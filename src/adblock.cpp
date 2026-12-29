#include "adblock.h"
#include "siteagent.h"
#include "linkclean.h"
#include "sitedata.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QSaveFile>
#include <QSettings>
#include <QStandardPaths>
#include <QThread>
#include <QUrl>
#include <QtWebEngineQuick/QQuickWebEngineProfile>

#include <libpsl.h>

#include <algorithm>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace {

// ---- the lists Hermod offers: AdGuard's (GPL-3.0), from filters.adtidy.org

struct ListInfo
{
    int id;
    const char *name;
    const char *description;
    bool defaultOn;
};

const ListInfo kLists[] = {
    { 2, "AdGuard Base", "Blocks ads on most websites.", true },
    { 3, "AdGuard Tracking Protection", "Blocks trackers and analytics that follow you around the web.", true },
    { 4, "AdGuard Social Media", "Removes share and like buttons and other social media widgets.", false },
    { 18, "AdGuard Cookie Notices", "Hides many cookie consent banners.", false },
    { 19, "AdGuard Popups", "Hides newsletter, push notification and other pop-ups.", false },
    { 21, "AdGuard Other Annoyances", "Hides other irritating page elements.", false },
};

const ListInfo *listInfo(int id)
{
    for (const ListInfo &l : kLists)
        if (l.id == id)
            return &l;
    return nullptr;
}

// AdGuard URL Tracking: its $removeparam rules take tracking out of links
// (LinkCleaner). Not one of the lists above: it has a switch of its own.
constexpr int kLinksList = 17;

constexpr qint64 kUpdateEveryMs = 4LL * 24 * 3600 * 1000;

// ---- rule data

enum : uint32_t {
    TScript = 1u << 0,
    TImage = 1u << 1,
    TStylesheet = 1u << 2,
    TObject = 1u << 3,
    TXhr = 1u << 4,
    TSubdocument = 1u << 5,
    TPing = 1u << 6,
    TMedia = 1u << 7,
    TFont = 1u << 8,
    TWebSocket = 1u << 9,
    TOther = 1u << 10,
    TAllRequests = (1u << 11) - 1,
};
enum : uint8_t { PartyAny, PartyFirst, PartyThird };
enum : uint8_t { FException = 1, FImportant = 2 };
// What a page-level exception (@@...$document, $generichide, ...) switches off.
enum : uint8_t {
    DocUrlBlock = 1,
    DocGenericHide = 2,
    DocSpecificHide = 4,
    DocElemHide = DocGenericHide | DocSpecificHide,
};

uint64_t hash64(const char *s, size_t n)
{
    uint64_t h = 1469598103934665603ULL; // FNV-1a
    for (size_t i = 0; i < n; ++i) {
        h ^= uint8_t(s[i]);
        h *= 1099511628211ULL;
    }
    return h;
}
uint64_t hash64(const std::string &s) { return hash64(s.data(), s.size()); }

inline bool isTokenChar(char c) { return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '%'; }
// "^" in a rule: anything but a letter, digit, _ - . %, or the end.
inline bool isSeparator(char c)
{
    return !((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_'
             || c == '-' || c == '.' || c == '%');
}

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

// host is domain or a subdomain of it; "example.*" stands for any ending.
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

// Does pattern p match text t from position ti on? "*" is any run of
// characters, "^" a separator or the end. With endAnchor all of t must match.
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

struct Request
{
    std::string url; // lowercased
    size_t hostStart = 0, hostEnd = 0;
    std::string host;
    std::string pageHost;
    uint32_t type = TOther;
    bool thirdParty = false;
};

struct Rule
{
    uint32_t types = TAllRequests;
    uint8_t party = PartyAny;
    uint8_t flags = 0;
    uint8_t doc = 0;
    int32_t domains = -1;
    bool operator==(const Rule &o) const
    {
        return types == o.types && party == o.party && flags == o.flags && doc == o.doc && domains == o.domains;
    }
};
struct RuleHash
{
    size_t operator()(const Rule &r) const
    {
        return std::hash<uint64_t>()((uint64_t(r.types) << 32) ^ (uint64_t(r.party) << 24)
                                     ^ (uint64_t(r.flags) << 16) ^ (uint64_t(r.doc) << 8)
                                     ^ (uint64_t(uint32_t(r.domains)) * 0x9E3779B97F4A7C15ULL));
    }
};

struct Pattern
{
    std::string body; // lowercased; unanchored patterns start with '*'
    bool hostAnchor = false;
    bool endAnchor = false;
    uint32_t rule = 0;
};

struct DomainList
{
    std::vector<std::string> include, exclude;
};

// A set of network rules with fast lookup: rules for a whole host by the
// host's hash, the others by the hash of one "token" (a run of letters and
// digits) they need to find in the address.
class RuleSet
{
public:
    std::vector<Rule> rules;
    std::vector<DomainList> domainLists;
    std::vector<Pattern> patterns;
    size_t count = 0;

    void addHost(const std::string &host, const Rule &r)
    {
        m_pendingHosts.emplace_back(hash64(host), intern(r));
        ++count;
    }
    void addPattern(Pattern p, const Rule &r)
    {
        p.rule = intern(r);
        const uint32_t index = uint32_t(patterns.size());
        uint64_t token;
        if (pickToken(p, token))
            m_pendingTokens.emplace_back(token, index);
        else
            m_untokenized.push_back(index);
        patterns.push_back(std::move(p));
        ++count;
    }
    void finish()
    {
        for (auto *pending : { &m_pendingHosts, &m_pendingTokens }) {
            std::sort(pending->begin(), pending->end());
            pending->erase(std::unique(pending->begin(), pending->end()), pending->end());
        }
        split(m_pendingHosts, m_hostHashes, m_hostRules);
        split(m_pendingTokens, m_tokenHashes, m_tokenPatterns);
        m_ids.clear();
    }

    size_t untokenizedCount() const { return m_untokenized.size(); }
    size_t hostEntries() const { return m_hostHashes.size(); }

    // Calls f(rule) for each rule that matches the request.
    template<typename F>
    void match(const Request &q, F &&f) const
    {
        // Whole-host rules: the host and each parent domain.
        size_t start = 0;
        for (;;) {
            const uint64_t h = hash64(q.host.data() + start, q.host.size() - start);
            auto range = std::equal_range(m_hostHashes.begin(), m_hostHashes.end(), h);
            for (auto it = range.first; it != range.second; ++it) {
                const Rule &r = rules[m_hostRules[size_t(it - m_hostHashes.begin())]];
                if (optionsMatch(r, q))
                    f(r);
            }
            const size_t dot = q.host.find('.', start);
            if (dot == std::string::npos)
                break;
            start = dot + 1;
        }
        // Pattern rules, by the tokens of the address.
        const std::string &u = q.url;
        size_t i = 0;
        while (i < u.size()) {
            if (!isTokenChar(u[i])) {
                ++i;
                continue;
            }
            const size_t b = i;
            while (i < u.size() && isTokenChar(u[i]))
                ++i;
            const uint64_t h = hash64(u.data() + b, i - b);
            auto range = std::equal_range(m_tokenHashes.begin(), m_tokenHashes.end(), h);
            for (auto it = range.first; it != range.second; ++it)
                check(patterns[m_tokenPatterns[size_t(it - m_tokenHashes.begin())]], q, f);
        }
        for (uint32_t index : m_untokenized)
            check(patterns[index], q, f);
    }

private:
    template<typename F>
    void check(const Pattern &p, const Request &q, F &&f) const
    {
        const Rule &r = rules[p.rule];
        if (optionsMatch(r, q) && patternMatches(p, q))
            f(r);
    }

    bool optionsMatch(const Rule &r, const Request &q) const
    {
        if (!(r.types & q.type))
            return false;
        if ((r.party == PartyFirst && q.thirdParty) || (r.party == PartyThird && !q.thirdParty))
            return false;
        if (r.domains >= 0) {
            const DomainList &d = domainLists[size_t(r.domains)];
            if (!d.include.empty()
                && std::none_of(d.include.begin(), d.include.end(),
                                [&](const std::string &x) { return hostMatches(q.pageHost, x); }))
                return false;
            for (const std::string &x : d.exclude)
                if (hostMatches(q.pageHost, x))
                    return false;
        }
        return true;
    }

    static bool patternMatches(const Pattern &p, const Request &q)
    {
        if (!p.hostAnchor)
            return globAt(p.body, q.url, 0, p.endAnchor);
        // "||": at the start of the host or of any of its labels.
        for (size_t pos = q.hostStart; pos < q.hostEnd; ++pos) {
            if (pos != q.hostStart && q.url[pos - 1] != '.')
                continue;
            if (globAt(p.body, q.url, pos, p.endAnchor))
                return true;
        }
        return false;
    }

    // The longest run of letters and digits the address must contain whole.
    static bool pickToken(const Pattern &p, uint64_t &token)
    {
        const std::string &s = p.body;
        size_t bestLen = 0, bestStart = 0, bestEnd = 0;
        size_t i = 0;
        while (i < s.size()) {
            if (!isTokenChar(s[i])) {
                ++i;
                continue;
            }
            const size_t b = i;
            while (i < s.size() && isTokenChar(s[i]))
                ++i;
            // At position 0 the pattern is anchored (unanchored ones start with '*').
            const bool okBefore = b == 0 || s[b - 1] != '*';
            const bool okAfter = i == s.size() ? p.endAnchor : s[i] != '*';
            if (!okBefore || !okAfter || i - b < 2)
                continue;
            // Prefer tokens that few addresses contain: "https" or "js" would
            // put a rule in a bucket checked for nearly every request.
            static const std::unordered_set<std::string> common = {
                "http", "https", "www", "com", "net", "org", "js", "css", "html", "php", "jpg", "png", "gif",
                "json", "min", "static", "cdn", "api", "assets", "img", "images", "ad", "ads", "v1", "v2",
            };
            const bool isCommon = common.count(s.substr(b, i - b)) > 0;
            const size_t score = (isCommon ? 0 : 1000) + (i - b);
            if (score > bestLen) {
                bestLen = score;
                bestStart = b;
                bestEnd = i;
            }
        }
        if (bestLen == 0)
            return false;
        bestLen = bestEnd - bestStart;
        token = hash64(s.data() + bestStart, bestLen);
        return true;
    }

    uint32_t intern(const Rule &r)
    {
        auto it = m_ids.find(r);
        if (it != m_ids.end())
            return it->second;
        const uint32_t id = uint32_t(rules.size());
        rules.push_back(r);
        m_ids.emplace(r, id);
        return id;
    }

    static void split(std::vector<std::pair<uint64_t, uint32_t>> &pairs, std::vector<uint64_t> &hashes,
                      std::vector<uint32_t> &values)
    {
        hashes.reserve(pairs.size());
        values.reserve(pairs.size());
        for (const auto &p : pairs) {
            hashes.push_back(p.first);
            values.push_back(p.second);
        }
        pairs.clear();
        pairs.shrink_to_fit();
    }

    std::unordered_map<Rule, uint32_t, RuleHash> m_ids;
    std::vector<std::pair<uint64_t, uint32_t>> m_pendingHosts, m_pendingTokens;
    std::vector<uint64_t> m_hostHashes, m_tokenHashes;
    std::vector<uint32_t> m_hostRules, m_tokenPatterns, m_untokenized;
};

// Element hiding: "##selector" everywhere, "a.com,b.com##selector" on those
// sites, "a.com#@#selector" exceptions, "a.com#$#selector { style }".
struct HideEntry
{
    std::string selector;
    std::vector<std::string> exclude;
};

const char *const kExtendedCss[] = { ":-abp-", ":contains(", ":has-text(", ":xpath(", ":upward(",
                                     ":matches-css", ":nth-ancestor(", ":remove(", ":style(",
                                     ":matches-attr(", ":matches-property(", ":min-text-length(",
                                     ":watch-attr(", ":others(", ":if(", ":if-not(", ":matches-path(" };

bool isPlainCss(const std::string &selector)
{
    for (const char *marker : kExtendedCss)
        if (selector.find(marker) != std::string::npos)
            return false;
    return !selector.empty();
}

} // namespace

// ---- the engine built from the enabled lists (immutable once built)

class FilterEngine
{
public:
    RuleSet network;   // block and exception rules for requests
    RuleSet pageRules; // page-level exceptions ($document, $generichide, ...)
    std::vector<std::string> generic;
    std::vector<HideEntry> genericExcluded;
    std::unordered_map<std::string, std::vector<HideEntry>> specific;
    std::unordered_map<std::string, std::unordered_set<std::string>> exceptions;
    std::unordered_map<std::string, std::vector<std::string>> styles;
    std::vector<std::string> wildcardDomains; // "example.*" keys of specific/exceptions/styles
    QByteArray genericJson;
    QHash<int, int> rulesPerList;
    int hidingCount = 0;

    void addList(int id, const QByteArray &text);
    void finish();
    bool shouldBlock(const Request &q) const;
    quint8 pageFlags(const Request &page) const;
    QString cosmeticScript(const std::string &host, quint8 flags) const;

private:
    bool parseNetwork(std::string line);
    bool parseCosmetic(const std::string &line);
    bool parseDomains(const std::string &text, char sep, DomainList &out) const;
    std::unordered_set<std::string> m_badfilters;
    std::unordered_set<std::string> m_genericExceptions;
};

bool FilterEngine::parseDomains(const std::string &text, char sep, DomainList &out) const
{
    for (std::string d : split(text, sep)) {
        if (d.empty())
            continue;
        if (d[0] == '/' || d.find('/') != std::string::npos)
            return false; // regular expressions are not supported
        toLower(d);
        if (d[0] == '~')
            out.exclude.push_back(d.substr(1));
        else
            out.include.push_back(d);
    }
    return true;
}

bool FilterEngine::parseCosmetic(const std::string &line)
{
    // Find the marker; what comes before it must be a list of domains.
    static const char *const markers[] = { "#@$?#", "#$?#", "#@%#", "#%#", "#@?#", "#?#", "#@$#", "#$#", "#@#", "##" };
    size_t at = std::string::npos;
    const char *marker = nullptr;
    for (const char *m : markers) {
        const size_t p = line.find(m);
        if (p != std::string::npos && (at == std::string::npos || p < at || (p == at && strlen(m) > strlen(marker)))) {
            at = p;
            marker = m;
        }
    }
    if (!marker) {
        if (line.find("$$") != std::string::npos || line.find("$@$") != std::string::npos) {
            const size_t p = line.find('$');
            const std::string d = line.substr(0, p);
            if (d.find_first_of("/|^*") == std::string::npos)
                return true; // HTML filtering: not supported, but it is a cosmetic rule
        }
        return false;
    }
    const std::string domains = line.substr(0, at);
    if (domains.find_first_of("/|^$=?&") != std::string::npos)
        return false; // a network rule that happens to contain '#'
    const std::string rule = line.substr(at + strlen(marker));
    const std::string kind = marker;
    if (kind != "##" && kind != "#@#" && kind != "#$#")
        return true; // extended CSS, scriptlets, JavaScript: not supported

    DomainList d;
    if (!parseDomains(domains, ',', d))
        return true;

    if (kind == "#$#") {
        // "selector { style }": only plain CSS, only on named sites.
        if (d.include.empty() || rule.find('{') == std::string::npos || rule.find("remove:") != std::string::npos
            || !isPlainCss(rule))
            return true;
        for (const std::string &host : d.include) {
            styles[host].push_back(rule);
            if (host.size() > 2 && host.compare(host.size() - 2, 2, ".*") == 0)
                wildcardDomains.push_back(host);
        }
        ++hidingCount;
        return true;
    }
    if (!isPlainCss(rule))
        return true;
    if (kind == "#@#") {
        if (d.include.empty())
            m_genericExceptions.insert(rule);
        for (const std::string &host : d.include) {
            exceptions[host].insert(rule);
            if (host.size() > 2 && host.compare(host.size() - 2, 2, ".*") == 0)
                wildcardDomains.push_back(host);
        }
        return true;
    }
    ++hidingCount;
    if (d.include.empty()) {
        if (d.exclude.empty())
            generic.push_back(rule);
        else
            genericExcluded.push_back({ rule, d.exclude });
        return true;
    }
    for (const std::string &host : d.include) {
        specific[host].push_back({ rule, d.exclude });
        if (host.size() > 2 && host.compare(host.size() - 2, 2, ".*") == 0)
            wildcardDomains.push_back(host);
    }
    return true;
}

bool FilterEngine::parseNetwork(std::string line)
{
    Rule rule;
    if (startsWith(line, "@@")) {
        rule.flags |= FException;
        line.erase(0, 2);
    }
    // Regular expression rules are not supported.
    if (line.size() > 1 && line[0] == '/') {
        const size_t close = line.find("/$", 1);
        if (line.back() == '/' || close != std::string::npos)
            return false;
    }

    std::string pattern = line, options;
    const size_t dollar = line.rfind('$');
    if (dollar != std::string::npos) {
        pattern = line.substr(0, dollar);
        options = line.substr(dollar + 1);
    }

    uint32_t positive = 0, negative = 0;
    bool documentLevel = false;
    if (!options.empty()) {
        for (std::string opt : split(options, ',')) {
            if (opt.empty() || opt.find_first_not_of('_') == std::string::npos)
                continue; // "$_": does nothing
            std::string value;
            const size_t eq = opt.find('=');
            if (eq != std::string::npos) {
                value = opt.substr(eq + 1);
                opt.erase(eq);
            }
            toLower(opt);
            const bool neg = !opt.empty() && opt[0] == '~';
            if (neg)
                opt.erase(0, 1);

            static const std::unordered_map<std::string, uint32_t> types = {
                { "script", TScript }, { "image", TImage }, { "stylesheet", TStylesheet }, { "css", TStylesheet },
                { "object", TObject }, { "object-subrequest", TObject }, { "xmlhttprequest", TXhr }, { "xhr", TXhr },
                { "subdocument", TSubdocument }, { "frame", TSubdocument }, { "ping", TPing }, { "beacon", TPing },
                { "media", TMedia }, { "font", TFont }, { "websocket", TWebSocket }, { "other", TOther },
            };
            auto type = types.find(opt);
            if (type != types.end()) {
                (neg ? negative : positive) |= type->second;
            } else if (opt == "all" && !neg) {
                positive |= TAllRequests;
            } else if (opt == "third-party" || opt == "3p") {
                rule.party = neg ? PartyFirst : PartyThird;
            } else if (opt == "first-party" || opt == "1p") {
                rule.party = neg ? PartyThird : PartyFirst;
            } else if ((opt == "domain" || opt == "from") && !neg) {
                DomainList d;
                if (!parseDomains(value, '|', d))
                    return false;
                rule.domains = int32_t(network.domainLists.size()); // set again below for page rules
                network.domainLists.push_back(std::move(d));
            } else if (opt == "important" && !neg) {
                rule.flags |= FImportant;
            } else if (opt == "match-case") {
                // Matched without regard to case anyway.
            } else if ((opt == "document" || opt == "doc") && !neg && (rule.flags & FException)) {
                rule.doc |= DocUrlBlock | DocElemHide;
                documentLevel = true;
            } else if (opt == "urlblock" && (rule.flags & FException)) {
                rule.doc |= DocUrlBlock;
                documentLevel = true;
            } else if ((opt == "elemhide" || opt == "ehide") && (rule.flags & FException)) {
                rule.doc |= DocElemHide;
                documentLevel = true;
            } else if ((opt == "generichide" || opt == "ghide") && (rule.flags & FException)) {
                rule.doc |= DocGenericHide;
                documentLevel = true;
            } else if ((opt == "specifichide" || opt == "shide") && (rule.flags & FException)) {
                rule.doc |= DocSpecificHide;
                documentLevel = true;
            } else {
                // Anything else (redirect, removeparam, csp, popup, $document
                // blocking, ...) needs features Hermod doesn't have.
                return false;
            }
        }
    }
    if (positive)
        rule.types = positive & ~negative;
    else if (negative)
        rule.types = TAllRequests & ~negative;

    Pattern p;
    if (!pattern.empty() && pattern.back() == '|' && !(pattern.size() >= 2 && pattern.compare(pattern.size() - 2, 2, "||") == 0)) {
        p.endAnchor = true;
        pattern.pop_back();
    }
    bool startAnchor = false;
    if (startsWith(pattern, "||")) {
        p.hostAnchor = true;
        pattern.erase(0, 2);
    } else if (startsWith(pattern, "|")) {
        startAnchor = true;
        pattern.erase(0, 1);
    }
    toLower(pattern);
    while (pattern.size() > 1 && pattern.back() == '*' && !p.endAnchor)
        pattern.pop_back();

    RuleSet &set = documentLevel ? pageRules : network;
    if (documentLevel && rule.domains >= 0) {
        // The domain list was stored with the network rules; move it.
        DomainList d = network.domainLists.back();
        network.domainLists.pop_back();
        rule.domains = int32_t(pageRules.domainLists.size());
        pageRules.domainLists.push_back(std::move(d));
    }
    if (documentLevel)
        rule.types = TAllRequests;

    auto isHost = [](const std::string &s) {
        return !s.empty() && s.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789.-") == std::string::npos
                && s.find('.') != std::string::npos && s.front() != '.' && s.back() != '.';
    };
    // "||host^": the host and its subdomains.
    if (p.hostAnchor && !p.endAnchor && pattern.size() > 1 && pattern.back() == '^'
        && isHost(pattern.substr(0, pattern.size() - 1))) {
        set.addHost(pattern.substr(0, pattern.size() - 1), rule);
        return true;
    }
    // A bare host name ("ads.example.com"): treated the same way.
    static const std::unordered_set<std::string> fileEndings = {
        "js", "css", "php", "html", "htm", "gif", "png", "jpg", "jpeg", "svg", "swf", "json", "xml",
        "txt", "aspx", "asp", "cgi", "mp4", "webp", "ico", "jsp", "pl", "woff", "woff2", "ttf"
    };
    if (!p.hostAnchor && !startAnchor && !p.endAnchor && isHost(pattern)
        && !fileEndings.count(pattern.substr(pattern.rfind('.') + 1))) {
        set.addHost(pattern, rule);
        return true;
    }
    p.body = (p.hostAnchor || startAnchor) ? pattern : "*" + pattern;
    if (p.body.empty())
        p.body = "*";
    set.addPattern(std::move(p), rule);
    return true;
}

void FilterEngine::addList(int id, const QByteArray &text)
{
    const size_t before = network.count + pageRules.count + size_t(hidingCount);
    std::vector<std::string> lines;
    lines.reserve(size_t(text.count('\n')) + 1);
    qsizetype start = 0;
    while (start < text.size()) {
        qsizetype end = text.indexOf('\n', start);
        if (end < 0)
            end = text.size();
        const QByteArrayView line = QByteArrayView(text).sliced(start, end - start).trimmed();
        start = end + 1;
        if (line.isEmpty() || line.front() == '!' || line.front() == '[')
            continue;
        lines.emplace_back(line.data(), size_t(line.size()));
    }
    // "rule$badfilter" switches "rule" off.
    for (const std::string &l : lines) {
        const size_t dollar = l.rfind('$');
        if (dollar == std::string::npos || l.find("badfilter", dollar) == std::string::npos)
            continue;
        std::string kept;
        for (const std::string &opt : split(l.substr(dollar + 1), ','))
            if (opt != "badfilter")
                kept += (kept.empty() ? "" : ",") + opt;
        m_badfilters.insert(l.substr(0, dollar) + (kept.empty() ? "" : "$" + kept));
    }
    for (const std::string &l : lines) {
        if (m_badfilters.count(l) || l.find("badfilter") != std::string::npos)
            continue;
        if (!parseCosmetic(l))
            parseNetwork(l);
    }
    rulesPerList[id] = int(network.count + pageRules.count + size_t(hidingCount) - before);
}

void FilterEngine::finish()
{
    network.finish();
    pageRules.finish();
    std::sort(wildcardDomains.begin(), wildcardDomains.end());
    wildcardDomains.erase(std::unique(wildcardDomains.begin(), wildcardDomains.end()), wildcardDomains.end());
    std::sort(generic.begin(), generic.end());
    generic.erase(std::unique(generic.begin(), generic.end()), generic.end());
    generic.erase(std::remove_if(generic.begin(), generic.end(),
                                 [this](const std::string &s) { return m_genericExceptions.count(s) > 0; }),
                  generic.end());
    QJsonArray array;
    for (const std::string &s : generic)
        array.append(QString::fromStdString(s));
    genericJson = QJsonDocument(array).toJson(QJsonDocument::Compact);
    m_badfilters.clear();
}

bool FilterEngine::shouldBlock(const Request &q) const
{
    bool block = false, importantBlock = false, allow = false, importantAllow = false;
    network.match(q, [&](const Rule &r) {
        if (r.flags & FException)
            (r.flags & FImportant ? importantAllow : allow) = true;
        else
            (r.flags & FImportant ? importantBlock : block) = true;
    });
    if (importantBlock)
        return !importantAllow;
    return block && !allow && !importantAllow;
}

quint8 FilterEngine::pageFlags(const Request &page) const
{
    quint8 flags = 0;
    pageRules.match(page, [&](const Rule &r) { flags |= r.doc; });
    return flags;
}

QString FilterEngine::cosmeticScript(const std::string &host, quint8 flags) const
{
    // Keys that apply to this host: the host, its parent domains, and any
    // matching "example.*".
    std::vector<std::string> keys;
    for (size_t start = 0;;) {
        keys.push_back(host.substr(start));
        const size_t dot = host.find('.', start);
        if (dot == std::string::npos)
            break;
        start = dot + 1;
    }
    for (const std::string &w : wildcardDomains)
        if (hostMatches(host, w))
            keys.push_back(w);

    std::unordered_set<std::string> except;
    for (const std::string &k : keys) {
        auto it = exceptions.find(k);
        if (it != exceptions.end())
            except.insert(it->second.begin(), it->second.end());
    }
    auto excluded = [&](const HideEntry &e) {
        return except.count(e.selector) > 0
                || std::any_of(e.exclude.begin(), e.exclude.end(), [&](const std::string &x) { return hostMatches(host, x); });
    };

    QJsonArray specificArray, styleArray;
    if (!(flags & DocSpecificHide)) {
        for (const std::string &k : keys) {
            auto it = specific.find(k);
            if (it != specific.end())
                for (const HideEntry &e : it->second)
                    if (!excluded(e))
                        specificArray.append(QString::fromStdString(e.selector));
            auto st = styles.find(k);
            if (st != styles.end())
                for (const std::string &css : st->second)
                    styleArray.append(QString::fromStdString(css));
        }
    }
    QByteArray genericPart = "[]";
    if (!(flags & DocGenericHide)) {
        for (const HideEntry &e : genericExcluded)
            if (!excluded(e))
                specificArray.append(QString::fromStdString(e.selector));
        bool touchesGeneric = false;
        for (const std::string &s : except)
            if (std::binary_search(generic.begin(), generic.end(), s)) {
                touchesGeneric = true;
                break;
            }
        if (!touchesGeneric) {
            genericPart = genericJson;
        } else {
            QJsonArray filtered;
            for (const std::string &s : generic)
                if (!except.count(s))
                    filtered.append(QString::fromStdString(s));
            genericPart = QJsonDocument(filtered).toJson(QJsonDocument::Compact);
        }
    }
    if (genericPart == "[]" && specificArray.isEmpty() && styleArray.isEmpty())
        return QString();

    QByteArray js;
    js.reserve(genericPart.size() + 4096);
    js += "(() => {\n"
          "if (window.__hermodCosmetic) return;\n"
          "window.__hermodCosmetic = true;\n"
          "const sheet = new CSSStyleSheet();\n"
          "const hide = (list) => {\n"
          "  for (let i = 0; i < list.length; i += 250) {\n"
          "    const chunk = list.slice(i, i + 250);\n"
          "    try { sheet.insertRule(chunk.join(',') + '{display:none!important}', sheet.cssRules.length); }\n"
          "    catch (e) { for (const s of chunk) { try { sheet.insertRule(s + '{display:none!important}', sheet.cssRules.length); } catch (e2) {} } }\n"
          "  }\n"
          "};\n"
          "hide(";
    js += genericPart;
    js += ");\nhide(";
    js += QJsonDocument(specificArray).toJson(QJsonDocument::Compact);
    js += ");\nfor (const css of ";
    js += QJsonDocument(styleArray).toJson(QJsonDocument::Compact);
    js += ") { try { sheet.insertRule(css, sheet.cssRules.length); } catch (e) {} }\n"
          "document.adoptedStyleSheets = [...document.adoptedStyleSheets, sheet];\n"
          "})();\n";
    return QString::fromUtf8(js);
}

// ---- requests

namespace {

uint32_t typeBit(QWebEngineUrlRequestInfo::ResourceType t)
{
    switch (t) {
    case QWebEngineUrlRequestInfo::ResourceTypeSubFrame:
    case QWebEngineUrlRequestInfo::ResourceTypeNavigationPreloadSubFrame:
        return TSubdocument;
    case QWebEngineUrlRequestInfo::ResourceTypeStylesheet:
        return TStylesheet;
    case QWebEngineUrlRequestInfo::ResourceTypeScript:
    case QWebEngineUrlRequestInfo::ResourceTypeWorker:
    case QWebEngineUrlRequestInfo::ResourceTypeSharedWorker:
    case QWebEngineUrlRequestInfo::ResourceTypeServiceWorker:
        return TScript;
    case QWebEngineUrlRequestInfo::ResourceTypeImage:
    case QWebEngineUrlRequestInfo::ResourceTypeFavicon:
        return TImage;
    case QWebEngineUrlRequestInfo::ResourceTypeFontResource:
        return TFont;
    case QWebEngineUrlRequestInfo::ResourceTypeObject:
    case QWebEngineUrlRequestInfo::ResourceTypePluginResource:
        return TObject;
    case QWebEngineUrlRequestInfo::ResourceTypeMedia:
        return TMedia;
    case QWebEngineUrlRequestInfo::ResourceTypeXhr:
    case QWebEngineUrlRequestInfo::ResourceTypeJson:
        return TXhr;
    case QWebEngineUrlRequestInfo::ResourceTypePing:
    case QWebEngineUrlRequestInfo::ResourceTypeCspReport:
        return TPing;
    case QWebEngineUrlRequestInfo::ResourceTypeWebSocket:
        return TWebSocket;
    default:
        return TOther;
    }
}

std::string registrable(const std::string &host)
{
    if (host.empty())
        return host;
    const char *r = psl_registrable_domain(psl_builtin(), host.c_str());
    return r ? std::string(r) : host;
}

Request makeRequest(const QUrl &url)
{
    Request q;
    q.url = url.toString(QUrl::FullyEncoded).toStdString();
    toLower(q.url);
    q.host = url.host(QUrl::FullyEncoded).toLower().toStdString();
    const size_t scheme = q.url.find("://");
    q.hostStart = scheme == std::string::npos ? 0 : scheme + 3;
    const size_t at = q.url.find('@', q.hostStart);
    const size_t slash = q.url.find_first_of("/?#", q.hostStart);
    if (at != std::string::npos && at < slash)
        q.hostStart = at + 1;
    const size_t end = q.url.find_first_of(":/?#", q.hostStart);
    q.hostEnd = end == std::string::npos ? q.url.size() : end;
    return q;
}

QString pageKey(const QUrl &url) { return url.adjusted(QUrl::RemoveFragment).toString(); }

QString siteHost(const QString &urlOrHost)
{
    QString host = urlOrHost.contains(QLatin1String("://")) ? QUrl(urlOrHost).host() : urlOrHost;
    host = host.toLower();
    if (host.startsWith(QLatin1String("www.")))
        host.remove(0, 4);
    return host;
}

} // namespace

// ---- AdBlocker

AdBlocker::AdBlocker(QObject *parent)
    : QWebEngineUrlRequestInterceptor(parent)
{
    m_dir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + QStringLiteral("/adblock");
    QDir().mkpath(m_dir);

    QSettings s;
    s.beginGroup(QStringLiteral("adblock"));
    m_enabled = s.value(QStringLiteral("enabled"), true).toBool();
    m_enabledFlag = m_enabled;
    if (s.contains(QStringLiteral("lists"))) {
        for (const QString &id : s.value(QStringLiteral("lists")).toString().split(QLatin1Char(','), Qt::SkipEmptyParts))
            if (listInfo(id.toInt()))
                m_enabledLists << id.toInt();
    } else {
        for (const ListInfo &l : kLists)
            if (l.defaultOn)
                m_enabledLists << l.id;
    }
    m_allowed = s.value(QStringLiteral("allowedSites")).toStringList();
    m_allowedSnapshot = m_allowed;
    for (const ListInfo &l : kLists)
        m_updated[l.id] = s.value(QStringLiteral("updated/%1").arg(l.id), 0).toLongLong();
    m_updated[kLinksList] = s.value(QStringLiteral("updated/%1").arg(kLinksList), 0).toLongLong();
    s.endGroup();

    QFile hidden(m_dir + QStringLiteral("/hidden.json"));
    if (hidden.open(QIODevice::ReadOnly)) {
        for (const QJsonValue v : QJsonDocument::fromJson(hidden.readAll()).array()) {
            const QJsonObject o = v.toObject();
            const Hidden h { o.value(QStringLiteral("site")).toString(), o.value(QStringLiteral("selector")).toString(),
                             o.value(QStringLiteral("label")).toString(), qint64(o.value(QStringLiteral("added")).toDouble()) };
            if (!h.site.isEmpty() && !h.selector.isEmpty())
                m_hidden << h;
        }
    }

    m_network = new QNetworkAccessManager(this);
    m_network->setRedirectPolicy(QNetworkRequest::NoLessSafeRedirectPolicy);

    m_notifyTimer.setSingleShot(true);
    m_notifyTimer.setInterval(300);
    connect(&m_notifyTimer, &QTimer::timeout, this, [this]() {
        m_notifyPending = false;
        ++m_countsVersion;
        emit countsChanged();
    });

    // Look for list updates a little after start, then every 6 hours.
    m_updateTimer.setInterval(6 * 3600 * 1000);
    connect(&m_updateTimer, &QTimer::timeout, this, [this]() { downloadLists(false); });
    m_updateTimer.start();
    QTimer::singleShot(3000, this, [this]() { downloadLists(false); });

    rebuild();
}

AdBlocker::~AdBlocker()
{
    if (m_buildThread) {
        m_buildThread->wait();
        delete m_buildThread;
    }
}

void AdBlocker::saveSettings() const
{
    QSettings s;
    s.beginGroup(QStringLiteral("adblock"));
    s.setValue(QStringLiteral("enabled"), m_enabled);
    QStringList ids;
    for (int id : m_enabledLists)
        ids << QString::number(id);
    s.setValue(QStringLiteral("lists"), ids.join(QLatin1Char(',')));
    if (m_allowed.isEmpty())
        s.remove(QStringLiteral("allowedSites"));
    else
        s.setValue(QStringLiteral("allowedSites"), m_allowed);
    for (auto it = m_updated.begin(); it != m_updated.end(); ++it)
        if (it.value() > 0)
            s.setValue(QStringLiteral("updated/%1").arg(it.key()), it.value());
}

QString AdBlocker::listPath(int id) const { return m_dir + QStringLiteral("/%1.txt").arg(id); }

std::shared_ptr<const FilterEngine> AdBlocker::engine() const
{
    QMutexLocker lock(&m_mutex);
    return m_engine;
}

bool AdBlocker::ready() const { return engine() != nullptr; }

int AdBlocker::networkRules() const
{
    const auto e = engine();
    return e ? int(e->network.count) : 0;
}

int AdBlocker::hidingRules() const
{
    const auto e = engine();
    return e ? e->hidingCount : 0;
}

QVariantList AdBlocker::lists() const
{
    const auto e = engine();
    QVariantList out;
    for (const ListInfo &l : kLists) {
        out << QVariantMap {
            { QStringLiteral("id"), l.id },
            { QStringLiteral("name"), QString::fromUtf8(l.name) },
            { QStringLiteral("description"), QString::fromUtf8(l.description) },
            { QStringLiteral("enabled"), m_enabledLists.contains(l.id) },
            { QStringLiteral("updated"), QFile::exists(listPath(l.id)) ? m_updated.value(l.id) : 0 },
            { QStringLiteral("rules"), e ? e->rulesPerList.value(l.id) : 0 },
        };
    }
    return out;
}

QStringList AdBlocker::allowedSites() const { return m_allowed; }

void AdBlocker::setEnabled(bool on)
{
    if (on == m_enabled)
        return;
    m_enabled = on;
    m_enabledFlag = on;
    saveSettings();
    emit enabledChanged();
}

void AdBlocker::attach(QObject *profile)
{
    if (auto *p = qobject_cast<QQuickWebEngineProfile *>(profile))
        p->setUrlRequestInterceptor(this);
}

void AdBlocker::setListEnabled(int id, bool on)
{
    if (!listInfo(id) || m_enabledLists.contains(id) == on)
        return;
    if (on)
        m_enabledLists << id;
    else
        m_enabledLists.removeAll(id);
    saveSettings();
    emit listsChanged();
    if (on && !QFile::exists(listPath(id)))
        download(id); // rebuilds when done
    else
        rebuild();
}

void AdBlocker::updateNow() { downloadLists(true); }

QList<int> AdBlocker::listsToFetch() const
{
    QList<int> ids = m_enabledLists;
    if (m_cleanLinks)
        ids << kLinksList;
    return ids;
}

void AdBlocker::downloadLists(bool force)
{
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    for (int id : listsToFetch())
        if (force || !QFile::exists(listPath(id)) || now - m_updated.value(id) > kUpdateEveryMs)
            download(id);
}

void AdBlocker::download(int id)
{
    QNetworkRequest request(QUrl(QStringLiteral("https://filters.adtidy.org/extension/chromium/filters/%1.txt").arg(id)));
    request.setTransferTimeout(90000);
    request.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("Hermod/") + QCoreApplication::applicationVersion());
    QNetworkReply *reply = m_network->get(request);
    if (m_downloads++ == 0)
        emit updatingChanged();
    connect(reply, &QNetworkReply::finished, this, [this, reply, id]() {
        reply->deleteLater();
        const QByteArray body = reply->readAll();
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        if (reply->error() == QNetworkReply::NoError && status == 200 && body.contains("! Title:")) {
            QSaveFile f(listPath(id));
            if (f.open(QIODevice::WriteOnly) && f.write(body) == body.size() && f.commit()) {
                m_updated[id] = QDateTime::currentMSecsSinceEpoch();
                m_downloadedSomething = true;
                m_lastError.clear();
            }
        } else {
            m_lastError = QStringLiteral("Couldn't download the filter lists: %1").arg(reply->errorString());
        }
        if (--m_downloads == 0) {
            saveSettings();
            emit updatingChanged();
            emit listsChanged();
            if (m_downloadedSomething) {
                m_downloadedSomething = false;
                rebuild();
            }
        }
    });
}

void AdBlocker::rebuild()
{
    if (m_buildThread) {
        m_rebuildPending = true;
        return;
    }
    QList<QPair<int, QString>> files;
    for (int id : std::as_const(m_enabledLists))
        if (QFile::exists(listPath(id)))
            files << qMakePair(id, listPath(id));
    const QString linksFile = m_cleanLinks && QFile::exists(listPath(kLinksList)) ? listPath(kLinksList) : QString();

    {
        QMutexLocker lock(&m_mutex);
        if (!m_engine && !files.isEmpty())
            m_firstBuild = true;
    }
    m_buildThread = QThread::create([this, files, linksFile]() {
        std::shared_ptr<FilterEngine> e;
        if (!files.isEmpty()) {
            e = std::make_shared<FilterEngine>();
            for (const auto &[id, path] : files) {
                QFile f(path);
                if (f.open(QIODevice::ReadOnly))
                    e->addList(id, f.readAll());
            }
            e->finish();
        }
        std::shared_ptr<LinkCleaner> cleaner;
        QFile links(linksFile);
        if (!linksFile.isEmpty() && links.open(QIODevice::ReadOnly)) {
            cleaner = std::make_shared<LinkCleaner>();
            cleaner->addList(links.readAll());
        }
        QMutexLocker lock(&m_mutex);
        m_engine = e;
        if (cleaner || linksFile.isEmpty())
            m_cleaner = cleaner;
        m_pageFlags.clear();
        m_firstBuild = false;
        m_firstBuildDone.wakeAll();
    });
    connect(m_buildThread, &QThread::finished, this, [this]() {
        m_buildThread->deleteLater();
        m_buildThread = nullptr;
        emit engineChanged();
        emit listsChanged();
        if (m_rebuildPending) {
            m_rebuildPending = false;
            rebuild();
        }
    });
    m_buildThread->start(QThread::LowPriority);
}

bool AdBlocker::hostAllowed(const QString &host) const
{
    // Called with m_mutex held.
    for (const QString &a : m_allowedSnapshot)
        if (host == a || host.endsWith(QLatin1Char('.') + a))
            return true;
    return false;
}

bool AdBlocker::isSiteAllowed(const QString &url) const
{
    QMutexLocker lock(&m_mutex);
    return hostAllowed(siteHost(url));
}

void AdBlocker::setSiteAllowed(const QString &urlOrHost, bool allowed)
{
    const QString host = siteHost(urlOrHost);
    if (host.isEmpty())
        return;
    if (allowed) {
        if (!m_allowed.contains(host))
            m_allowed << host;
    } else {
        // Also remove entries for parent domains that cover this host.
        m_allowed.erase(std::remove_if(m_allowed.begin(), m_allowed.end(), [&](const QString &a) {
                            return host == a || host.endsWith(QLatin1Char('.') + a);
                        }),
                        m_allowed.end());
    }
    m_allowed.sort();
    {
        QMutexLocker lock(&m_mutex);
        m_allowedSnapshot = m_allowed;
    }
    saveSettings();
    emit allowedSitesChanged();
}

int AdBlocker::blockedCount(const QString &pageUrl) const
{
    QMutexLocker lock(&m_mutex);
    return m_counts.value(pageKey(QUrl(pageUrl)));
}

void AdBlocker::resetCount(const QString &pageUrl)
{
    {
        QMutexLocker lock(&m_mutex);
        m_counts.remove(pageKey(QUrl(pageUrl)));
    }
    ++m_countsVersion;
    emit countsChanged();
}

quint8 AdBlocker::pageFlags(const std::shared_ptr<const FilterEngine> &engine, const QUrl &page) const
{
    const QString key = pageKey(page);
    {
        QMutexLocker lock(&m_mutex);
        auto it = m_pageFlags.constFind(key);
        if (it != m_pageFlags.constEnd())
            return it.value();
    }
    Request q = makeRequest(page);
    q.pageHost = q.host;
    q.type = TAllRequests;
    const quint8 flags = engine->pageFlags(q);
    QMutexLocker lock(&m_mutex);
    if (m_pageFlags.size() > 500)
        m_pageFlags.clear();
    m_pageFlags.insert(key, flags);
    return flags;
}

void AdBlocker::interceptRequest(QWebEngineUrlRequestInfo &info)
{
    if (m_gpc.load(std::memory_order_relaxed))
        info.setHttpHeader(QByteArrayLiteral("Sec-GPC"), QByteArrayLiteral("1"));
    // A site that turns Hermod's engine away gets another user agent.
    const QByteArray agent = SiteAgent::forUrl(info.requestUrl());
    if (!agent.isEmpty())
        info.setHttpHeader(QByteArrayLiteral("User-Agent"), agent);
    const auto type = info.resourceType();
    if (type == QWebEngineUrlRequestInfo::ResourceTypeMainFrame
        || type == QWebEngineUrlRequestInfo::ResourceTypeNavigationPreloadMainFrame) {
        if (type == QWebEngineUrlRequestInfo::ResourceTypeMainFrame && m_cleanFlag.load(std::memory_order_relaxed))
            cleanNavigation(info);
        return; // never block the page itself
    }
    if (!m_enabledFlag.load(std::memory_order_relaxed))
        return;
    const QUrl url = info.requestUrl();
    const QString scheme = url.scheme();
    if (scheme != QLatin1String("https") && scheme != QLatin1String("http") && scheme != QLatin1String("wss")
        && scheme != QLatin1String("ws"))
        return;

    const QUrl page = info.firstPartyUrl();
    std::shared_ptr<const FilterEngine> e;
    {
        QMutexLocker lock(&m_mutex);
        // Right after start the lists may still be loading: wait rather than
        // let the first page's ads through.
        if (!m_engine && m_firstBuild)
            m_firstBuildDone.wait(&m_mutex, QDeadlineTimer(3000));
        e = m_engine;
        if (!e || hostAllowed(siteHost(page.host())))
            return;
    }
    if (page.isValid() && !page.host().isEmpty() && (pageFlags(e, page) & DocUrlBlock))
        return;

    Request q = makeRequest(url);
    q.type = typeBit(type);
    q.pageHost = page.host(QUrl::FullyEncoded).toLower().toStdString();
    q.thirdParty = q.pageHost.empty() || registrable(q.host) != registrable(q.pageHost);
    if (!e->shouldBlock(q))
        return;

    info.block(true);
    {
        QMutexLocker lock(&m_mutex);
        if (m_counts.size() > 3000)
            m_counts.clear(); // counts are only for the shield; keep the table small
        ++m_counts[pageKey(page)];
    }
    if (!m_notifyPending.exchange(true))
        QMetaObject::invokeMethod(&m_notifyTimer, qOverload<>(&QTimer::start), Qt::QueuedConnection);
}

QString AdBlocker::cosmeticScript(const QString &pageUrl) const
{
    if (!m_enabled)
        return QString();
    const QUrl page(pageUrl);
    if (page.scheme() != QLatin1String("https") && page.scheme() != QLatin1String("http"))
        return QString();
    const auto e = engine();
    if (!e)
        return QString();
    {
        QMutexLocker lock(&m_mutex);
        if (hostAllowed(siteHost(page.host())))
            return QString();
    }
    const quint8 flags = pageFlags(e, page);
    if ((flags & DocElemHide) == DocElemHide)
        return QString();
    return e->cosmeticScript(page.host(QUrl::FullyEncoded).toLower().toStdString(), flags);
}

// ---- tracking taken out of links (LinkCleaner)

int AdBlocker::linkRules() const
{
    QMutexLocker lock(&m_mutex);
    return m_cleaner ? m_cleaner->ruleCount() : 0;
}

double AdBlocker::linksUpdated() const
{
    return QFile::exists(listPath(kLinksList)) ? double(m_updated.value(kLinksList)) : 0;
}

void AdBlocker::setCleanLinks(bool on, const QStringList &keepSites)
{
    {
        QMutexLocker lock(&m_mutex);
        m_keepLinks = keepSites;
    }
    m_cleanFlag = on;
    if (on == m_cleanLinks)
        return;
    m_cleanLinks = on;
    if (!on)
        return;
    if (!QFile::exists(listPath(kLinksList)))
        download(kLinksList); // rebuilds when done
    else
        rebuild();
}

bool AdBlocker::keepsLinks(const QUrl &url) const
{
    // Called with m_mutex held.
    // Sites as the settings name them (SiteData: an address is a site of its own).
    return !m_keepLinks.isEmpty() && m_keepLinks.contains(SiteData::siteOf(url.host()));
}

// The address a tab is about to open, without its tracking parameters: the
// request goes to that address instead. Not a form's (its fields are the
// user's), nor anything but GET. A server's redirect can't be sent on again
// from here (the engine fails it); Tab does those, with cleanRedirect.
void AdBlocker::cleanNavigation(QWebEngineUrlRequestInfo &info)
{
    if (info.requestMethod() != QByteArrayLiteral("GET")
        || info.navigationType() == QWebEngineUrlRequestInfo::NavigationTypeFormSubmitted)
        return;
    const QUrl url = info.requestUrl();
    if (!url.hasQuery())
        return;
    std::shared_ptr<const LinkCleaner> cleaner;
    {
        QMutexLocker lock(&m_mutex);
        if (!m_cleaner || keepsLinks(url))
            return;
        cleaner = m_cleaner;
    }
    QStringList removed;
    const QUrl clean = cleaner->clean(url, &removed);
    if (removed.isEmpty())
        return;
    info.redirect(clean);
    QMutexLocker lock(&m_mutex);
    if (m_cleaned.size() > 500)
        m_cleaned.clear();
    m_cleaned.insert(pageKey(clean), { url.toString(QUrl::FullyEncoded), removed });
}

QString AdBlocker::cleaned(const QString &address, bool remember)
{
    if (!m_cleanFlag.load(std::memory_order_relaxed))
        return address;
    const QUrl url(address);
    std::shared_ptr<const LinkCleaner> cleaner;
    {
        QMutexLocker lock(&m_mutex);
        if (!m_cleaner || keepsLinks(url))
            return address;
        cleaner = m_cleaner;
    }
    QStringList removed;
    const QUrl clean = cleaner->clean(url, &removed);
    if (removed.isEmpty())
        return address;
    if (remember) {
        QMutexLocker lock(&m_mutex);
        if (m_cleaned.size() > 500)
            m_cleaned.clear();
        m_cleaned.insert(pageKey(clean), { url.toString(QUrl::FullyEncoded), removed });
    }
    return clean.toString(QUrl::FullyEncoded);
}

QString AdBlocker::cleanLink(const QString &address) const
{
    return const_cast<AdBlocker *>(this)->cleaned(address, false);
}

QString AdBlocker::cleanRedirect(const QString &address) { return cleaned(address, true); }

QStringList AdBlocker::removedFrom(const QString &pageUrl) const
{
    QMutexLocker lock(&m_mutex);
    return m_cleaned.value(pageKey(QUrl(pageUrl))).removed;
}

QString AdBlocker::originalOf(const QString &pageUrl) const
{
    QMutexLocker lock(&m_mutex);
    return m_cleaned.value(pageKey(QUrl(pageUrl))).original;
}

// ---- parts of pages the user hid

QVariantList AdBlocker::hidden() const
{
    QVariantList out;
    for (const Hidden &h : m_hidden)
        out << QVariantMap { { QStringLiteral("site"), h.site }, { QStringLiteral("selector"), h.selector },
                             { QStringLiteral("label"), h.label }, { QStringLiteral("added"), double(h.added) } };
    return out;
}

void AdBlocker::saveHidden() const
{
    QJsonArray array;
    for (const Hidden &h : m_hidden)
        array.append(QJsonObject { { QStringLiteral("site"), h.site }, { QStringLiteral("selector"), h.selector },
                                   { QStringLiteral("label"), h.label }, { QStringLiteral("added"), double(h.added) } });
    QSaveFile f(m_dir + QStringLiteral("/hidden.json"));
    if (f.open(QIODevice::WriteOnly)) {
        f.write(QJsonDocument(array).toJson(QJsonDocument::Indented));
        f.commit();
    }
}

QString AdBlocker::siteOfPage(const QString &pageUrl) const
{
    const QUrl page(pageUrl);
    if (page.scheme() != QLatin1String("https") && page.scheme() != QLatin1String("http"))
        return QString();
    return siteHost(page.host());
}

void AdBlocker::hide(const QString &pageUrl, const QString &selector, const QString &label)
{
    const QString site = siteOfPage(pageUrl);
    const QString sel = selector.trimmed();
    // A selector is one rule's: no braces, nothing that ends the rule.
    if (site.isEmpty() || sel.isEmpty() || sel.size() > 1000 || sel.contains(QLatin1Char('{')) || sel.contains(QLatin1Char('}'))
        || sel.contains(QLatin1Char(';')))
        return;
    for (const Hidden &h : std::as_const(m_hidden))
        if (h.site == site && h.selector == sel)
            return;
    m_hidden.prepend({ site, sel, label.left(120), QDateTime::currentMSecsSinceEpoch() });
    saveHidden();
    emit hiddenChanged();
}

void AdBlocker::unhide(const QString &site, const QString &selector)
{
    const qsizetype before = m_hidden.size();
    m_hidden.removeIf([&](const Hidden &h) { return h.site == site && h.selector == selector; });
    if (m_hidden.size() == before)
        return;
    saveHidden();
    emit hiddenChanged();
}

QVariantList AdBlocker::hiddenOn(const QString &pageUrl) const
{
    const QString host = siteOfPage(pageUrl);
    QVariantList out;
    if (host.isEmpty())
        return out;
    for (const Hidden &h : m_hidden)
        if (host == h.site || host.endsWith(QLatin1Char('.') + h.site))
            out << QVariantMap { { QStringLiteral("site"), h.site }, { QStringLiteral("selector"), h.selector },
                                 { QStringLiteral("label"), h.label }, { QStringLiteral("added"), double(h.added) } };
    return out;
}

QString AdBlocker::hiddenScript(const QString &pageUrl, bool evenEmpty) const
{
    QJsonArray selectors;
    for (const QVariant &v : hiddenOn(pageUrl))
        selectors.append(v.toMap().value(QStringLiteral("selector")).toString());
    if (selectors.isEmpty() && !evenEmpty)
        return QString();
    QByteArray js = "(() => {\n"
                    "const list = ";
    js += QJsonDocument(selectors).toJson(QJsonDocument::Compact);
    js += ";\n"
          "if (window.__hermodHidden) { window.__hermodHidden.set(list); return; }\n"
          "const sheet = new CSSStyleSheet();\n"
          "const set = (l) => {\n"
          "  while (sheet.cssRules.length) sheet.deleteRule(0);\n"
          "  for (const s of l) { try { sheet.insertRule(s + '{display:none!important}', sheet.cssRules.length); } catch (e) {} }\n"
          "};\n"
          "window.__hermodHidden = { set };\n"
          "set(list);\n"
          "document.adoptedStyleSheets = [...document.adoptedStyleSheets, sheet];\n"
          "})();\n";
    return QString::fromUtf8(js);
}
