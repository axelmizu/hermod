// Saved passwords: the logins the user lets Hermod keep, for each site (an
// origin: https://example.com), in passwords.sqlite in Hermod's data folder.
// A password is encrypted (AES-256-GCM) with a key that's only in the
// desktop's keyring (the Secret Service; KWallet on ValkyrieOS). Sites and
// usernames aren't encrypted, so lists don't need the keyring. Without a
// keyring nothing is saved. Never used by private windows to save.
#pragma once

#include <functional>

#include <QByteArray>
#include <QHash>
#include <QList>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QVariantList>
#include <QVariantMap>

#include "importer.h"
#include "loginseal.h"

class QThread;

namespace Logins {

struct Login
{
    QString origin;
    QString username;
    QString password;
    qint64 created = 0; // milliseconds since 1970
};

// What was read from another browser or a file.
struct Found
{
    QList<Login> logins;
    QStringList never; // sites the other browser never saves passwords for
    QString error;     // nothing could be read
    QString note;      // some of it couldn't
    bool needsPassword = false; // Firefox's Primary Password
};

// Comma-separated values (RFC 4180): quoted fields, with "" for a quote.
QList<QStringList> parseCsv(const QString &text);
// A password file exported by a browser or password manager: the columns
// are found by their names (url, username, password; Bitwarden's login_uri...).
Found readCsv(const QString &file);
// Chrome's format, which Firefox, Bitwarden and others read too.
QByteArray writeCsv(const QList<Login> &logins);

// Chrome and browsers built on it: Login Data and Login Data For Account.
Found readChromium(const QString &profileDir, const std::function<QList<QByteArray>(QString *error)> &secrets);
// Firefox, through a helper process (FirefoxLogins).
Found readFirefox(const QString &profileDir, const QString &primaryPassword, const QString &helper);

} // namespace Logins

class Passwords : public QObject
{
    Q_OBJECT
    Q_PROPERTY(int version READ version NOTIFY changed)
    Q_PROPERTY(int count READ count NOTIFY changed)
    // Why the last thing that needed the keyring failed ("" if it worked).
    Q_PROPERTY(QString problem READ problem NOTIFY problemChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)

public:
    // secret gives the keyring's secret for Hermod, making it if create is set
    // (SafeStorage::hermodSecret; a test passes a made-up one).
    using SecretSource = std::function<QByteArray(bool create, QString *error)>;
    Passwords(const QString &databaseFile, SecretSource secret, QObject *parent = nullptr);
    ~Passwords() override;

    int version() const { return m_version; }
    int count() const;
    QString problem() const { return m_problem; }
    bool busy() const { return m_thread != nullptr; }
    // The program that reads Firefox's logins (default: Hermod itself).
    void setHelper(const QString &program) { m_helper = program; }

    Q_INVOKABLE QString originOf(const QString &url) const { return Logins::originOf(url); }
    // The logins to offer on a page: [{ id, username, site, exact }], those
    // saved for its own origin first (exact), then for the rest of its site
    // (login.example.com on example.com), the last used first.
    Q_INVOKABLE QVariantList loginsFor(const QString &url) const;
    // [{ id, origin, site, username, created, used }], by site.
    Q_INVOKABLE QVariantList all() const;
    // Decrypted, for filling it in or showing it; "" if it can't be (problem).
    Q_INVOKABLE QString password(int id);
    // What to ask after a login was sent: { action: "save", "update" (with
    // id and username, which may be found for a login sent without one) or
    // "" (nothing to ask: saved already, or never for this site), suggested:
    // whether Hermod made this password up for this site }.
    Q_INVOKABLE QVariantMap offer(const QString &url, const QString &username, const QString &password);
    // A new login, or the new password of one saved; its id, or 0 (problem).
    Q_INVOKABLE int save(const QString &url, const QString &username, const QString &password);
    // false if another login of the site has that username, or it can't be
    // encrypted (problem). An empty password keeps the old one.
    Q_INVOKABLE bool edit(int id, const QString &username, const QString &password);
    Q_INVOKABLE void remove(int id);
    Q_INVOKABLE void markUsed(int id);
    Q_INVOKABLE void neverFor(const QString &url);
    Q_INVOKABLE bool isNever(const QString &url) const;
    Q_INVOKABLE QStringList neverSites() const;
    Q_INVOKABLE void allowAgain(const QString &origin);

    // Made-up passwords for a page with these rules: { min, max, rules }, from
    // its fields (NewPassword). The best first; none if there's no strong one.
    Q_INVOKABLE QStringList makeUp(const QVariantMap &rules) const;
    // One the user took is kept here before it's filled in, so that it can't
    // be lost if Hermod doesn't notice the form being sent. Its id, or 0
    // (problem). Without a username it's for the only login saved there, if
    // there's one. Saving a login with it (save) takes it off this list.
    Q_INVOKABLE int keepSuggestion(const QString &url, const QString &username, const QString &password);
    // [{ id, origin, site, username, created, replaces }], the newest first:
    // all, or those for a page's site. replaces: a login saved for that site
    // and name has another password.
    Q_INVOKABLE QVariantList suggestions(const QString &url = QString()) const;
    Q_INVOKABLE QString suggestion(int id);
    Q_INVOKABLE void dropSuggestion(int id);
    // As a login, with the name it was kept with; its id, or 0 (problem).
    Q_INVOKABLE int saveSuggestion(int id);

    // What another computer's change took the place of, or deleted, in the
    // last 30 days: [{ id, origin, site, username, time, gone }].
    Q_INVOKABLE QVariantList replaced() const;
    Q_INVOKABLE QString replacedPassword(int id);
    // Saves it again, everywhere; what's there now goes on this list instead.
    Q_INVOKABLE bool bringBack(int id);
    Q_INVOKABLE void dropReplaced(int id);
    // The sync changed the database.
    Q_INVOKABLE void refresh();

    // For PasswordCheck: every login that can be read, and (sealedNow) how
    // each is saved now, which differs once its password is changed.
    struct Readable { int id; QString origin, username, password; QByteArray sealed; };
    QList<Readable> readAll();
    QHash<int, QByteArray> sealedNow() const;

    // Browsers here with saved passwords: [{ id, browser, profile }].
    Q_INVOKABLE QVariantList importSources();
    // In the background; ends with importFinished. A login already saved for
    // the same site and username keeps the password saved here.
    Q_INVOKABLE void startImport(const QString &sourceId, const QString &primaryPassword);
    Q_INVOKABLE void startImportFile(const QString &fileOrUrl);
    // Every login, as a CSV file only the user can read: { count, error }.
    Q_INVOKABLE QVariantMap exportFile(const QString &fileOrUrl);
    // Adds what was found: { added, same, kept, never, error }.
    QVariantMap merge(const Logins::Found &found);

signals:
    void changed();
    // A login was added, changed or deleted here.
    void edited();
    void problemChanged();
    void busyChanged();
    // { name, added, same, kept, never, error, note, needsPassword, source }
    void importFinished(const QVariantMap &result);

private:
    bool openKey(bool create);
    // The id of a suggestion for url's site with this password, or 0.
    int findSuggestion(const QString &url, const QString &password);
    QString unlocked(const char *table, int id);
    void setProblem(const QString &problem);
    void run(const QString &name, const QString &source, std::function<Logins::Found()> read);

    QString m_connection;
    SecretSource m_secret;
    QByteArray m_key;
    QString m_problem;
    QString m_helper;
    int m_version = 0;
    QList<Import::Source> m_sources;
    QThread *m_thread = nullptr;
};
