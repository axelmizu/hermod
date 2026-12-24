#include "linkclean.h"

#include <QByteArrayView>

#include <algorithm>
#include <cstring>

namespace {

void toLower(std::string &s)
{
    for (char &c : s)
        if (c >= 'A' && c <= 'Z')
            c = char(c + 32);
}

bool startsWith(const std::string &s, const char *p)
{
    const size_t n = strlen(p);
    return s.size() >= n && s.compare(0, n, p) == 0;
}

std::vector<std::string> split(const std::string &s, char sep)
{
    std::vector<std::string> out;
    size_t start = 0;
    for (size_t i = 0; i <= s.size(); ++i)
        if (i == s.size() || s[i] == sep) {
            out.push_back(s.substr(start, i - start));
            start = i + 1;
        }
    return out;
}

// The same rules as the ad blocking's (src/adblock.cpp): "^" in a pattern is
// anything but a letter, digit, _ - . %, or the end.
inline bool isSeparator(char c)
{
    return !((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_'
             || c == '-' || c == '.' || c == '%');
}

// host is domain or a name under it; "example.*" stands for any ending.
bool hostMatches(const std::string &host, const std::string &domain)
{
    if (domain.size() > 2 && domain.compare(domain.size() - 2, 2, ".*") == 0) {
        const std::string base = domain.substr(0, domain.size() - 1); // "example."
        return host.compare(0, base.size(), base) == 0 || host.find("." + base) != std::string::npos;
    }
    if (host.size() == domain.size())
        return host == domain;
    return host.size() > domain.size() && host[host.size() - domain.size() - 1] == '.'
            && host.compare(host.size() - domain.size(), domain.size(), domain) == 0;
}

// Does pattern p match text t from position ti on? With endAnchor all of t must.
bool globAt(const std::string &p, const std::string &t, size_t ti, bool endAnchor)
{
    size_t pi = 0, starP = std::string::npos, starT = 0;
    for (;;) {
        if (pi == p.size()) {
            if (!endAnchor || ti == t.size())
                return true;
        } else if (p[pi] == '*') {
            starP = pi++;
            starT = ti;
            continue;
        } else if (ti < t.size() && (p[pi] == t[ti] || (p[pi] == '^' && isSeparator(t[ti])))) {
            ++pi;
            ++ti;
            continue;
        } else if (ti == t.size() && p[pi] == '^') {
            ++pi;
            continue;
        }
        if (starP != std::string::npos && starT < t.size()) {
            pi = starP + 1;
            ti = ++starT;
            continue;
        }
        return false;
    }
}

const char *const kTypes[] = { "subdocument", "frame", "xmlhttprequest", "xhr", "script", "image", "stylesheet", "css",
                               "media", "font", "other", "object", "ping", "beacon", "websocket" };

bool isType(const std::string &name)
{
    for (const char *t : kTypes)
        if (name == t)
            return true;
    return false;
}

} // namespace

bool LinkCleaner::parse(const std::string &line, Rule &r) const
{
    // The options start at the "$" before "removeparam" (a regular
    // expression after it may have a "$" of its own).
    size_t at = std::string::npos;
    for (size_t p = line.find("removeparam"); p != std::string::npos; p = line.find("removeparam", p + 1))
        if (p > 0 && (line[p - 1] == '$' || line[p - 1] == ',')) {
            at = p;
            break;
        }
    if (at == std::string::npos)
        return false;
    const size_t dollar = line.rfind('$', at - 1);
    if (dollar == std::string::npos)
        return false;
    std::string pattern = line.substr(0, dollar);
    const std::string options = line.substr(dollar + 1);
    if (startsWith(pattern, "@@")) {
        r.exception = true;
        pattern.erase(0, 2);
    }

    // Split at commas, except those escaped in a regular expression ("\,").
    std::vector<std::string> opts(1);
    for (size_t i = 0; i < options.size(); ++i) {
        if (options[i] == '\\' && i + 1 < options.size()) {
            opts.back() += options[i];
            opts.back() += options[++i];
        } else if (options[i] == ',') {
            opts.emplace_back();
        } else {
            opts.back() += options[i];
        }
    }
    bool removeparam = false, document = false, types = false;
    for (std::string opt : opts) {
        if (opt.empty())
            continue;
        std::string value;
        bool hasValue = false;
        const size_t eq = opt.find('=');
        if (eq != std::string::npos) {
            value = opt.substr(eq + 1);
            opt.erase(eq);
            hasValue = true;
        }
        toLower(opt);
        if (opt == "removeparam") {
            removeparam = true;
            if (!hasValue || value.empty()) {
                r.kind = Rule::All;
                continue;
            }
            r.value = QString::fromStdString(value);
            if (value[0] == '~') {
                r.invert = true;
                value.erase(0, 1);
            }
            const size_t close = value.rfind('/');
            if (value.size() > 2 && value[0] == '/' && close > 0) {
                std::string body = value.substr(1, close - 1);
                const std::string flags = value.substr(close + 1);
                for (size_t p = body.find("\\,"); p != std::string::npos; p = body.find("\\,", p))
                    body.erase(p, 1);
                QRegularExpression::PatternOptions o = QRegularExpression::NoPatternOption;
                if (flags.find('i') != std::string::npos)
                    o |= QRegularExpression::CaseInsensitiveOption;
                r.regex = QRegularExpression(QString::fromStdString(body), o);
                if (!r.regex.isValid())
                    return false;
                r.kind = Rule::Pattern;
            } else {
                r.kind = Rule::Name;
                r.name = QString::fromStdString(value);
            }
        } else if (opt == "domain" || opt == "from") {
            for (std::string d : split(value, '|')) {
                if (d.empty())
                    continue;
                if (d.find('/') != std::string::npos)
                    return false; // regular expressions for sites aren't read
                toLower(d);
                if (d[0] == '~')
                    r.notDomains.push_back(d.substr(1));
                else
                    r.domains.push_back(d);
            }
        } else if (opt == "document" || opt == "doc") {
            document = types = true;
        } else if (isType(opt)) {
            types = true; // only for what a page asks for itself
        } else if (opt.size() > 1 && opt[0] == '~' && isType(opt.substr(1))) {
            // Every kind but that one: addresses opened too.
        } else if (opt == "important") {
            r.important = true;
        } else if (opt == "match-case") {
            // Addresses are compared without regard to case anyway.
        } else {
            return false; // ~document, third-party, app, and the like: not for this
        }
    }
    // Without a kind of request named, AdGuard's rules are for addresses
    // opened (documents) only; with kinds named, only if that's one of them.
    if (!removeparam || (types && !document))
        return false;

    if (!pattern.empty() && pattern.back() == '|' && !(pattern.size() >= 2 && pattern.compare(pattern.size() - 2, 2, "||") == 0)) {
        r.endAnchor = true;
        pattern.pop_back();
    }
    if (startsWith(pattern, "||")) {
        r.hostAnchor = true;
        pattern.erase(0, 2);
    } else if (startsWith(pattern, "|")) {
        r.startAnchor = true;
        pattern.erase(0, 1);
    }
    toLower(pattern);
    if (pattern.size() > 1 && pattern.front() == '/' && pattern.back() == '/')
        return false; // a regular expression for addresses: not read
    while (!pattern.empty() && pattern.back() == '*' && !r.endAnchor)
        pattern.pop_back();
    if (!r.hostAnchor && !r.startAnchor)
        while (!pattern.empty() && pattern.front() == '*')
            pattern.erase(0, 1);
    r.pattern = pattern;
    return true;
}

void LinkCleaner::add(Rule &&r)
{
    if (!r.exception && !r.important && r.kind == Rule::Name && !r.invert && r.pattern.empty() && !r.hostAnchor
        && !r.startAnchor && r.domains.empty() && r.notDomains.empty()) {
        m_names.insert(r.name);
        return;
    }
    const int index = int(m_rules.size());
    // "||host^", "||host/...", "||host:": found by the host.
    std::string key;
    if (r.hostAnchor) {
        const size_t end = r.pattern.find_first_of("^/:");
        if (end != std::string::npos && end > 0) {
            key = r.pattern.substr(0, end);
            if (key.find_first_of("*|?=&") != std::string::npos || key.back() == '.')
                key.clear();
        }
    }
    m_rules.push_back(std::move(r));
    if (key.empty())
        m_others.push_back(index);
    else
        m_byHost[key].push_back(index);
}

void LinkCleaner::addList(const QByteArray &text)
{
    qsizetype start = 0;
    while (start < text.size()) {
        qsizetype end = text.indexOf('\n', start);
        if (end < 0)
            end = text.size();
        const QByteArrayView line = QByteArrayView(text).sliced(start, end - start).trimmed();
        start = end + 1;
        if (line.isEmpty() || line.front() == '!' || line.front() == '[' || !line.contains(QByteArrayView("removeparam"))
            || line.contains(QByteArrayView("badfilter")))
            continue;
        Rule r;
        if (parse(std::string(line.data(), size_t(line.size())), r))
            add(std::move(r));
    }
}

bool LinkCleaner::matches(const Rule &r, const std::string &address, size_t hostStart, size_t hostEnd,
                          const std::string &host)
{
    if (!r.domains.empty()
        && std::none_of(r.domains.begin(), r.domains.end(), [&](const std::string &d) { return hostMatches(host, d); }))
        return false;
    if (std::any_of(r.notDomains.begin(), r.notDomains.end(), [&](const std::string &d) { return hostMatches(host, d); }))
        return false;
    if (r.pattern.empty())
        return true;
    if (r.hostAnchor) {
        for (size_t p = hostStart; p < hostEnd; ++p)
            if ((p == hostStart || address[p - 1] == '.') && globAt(r.pattern, address, p, r.endAnchor))
                return true;
        return false;
    }
    if (r.startAnchor)
        return globAt(r.pattern, address, 0, r.endAnchor);
    return globAt("*" + r.pattern, address, 0, r.endAnchor);
}

bool LinkCleaner::takes(const Rule &r, const QString &name, const QString &part)
{
    switch (r.kind) {
    case Rule::All:
        return true;
    case Rule::Name:
        return (name == r.name) != r.invert;
    case Rule::Pattern:
        return r.regex.match(part).hasMatch() != r.invert;
    }
    return false;
}

QUrl LinkCleaner::clean(const QUrl &url, QStringList *removed) const
{
    if (removed)
        removed->clear();
    if (!url.hasQuery() || (url.scheme() != QLatin1String("https") && url.scheme() != QLatin1String("http")))
        return url;

    std::string address = url.toString(QUrl::FullyEncoded).toStdString();
    toLower(address);
    const std::string host = url.host(QUrl::FullyEncoded).toLower().toStdString();
    size_t hostStart = address.find("://");
    hostStart = hostStart == std::string::npos ? 0 : hostStart + 3;
    const size_t slash = address.find_first_of("/?#", hostStart);
    const size_t atSign = address.find('@', hostStart);
    if (atSign != std::string::npos && atSign < slash)
        hostStart = atSign + 1;
    const size_t hostEndAt = address.find_first_of(":/?#", hostStart);
    const size_t hostEnd = hostEndAt == std::string::npos ? address.size() : hostEndAt;

    // The rules for this address, and the exceptions: all of them, or those
    // of one parameter (by the value of the rules they cancel).
    std::vector<const Rule *> rules;
    bool keepAll = false, keepAllImportant = false;
    QSet<QString> kept, keptImportant;
    auto consider = [&](int i) {
        const Rule &r = m_rules[size_t(i)];
        if (!matches(r, address, hostStart, hostEnd, host))
            return;
        if (!r.exception)
            rules.push_back(&r);
        else if (r.value.isEmpty())
            (r.important ? keepAllImportant : keepAll) = true;
        else
            (r.important ? keptImportant : kept).insert(r.value);
    };
    for (size_t start = 0;;) {
        auto it = m_byHost.find(host.substr(start));
        if (it != m_byHost.end())
            for (int i : it->second)
                consider(i);
        const size_t dot = host.find('.', start);
        if (dot == std::string::npos)
            break;
        start = dot + 1;
    }
    for (int i : m_others)
        consider(i);
    auto cancelled = [&](bool important, const QString &value) {
        if (keepAllImportant || keptImportant.contains(value))
            return true;
        return !important && (keepAll || kept.contains(value));
    };
    if (keepAllImportant || (keepAll && std::none_of(rules.begin(), rules.end(), [](const Rule *r) { return r->important; })))
        return url;

    const QStringList parts = url.query(QUrl::FullyEncoded).split(QLatin1Char('&'));
    QStringList names, decoded;
    for (const QString &part : parts) {
        const qsizetype eq = part.indexOf(QLatin1Char('='));
        const QString name = eq < 0 ? part : part.left(eq);
        names << QUrl::fromPercentEncoding(name.toUtf8());
        decoded << QUrl::fromPercentEncoding(part.toUtf8());
    }
    std::vector<bool> gone(size_t(parts.size()), false);
    bool any = false;
    for (qsizetype i = 0; i < parts.size(); ++i)
        if (!parts[i].isEmpty() && m_names.contains(names[i]) && !cancelled(false, names[i])) {
            gone[size_t(i)] = true;
            any = true;
        }
    for (const Rule *r : rules) {
        if (cancelled(r->important, r->value))
            continue;
        for (qsizetype i = 0; i < parts.size(); ++i)
            if (!gone[size_t(i)] && !parts[i].isEmpty() && takes(*r, names[i], decoded[i])) {
                gone[size_t(i)] = true;
                any = true;
            }
    }
    if (!any)
        return url;

    QStringList left;
    for (qsizetype i = 0; i < parts.size(); ++i) {
        if (!gone[size_t(i)])
            left << parts[i];
        else if (removed)
            removed->append(names[i]);
    }
    while (!left.isEmpty() && left.back().isEmpty())
        left.removeLast();
    QUrl out = url;
    out.setQuery(left.isEmpty() ? QString() : left.join(QLatin1Char('&')), QUrl::TolerantMode);
    return out;
}
