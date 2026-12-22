#include "newpassword.h"

#include <algorithm>
#include <cmath>

#include <QList>
#include <QRandomGenerator>

namespace {

// Without those that are easily mixed up when read or typed: l 1 I, o 0 O.
const QString lower = QStringLiteral("abcdefghijkmnpqrstuvwxyz");
const QString upper = QStringLiteral("ABCDEFGHJKLMNPQRSTUVWXYZ");
const QString digits = QStringLiteral("23456789");
// Those most pages take.
const QString symbols = QStringLiteral("-_.!@#$%&*+=?");

// Below this it isn't a strong one: 8 letters and digits have 46 bits.
constexpr double leastBits = 45;
constexpr int shortest = 8;
constexpr int usual = 20;

QString range(char from, char to)
{
    QString out;
    for (char c = from; c <= to; ++c)
        out += QLatin1Char(c);
    return out;
}

QString both(const QString &a, const QString &b)
{
    QString out;
    for (const QChar c : a) {
        if (b.contains(c) && !out.contains(c))
            out += c;
    }
    return out;
}

QString unique(const QString &text) { return both(text, text); }

// "upper", "special", "[-_.]"...; empty if it's none of them.
QString characters(const QString &name)
{
    if (name.startsWith(QLatin1Char('['))) {
        QString out;
        for (const QChar c : name.mid(1, name.size() - 2)) {
            if (c.unicode() >= 0x20 && c.unicode() < 0x7f)
                out += c;
        }
        return unique(out);
    }
    const QString known = name.toLower();
    const QString special = QStringLiteral("-~!@#$%^&*_+=`|(){}[:;\"'<>,.?] ");
    if (known == QLatin1String("lower"))
        return range('a', 'z');
    if (known == QLatin1String("upper"))
        return range('A', 'Z');
    if (known == QLatin1String("digit"))
        return range('0', '9');
    if (known == QLatin1String("special"))
        return special;
    if (known == QLatin1String("ascii-printable") || known == QLatin1String("unicode"))
        return range(' ', '~');
    return QString();
}

// Cut at separator, but not inside [ ], where it's a character like any other.
QStringList split(const QString &text, QChar separator)
{
    QStringList out { QString() };
    bool inside = false;
    for (qsizetype i = 0; i < text.size(); ++i) {
        const QChar c = text.at(i);
        if (!inside && c == QLatin1Char('[')) {
            inside = true;
        } else if (inside && c == QLatin1Char(']')) {
            // "[]]" and "[a]]": a ] may be in it as the last one.
            if (i + 1 < text.size() && text.at(i + 1) == QLatin1Char(']')) {
                out.last() += c;
                ++i;
            }
            inside = false;
        } else if (!inside && c == separator) {
            out.append(QString());
            continue;
        }
        out.last() += text.at(i);
    }
    return out;
}

// Every password that has at least one of each of needs is as likely as any other.
QString random(int length, const QString &from, const QStringList &needs, int maxConsecutive)
{
    auto *source = QRandomGenerator::system();
    const bool letters = !both(from, lower + upper).isEmpty();
    // The random numbers for a whole try at once: asking the system for each
    // character was most of the time. Scaled as QRandomGenerator::bounded does.
    QList<quint32> numbers(length);
    // Which of the needed sets each character is in, as bits (up to 31 sets,
    // more than any page has; past that, each set is looked at as before).
    const bool bits = needs.size() < 32;
    QList<quint32> setsOf(from.size(), 0);
    quint32 every = 0;
    for (qsizetype n = 0; bits && n < needs.size(); ++n) {
        every |= 1u << n;
        for (qsizetype k = 0; k < from.size(); ++k)
            if (needs.at(n).contains(from.at(k)))
                setsOf[k] |= 1u << n;
    }
    for (int tries = 0; tries < 5000; ++tries) {
        source->fillRange(numbers.data(), numbers.size());
        QString out;
        out.reserve(length);
        int run = 0;
        quint32 have = 0;
        bool ok = true;
        for (int i = 0; i < length; ++i) {
            const qsizetype k = qsizetype((quint64(numbers.at(i)) * quint64(from.size())) >> 32);
            const QChar c = from.at(k);
            run = i > 0 && out.at(i - 1) == c ? run + 1 : 1;
            ok = ok && (maxConsecutive == 0 || run <= maxConsecutive);
            have |= setsOf.at(k);
            out += c;
        }
        // Some pages want a letter first.
        ok = ok && (!letters || out.at(0).isLetter());
        if (bits) {
            ok = ok && (have & every) == every;
        } else {
            for (const QString &set : needs)
                ok = ok && !both(set, out).isEmpty();
        }
        if (ok)
            return out;
    }
    return QString();
}

// "k7TfmQ-Wz4hnP-c9RsVe" is easier to read, and to type on a phone or a TV.
QString grouped(int groups, const QString &from, const QStringList &needs, int maxConsecutive)
{
    QString out = random(groups * 6, from, needs, maxConsecutive);
    for (int i = groups - 1; i > 0 && !out.isEmpty(); --i)
        out.insert(i * 6, QLatin1Char('-'));
    return out;
}

} // namespace

NewPassword::Rules NewPassword::parse(const QString &text)
{
    Rules rules;
    for (const QString &property : split(text.left(2000), QLatin1Char(';'))) {
        const qsizetype colon = property.indexOf(QLatin1Char(':'));
        if (colon < 0)
            continue;
        const QString name = property.left(colon).trimmed().toLower();
        const QString value = property.mid(colon + 1).trimmed();
        if (name == QLatin1String("required") || name == QLatin1String("allowed")) {
            QString set;
            for (const QString &one : split(value, QLatin1Char(',')))
                set += characters(one.trimmed());
            set = unique(set);
            if (set.isEmpty())
                continue;
            if (name == QLatin1String("required"))
                rules.required.append(set);
            else
                rules.allowed = unique(rules.allowed + set);
            continue;
        }
        bool ok = false;
        const int number = value.toInt(&ok);
        if (!ok || number < 1)
            continue;
        if (name == QLatin1String("minlength"))
            rules.min = std::max(rules.min, number);
        else if (name == QLatin1String("maxlength"))
            rules.max = rules.max == 0 ? number : std::min(rules.max, number);
        else if (name == QLatin1String("max-consecutive"))
            rules.maxConsecutive = rules.maxConsecutive == 0 ? number : std::min(rules.maxConsecutive, number);
    }
    return rules;
}

QStringList NewPassword::make(const Rules &rules)
{
    // Nobody can use one of thousands of characters.
    if ((rules.max > 0 && rules.max < std::max(rules.min, shortest)) || rules.min > 200)
        return {};
    const bool anything = rules.required.isEmpty() && rules.allowed.isEmpty();
    const QString may = anything ? range('!', '~') : unique(rules.allowed + rules.required.join(QString()));

    // Everyday characters as far as they may be used, and for each set
    // that's needed and has none of them, its own.
    const QString simple = both(lower + upper + digits, may);
    const QString marks = both(symbols, may);
    QString own;
    bool marksNeeded = false;
    for (const QString &set : rules.required) {
        if (both(set, simple).isEmpty()) {
            marksNeeded = true;
            if (both(set, marks).isEmpty())
                own += set;
        }
    }
    QStringList needs = rules.required;
    for (const QString &set : { lower, upper, digits }) {
        if (!both(set, simple).isEmpty())
            needs.append(set);
    }

    QList<int> lengths;
    const int most = rules.max > 0 ? rules.max : std::max(200, rules.min);
    if (rules.min > usual)
        lengths.append(rules.min);
    for (const int length : { usual, std::min(most, usual), 16, 14, 12, 10, shortest }) {
        if (length >= rules.min && length <= most && !lengths.contains(length))
            lengths.append(length);
    }

    QStringList out;
    const auto add = [&](const QString &password) {
        if (!password.isEmpty() && !out.contains(password))
            out.append(password);
    };
    const auto strong = [](int length, const QString &from) {
        return from.size() > 1 && length * std::log2(double(from.size())) >= leastBits;
    };
    constexpr int ofEach = 3;

    // In groups, where the line between them may be used and is the only mark needed.
    const int groups = std::max(3, (rules.min + 1 + 6) / 7);
    bool lineIsEnough = may.contains(QLatin1Char('-')) && own.isEmpty();
    QStringList groupNeeds;
    for (const QString &set : std::as_const(needs)) {
        if (!set.contains(QLatin1Char('-')))
            groupNeeds.append(set);
        if (both(set, simple).isEmpty() && !set.contains(QLatin1Char('-')))
            lineIsEnough = false;
    }
    if (lineIsEnough && groups * 7 - 1 <= most && strong(groups * 6, simple)) {
        for (int i = 0; i < ofEach; ++i)
            add(grouped(groups, simple, groupNeeds, rules.maxConsecutive));
    }
    for (const int length : std::as_const(lengths)) {
        const QString all = unique(simple + marks + own);
        if (all != simple && strong(length, all)) {
            QStringList withMark = needs;
            withMark.append(marks + own);
            for (int i = 0; i < ofEach; ++i)
                add(random(length, all, withMark, rules.maxConsecutive));
        }
        if (!marksNeeded && strong(length, simple)) {
            for (int i = 0; i < ofEach; ++i)
                add(random(length, simple, needs, rules.maxConsecutive));
        }
    }
    // A page whose pattern takes only some marks ("[!@#$%^&*]") may fit none of
    // those, as their marks come from all of them: so also one with a single
    // kind of mark, for every mark and length. Last, so the first ones stay.
    for (const int length : std::as_const(lengths)) {
        for (const QChar mark : marks) {
            const QString from = unique(simple + mark + own);
            if (!strong(length, from))
                continue;
            const bool possible = std::all_of(needs.begin(), needs.end(),
                                              [&](const QString &set) { return !both(set, from).isEmpty(); });
            if (possible)
                add(random(length, from, needs + QStringList { QString(mark) }, rules.maxConsecutive));
        }
    }
    return out;
}
