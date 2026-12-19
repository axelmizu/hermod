// Chrome and the browsers built on Chromium keep some files encrypted on
// Linux ("Safe Storage"): the bookmarks since Chrome's bookmark encryption
// (EncryptedBookmarks2, EncryptedAccountBookmarks2), and saved passwords.
// An encrypted blob starts with "v10" (a key every Chromium knows) or "v11"
// (a secret the browser keeps in the desktop's keyring, the Secret Service),
// then AES-128-CBC.
#pragma once

#include <functional>

#include <QByteArray>
#include <QDBusVariant>
#include <QList>
#include <QObject>
#include <QString>
#include <QVariant>

namespace SafeStorage {

// The plain text of blob: the first one that decrypts with one of secrets
// (or the "v10" key) and that accept takes. A wrong key decrypts to garbage
// that sometimes looks well padded, so accept should check the content.
// Null if none does.
QByteArray decrypt(const QByteArray &blob, const QList<QByteArray> &secrets,
                   const std::function<bool(const QByteArray &)> &accept = {});
// blob as Chromium writes it: "v11" with secret, or "v10" if it's empty (for tests).
QByteArray encrypt(const QByteArray &plain, const QByteArray &secret);

// The browser's Safe Storage secrets from the Secret Service. If the
// keyring is locked, the desktop asks to unlock it. browser is the name
// Import::findSources gives ("Google Chrome", "Brave", ...). Empty, with
// *error set, if there are none.
QList<QByteArray> secrets(const QString &browser, QString *error);

// Hermod's own secret in the Secret Service ("Hermod Safe Storage"), the key
// of its saved passwords: made (32 random bytes) if there is none and create
// is set. Empty, with *error set, if there's no keyring or it stays locked.
QByteArray hermodSecret(bool create, QString *error);

} // namespace SafeStorage

// Waits for a Secret Service prompt to finish (used by SafeStorage::secrets).
class SecretPromptWaiter : public QObject
{
    Q_OBJECT
public:
    bool done = false;
    bool dismissed = true;
    QVariant result;
public slots:
    void completed(bool dismissed, const QDBusVariant &result);
signals:
    void finished();
};
