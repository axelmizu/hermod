// Taking the parts out of addresses that only say where you came from
// (utm_source, fbclid, ...), with the $removeparam rules of AdGuard's lists
// (its URL Tracking filter is list 17). AdBlocker uses it for the pages tabs
// open, and for links that are copied.
#pragma once

#include <QByteArray>
#include <QRegularExpression>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QUrl>

#include <string>
#include <unordered_map>
#include <vector>

class LinkCleaner
{
public:
    // Reads the $removeparam rules of an AdGuard list; the rest is left.
    void addList(const QByteArray &text);
    int ruleCount() const { return int(m_rules.size()) + int(m_names.size()); }

    // url without the parameters the rules take out of an address opened in
    // a tab (what AdGuard calls a "document" request). removed: the names of
    // those taken out, in order. url itself if nothing goes.
    QUrl clean(const QUrl &url, QStringList *removed = nullptr) const;

private:
    struct Rule
    {
        // Which addresses: an AdGuard pattern, lowercased ("*" any run of
        // characters, "^" a separator); empty: every address.
        std::string pattern;
        bool hostAnchor = false, startAnchor = false, endAnchor = false;
        std::vector<std::string> domains, notDomains; // $domain=
        // What goes: every parameter, those with a name, or those whose
        // "name=value" a regular expression finds; invert: all the others.
        enum Kind { All, Name, Pattern } kind = All;
        bool invert = false;
        QString name;
        QRegularExpression regex;
        QString value; // as written, for exceptions naming it
        bool exception = false, important = false;
    };
    bool parse(const std::string &line, Rule &rule) const;
    void add(Rule &&rule);
    static bool matches(const Rule &rule, const std::string &address, size_t hostStart, size_t hostEnd,
                        const std::string &host);
    static bool takes(const Rule &rule, const QString &name, const QString &part);

    std::vector<Rule> m_rules;
    // Rules for one host and the names under it ("||host^..."), by that host.
    std::unordered_map<std::string, std::vector<int>> m_byHost;
    // Rules for every address, and those that can't be found by host.
    std::vector<int> m_others;
    // "$removeparam=name" on its own, the most common rule: just the names.
    QSet<QString> m_names;
};
