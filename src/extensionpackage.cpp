#include "extensionpackage.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QVersionNumber>
#include <QXmlStreamReader>
#include <QtEndian>

#include <archive.h>
#include <archive_entry.h>
#include <openssl/evp.h>
#include <openssl/x509.h>

namespace {

QString str(const char *s) { return QString::fromUtf8(s); }

constexpr qint64 mostUnpacked = 1024LL * 1024 * 1024;
constexpr int mostFiles = 60000;

// The few kinds of fields that are in a .crx file's header (Protocol Buffers).
struct Fields
{
    QByteArray data;
    qsizetype at = 0;
    bool ok = true;

    quint64 number()
    {
        quint64 out = 0;
        for (int shift = 0; shift < 64; shift += 7) {
            if (at >= data.size())
                break;
            const quint8 byte = quint8(data.at(at++));
            out |= quint64(byte & 0x7f) << shift;
            if (!(byte & 0x80))
                return out;
        }
        ok = false;
        return 0;
    }
    // The next field with bytes in it; others are passed over. 0 at the end.
    int next(QByteArray *value)
    {
        while (ok && at < data.size()) {
            const quint64 tag = number();
            switch (tag & 7) {
            case 0: number(); break;
            case 1: at += 8; break;
            case 5: at += 4; break;
            case 2: {
                const quint64 size = number();
                if (!ok || size > quint64(data.size() - at)) {
                    ok = false;
                    return 0;
                }
                *value = data.mid(at, qsizetype(size));
                at += qsizetype(size);
                return int(tag >> 3);
            }
            default: ok = false;
            }
            ok = ok && at <= data.size();
        }
        return 0;
    }
};

// rsa: the signature is in the field for RSA keys, so the key has to be one
// (and an EC key in the other), as Chrome checks.
bool signedBy(const QByteArray &publicKey, bool rsa, const QByteArray &signature, const QList<QByteArrayView> &parts)
{
    const auto *start = reinterpret_cast<const unsigned char *>(publicKey.constData());
    const unsigned char *der = start;
    EVP_PKEY *key = d2i_PUBKEY(nullptr, &der, publicKey.size());
    EVP_MD_CTX *ctx = EVP_MD_CTX_new();
    bool ok = key && ctx && der == start + publicKey.size() && EVP_PKEY_is_a(key, rsa ? "RSA" : "EC")
            && EVP_DigestVerifyInit(ctx, nullptr, EVP_sha256(), nullptr, key) == 1;
    for (const QByteArrayView part : parts)
        ok = ok && EVP_DigestVerifyUpdate(ctx, part.data(), size_t(part.size())) == 1;
    ok = ok && EVP_DigestVerifyFinal(ctx, reinterpret_cast<const unsigned char *>(signature.constData()), size_t(signature.size())) == 1;
    EVP_MD_CTX_free(ctx);
    EVP_PKEY_free(key);
    return ok;
}

QString lettersOf(const QByteArray &sixteen)
{
    QString out;
    for (const char c : sixteen) {
        out += QChar(u'a' + (quint8(c) >> 4));
        out += QChar(u'a' + (quint8(c) & 15));
    }
    return out;
}

} // namespace

// ---- the file

QString ExtensionPackage::storeIdOf(const QByteArray &publicKey)
{
    return lettersOf(QCryptographicHash::hash(publicKey, QCryptographicHash::Sha256).left(16));
}

QByteArray ExtensionPackage::webStoreKey()
{
    return QByteArray::fromHex("61f7f2a6bfcf74cd0bc1fe2497cc9b04254c658f79f2145392867ea8366367cf");
}

QString ExtensionPackage::verify(const QByteArray &crx, const QString &storeId, qint64 *zipStart, const QByteArray &storeKey)
{
    const QString damaged = str("The download was damaged.");
    // "Cr24", 3, the header's size, the header, the zip.
    if (crx.size() < 12 || !crx.startsWith("Cr24"))
        return damaged;
    if (qFromLittleEndian<quint32>(crx.constData() + 4) != 3)
        return str("This .crx file version isn't supported.");
    const qint64 size = qFromLittleEndian<quint32>(crx.constData() + 8);
    if (size > crx.size() - 12)
        return damaged;
    *zipStart = 12 + size;

    struct Proof { bool rsa; QByteArray key, signature; };
    QList<Proof> proofs;
    QByteArray signedData;
    Fields header { crx.mid(12, size) };
    QByteArray value;
    while (const int field = header.next(&value)) {
        if (field == 10000) {
            signedData = value;
        } else if (field == 2 || field == 3) { // RSA and ECDSA, both with SHA-256
            Proof proof { field == 2, {}, {} };
            Fields inner { value };
            QByteArray part;
            while (const int which = inner.next(&part))
                (which == 1 ? proof.key : proof.signature) = part;
            proofs.append(proof);
        }
    }
    QByteArray id;
    Fields inner { signedData };
    while (const int field = inner.next(&value))
        if (field == 1)
            id = value;
    // A store file has two: the extension's and the store's. Each one means
    // reading the whole file again.
    if (!header.ok || !inner.ok || id.size() != 16 || proofs.size() > 8)
        return damaged;
    if (lettersOf(id) != storeId)
        return str("The store sent another extension than the one asked for.");
    bool maker = false, store = false;
    for (const Proof &p : std::as_const(proofs)) {
        const QByteArray hash = QCryptographicHash::hash(p.key, QCryptographicHash::Sha256);
        maker = maker || lettersOf(hash.left(16)) == storeId;
        store = store || (!storeKey.isEmpty() && hash == storeKey);
    }
    if (!maker)
        return str("The download isn't signed by this extension's maker, so Hermod didn't use it.");
    if (!store)
        return str("The download isn't signed by the Chrome Web Store, so Hermod didn't use it.");
    const quint32 length = qToLittleEndian(quint32(signedData.size()));
    const QList<QByteArrayView> parts { QByteArrayView("CRX3 SignedData\0", 16), QByteArrayView(reinterpret_cast<const char *>(&length), 4),
                                        signedData, QByteArrayView(crx).sliced(*zipStart) };
    for (const Proof &p : std::as_const(proofs))
        if (!signedBy(p.key, p.rsa, p.signature, parts))
            return str("The download was changed on the way, so Hermod didn't use it.");
    return QString();
}

QString ExtensionPackage::unpack(const QByteArray &zip, const QString &folder)
{
    const QString damaged = str("The extension's file is damaged.");
    archive *a = archive_read_new();
    const auto done = [a](const QString &problem) {
        archive_read_free(a);
        return problem;
    };
    archive_read_support_format_zip(a);
    archive_read_set_options(a, "hdrcharset=UTF-8");
    if (archive_read_open_memory(a, zip.constData(), size_t(zip.size())) != ARCHIVE_OK)
        return done(damaged);
    const QDir into(folder);
    if (!QDir().mkpath(folder))
        return done(str("There's no room for the extension's files."));
    qint64 total = 0;
    int files = 0;
    archive_entry *entry = nullptr;
    for (;;) {
        const int r = archive_read_next_header(a, &entry);
        if (r == ARCHIVE_EOF)
            break;
        if (r != ARCHIVE_OK && r != ARCHIVE_WARN)
            return done(damaged);
        const char *utf8 = archive_entry_pathname_utf8(entry);
        const QString name = QString::fromUtf8(utf8 ? utf8 : archive_entry_pathname(entry));
        const auto type = archive_entry_filetype(entry);
        const QString clean = QDir::cleanPath(name);
        if (name.isEmpty() || name.startsWith(QLatin1Char('/')) || name.contains(QLatin1Char('\\')) || name.contains(QChar(0))
            || clean == str("..") || clean.startsWith(str("../")) || (type != AE_IFREG && type != AE_IFDIR) || ++files > mostFiles)
            return done(str("The extension's file has something in it that doesn't belong there."));
        if (type == AE_IFDIR) {
            into.mkpath(clean);
            continue;
        }
        into.mkpath(QFileInfo(clean).path());
        QFile out(into.filePath(clean));
        if (!out.open(QIODevice::WriteOnly | QIODevice::NewOnly))
            return done(str("The extension's files can't be written: %1").arg(out.errorString()));
        const void *block = nullptr;
        size_t size = 0;
        la_int64_t offset = 0;
        for (;;) {
            const int got = archive_read_data_block(a, &block, &size, &offset);
            if (got == ARCHIVE_EOF)
                break;
            if (got != ARCHIVE_OK)
                return done(damaged);
            total += qint64(size);
            if (total > mostUnpacked)
                return done(str("The extension is too large."));
            if (!out.seek(offset) || out.write(static_cast<const char *>(block), qint64(size)) != qint64(size))
                return done(str("There's no room for the extension's files."));
        }
        if (!out.flush())
            return done(str("There's no room for the extension's files."));
    }
    return done(files > 0 ? QString() : damaged);
}

// ---- versions and rights

QJsonObject ExtensionPackage::manifestIn(const QString &folder)
{
    QFile f(folder + str("/manifest.json"));
    if (folder.isEmpty() || !f.open(QIODevice::ReadOnly))
        return {};
    QByteArray text = f.readAll();
    if (text.startsWith("\xef\xbb\xbf"))
        text.remove(0, 3);
    return QJsonDocument::fromJson(text).object();
}

bool ExtensionPackage::isNewer(const QString &version, const QString &than)
{
    return QVersionNumber::fromString(version).normalized() > QVersionNumber::fromString(than).normalized();
}

namespace {

// "*://*.example.com/*" as far as it says which sites: scheme and host.
struct Sites
{
    QString scheme; // "*" is http and https
    QString host;   // "*" is every one, "*.example.com" has example.com too
};

bool isPattern(const QString &s) { return s == QLatin1String("<all_urls>") || s.contains(QLatin1String("://")); }

Sites sitesOf(const QString &pattern)
{
    if (pattern == QLatin1String("<all_urls>"))
        return { str("<all>"), str("*") };
    const qsizetype at = pattern.indexOf(QLatin1String("://"));
    return { pattern.left(at).toLower(), pattern.mid(at + 3).section(QLatin1Char('/'), 0, 0).toLower() };
}

bool covers(const Sites &wide, const Sites &narrow)
{
    const bool web = narrow.scheme == QLatin1String("*") || narrow.scheme == QLatin1String("http") || narrow.scheme == QLatin1String("https");
    if (wide.scheme != QLatin1String("<all>") && wide.scheme != narrow.scheme && !(wide.scheme == QLatin1String("*") && web))
        return false;
    if (wide.host == QLatin1String("*") || wide.host == narrow.host)
        return true;
    return wide.host.startsWith(QLatin1String("*.")) && (narrow.host == wide.host.mid(2) || narrow.host.endsWith(wide.host.mid(1)));
}

struct Rights
{
    QStringList uses;
    QStringList sites;
};

Rights rightsOf(const QJsonObject &manifest)
{
    Rights out;
    const auto add = [&out](const QJsonValue &list) {
        for (const QJsonValue &v : list.toArray()) {
            const QString one = v.toString();
            if (!one.isEmpty())
                (isPattern(one) ? out.sites : out.uses).append(one);
        }
    };
    add(manifest.value(str("permissions")));
    add(manifest.value(str("host_permissions")));
    for (const QJsonValue &script : manifest.value(str("content_scripts")).toArray())
        add(script.toObject().value(str("matches")));
    return out;
}

} // namespace

QStringList ExtensionPackage::newRights(const QJsonObject &before, const QJsonObject &after)
{
    // Those that only work on the sites it has anyway (they're compared
    // below), or say nothing about the user.
    static const QStringList harmless {
        str("activeTab"), str("alarms"), str("contextMenus"), str("cookies"), str("declarativeContent"),
        str("declarativeNetRequestWithHostAccess"), str("dom"), str("favicon"), str("fontSettings"), str("gcm"),
        str("identity"), str("idle"), str("menus"), str("offscreen"), str("power"), str("printerProvider"),
        str("scripting"), str("search"), str("sidePanel"), str("storage"), str("system.cpu"), str("system.memory"),
        str("tts"), str("unlimitedStorage"), str("webRequest"), str("webRequestAuthProvider")
    };
    static const QList<std::pair<QString, QString>> words {
        { str("tabs"), str("See the addresses of the pages you have open") },
        { str("webNavigation"), str("See the addresses of the pages you open") },
        { str("history"), str("Read and change your history") },
        { str("topSites"), str("See the sites you open most") },
        { str("bookmarks"), str("Read and change your bookmarks") },
        { str("downloads"), str("Manage your downloads") },
        { str("clipboardRead"), str("Read what you copy") },
        { str("clipboardWrite"), str("Change what you copied") },
        { str("notifications"), str("Show notifications") },
        { str("geolocation"), str("See where you are") },
        { str("management"), str("Manage your other extensions") },
        { str("nativeMessaging"), str("Talk to other programs on this computer") },
        { str("proxy"), str("Choose which way your traffic goes") },
        { str("privacy"), str("Change your privacy settings") },
        { str("debugger"), str("Read and change everything on every page") },
        { str("declarativeNetRequest"), str("Block parts of any page") },
        { str("tabCapture"), str("Record what's in your tabs") },
        { str("desktopCapture"), str("Record your screen") },
        { str("pageCapture"), str("Save the pages you open") },
        { str("browsingData"), str("Delete your browsing data") },
        { str("contentSettings"), str("Change what sites may do") },
        { str("sessions"), str("See the tabs you closed") },
    };
    const Rights old = rightsOf(before), now = rightsOf(after);
    QStringList out;
    for (const QString &use : now.uses) {
        if (old.uses.contains(use) || harmless.contains(use))
            continue;
        const auto known = std::find_if(words.begin(), words.end(), [&use](const auto &w) { return w.first == use; });
        const QString said = known != words.end() ? known->second : str("Use “%1”").arg(use);
        if (!out.contains(said))
            out.append(said);
    }
    QStringList hosts;
    for (const QString &pattern : now.sites) {
        const Sites wanted = sitesOf(pattern);
        const bool had = std::any_of(old.sites.begin(), old.sites.end(), [&wanted](const QString &p) { return covers(sitesOf(p), wanted); });
        const QString name = wanted.host.startsWith(QLatin1String("*.")) ? wanted.host.mid(2) : wanted.host;
        if (!had && !hosts.contains(name))
            hosts.append(name);
    }
    if (hosts.contains(str("*"))) {
        out.prepend(str("Read and change everything on every site"));
    } else if (!hosts.isEmpty()) {
        const qsizetype more = hosts.size() - 3;
        out.prepend(str("Read and change what's on ")
                    + (more > 0 ? QStringList(hosts.mid(0, 3)).join(str(", ")) + (more == 1 ? str(" and one more site") : str(" and %1 more sites").arg(more))
                                : hosts.size() > 1 ? QStringList(hosts.mid(0, hosts.size() - 1)).join(str(", ")) + str(" and ") + hosts.last() : hosts.first()));
    }
    return out;
}

// ---- the update server

QList<ExtensionPackage::Offer> ExtensionPackage::offersIn(const QByteArray &answer, bool *ok)
{
    // <gupdate><app appid="…"><updatecheck status="ok" version="…" codebase="…" hash_sha256="…"/></app>…
    QList<Offer> out;
    QXmlStreamReader xml(answer);
    *ok = false;
    QString app;
    while (!xml.atEnd()) {
        if (xml.readNext() != QXmlStreamReader::StartElement)
            continue;
        if (xml.name() == QLatin1String("gupdate")) {
            *ok = true;
        } else if (xml.name() == QLatin1String("app")) {
            app = xml.attributes().value(QLatin1String("appid")).toString();
        } else if (xml.name() == QLatin1String("updatecheck") && xml.attributes().value(QLatin1String("status")) == QLatin1String("ok")) {
            const Offer offer { app, xml.attributes().value(QLatin1String("version")).toString(), QUrl(xml.attributes().value(QLatin1String("codebase")).toString()),
                                xml.attributes().value(QLatin1String("hash_sha256")).toLatin1().toLower() };
            if (!offer.version.isEmpty() && offer.from.isValid())
                out.append(offer);
        }
    }
    *ok = *ok && !xml.hasError();
    return *ok ? out : QList<Offer>();
}
