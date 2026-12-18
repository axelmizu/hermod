// Spell checking: Chromium checks words against Hunspell dictionaries in its
// own .bdic form. SpellCheck converts the system's Hunspell dictionaries
// (hunspell-en_us, hunspell-de, ...) into Hermod's dictionaries folder with
// Qt's qwebengine_convert_dict, and keeps the words the user added as one
// more dictionary, "hermod-personal" (Chromium has no other way in for them
// in Qt: its own custom word list is read only at start).
#pragma once

#include <QObject>
#include <QProcess>
#include <QStringList>
#include <QVariantList>

class SpellCheck : public QObject
{
    Q_OBJECT
    // The languages that can be checked: [{ code: "en-US", name: "English (United States)" }].
    Q_PROPERTY(QVariantList languages READ languages NOTIFY languagesChanged)
    // The words the user added, sorted; personalReady once their dictionary is made.
    Q_PROPERTY(QStringList personalWords READ personalWords NOTIFY personalChanged)
    Q_PROPERTY(bool personalReady READ personalReady NOTIFY personalChanged)
    // Bumped each time a dictionary file changes, so the profiles load it again.
    Q_PROPERTY(int version READ version NOTIFY personalChanged)

public:
    explicit SpellCheck(QObject *parent = nullptr);

    // Where the .bdic files are: Hermod's data folder, or $QTWEBENGINE_DICTIONARIES_PATH.
    static QString dictionariesDir();
    // Points Qt WebEngine at dictionariesDir(); call before it starts.
    static void prepareEnvironment();
    static constexpr const char *personalName = "hermod-personal";

    QVariantList languages() const { return m_languages; }
    QStringList personalWords() const { return m_personal; }
    bool personalReady() const { return m_personalReady; }
    int version() const { return m_version; }

    // Looks for dictionaries and converts the new or changed ones (in the background).
    Q_INVOKABLE void refresh();
    // The system's language as a dictionary code ("en-US"), and the best
    // dictionary for it among those there ("" if none).
    Q_INVOKABLE QString systemLanguage() const;
    Q_INVOKABLE QString bestFor(const QString &code) const;
    // A word that isn't wrong after all; false if it can't be one (spaces,
    // slashes, too long). It counts once its dictionary is made again.
    Q_INVOKABLE bool addWord(const QString &word);
    Q_INVOKABLE void removeWord(const QString &word);

    // For tests: is this a word the personal dictionary can take?
    static bool validWord(const QString &word);
    // "en_US" from a Hunspell file name to "en-US"; "" for names that aren't
    // a plain language (en_US-large, hyph_de_DE, ...).
    static QString codeFor(const QString &hunspellName);

signals:
    void languagesChanged();
    void personalChanged();
    // The personal dictionary was made again (or removed): load it.
    void personalBuilt();

private:
    struct Job
    {
        QString dic, aff, out;
    };
    void runNext();
    void finishScan();
    void savePersonal();
    void buildPersonal();

    QVariantList m_languages;
    QStringList m_personal;
    bool m_personalReady = false;
    int m_version = 0;
    QList<Job> m_jobs;
    QProcess *m_process = nullptr;
    bool m_personalQueued = false;
};
