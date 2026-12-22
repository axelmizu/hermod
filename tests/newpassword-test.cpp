// Making up passwords (src/newpassword.cpp): that they're strong, all
// different, and follow the rules a page states.
#include "../src/newpassword.h"

#include <QRegularExpression>
#include <QSet>
#include <QTextStream>

#include <algorithm>

static int failures = 0;

static void check(bool ok, const char *what, const QString &got = QString())
{
    QTextStream out(stdout);
    out << (ok ? "ok    " : "FAIL  ") << what;
    if (!ok && !got.isEmpty())
        out << "  (" << got << ")";
    out << Qt::endl;
    if (!ok)
        ++failures;
}

static QString s(const char *text) { return QString::fromUtf8(text); }
static NewPassword::Rules rules(int min, int max, const char *text = "")
{
    NewPassword::Rules r = NewPassword::parse(s(text));
    r.min = std::max(r.min, min);
    r.max = max > 0 ? max : r.max;
    return r;
}
// Every one made, many times over, matches.
static bool all(const NewPassword::Rules &r, const char *pattern, QString *bad)
{
    const QRegularExpression match(s("^(?:%1)$").arg(s(pattern)));
    for (int i = 0; i < 200; ++i) {
        const QStringList made = NewPassword::make(r);
        if (made.isEmpty()) {
            *bad = s("none");
            return false;
        }
        for (const QString &one : made) {
            if (!match.match(one).hasMatch()) {
                *bad = one;
                return false;
            }
        }
    }
    return true;
}

int main()
{
    QString bad;

    // ---- no rules
    const QRegularExpression usual(s("^[a-km-np-zA-HJ-NP-Z2-9]{6}-[a-km-np-zA-HJ-NP-Z2-9]{6}-[a-km-np-zA-HJ-NP-Z2-9]{6}$"));
    QSet<QString> seen;
    QList<int> count(128, 0);
    bool good = true, kinds = true;
    for (int i = 0; i < 3000; ++i) {
        const QString one = NewPassword::make({}).value(0);
        good = good && usual.match(one).hasMatch() && one.at(0).isLetter();
        kinds = kinds && one.contains(QRegularExpression(s("[a-z]"))) && one.contains(QRegularExpression(s("[A-Z]")))
                && one.contains(QRegularExpression(s("[0-9]")));
        seen.insert(one);
        for (const QChar c : one)
            ++count[c.unicode()];
    }
    check(good, "three groups of six, a letter first, none that are easily mixed up");
    check(kinds, "always small and capital letters and a digit");
    check(seen.size() == 3000, "never the same twice");
    // 3000 * 18 characters from 56: about 964 of each.
    int least = 1 << 30, most = 0;
    for (const QChar c : s("abcdefghijkmnpqrstuvwxyzABCDEFGHJKLMNPQRSTUVWXYZ")) {
        least = std::min(least, count[c.unicode()]);
        most = std::max(most, count[c.unicode()]);
    }
    check(least > 780 && most < 1180, "every letter about as often", s("%1 to %2").arg(least).arg(most));

    // ---- lengths
    check(all(rules(0, 16), ".{8,16}", &bad), "at most 16 characters", bad);
    check(NewPassword::make(rules(0, 16)).value(0).size() == 16, "and then all of them");
    check(NewPassword::make(rules(0, 15)).value(0).size() == 15, "also 15");
    check(all(rules(0, 8), ".{8}", &bad), "at most 8", bad);
    check(all(rules(24, 0), ".{24,}", &bad) && NewPassword::make(rules(24, 0)).value(0).size() == 27, "at least 24: four groups", bad);
    check(all(rules(25, 26), ".{25,26}", &bad), "between 25 and 26", bad);
    check(all(rules(64, 64), ".{64}", &bad), "exactly 64", bad);
    check(NewPassword::make(rules(0, 6)).isEmpty() && NewPassword::make(rules(4, 4)).isEmpty(), "none for a PIN or 6 characters");
    check(NewPassword::make(rules(12, 10)).isEmpty() && NewPassword::make(rules(100000, 0)).isEmpty(), "none for rules nothing can follow");

    // ---- what a page says it needs
    const NewPassword::Rules parsed = NewPassword::parse(
            s("minlength: 10; MaxLength: 18; required: lower, upper; required: digit; required: [-;,]]; allowed: [_]; max-consecutive: 2; nonsense; minlength: many; colour: red;"));
    check(parsed.min == 10 && parsed.max == 18 && parsed.maxConsecutive == 2 && parsed.required.size() == 3 && parsed.allowed == s("_")
                  && parsed.required.at(0).size() == 52 && parsed.required.at(1) == s("0123456789") && parsed.required.at(2) == s("-;,]"),
          "the rules are understood, also ; , and ] as characters", parsed.required.join(QLatin1Char(' ')));
    check(all(parsed, "(?=.*[a-zA-Z])(?=.*[0-9])(?=.*[-;,\\]])[-a-zA-Z0-9;,\\]_]{10,18}", &bad), "and followed", bad);
    check(all(rules(0, 0, "required: digit; minlength: 16"), "[0-9]{16,}", &bad), "digits only", bad);
    check(NewPassword::make(rules(0, 0, "required: digit; maxlength: 12")).isEmpty(), "but not 12 of them: not strong");
    check(all(rules(0, 0, "required: upper; required: digit; allowed: lower"), "[a-zA-Z0-9]+", &bad), "letters and digits only: no line between groups", bad);
    check(all(rules(0, 0, "required: lower; required: [!]"), "(?=.*[a-z])(?=.*!)[a-z!]+", &bad), "a certain mark", bad);
    check(all(rules(0, 0, "required: lower; required: digit; required: [<>]"), "(?=.*[a-z])(?=.*[0-9])(?=.*[<>])[a-z0-9<>]+", &bad), "an unusual one", bad);
    check(all(rules(0, 8, "required: lower; required: upper; required: digit; required: special"), "(?=.*[a-z])(?=.*[A-Z])(?=.*[0-9])(?=.*[^a-zA-Z0-9]).{8}", &bad),
          "four kinds in 8 characters", bad);
    check(all(rules(0, 0, "max-consecutive: 1"), "(?!.*(.)\\1).+", &bad), "never the same one twice in a row", bad);
    check(all(rules(0, 0, "allowed: unicode"), "[!-~]+", &bad), "nothing a keyboard hasn't got", bad);
    check(NewPassword::make(rules(0, 0, "allowed: [ab]")).isEmpty(), "two characters aren't enough for a strong one");
    check(NewPassword::parse(QString(100000, QLatin1Char('['))).required.isEmpty() && NewPassword::parse(s("required:;:;;[")).required.isEmpty(), "nonsense is no rule");

    // ---- for pages with a pattern: kinds to choose from
    const auto fits = [](const NewPassword::Rules &r, const char *pattern) {
        const QRegularExpression match(s("^(?:%1)$").arg(s(pattern)));
        for (int i = 0; i < 100; ++i) {
            const QStringList made = NewPassword::make(r);
            if (std::none_of(made.begin(), made.end(), [&](const QString &one) { return match.match(one).hasMatch(); }))
                return false;
        }
        return true;
    };
    check(fits({}, "[A-Za-z0-9]{8,12}"), "letters and digits, at most 12");
    check(fits({}, "(?=.*\\d)(?=.*[a-z])(?=.*[A-Z]).{8,}"), "the usual one");
    check(fits({}, "(?=.*[!@#$%^&*])[A-Za-z0-9!@#$%^&*]{8,20}"), "with a mark, and not just any");
    check(fits({}, "(?=.*_)[A-Za-z0-9_]{8,16}"), "only _ as a mark, and it's needed");
    check(fits({}, "(?=.*[.])[A-Za-z0-9.]{12}"), "only . as a mark, exactly 12");
    check(fits({}, "(?=.*[?])(?=.*\\d)[A-Za-z0-9?]{8,10}"), "only ? as a mark, at most 10");
    check(fits({}, "\\S{8,10}"), "at most 10");
    check(!fits({}, "\\d{6}"), "a PIN: none");

    QTextStream(stdout) << (failures ? s("%1 failed").arg(failures) : s("all passed")) << Qt::endl;
    return failures ? 1 : 0;
}
