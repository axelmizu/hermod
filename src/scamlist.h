// The lists of known scam and malware sites, in memory, and looking a host up
// in them. No network and no files here (see scamcheck.h).
#pragma once

#include <QByteArray>
#include <QSet>
#include <QString>

#include <vector>

class ScamList
{
public:
    enum Kind { None, Scam, Malware };

    // Sites that are never flagged as a whole, whatever the lists say
    // (data/wellknown.txt): "example.com" only itself (pages of others under
    // it still are), "*.example.com" with everything under it.
    void setWellKnown(const QByteArray &text);
    // A list: one host a line, "#" starts a comment. Returns how many hosts
    // it had; lines that are no host are left out.
    int add(const QByteArray &text, Kind kind);
    // Once, after the last add().
    void finish();

    // Whether host, or a site it belongs to, is listed (evil.com also covers
    // login.evil.com, but never more than one registered domain).
    Kind find(const QString &host) const;
    int size() const { return int(m_scam.size() + m_malware.size()); }

    // How hosts are compared: lower case, no dot at the end, no "www.".
    // Empty for what isn't a host.
    static QString normal(const QString &host);

private:
    bool has(const std::vector<quint64> &list, const QString &host) const;

    // Hashes, sorted: 400,000 hosts take 3 MB.
    std::vector<quint64> m_scam;
    std::vector<quint64> m_malware;
    QSet<QString> m_known;      // themselves only
    QSet<QString> m_knownOwner; // and everything under them
};
