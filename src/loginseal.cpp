#include "loginseal.h"

#include <QCryptographicHash>
#include <QUrl>

#include <openssl/evp.h>
#include <openssl/rand.h>

namespace {

QString str(const char *s) { return QString::fromUtf8(s); }

constexpr int nonceSize = 12;
constexpr int tagSize = 16;

} // namespace

QString Logins::originOf(const QString &url)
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

QByteArray LoginSeal::keyFrom(const QByteArray &secret)
{
    return QCryptographicHash::hash(secret, QCryptographicHash::Sha256);
}

QByteArray LoginSeal::seal(const QByteArray &plain, const QByteArray &key, const QString &site)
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

QByteArray LoginSeal::unseal(const QByteArray &sealed, const QByteArray &key, const QString &site, bool *ok)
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
