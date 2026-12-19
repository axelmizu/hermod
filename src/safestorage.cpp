#include "safestorage.h"

#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusInterface>
#include <QDBusMessage>
#include <QDBusMetaType>
#include <QDBusObjectPath>
#include <QEventLoop>
#include <QMap>
#include <QTimer>

#include <openssl/evp.h>
#include <openssl/rand.h>

namespace {

QString str(const char *s)
{
    return QString::fromLatin1(s);
}

// Chromium's Linux key: PBKDF2-SHA1 of the secret, salt "saltysalt", one
// round, 16 bytes; the IV is 16 spaces.
QByteArray deriveKey(const QByteArray &secret)
{
    static const unsigned char salt[] = { 's', 'a', 'l', 't', 'y', 's', 'a', 'l', 't' };
    QByteArray key(16, '\0');
    if (PKCS5_PBKDF2_HMAC(secret.constData(), int(secret.size()), salt, int(sizeof salt), 1, EVP_sha1(), 16,
                          reinterpret_cast<unsigned char *>(key.data())) != 1)
        return {};
    return key;
}

QByteArray aes128cbc(const QByteArray &in, const QByteArray &key, bool encrypting, bool *ok)
{
    *ok = false;
    if (key.size() != 16)
        return {};
    unsigned char iv[16];
    std::fill(std::begin(iv), std::end(iv), ' ');
    EVP_CIPHER_CTX *ctx = EVP_CIPHER_CTX_new();
    if (!ctx)
        return {};
    QByteArray out(in.size() + 16, '\0');
    int written = 0, last = 0;
    auto *o = reinterpret_cast<unsigned char *>(out.data());
    *ok = EVP_CipherInit_ex(ctx, EVP_aes_128_cbc(), nullptr, reinterpret_cast<const unsigned char *>(key.constData()), iv,
                            encrypting ? 1 : 0) == 1
            && EVP_CipherUpdate(ctx, o, &written, reinterpret_cast<const unsigned char *>(in.constData()), int(in.size())) == 1
            && EVP_CipherFinal_ex(ctx, o + written, &last) == 1;
    EVP_CIPHER_CTX_free(ctx);
    if (!*ok)
        return {};
    out.resize(written + last);
    return out;
}

// org.freedesktop.Secret.Item.GetSecret's answer: (oayays).
struct Secret
{
    QDBusObjectPath session;
    QByteArray parameters;
    QByteArray value;
    QString contentType;
};

} // namespace

Q_DECLARE_METATYPE(Secret)

static QDBusArgument &operator<<(QDBusArgument &a, const Secret &s)
{
    a.beginStructure();
    a << s.session << s.parameters << s.value << s.contentType;
    a.endStructure();
    return a;
}

static const QDBusArgument &operator>>(const QDBusArgument &a, Secret &s)
{
    a.beginStructure();
    a >> s.session >> s.parameters >> s.value >> s.contentType;
    a.endStructure();
    return a;
}

void SecretPromptWaiter::completed(bool wasDismissed, const QDBusVariant &result)
{
    done = true;
    dismissed = wasDismissed;
    this->result = result.variant();
    emit finished();
}

// Shows a Secret Service prompt (the desktop asks for the keyring's password,
// or whether to make a keyring) and waits, at most 2 minutes. True if it was
// answered; *result is what it gives back (an unlocked or created item).
static bool runPrompt(const QString &prompt, QVariant *result = nullptr)
{
    static const QString service = QStringLiteral("org.freedesktop.secrets");
    if (prompt.isEmpty() || prompt == QLatin1String("/"))
        return true;
    QDBusConnection bus = QDBusConnection::sessionBus();
    SecretPromptWaiter waiter;
    QEventLoop loop;
    QObject::connect(&waiter, &SecretPromptWaiter::finished, &loop, &QEventLoop::quit);
    bus.connect(service, prompt, QStringLiteral("org.freedesktop.Secret.Prompt"), QStringLiteral("Completed"), &waiter,
                SLOT(completed(bool, QDBusVariant)));
    QDBusInterface(service, prompt, QStringLiteral("org.freedesktop.Secret.Prompt"), bus).call(QStringLiteral("Prompt"), QString());
    QTimer::singleShot(120000, &loop, &QEventLoop::quit);
    if (!waiter.done)
        loop.exec();
    bus.disconnect(service, prompt, QStringLiteral("org.freedesktop.Secret.Prompt"), QStringLiteral("Completed"), &waiter,
                   SLOT(completed(bool, QDBusVariant)));
    if (result)
        *result = waiter.result;
    return waiter.done && !waiter.dismissed;
}

namespace SafeStorage {

QByteArray decrypt(const QByteArray &blob, const QList<QByteArray> &secrets,
                   const std::function<bool(const QByteArray &)> &accept)
{
    const QByteArray prefix = blob.left(3);
    QList<QByteArray> candidates;
    if (prefix == "v10")
        candidates = { QByteArrayLiteral("peanuts") };
    else if (prefix == "v11")
        candidates = secrets + QList<QByteArray> { QByteArray() }; // older Chromes sometimes used an empty secret
    else
        return {};
    const QByteArray body = blob.mid(3);
    if (body.isEmpty() || body.size() % 16 != 0)
        return {};
    for (const QByteArray &secret : std::as_const(candidates)) {
        bool ok = false;
        const QByteArray plain = aes128cbc(body, deriveKey(secret), false, &ok);
        if (ok && (!accept || accept(plain)))
            return plain;
    }
    return {};
}

QByteArray encrypt(const QByteArray &plain, const QByteArray &secret)
{
    bool ok = false;
    const QByteArray body = aes128cbc(plain, deriveKey(secret.isEmpty() ? QByteArrayLiteral("peanuts") : secret), true, &ok);
    return ok ? (secret.isEmpty() ? QByteArrayLiteral("v10") : QByteArrayLiteral("v11")) + body : QByteArray();
}

QList<QByteArray> secrets(const QString &browser, QString *error)
{
    static const QString service = str("org.freedesktop.secrets");
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.isConnected()) {
        *error = str("no desktop session bus");
        return {};
    }
    qDBusRegisterMetaType<QMap<QString, QString>>();
    qDBusRegisterMetaType<Secret>();
    QDBusInterface secretService(service, str("/org/freedesktop/secrets"), str("org.freedesktop.Secret.Service"), bus);
    secretService.setTimeout(10000);

    QList<QDBusObjectPath> unlocked, locked;
    const auto search = [&](const QMap<QString, QString> &attributes) {
        const QDBusMessage reply = secretService.call(str("SearchItems"), QVariant::fromValue(attributes));
        if (reply.type() != QDBusMessage::ReplyMessage || reply.arguments().size() < 2) {
            *error = reply.errorMessage().isEmpty() ? str("no Secret Service") : reply.errorMessage();
            return false;
        }
        unlocked += qdbus_cast<QList<QDBusObjectPath>>(reply.arguments().at(0));
        locked += qdbus_cast<QList<QDBusObjectPath>>(reply.arguments().at(1));
        return true;
    };
    // The browser's own entry ("Chrome Safe Storage", ...); for a browser
    // whose name there isn't known, every Chromium's.
    QStringList apps;
    if (browser.startsWith(str("Google Chrome")))
        apps = { str("chrome") };
    else if (browser == str("Chromium"))
        apps = { str("chromium") };
    else if (browser == str("Brave"))
        apps = { str("brave") };
    for (const QString &app : std::as_const(apps))
        if (!search({ { str("application"), app } }))
            return {};
    if (unlocked.isEmpty() && locked.isEmpty()
        && !search({ { str("xdg:schema"), str("chrome_libsecret_os_crypt_password_v2") } }))
        return {};
    if (unlocked.isEmpty() && locked.isEmpty()) {
        *error = str("no Safe Storage entry in the keyring");
        return {};
    }

    if (!locked.isEmpty()) {
        const QDBusMessage reply = secretService.call(str("Unlock"), QVariant::fromValue(locked));
        if (reply.type() == QDBusMessage::ReplyMessage && reply.arguments().size() >= 2) {
            unlocked += qdbus_cast<QList<QDBusObjectPath>>(reply.arguments().at(0));
            const QString prompt = qdbus_cast<QDBusObjectPath>(reply.arguments().at(1)).path();
            // The desktop asks for the keyring's password.
            if (prompt != str("/") && !prompt.isEmpty() && runPrompt(prompt))
                unlocked += locked;
        }
        if (unlocked.isEmpty()) {
            *error = str("the keyring stayed locked");
            return {};
        }
    }

    const QDBusMessage opened = secretService.call(str("OpenSession"), str("plain"), QVariant::fromValue(QDBusVariant(QString())));
    if (opened.type() != QDBusMessage::ReplyMessage || opened.arguments().size() < 2) {
        *error = opened.errorMessage().isEmpty() ? str("no Secret Service session") : opened.errorMessage();
        return {};
    }
    const QDBusObjectPath session = qdbus_cast<QDBusObjectPath>(opened.arguments().at(1));
    QList<QByteArray> out;
    for (const QDBusObjectPath &item : std::as_const(unlocked)) {
        QDBusInterface itemInterface(service, item.path(), str("org.freedesktop.Secret.Item"), bus);
        const QDBusMessage reply = itemInterface.call(str("GetSecret"), QVariant::fromValue(session));
        if (reply.type() == QDBusMessage::ReplyMessage && !reply.arguments().isEmpty()) {
            const Secret secret = qdbus_cast<Secret>(reply.arguments().at(0));
            if (!secret.value.isEmpty() && !out.contains(secret.value))
                out.append(secret.value);
        }
    }
    QDBusInterface(service, session.path(), str("org.freedesktop.Secret.Session"), bus).call(str("Close"));
    if (out.isEmpty())
        *error = str("the keyring gave no secret");
    return out;
}

QByteArray hermodSecret(bool create, QString *error)
{
    static const QString service = str("org.freedesktop.secrets");
    static const QMap<QString, QString> attributes { { str("application"), str("hermod") },
                                                     { str("xdg:schema"), str("org.valkyrieos.Hermod.SafeStorage") } };
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.isConnected()) {
        *error = str("There's no desktop session.");
        return {};
    }
    qDBusRegisterMetaType<QMap<QString, QString>>();
    qDBusRegisterMetaType<Secret>();
    QDBusInterface secretService(service, str("/org/freedesktop/secrets"), str("org.freedesktop.Secret.Service"), bus);
    secretService.setTimeout(10000);
    const auto failed = [error](const QDBusMessage &reply, const char *otherwise) {
        *error = reply.type() == QDBusMessage::ErrorMessage && reply.errorName() == str("org.freedesktop.DBus.Error.ServiceUnknown")
                ? str("There's no keyring (Secret Service) on this desktop.")
                : str(otherwise);
    };

    const QDBusMessage opened = secretService.call(str("OpenSession"), str("plain"), QVariant::fromValue(QDBusVariant(QString())));
    if (opened.type() != QDBusMessage::ReplyMessage || opened.arguments().size() < 2) {
        failed(opened, "The keyring can't be opened.");
        return {};
    }
    const QDBusObjectPath session = qdbus_cast<QDBusObjectPath>(opened.arguments().at(1));
    const auto closeSession = [&] {
        QDBusInterface(service, session.path(), str("org.freedesktop.Secret.Session"), bus).call(str("Close"));
    };
    const auto read = [&](const QDBusObjectPath &item) {
        QDBusInterface itemInterface(service, item.path(), str("org.freedesktop.Secret.Item"), bus);
        const QDBusMessage reply = itemInterface.call(str("GetSecret"), QVariant::fromValue(session));
        return reply.type() == QDBusMessage::ReplyMessage && !reply.arguments().isEmpty()
                ? qdbus_cast<Secret>(reply.arguments().at(0)).value
                : QByteArray();
    };

    // Hermod's entry, unlocking it if need be: 1 found (in *value), 0 none, -1 failed.
    const auto find = [&](QByteArray *value) {
        const QDBusMessage found = secretService.call(str("SearchItems"), QVariant::fromValue(attributes));
        if (found.type() != QDBusMessage::ReplyMessage || found.arguments().size() < 2) {
            failed(found, "The keyring can't be searched.");
            return -1;
        }
        QList<QDBusObjectPath> unlocked = qdbus_cast<QList<QDBusObjectPath>>(found.arguments().at(0));
        const QList<QDBusObjectPath> locked = qdbus_cast<QList<QDBusObjectPath>>(found.arguments().at(1));
        if (unlocked.isEmpty() && locked.isEmpty())
            return 0;
        if (unlocked.isEmpty()) {
            const QDBusMessage reply = secretService.call(str("Unlock"), QVariant::fromValue(locked));
            if (reply.type() == QDBusMessage::ReplyMessage && reply.arguments().size() >= 2) {
                unlocked = qdbus_cast<QList<QDBusObjectPath>>(reply.arguments().at(0));
                if (unlocked.isEmpty() && runPrompt(qdbus_cast<QDBusObjectPath>(reply.arguments().at(1)).path()))
                    unlocked = locked;
            }
        }
        for (const QDBusObjectPath &item : std::as_const(unlocked)) {
            *value = read(item);
            if (!value->isEmpty())
                return 1;
        }
        *error = str(unlocked.isEmpty() ? "The keyring stayed locked." : "The keyring didn't give Hermod's key.");
        return -1;
    };

    QByteArray kept;
    int state = find(&kept);
    QString collection;
    if (state == 0) {
        // KWallet can't search a closed wallet: "none" may only mean closed.
        // The default keyring is opened and searched again; a second key
        // would make the passwords saved with the first one unreadable.
        collection = qdbus_cast<QDBusObjectPath>(secretService.call(str("ReadAlias"), str("default")).arguments().value(0)).path();
        if (collection.isEmpty() || collection == str("/"))
            collection = str("/org/freedesktop/secrets/aliases/default");
        const QDBusMessage reply = secretService.call(str("Unlock"), QVariant::fromValue(QList<QDBusObjectPath> { QDBusObjectPath(collection) }));
        if (reply.type() == QDBusMessage::ReplyMessage && reply.arguments().size() >= 2
            && qdbus_cast<QList<QDBusObjectPath>>(reply.arguments().at(0)).isEmpty()
            && !runPrompt(qdbus_cast<QDBusObjectPath>(reply.arguments().at(1)).path())) {
            *error = str("The keyring stayed locked.");
            state = -1;
        } else {
            state = find(&kept);
        }
    }
    if (state != 0 || !create) {
        if (state == 0)
            *error = str("Hermod's key isn't in the keyring.");
        closeSession();
        return state == 1 ? kept : QByteArray();
    }

    // None: a new one.
    QByteArray random(32, '\0');
    if (RAND_bytes(reinterpret_cast<unsigned char *>(random.data()), int(random.size())) != 1) {
        *error = str("No random numbers for a key.");
        closeSession();
        return {};
    }
    const QByteArray value = random.toBase64();
    QVariantMap properties { { str("org.freedesktop.Secret.Item.Label"), str("Hermod Safe Storage") },
                             { str("org.freedesktop.Secret.Item.Attributes"), QVariant::fromValue(attributes) } };
    Secret secret { session, QByteArray(), value, str("text/plain") };
    QDBusInterface collectionInterface(service, collection, str("org.freedesktop.Secret.Collection"), bus);
    collectionInterface.setTimeout(10000);
    const QDBusMessage made = collectionInterface.call(str("CreateItem"), properties, QVariant::fromValue(secret), false);
    bool ok = made.type() == QDBusMessage::ReplyMessage && made.arguments().size() >= 2;
    if (ok) {
        const QString item = qdbus_cast<QDBusObjectPath>(made.arguments().at(0)).path();
        if (item.isEmpty() || item == str("/"))
            ok = runPrompt(qdbus_cast<QDBusObjectPath>(made.arguments().at(1)).path());
    }
    closeSession();
    if (!ok) {
        failed(made, "The keyring didn't keep Hermod's key.");
        return {};
    }
    return value;
}

} // namespace SafeStorage
