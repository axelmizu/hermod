#include "passwords.h"
#include "firefoxlogins.h"
#include "newpassword.h"
#include "safestorage.h"
#include "sitedata.h"

#include <memory>

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QSaveFile>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QStringDecoder>
#include <QThread>
#include <QUrl>

#include <openssl/evp.h>
#include <openssl/rand.h>

namespace {

QString str(const char *s)
{
    return QString::fromUtf8(s);
}

constexpr int nonceSize = 12;
constexpr int tagSize = 16;

bool validUtf8(const QByteArray &text)
{
    QStringDecoder decoder(QStringDecoder::Utf8, QStringDecoder::Flag::Stateless);
    const QString decoded = decoder.decode(text);
    return !decoder.hasError() && !decoded.contains(QChar(0));
}

QString localPath(const QString &fileOrUrl)
{
    const QUrl url(fileOrUrl);
    return url.isLocalFile() ? url.toLocalFile() : fileOrUrl;
}

} // namespace

namespace Logins {

QString originOf(const QString &url)
{
    const QUrl u(url.trimmed());
    const QString scheme = u.scheme().toLower();
    if (!u.isValid() || u.host().isEmpty() || (scheme != str("https") && scheme != str("http")))
        return QString();
    const int standard = scheme == str("https") ? 443 : 80;
    QString host = u.host(QUrl::FullyEncoded).toLower();
    if (host.contains(QLatin1Char(':')))
        host = QLatin1Char('[') + host + QLatin1Char(']'); // IPv6
    return scheme + str("://") + host
            + (u.port() > 0 && u.port() != standard ? QLatin1Char(':') + QString::number(u.port()) : QString());
}

QList<QStringList> parseCsv(const QString &text)
{
    QList<QStringList> rows;
    QStringList row;
    QString field;
    bool quoted = false, any = false;
    const auto endRow = [&] {
        if (any || !row.isEmpty() || !field.isEmpty()) {
            row.append(field);
            rows.append(row);
        }
        row.clear();
        field.clear();
        any = false;
    };
    for (qsizetype i = 0; i < text.size(); ++i) {
        const QChar c = text.at(i);
        if (quoted) {
            if (c == QLatin1Char('"') && i + 1 < text.size() && text.at(i + 1) == QLatin1Char('"')) {
                field += c;
                ++i;
            } else if (c == QLatin1Char('"')) {
                quoted = false;
            } else {
                field += c;
            }
        } else if (c == QLatin1Char('"')) {
            quoted = true;
            any = true;
        } else if (c == QLatin1Char(',')) {
            row.append(field);
            field.clear();
            any = true;
        } else if (c == QLatin1Char('\n')) {
            endRow();
        } else if (c != QLatin1Char('\r')) {
            field += c;
        }
    }
    endRow();
    return rows;
}

Found readCsv(const QString &file)
{
    Found found;
    QFile f(file);
    if (!f.open(QIODevice::ReadOnly)) {
        found.error = str("%1 can't be read.").arg(QFileInfo(file).fileName());
        return found;
    }
    QByteArray data = f.readAll();
    if (data.startsWith("\xEF\xBB\xBF"))
        data.remove(0, 3);
    const QList<QStringList> rows = parseCsv(QString::fromUtf8(data));
    if (rows.size() < 2) {
        found.error = str("There are no passwords in this file.");
        return found;
    }
    const auto column = [&rows](const QStringList &names) {
        for (const QString &name : names)
            for (int i = 0; i < rows.first().size(); ++i)
                if (rows.first().at(i).trimmed().compare(name, Qt::CaseInsensitive) == 0)
                    return i;
        return -1;
    };
    const int url = column({ str("url"), str("login_uri"), str("website"), str("web site"), str("login url"), str("hostname") });
    const int username = column({ str("username"), str("login_username"), str("user name"), str("login"), str("email") });
    const int password = column({ str("password"), str("login_password") });
    const int realm = column({ str("httpRealm") });          // Firefox: not a page's form
    const int created = column({ str("timeCreated") });      // Firefox: milliseconds
    if (url < 0 || password < 0) {
        found.error = str("This file has no columns named url and password.");
        return found;
    }
    int skipped = 0;
    for (const QStringList &row : rows.mid(1)) {
        const QString origin = originOf(row.value(url));
        const QString secret = row.value(password);
        if (origin.isEmpty() || secret.isEmpty() || (realm >= 0 && !row.value(realm).isEmpty())) {
            ++skipped;
            continue;
        }
        found.logins.append({ origin, username < 0 ? QString() : row.value(username), secret,
                              created < 0 ? 0 : row.value(created).toLongLong() });
    }
    if (found.logins.isEmpty())
        found.error = str("There are no website passwords in this file.");
    else if (skipped > 0)
        found.note = str("%1 entries weren't website passwords.").arg(skipped);
    return found;
}

QByteArray writeCsv(const QList<Login> &logins)
{
    const auto field = [](QString text) {
        if (text.contains(QLatin1Char(',')) || text.contains(QLatin1Char('"')) || text.contains(QLatin1Char('\n'))
            || text.contains(QLatin1Char('\r')) || text.startsWith(QLatin1Char(' ')) || text.endsWith(QLatin1Char(' ')))
            return QLatin1Char('"') + text.replace(QLatin1Char('"'), str("\"\"")) + QLatin1Char('"');
        return text;
    };
    QString out = str("name,url,username,password,note\r\n");
    for (const Login &l : logins)
        out += field(QUrl(l.origin).host()) + QLatin1Char(',') + field(l.origin + QLatin1Char('/')) + QLatin1Char(',')
                + field(l.username) + QLatin1Char(',') + field(l.password) + str(",\r\n");
    return out.toUtf8();
}

Found readChromium(const QString &profileDir, const std::function<QList<QByteArray>(QString *error)> &secrets)
{
    Found found;
    QList<QByteArray> keys;
    bool asked = false;
    QString keyError;
    int unreadable = 0, files = 0;
    // Login Data For Account: passwords kept in the Google account, if it's
    // signed in.
    for (const char *name : { "Login Data", "Login Data For Account" }) {
        const QString file = profileDir + QLatin1Char('/') + QLatin1String(name);
        if (!QFileInfo::exists(file))
            continue;
        const Import::Copy copy(file);
        if (!copy.error.isEmpty()) {
            found.error = copy.error;
            continue;
        }
        ++files;
        QSqlQuery q(copy.db());
        if (!q.exec(str("SELECT origin_url, username_value, password_value, date_created, blacklisted_by_user, scheme FROM logins"))) {
            found.error = q.lastError().text();
            continue;
        }
        while (q.next()) {
            const QString origin = originOf(q.value(0).toString());
            if (origin.isEmpty())
                continue; // an Android app's
            if (q.value(4).toInt() != 0) {
                if (!found.never.contains(origin))
                    found.never.append(origin);
                continue;
            }
            if (q.value(5).toInt() != 0)
                continue; // not a page's form
            const QByteArray blob = q.value(2).toByteArray();
            if (blob.startsWith("v11") && !asked) {
                asked = true;
                keys = secrets(&keyError);
            }
            const QByteArray plain = SafeStorage::decrypt(blob, keys, validUtf8);
            if (plain.isEmpty()) {
                if (!blob.isEmpty())
                    ++unreadable;
                continue;
            }
            // Microseconds since 1601.
            const qint64 created = q.value(3).toLongLong() / 1000 - 11644473600000LL;
            found.logins.append({ origin, q.value(1).toString(), QString::fromUtf8(plain), qMax<qint64>(created, 0) });
        }
        // Only one of the two files could be read.
        if (files > 0)
            found.error.clear();
    }
    if (files == 0 && found.error.isEmpty())
        found.error = str("There are no saved passwords here.");
    else if (unreadable > 0 && found.logins.isEmpty())
        found.error = keyError.isEmpty() ? str("The passwords couldn't be decrypted.")
                                         : str("The passwords are locked: %1.").arg(keyError);
    else if (unreadable > 0)
        found.note = str("%1 passwords couldn't be decrypted.").arg(unreadable);
    return found;
}

Found readFirefox(const QString &profileDir, const QString &primaryPassword, const QString &helper)
{
    Found found;
    QProcess process;
    process.setProcessChannelMode(QProcess::SeparateChannels);
    process.start(helper, { QLatin1String(FirefoxLogins::argument), profileDir });
    if (!process.waitForStarted(10000)) {
        found.error = str("The Firefox helper can't be started.");
        return found;
    }
    process.write(primaryPassword.toUtf8() + '\n');
    process.closeWriteChannel();
    if (!process.waitForFinished(60000)) {
        process.kill();
        process.waitForFinished(2000);
        found.error = str("Reading Firefox's passwords took too long.");
        return found;
    }
    const QJsonObject result = QJsonDocument::fromJson(process.readAllStandardOutput()).object();
    found.error = result.value(str("error")).toString();
    found.note = result.value(str("note")).toString();
    found.needsPassword = result.value(str("needsPassword")).toBool();
    if (result.isEmpty())
        found.error = str("Firefox's passwords couldn't be read.");
    for (const QJsonValue &value : result.value(str("logins")).toArray()) {
        const QJsonObject login = value.toObject();
        const QString origin = originOf(login.value(str("origin")).toString());
        const QString password = login.value(str("password")).toString();
        if (!origin.isEmpty() && !password.isEmpty())
            found.logins.append({ origin, login.value(str("username")).toString(), password,
                                  qint64(login.value(str("created")).toDouble()) });
    }
    return found;
}

} // namespace Logins

// ---- encryption

QByteArray Passwords::seal(const QByteArray &plain, const QByteArray &key, const QString &site)
{
    QByteArray nonce(nonceSize, '\0');
    if (key.size() != 32 || RAND_bytes(reinterpret_cast<unsigned char *>(nonce.data()), nonceSize) != 1)
        return {};
    EVP_CIPHER_CTX *ctx = EVP_CIPHER_CTX_new();
    if (!ctx)
        return {};
    const QByteArray bound = site.toUtf8();
    QByteArray text(plain.size() + 16, '\0'), tag(tagSize, '\0');
    int written = 0, last = 0, ignored = 0;
    auto *out = reinterpret_cast<unsigned char *>(text.data());
    const bool ok = EVP_EncryptInit_ex(ctx, EVP_aes_256_gcm(), nullptr, nullptr, nullptr) == 1
            && EVP_CIPHER_CTX_ctrl(ctx, EVP_CTRL_GCM_SET_IVLEN, nonceSize, nullptr) == 1
            && EVP_EncryptInit_ex(ctx, nullptr, nullptr, reinterpret_cast<const unsigned char *>(key.constData()),
                                  reinterpret_cast<const unsigned char *>(nonce.constData())) == 1
            && EVP_EncryptUpdate(ctx, nullptr, &ignored, reinterpret_cast<const unsigned char *>(bound.constData()), int(bound.size())) == 1
            && EVP_EncryptUpdate(ctx, out, &written, reinterpret_cast<const unsigned char *>(plain.constData()), int(plain.size())) == 1
            && EVP_EncryptFinal_ex(ctx, out + written, &last) == 1
            && EVP_CIPHER_CTX_ctrl(ctx, EVP_CTRL_GCM_GET_TAG, tagSize, tag.data()) == 1;
    EVP_CIPHER_CTX_free(ctx);
    if (!ok)
        return {};
    text.resize(written + last);
    return "h1" + nonce + text + tag;
}

QByteArray Passwords::unseal(const QByteArray &sealed, const QByteArray &key, const QString &site, bool *ok)
{
    *ok = false;
    if (!sealed.startsWith("h1") || sealed.size() < 2 + nonceSize + tagSize || key.size() != 32)
        return {};
    const QByteArray nonce = sealed.mid(2, nonceSize);
    const QByteArray text = sealed.mid(2 + nonceSize, sealed.size() - 2 - nonceSize - tagSize);
    QByteArray tag = sealed.right(tagSize);
    EVP_CIPHER_CTX *ctx = EVP_CIPHER_CTX_new();
    if (!ctx)
        return {};
    const QByteArray bound = site.toUtf8();
    QByteArray plain(text.size() + 16, '\0');
    int written = 0, last = 0, ignored = 0;
    auto *out = reinterpret_cast<unsigned char *>(plain.data());
    *ok = EVP_DecryptInit_ex(ctx, EVP_aes_256_gcm(), nullptr, nullptr, nullptr) == 1
            && EVP_CIPHER_CTX_ctrl(ctx, EVP_CTRL_GCM_SET_IVLEN, nonceSize, nullptr) == 1
            && EVP_DecryptInit_ex(ctx, nullptr, nullptr, reinterpret_cast<const unsigned char *>(key.constData()),
                                  reinterpret_cast<const unsigned char *>(nonce.constData())) == 1
            && EVP_DecryptUpdate(ctx, nullptr, &ignored, reinterpret_cast<const unsigned char *>(bound.constData()), int(bound.size())) == 1
            && EVP_DecryptUpdate(ctx, out, &written, reinterpret_cast<const unsigned char *>(text.constData()), int(text.size())) == 1
            && EVP_CIPHER_CTX_ctrl(ctx, EVP_CTRL_GCM_SET_TAG, tagSize, tag.data()) == 1
            && EVP_DecryptFinal_ex(ctx, out + written, &last) == 1;
    EVP_CIPHER_CTX_free(ctx);
    if (!*ok)
        return {};
    plain.resize(written + last);
    return plain;
}

// ---- the database

Passwords::Passwords(const QString &databaseFile, SecretSource secret, QObject *parent)
    : QObject(parent)
    , m_connection(str("hermod-passwords-%1").arg(reinterpret_cast<quintptr>(this)))
    , m_secret(std::move(secret))
{
    QDir().mkpath(QFileInfo(databaseFile).absolutePath());
    QSqlDatabase db = QSqlDatabase::addDatabase(str("QSQLITE"), m_connection);
    db.setDatabaseName(databaseFile);
    if (!db.open()) {
        setProblem(str("Saved passwords can't be opened: %1").arg(db.lastError().text()));
        return;
    }
    QSqlQuery q(db);
    q.exec(str("CREATE TABLE IF NOT EXISTS logins (id INTEGER PRIMARY KEY, origin TEXT NOT NULL, username TEXT NOT NULL, "
               "password BLOB NOT NULL, created INTEGER, changed INTEGER, used INTEGER DEFAULT 0, uses INTEGER DEFAULT 0, "
               "UNIQUE (origin, username))"));
    q.exec(str("CREATE TABLE IF NOT EXISTS never (origin TEXT PRIMARY KEY, added INTEGER)"));
    q.exec(str("CREATE TABLE IF NOT EXISTS suggested (id INTEGER PRIMARY KEY, origin TEXT NOT NULL, username TEXT NOT NULL, "
               "password BLOB NOT NULL, created INTEGER)"));
    // Only the user reads it: the sites and usernames in it aren't encrypted.
    QFile::setPermissions(databaseFile, QFileDevice::ReadOwner | QFileDevice::WriteOwner);
}

Passwords::~Passwords()
{
    if (m_thread)
        m_thread->wait();
    {
        QSqlDatabase db = QSqlDatabase::database(m_connection, false);
        if (db.isValid())
            db.close();
    }
    QSqlDatabase::removeDatabase(m_connection);
}

void Passwords::setProblem(const QString &problem)
{
    if (m_problem == problem)
        return;
    m_problem = problem;
    emit problemChanged();
}

bool Passwords::openKey(bool create)
{
    if (!m_key.isEmpty())
        return true;
    QString error;
    const QByteArray secret = m_secret ? m_secret(create, &error) : QByteArray();
    if (secret.isEmpty()) {
        setProblem(error.isEmpty() ? str("The keyring has no key for saved passwords.") : error);
        return false;
    }
    m_key = QCryptographicHash::hash(secret, QCryptographicHash::Sha256);
    setProblem(QString());
    return true;
}

int Passwords::count() const
{
    QSqlQuery q(QSqlDatabase::database(m_connection));
    return q.exec(str("SELECT COUNT(*) FROM logins")) && q.next() ? q.value(0).toInt() : 0;
}

// Whether a page may have what's saved for another part of its site
// (login.example.com on example.com): over https only if it is itself.
static bool sameSite(const QString &page, const QString &other)
{
    const QUrl a(page), b(other);
    const QString site = SiteData::siteOf(a.host());
    return !site.isEmpty() && SiteData::siteOf(b.host()) == site && (b.scheme() == a.scheme() || a.scheme() == str("https"));
}

static QString shownSite(const QString &origin)
{
    const QString host = QUrl(origin).host();
    return host.startsWith(str("www.")) ? host.mid(4) : host;
}

QVariantList Passwords::loginsFor(const QString &url) const
{
    QVariantList out, rest;
    const QString origin = Logins::originOf(url);
    if (origin.isEmpty())
        return out;
    QSqlQuery q(QSqlDatabase::database(m_connection));
    q.exec(str("SELECT id, origin, username FROM logins ORDER BY used DESC, uses DESC, username"));
    while (q.next()) {
        const QString other = q.value(1).toString();
        const QVariantMap login { { str("id"), q.value(0).toInt() },
                                  { str("username"), q.value(2).toString() },
                                  { str("site"), QUrl(other).host() },
                                  { str("exact"), other == origin } };
        if (other == origin)
            out.append(login);
        else if (sameSite(origin, other))
            rest.append(login);
    }
    return out + rest;
}

QVariantList Passwords::all() const
{
    QVariantList out;
    QSqlQuery q(QSqlDatabase::database(m_connection));
    q.exec(str("SELECT id, origin, username, created, used FROM logins"));
    while (q.next()) {
        out.append(QVariantMap { { str("id"), q.value(0).toInt() },
                                 { str("origin"), q.value(1).toString() },
                                 { str("site"), shownSite(q.value(1).toString()) },
                                 { str("username"), q.value(2).toString() },
                                 { str("created"), q.value(3).toLongLong() },
                                 { str("used"), q.value(4).toLongLong() } });
    }
    std::stable_sort(out.begin(), out.end(), [](const QVariant &a, const QVariant &b) {
        const QVariantMap x = a.toMap(), y = b.toMap();
        const int site = QString::localeAwareCompare(x.value(str("site")).toString(), y.value(str("site")).toString());
        return site != 0 ? site < 0
                         : QString::localeAwareCompare(x.value(str("username")).toString(), y.value(str("username")).toString()) < 0;
    });
    return out;
}

QString Passwords::password(int id) { return unlocked("logins", id); }

QString Passwords::unlocked(const char *table, int id)
{
    QSqlQuery q(QSqlDatabase::database(m_connection));
    q.prepare(str("SELECT origin, password FROM %1 WHERE id = ?").arg(str(table)));
    q.addBindValue(id);
    if (!q.exec() || !q.next() || !openKey(false))
        return QString();
    bool ok = false;
    const QByteArray plain = unseal(q.value(1).toByteArray(), m_key, q.value(0).toString(), &ok);
    if (!ok)
        setProblem(str("This password can't be decrypted: the key in the keyring isn't the one it was saved with."));
    else
        setProblem(QString());
    return QString::fromUtf8(plain);
}

QVariantMap Passwords::offer(const QString &url, const QString &username, const QString &password)
{
    const QString origin = Logins::originOf(url);
    const QVariantMap nothing { { str("action"), QString() } };
    if (origin.isEmpty() || password.isEmpty() || isNever(url))
        return nothing;
    const bool suggested = findSuggestion(url, password) > 0;
    const QVariantMap save { { str("action"), str("save") }, { str("suggested"), suggested } };
    QSqlQuery q(QSqlDatabase::database(m_connection));
    q.prepare(str("SELECT id FROM logins WHERE origin = ? AND username = ?"));
    q.addBindValue(origin);
    q.addBindValue(username);
    if (!q.exec() || !q.next()) {
        if (!username.isEmpty())
            return save;
        // Pages to change a password don't say whose it is. With one login
        // saved for the site it's that one; with more there's no telling.
        q.prepare(str("SELECT id, username FROM logins WHERE origin = ?"));
        q.addBindValue(origin);
        QList<QPair<int, QString>> there;
        for (bool ok = q.exec(); ok && q.next();)
            there.append({ q.value(0).toInt(), q.value(1).toString() });
        for (const auto &[id, _] : std::as_const(there)) {
            if (this->password(id) == password)
                return nothing;
        }
        if (there.size() != 1)
            return save;
        return { { str("action"), str("update") }, { str("id"), there.first().first }, { str("username"), there.first().second },
                 { str("suggested"), suggested } };
    }
    const int id = q.value(0).toInt();
    if (this->password(id) == password) {
        markUsed(id);
        return nothing;
    }
    // A password that can't be read any more can be saved again.
    return { { str("action"), str("update") }, { str("id"), id }, { str("username"), username }, { str("suggested"), suggested } };
}

int Passwords::save(const QString &url, const QString &username, const QString &password)
{
    const QString origin = Logins::originOf(url);
    if (origin.isEmpty() || password.isEmpty() || !openKey(true))
        return 0;
    const QByteArray sealed = seal(password.toUtf8(), m_key, origin);
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    QSqlQuery q(QSqlDatabase::database(m_connection));
    q.prepare(str("INSERT INTO logins (origin, username, password, created, changed, used, uses) VALUES (?, ?, ?, ?, ?, ?, 1) "
                  "ON CONFLICT (origin, username) DO UPDATE SET password = excluded.password, changed = excluded.changed, "
                  "used = excluded.used, uses = uses + 1"));
    for (const QVariant &v : { QVariant(origin), QVariant(username), QVariant(sealed), QVariant(now), QVariant(now), QVariant(now) })
        q.addBindValue(v);
    if (sealed.isEmpty() || !q.exec()) {
        setProblem(str("The password couldn't be saved: %1").arg(sealed.isEmpty() ? str("encryption failed") : q.lastError().text()));
        return 0;
    }
    QSqlQuery id(QSqlDatabase::database(m_connection));
    id.prepare(str("SELECT id FROM logins WHERE origin = ? AND username = ?"));
    id.addBindValue(origin);
    id.addBindValue(username);
    const int saved = id.exec() && id.next() ? id.value(0).toInt() : 0;
    if (const int suggested = findSuggestion(url, password))
        dropSuggestion(suggested);
    ++m_version;
    emit changed();
    return saved;
}

bool Passwords::edit(int id, const QString &username, const QString &password)
{
    QSqlQuery q(QSqlDatabase::database(m_connection));
    q.prepare(str("SELECT origin FROM logins WHERE id = ?"));
    q.addBindValue(id);
    if (!q.exec() || !q.next())
        return false;
    const QString origin = q.value(0).toString();
    QSqlQuery other(QSqlDatabase::database(m_connection));
    other.prepare(str("SELECT 1 FROM logins WHERE origin = ? AND username = ? AND id <> ?"));
    other.addBindValue(origin);
    other.addBindValue(username);
    other.addBindValue(id);
    if (other.exec() && other.next())
        return false;
    QSqlQuery u(QSqlDatabase::database(m_connection));
    if (password.isEmpty()) {
        u.prepare(str("UPDATE logins SET username = ? WHERE id = ?"));
        u.addBindValue(username);
        u.addBindValue(id);
    } else {
        if (!openKey(true))
            return false;
        const QByteArray sealed = seal(password.toUtf8(), m_key, origin);
        if (sealed.isEmpty())
            return false;
        u.prepare(str("UPDATE logins SET username = ?, password = ?, changed = ? WHERE id = ?"));
        u.addBindValue(username);
        u.addBindValue(sealed);
        u.addBindValue(QDateTime::currentMSecsSinceEpoch());
        u.addBindValue(id);
    }
    if (!u.exec())
        return false;
    ++m_version;
    emit changed();
    return true;
}

void Passwords::remove(int id)
{
    QSqlQuery q(QSqlDatabase::database(m_connection));
    q.prepare(str("DELETE FROM logins WHERE id = ?"));
    q.addBindValue(id);
    q.exec();
    ++m_version;
    emit changed();
}

void Passwords::markUsed(int id)
{
    QSqlQuery q(QSqlDatabase::database(m_connection));
    q.prepare(str("UPDATE logins SET used = ?, uses = uses + 1 WHERE id = ?"));
    q.addBindValue(QDateTime::currentMSecsSinceEpoch());
    q.addBindValue(id);
    q.exec();
    ++m_version;
    emit changed();
}

void Passwords::neverFor(const QString &url)
{
    const QString origin = Logins::originOf(url);
    if (origin.isEmpty())
        return;
    QSqlQuery q(QSqlDatabase::database(m_connection));
    q.prepare(str("INSERT OR IGNORE INTO never (origin, added) VALUES (?, ?)"));
    q.addBindValue(origin);
    q.addBindValue(QDateTime::currentMSecsSinceEpoch());
    q.exec();
    ++m_version;
    emit changed();
}

bool Passwords::isNever(const QString &url) const
{
    QSqlQuery q(QSqlDatabase::database(m_connection));
    q.prepare(str("SELECT 1 FROM never WHERE origin = ?"));
    q.addBindValue(Logins::originOf(url));
    return q.exec() && q.next();
}

QStringList Passwords::neverSites() const
{
    QStringList out;
    QSqlQuery q(QSqlDatabase::database(m_connection));
    q.exec(str("SELECT origin FROM never ORDER BY origin"));
    while (q.next())
        out.append(q.value(0).toString());
    return out;
}

void Passwords::allowAgain(const QString &origin)
{
    QSqlQuery q(QSqlDatabase::database(m_connection));
    q.prepare(str("DELETE FROM never WHERE origin = ?"));
    q.addBindValue(origin);
    q.exec();
    ++m_version;
    emit changed();
}

// ---- made-up passwords

QStringList Passwords::makeUp(const QVariantMap &rules) const
{
    NewPassword::Rules r = NewPassword::parse(rules.value(str("rules")).toString());
    // The stricter of what the fields and the rules say.
    r.min = qMax(r.min, rules.value(str("min")).toInt());
    const int max = rules.value(str("max")).toInt();
    if (max > 0)
        r.max = r.max > 0 ? qMin(r.max, max) : max;
    return NewPassword::make(r);
}

int Passwords::keepSuggestion(const QString &url, const QString &username, const QString &password)
{
    const QString origin = Logins::originOf(url);
    if (origin.isEmpty() || password.isEmpty() || !openKey(true))
        return 0;
    const QByteArray sealed = seal(password.toUtf8(), m_key, origin);
    QSqlQuery q(QSqlDatabase::database(m_connection));
    // Pages to change a password don't say whose it is: as in offer, it's
    // the only login there.
    QString name = username;
    if (name.isEmpty()) {
        q.prepare(str("SELECT username FROM logins WHERE origin = ?"));
        q.addBindValue(origin);
        QStringList there;
        for (bool ok = q.exec(); ok && q.next();)
            there.append(q.value(0).toString());
        name = there.size() == 1 ? there.first() : str("");
    }
    q.prepare(str("INSERT INTO suggested (origin, username, password, created) VALUES (?, ?, ?, ?)"));
    for (const QVariant &v : { QVariant(origin), QVariant(name), QVariant(sealed),
                               QVariant(QDateTime::currentMSecsSinceEpoch()) })
        q.addBindValue(v);
    if (sealed.isEmpty() || !q.exec()) {
        setProblem(str("The password couldn't be saved: %1").arg(sealed.isEmpty() ? str("encryption failed") : q.lastError().text()));
        return 0;
    }
    const int id = q.lastInsertId().toInt();
    ++m_version;
    emit changed();
    return id;
}

QVariantList Passwords::suggestions(const QString &url) const
{
    QVariantList out;
    const QString origin = Logins::originOf(url);
    if (origin.isEmpty() && !url.isEmpty())
        return out;
    QSqlQuery q(QSqlDatabase::database(m_connection));
    q.exec(str("SELECT s.id, s.origin, s.username, s.created, l.id IS NOT NULL FROM suggested s "
               "LEFT JOIN logins l ON l.origin = s.origin AND l.username = s.username ORDER BY s.created DESC, s.id DESC"));
    while (q.next()) {
        const QString other = q.value(1).toString();
        if (!url.isEmpty() && other != origin && !sameSite(origin, other))
            continue;
        out.append(QVariantMap { { str("id"), q.value(0).toInt() },
                                 { str("origin"), other },
                                 { str("site"), shownSite(other) },
                                 { str("username"), q.value(2).toString() },
                                 { str("created"), q.value(3).toLongLong() },
                                 { str("replaces"), q.value(4).toBool() } });
    }
    return out;
}

QString Passwords::suggestion(int id) { return unlocked("suggested", id); }

int Passwords::findSuggestion(const QString &url, const QString &password)
{
    // Without any there, the keyring isn't touched.
    for (const QVariant &one : suggestions(url)) {
        const int id = one.toMap().value(str("id")).toInt();
        if (suggestion(id) == password)
            return id;
    }
    return 0;
}

void Passwords::dropSuggestion(int id)
{
    QSqlQuery q(QSqlDatabase::database(m_connection));
    q.prepare(str("DELETE FROM suggested WHERE id = ?"));
    q.addBindValue(id);
    q.exec();
    ++m_version;
    emit changed();
}

int Passwords::saveSuggestion(int id)
{
    for (const QVariant &one : suggestions()) {
        const QVariantMap s = one.toMap();
        const QString password = s.value(str("id")).toInt() == id ? suggestion(id) : QString();
        if (!password.isEmpty())
            return save(s.value(str("origin")).toString(), s.value(str("username")).toString(), password);
    }
    return 0;
}

// ---- import and export

QVariantMap Passwords::merge(const Logins::Found &found)
{
    int added = 0, same = 0, kept = 0, never = 0;
    QVariantMap result;
    if (!found.logins.isEmpty()) {
        if (!openKey(true))
            return { { str("error"), m_problem } };
        QSqlDatabase db = QSqlDatabase::database(m_connection);
        db.transaction();
        for (const Logins::Login &l : found.logins) {
            QSqlQuery q(db);
            q.prepare(str("SELECT password FROM logins WHERE origin = ? AND username = ?"));
            q.addBindValue(l.origin);
            q.addBindValue(l.username);
            if (q.exec() && q.next()) {
                bool ok = false;
                const QByteArray saved = unseal(q.value(0).toByteArray(), m_key, l.origin, &ok);
                if (ok && saved == l.password.toUtf8())
                    ++same;
                else
                    ++kept;
                continue;
            }
            const qint64 now = QDateTime::currentMSecsSinceEpoch();
            QSqlQuery in(db);
            in.prepare(str("INSERT INTO logins (origin, username, password, created, changed, used, uses) VALUES (?, ?, ?, ?, ?, 0, 0)"));
            for (const QVariant &v : { QVariant(l.origin), QVariant(l.username), QVariant(seal(l.password.toUtf8(), m_key, l.origin)),
                                       QVariant(l.created > 0 ? l.created : now), QVariant(now) })
                in.addBindValue(v);
            if (in.exec())
                ++added;
        }
        db.commit();
    }
    for (const QString &origin : found.never) {
        if (!isNever(origin)) {
            neverFor(origin);
            ++never;
        }
    }
    ++m_version;
    emit changed();
    result = { { str("added"), added }, { str("same"), same }, { str("kept"), kept }, { str("never"), never } };
    return result;
}

QVariantList Passwords::importSources()
{
    m_sources.clear();
    QVariantList out;
    for (const Import::Source &s : Import::findSources(QDir::homePath())) {
        const bool here = s.kind == str("firefox")
                ? QFileInfo::exists(s.path + str("/logins.json"))
                : s.kind == str("chromium") && (QFileInfo::exists(s.path + str("/Login Data"))
                                                || QFileInfo::exists(s.path + str("/Login Data For Account")));
        if (!here)
            continue;
        m_sources.append(s);
        out.append(QVariantMap { { str("id"), s.id }, { str("browser"), s.browser }, { str("profile"), s.profile } });
    }
    return out;
}

void Passwords::startImport(const QString &sourceId, const QString &primaryPassword)
{
    for (const Import::Source &s : std::as_const(m_sources)) {
        if (s.id != sourceId)
            continue;
        const QString name = s.profile.isEmpty() ? s.browser : s.browser + str(" (") + s.profile + QLatin1Char(')');
        const QString helper = m_helper.isEmpty() ? QCoreApplication::applicationFilePath() : m_helper;
        run(name, sourceId, [s, primaryPassword, helper] {
            return s.kind == str("firefox")
                    ? Logins::readFirefox(s.path, primaryPassword, helper)
                    : Logins::readChromium(s.path, [browser = s.browser](QString *error) { return SafeStorage::secrets(browser, error); });
        });
        return;
    }
    emit importFinished({ { str("error"), str("That browser is no longer there.") } });
}

void Passwords::startImportFile(const QString &fileOrUrl)
{
    const QString path = localPath(fileOrUrl);
    run(QFileInfo(path).fileName(), QString(), [path] { return Logins::readCsv(path); });
}

void Passwords::run(const QString &name, const QString &source, std::function<Logins::Found()> read)
{
    if (m_thread)
        return;
    auto found = std::make_shared<Logins::Found>();
    m_thread = QThread::create([read, found] { *found = read(); });
    // Encrypting what was read (and asking the keyring) is done here: the
    // database is this thread's.
    connect(m_thread, &QThread::finished, this, [this, found, name, source] {
        m_thread->deleteLater();
        m_thread = nullptr;
        QVariantMap result;
        if (!found->error.isEmpty())
            result.insert(str("error"), found->error);
        else
            result = merge(*found);
        result.insert(str("name"), name);
        result.insert(str("source"), source);
        result.insert(str("needsPassword"), found->needsPassword);
        if (!found->note.isEmpty())
            result.insert(str("note"), found->note);
        emit busyChanged();
        emit importFinished(result);
    });
    m_thread->start();
    emit busyChanged();
}

QVariantMap Passwords::exportFile(const QString &fileOrUrl)
{
    if (count() > 0 && !openKey(false))
        return { { str("error"), m_problem } };
    QList<Logins::Login> logins;
    int unreadable = 0;
    QSqlQuery q(QSqlDatabase::database(m_connection));
    q.exec(str("SELECT origin, username, password, created FROM logins ORDER BY origin, username"));
    while (q.next()) {
        bool ok = false;
        const QByteArray plain = unseal(q.value(2).toByteArray(), m_key, q.value(0).toString(), &ok);
        if (!ok) {
            ++unreadable;
            continue;
        }
        logins.append({ q.value(0).toString(), q.value(1).toString(), QString::fromUtf8(plain), q.value(3).toLongLong() });
    }
    // Readable by nobody else, from the start: the passwords in it are plain.
    const QString path = localPath(fileOrUrl);
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly) || !file.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner)
        || file.write(Logins::writeCsv(logins)) < 0 || !file.commit())
        return { { str("error"), str("%1 can't be written.").arg(QFileInfo(path).fileName()) } };
    QVariantMap result { { str("count"), int(logins.size()) } };
    if (unreadable > 0)
        result.insert(str("note"), str("%1 passwords couldn't be decrypted, and aren't in the file.").arg(unreadable));
    return result;
}
