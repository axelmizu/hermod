#include "scamlist.h"

#include "sitedata.h"

#include <QUrl>

#include <algorithm>

namespace {

// FNV-1a with a final mix. With 400,000 hosts in 64 bits, a site sharing its
// hash with a listed one isn't a case to plan for.
quint64 hash(const QByteArray &s)
{
    quint64 h = 14695981039346656037ull;
    for (const char c : s) {
        h ^= quint8(c);
        h *= 1099511628211ull;
    }
    h ^= h >> 32;
    h *= 0xd6e8feb86659fd93ull;
    return h ^ (h >> 32);
}

// The registered domain, written as the lists write it (xn--...).
QString registered(const QString &host) { return QString::fromLatin1(QUrl::toAce(SiteData::siteOf(host))); }

bool plainHost(const QByteArray &s)
{
    if (s.isEmpty() || s.size() > 253 || !s.contains('.') || s.startsWith('.') || s.contains(".."))
        return false;
    return std::all_of(s.begin(), s.end(), [](char c) {
        return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '.' || c == '-' || c == '_';
    });
}

void sortUnique(std::vector<quint64> &v)
{
    std::sort(v.begin(), v.end());
    v.erase(std::unique(v.begin(), v.end()), v.end());
    v.shrink_to_fit();
}

} // namespace

QString ScamList::normal(const QString &host)
{
    QString h = host.trimmed().toLower();
    while (h.endsWith(QLatin1Char('.')))
        h.chop(1);
    // Not for www.github.io and the like, which are somebody's own site.
    if (h.startsWith(QLatin1String("www.")) && registered(h) != h)
        h.remove(0, 4);
    return plainHost(h.toLatin1()) ? h : QString();
}

void ScamList::setWellKnown(const QByteArray &text)
{
    m_known.clear();
    m_knownOwner.clear();
    for (const QByteArray &raw : text.split('\n')) {
        const QString line = QString::fromLatin1(raw.left(raw.indexOf('#') < 0 ? raw.size() : raw.indexOf('#'))).trimmed();
        if (line.startsWith(QLatin1String("*.")))
            m_knownOwner << line.mid(2);
        else if (!line.isEmpty())
            m_known << line;
    }
}

int ScamList::add(const QByteArray &text, Kind kind)
{
    std::vector<quint64> &list = kind == Malware ? m_malware : m_scam;
    int count = 0;
    for (qsizetype at = 0; at < text.size();) {
        qsizetype end = text.indexOf('\n', at);
        if (end < 0)
            end = text.size();
        QByteArray line = text.mid(at, end - at).trimmed().toLower();
        at = end + 1;
        if (line.startsWith('#'))
            continue;
        // Only lines with "www." need the slower comparison.
        if (line.startsWith("www."))
            line = normal(QString::fromLatin1(line)).toLatin1();
        if (!plainHost(line))
            continue;
        list.push_back(hash(line));
        ++count;
    }
    return count;
}

void ScamList::finish()
{
    sortUnique(m_scam);
    sortUnique(m_malware);
}

bool ScamList::has(const std::vector<quint64> &list, const QString &host) const
{
    return std::binary_search(list.begin(), list.end(), hash(host.toLatin1()));
}

ScamList::Kind ScamList::find(const QString &host) const
{
    const QString h = normal(host);
    if (h.isEmpty())
        return None;
    const QString site = registered(h);
    QStringList names; // h, then what it's under, up to its registered domain
    for (QString d = h;; d = d.mid(d.indexOf(QLatin1Char('.')) + 1)) {
        if (m_knownOwner.contains(d))
            return None;
        names << d;
        if (d == site || !d.contains(QLatin1Char('.')))
            break;
    }
    for (const QString &d : std::as_const(names)) {
        if (m_known.contains(d))
            continue;
        if (has(m_malware, d))
            return Malware;
        if (has(m_scam, d))
            return Scam;
    }
    return None;
}
