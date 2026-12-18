// Spell checking's dictionaries (src/spellcheck.cpp): which Hunspell files
// count, which words can be added, and made-up dictionaries converted with
// Qt's qwebengine_convert_dict, in a throwaway folder.
#include "../src/spellcheck.h"

#include <QCoreApplication>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>
#include <QTextStream>
#include <QTimer>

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

static void writeFile(const QString &path, const QByteArray &content)
{
    QFile f(path);
    if (f.open(QIODevice::WriteOnly))
        f.write(content);
}

// Does what, then waits for a signal (which may come at once), at most 20 s.
template <typename Signal, typename Action>
static bool waitFor(SpellCheck *sc, Signal signal, Action what)
{
    QEventLoop loop;
    bool came = false;
    QTimer::singleShot(20000, &loop, [&loop] { loop.exit(1); });
    QObject::connect(sc, signal, &loop, [&loop, &came] {
        came = true;
        loop.exit(0);
    });
    what();
    return came || loop.exec() == 0;
}

int main(int argc, char **argv)
{
    QTemporaryDir home;
    qputenv("XDG_DATA_HOME", QFile::encodeName(home.path() + s("/data")));
    qunsetenv("QTWEBENGINE_DICTIONARIES_PATH");
    const QString hunspell = home.path() + s("/hunspell");
    QDir().mkpath(hunspell);
    qputenv("HERMOD_HUNSPELL_DIRS", QFile::encodeName(hunspell));
    QCoreApplication app(argc, argv);
    QCoreApplication::setOrganizationName(s("valkyrieos"));
    QCoreApplication::setApplicationName(s("hermod"));

    check(SpellCheck::codeFor(s("en_US")) == s("en-US") && SpellCheck::codeFor(s("de")) == s("de"), "plain dictionary names");
    check(SpellCheck::codeFor(s("en_US-large")).isEmpty() && SpellCheck::codeFor(s("hyph_de_DE")).isEmpty()
                  && SpellCheck::codeFor(s("es_ANY")).isEmpty() && SpellCheck::codeFor(s("personal")).isEmpty(),
          "other files are left out");
    check(SpellCheck::validWord(s("frobnicate")) && SpellCheck::validWord(s("Ångström")), "words that can be added");
    check(!SpellCheck::validWord(s("two words")) && !SpellCheck::validWord(s("a/b")) && !SpellCheck::validWord(QString())
                  && !SpellCheck::validWord(QString(100, QLatin1Char('a'))),
          "spaces, slashes, nothing and too long can't");

    // Made-up dictionaries: one to convert, one without its .aff, one not a language.
    const QByteArray aff = "SET UTF-8\nTRY esianrtolcdugmphbyfvkwz\n";
    writeFile(hunspell + s("/en_US.aff"), aff);
    writeFile(hunspell + s("/en_US.dic"), "3\nhello\nworld\ncat\n");
    writeFile(hunspell + s("/fr_FR.dic"), "2\nbonjour\nmonde\n");
    writeFile(hunspell + s("/en_US-large.aff"), aff);
    writeFile(hunspell + s("/en_US-large.dic"), "2\nhello\nworld\n");
    const QString dir = SpellCheck::dictionariesDir();
    check(dir == home.path() + s("/data/valkyrieos/hermod/dictionaries"), "dictionaries in Hermod's data folder", dir);
    // A dictionary whose Hunspell files are gone.
    QDir().mkpath(dir);
    writeFile(dir + s("/it-IT.bdic"), "old");

    SpellCheck sc;
    const bool scanned = waitFor(&sc, &SpellCheck::languagesChanged, [&sc] { sc.refresh(); });
    const QVariantList languages = sc.languages();
    QStringList codes;
    for (const QVariant &l : languages)
        codes << l.toMap().value(s("code")).toString();
    check(scanned && codes == QStringList { s("en-US") }, "en_US converted; no .aff or not a language: left out", codes.join(s(",")));
    check(!languages.isEmpty() && languages.at(0).toMap().value(s("name")).toString() == s("English (United States)"),
          "its name");
    check(QFileInfo::exists(dir + s("/en-US.bdic")) && !QFileInfo::exists(dir + s("/it-IT.bdic"))
                  && !QFileInfo::exists(dir + s("/en-US.bdic.new")),
          "the .bdic made, the stale one removed, nothing left over");
    check(sc.bestFor(s("en-US")) == s("en-US") && sc.bestFor(s("en-GB")) == s("en-US") && sc.bestFor(s("de-DE")).isEmpty(),
          "the best dictionary for a language");

    // The user's words.
    check(!sc.addWord(s("two words")), "a word with a space isn't added");
    bool added = false;
    const bool built = waitFor(&sc, &SpellCheck::personalBuilt, [&] { added = sc.addWord(s("frobnicate")); });
    check(added, "a word is added");
    check(built && sc.personalReady() && QFileInfo::exists(dir + s("/hermod-personal.bdic"))
                  && sc.personalWords() == QStringList { s("frobnicate") },
          "its dictionary is made (with Hermod's own two words, so never one word)");
    QFile saved(home.path() + s("/data/valkyrieos/hermod/personal-words.txt"));
    check(saved.open(QIODevice::ReadOnly) && saved.readAll() == "frobnicate\n", "the words are saved");
    {
        SpellCheck again;
        check(again.personalWords() == QStringList { s("frobnicate") } && again.personalReady(), "and read at the next start");
    }
    const bool removed = waitFor(&sc, &SpellCheck::personalBuilt, [&sc] { sc.removeWord(s("frobnicate")); });
    check(removed && !sc.personalReady() && !QFileInfo::exists(dir + s("/hermod-personal.bdic")), "no words: no dictionary");

    QTextStream(stdout) << (failures ? "FAILED: " : "all passed") << (failures ? QString::number(failures) : QString()) << Qt::endl;
    return failures ? 1 : 0;
}
