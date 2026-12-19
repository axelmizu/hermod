// NSS has a struct field called slots, which Qt would replace.
#define QT_NO_KEYWORDS
#include "firefoxlogins.h"

#include <QByteArray>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QTextStream>

#include <nss.h>
#include <pk11pub.h>
#include <pk11sdr.h>
#include <secitem.h>

namespace {

QString str(const char *s)
{
    return QString::fromLatin1(s);
}

int answer(const QJsonObject &result)
{
    QTextStream(stdout) << QJsonDocument(result).toJson(QJsonDocument::Compact) << Qt::endl;
    return result.contains(str("error")) ? 1 : 0;
}

int fail(const QString &error, bool needsPassword = false)
{
    QJsonObject result { { str("error"), error } };
    if (needsPassword)
        result.insert(str("needsPassword"), true);
    return answer(result);
}

} // namespace

namespace FirefoxLogins {

int run(const QString &profileDir)
{
    // The Primary Password, if the caller has one: a line, then the end.
    const QByteArray primaryPassword = QTextStream(stdin).readLine().toUtf8();

    // From a copy: Firefox keeps its files open, and NSS writes to its database.
    QTemporaryDir dir;
    if (!dir.isValid())
        return fail(str("No room for a copy of Firefox's files."));
    if (!QFile::exists(profileDir + str("/logins.json")))
        return fail(str("Firefox has no saved passwords here."));
    if (!QFile::exists(profileDir + str("/key4.db")))
        return fail(str("Firefox's key4.db is missing."));
    for (const char *name : { "key4.db", "cert9.db", "logins.json" }) {
        const QString from = profileDir + QLatin1Char('/') + QLatin1String(name);
        if (QFile::exists(from) && !QFile::copy(from, dir.path() + QLatin1Char('/') + QLatin1String(name)))
            return fail(str("%1 can't be read.").arg(QLatin1String(name)));
    }
    QFile file(dir.path() + str("/logins.json"));
    if (!file.open(QIODevice::ReadOnly))
        return fail(str("logins.json can't be read."));
    const QJsonArray logins = QJsonDocument::fromJson(file.readAll()).object().value(str("logins")).toArray();

    if (NSS_Init(QByteArray("sql:" + QFile::encodeName(dir.path())).constData()) != SECSuccess)
        return fail(str("Firefox's key4.db can't be opened."));
    PK11SlotInfo *slot = PK11_GetInternalKeySlot();
    if (!slot) {
        NSS_Shutdown();
        return fail(str("Firefox's key4.db has no key."));
    }
    // No Primary Password: the empty one opens it.
    if (PK11_CheckUserPassword(slot, "") != SECSuccess
        && (primaryPassword.isEmpty() || PK11_CheckUserPassword(slot, primaryPassword.constData()) != SECSuccess)) {
        PK11_FreeSlot(slot);
        NSS_Shutdown();
        return fail(primaryPassword.isEmpty() ? str("Firefox's passwords are locked with a Primary Password.")
                                              : str("That isn't Firefox's Primary Password."),
                    true);
    }

    const auto decrypt = [](const QString &base64, bool *ok) {
        QByteArray der = QByteArray::fromBase64(base64.toLatin1());
        SECItem in { siBuffer, reinterpret_cast<unsigned char *>(der.data()), static_cast<unsigned int>(der.size()) };
        SECItem out { siBuffer, nullptr, 0 };
        *ok = !der.isEmpty() && PK11SDR_Decrypt(&in, &out, nullptr) == SECSuccess;
        QByteArray plain;
        if (*ok)
            plain = QByteArray(reinterpret_cast<const char *>(out.data), int(out.len));
        SECITEM_ZfreeItem(&out, PR_FALSE);
        return QString::fromUtf8(plain);
    };
    QJsonArray out;
    int unreadable = 0;
    for (const QJsonValue &value : logins) {
        const QJsonObject login = value.toObject();
        // HTTP authentication (httpRealm) isn't a page's form: Hermod doesn't fill it.
        if (!login.value(str("httpRealm")).isNull() && !login.value(str("httpRealm")).isUndefined())
            continue;
        bool userOk = false, passwordOk = false;
        const QString username = decrypt(login.value(str("encryptedUsername")).toString(), &userOk);
        const QString password = decrypt(login.value(str("encryptedPassword")).toString(), &passwordOk);
        if (!userOk || !passwordOk) {
            ++unreadable;
            continue;
        }
        out.append(QJsonObject { { str("origin"), login.value(str("hostname")).toString() },
                                 { str("username"), username },
                                 { str("password"), password },
                                 { str("created"), login.value(str("timeCreated")).toDouble() } });
    }
    PK11_FreeSlot(slot);
    NSS_Shutdown();
    QJsonObject result { { str("logins"), out } };
    if (unreadable > 0)
        result.insert(str("note"), str("%1 of Firefox's logins couldn't be decrypted.").arg(unreadable));
    return answer(result);
}

} // namespace FirefoxLogins
