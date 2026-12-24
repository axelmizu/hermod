// Extensions from the Chrome Web Store: files signed with made-up keys,
// rights, and updates from a small made-up store.
//   extensions-test make <folder> <key.pem> <file.crx>: signs a folder (and
//   makes the key if there's none), and signs it as a made-up store with
//   store.pem next to key.pem; prints its store id and the store's key for
//   HERMOD_EXTENSION_STORE_KEY. For trying Hermod.
//   extensions-test check <file.crx> <store id>: whether a real file from the
//   Chrome Web Store passes.
#include "../src/extensionupdates.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QDirIterator>
#include <QElapsedTimer>
#include <QFile>
#include <QJsonDocument>
#include <QSignalSpy>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QtEndian>
#include <cstdio>

#include <archive.h>
#include <archive_entry.h>
#include <openssl/evp.h>
#include <openssl/pem.h>
#include <openssl/rsa.h>
#include <openssl/x509.h>

static int failures = 0;
#define CHECK(x) do { if (!(x)) { std::printf("FAILED line %d: %s\n", __LINE__, #x); ++failures; } } while (0)
#define SAME(a, b) do { const QString x_ = a, y_ = b; if (x_ != y_) { std::printf("FAILED line %d:\n  got  %s\n  want %s\n", __LINE__, qPrintable(x_), qPrintable(y_)); ++failures; } } while (0)
static QString s(const char *t) { return QString::fromUtf8(t); }
using namespace ExtensionPackage;

static QByteArray publicOf(EVP_PKEY *key)
{
    unsigned char *der = nullptr;
    const int size = i2d_PUBKEY(key, &der);
    const QByteArray out(reinterpret_cast<char *>(der), size);
    OPENSSL_free(der);
    return out;
}

static QByteArray field(int number, const QByteArray &value)
{
    const auto varint = [](quint64 n) {
        QByteArray out;
        do {
            out += char((n & 0x7f) | (n > 0x7f ? 0x80 : 0));
            n >>= 7;
        } while (n);
        return out;
    };
    return varint(quint64(number) << 3 | 2) + varint(quint64(value.size())) + value;
}

static QByteArray sign(EVP_PKEY *key, const QByteArray &data)
{
    EVP_MD_CTX *ctx = EVP_MD_CTX_new();
    size_t size = 0;
    EVP_DigestSignInit(ctx, nullptr, EVP_sha256(), nullptr, key);
    EVP_DigestSign(ctx, nullptr, &size, reinterpret_cast<const unsigned char *>(data.constData()), size_t(data.size()));
    QByteArray out(qsizetype(size), '\0');
    EVP_DigestSign(ctx, reinterpret_cast<unsigned char *>(out.data()), &size, reinterpret_cast<const unsigned char *>(data.constData()), size_t(data.size()));
    out.resize(qsizetype(size));
    EVP_MD_CTX_free(ctx);
    return out;
}

using Files = QList<std::pair<QByteArray, QByteArray>>;

static QByteArray zipOf(const Files &files, int type = AE_IFREG)
{
    QByteArray out(32 * 1024 * 1024, '\0');
    size_t used = 0;
    archive *a = archive_write_new();
    archive_write_set_format_zip(a);
    archive_write_open_memory(a, out.data(), size_t(out.size()), &used);
    for (const auto &[name, content] : files) {
        archive_entry *e = archive_entry_new();
        archive_entry_set_pathname(e, name.constData());
        archive_entry_set_filetype(e, unsigned(type));
        archive_entry_set_perm(e, 0644);
        if (type == AE_IFLNK)
            archive_entry_set_symlink(e, content.constData());
        else
            archive_entry_set_size(e, content.size());
        archive_write_header(a, e);
        if (type == AE_IFREG)
            archive_write_data(a, content.constData(), size_t(content.size()));
        archive_entry_free(e);
    }
    archive_write_close(a);
    archive_write_free(a);
    out.resize(qsizetype(used));
    return out;
}

// The made-up store's key: it signs every file, as the Chrome Web Store does.
static EVP_PKEY *shopKey = nullptr;
static QByteArray shopHash() { return QCryptographicHash::hash(publicOf(shopKey), QCryptographicHash::Sha256); }
static QByteArray idOf(EVP_PKEY *key) { return QCryptographicHash::hash(publicOf(key), QCryptographicHash::Sha256).left(16); }

// What every signature in a file is made over.
static QByteArray signedPart(const QByteArray &data, const QByteArray &zip)
{
    const quint32 size = qToLittleEndian(quint32(data.size()));
    return QByteArray("CRX3 SignedData\0", 16) + QByteArray(reinterpret_cast<const char *>(&size), 4) + data + zip;
}
// kind 2: RSA, 3: ECDSA.
static QByteArray proof(int kind, EVP_PKEY *key, const QByteArray &all) { return field(kind, field(1, publicOf(key)) + field(2, sign(key, all))); }
static QByteArray fileOf(const QByteArray &header, const QByteArray &zip)
{
    const quint32 three = qToLittleEndian(quint32(3)), length = qToLittleEndian(quint32(header.size()));
    return "Cr24" + QByteArray(reinterpret_cast<const char *>(&three), 4) + QByteArray(reinterpret_cast<const char *>(&length), 4) + header + zip;
}

// As the store signs: its own key too (also), before the extension's.
static QByteArray crxOf(EVP_PKEY *key, const QByteArray &zip, EVP_PKEY *also = shopKey, const QByteArray &id = {})
{
    const QByteArray data = field(1, id.isEmpty() ? idOf(key) : id);
    const QByteArray all = signedPart(data, zip);
    return fileOf((also ? proof(2, also, all) : QByteArray()) + proof(2, key, all) + field(10000, data), zip);
}

static EVP_PKEY *keyIn(const QString &keyFile)
{
    EVP_PKEY *key = nullptr;
    if (FILE *f = fopen(qPrintable(keyFile), "r")) {
        key = PEM_read_PrivateKey(f, nullptr, nullptr, nullptr);
        fclose(f);
    } else {
        key = EVP_RSA_gen(2048);
        FILE *out = fopen(qPrintable(keyFile), "w");
        PEM_write_PrivateKey(out, key, nullptr, nullptr, 0, nullptr, nullptr);
        fclose(out);
    }
    return key;
}

static int make(const QString &from, const QString &keyFile, const QString &to)
{
    const QString folder = QDir(from).absolutePath();
    EVP_PKEY *key = keyIn(keyFile);
    shopKey = keyIn(QFileInfo(keyFile).dir().filePath(s("store.pem")));
    Files files;
    QDirIterator it(folder, QDir::Files, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        QFile f(it.next());
        if (f.open(QIODevice::ReadOnly))
            files.append({ QDir(folder).relativeFilePath(f.fileName()).toUtf8(), f.readAll() });
    }
    QFile out(to);
    if (!out.open(QIODevice::WriteOnly) || out.write(crxOf(key, zipOf(files))) < 0)
        return 1;
    std::printf("%s\nHERMOD_EXTENSION_STORE_KEY=%s\n", qPrintable(storeIdOf(publicOf(key))), shopHash().toHex().constData());
    return 0;
}

static void signatures()
{
    EVP_PKEY *key = EVP_RSA_gen(2048), *other = EVP_RSA_gen(2048), *curve = EVP_EC_gen("P-256");
    const QString id = storeIdOf(publicOf(key));
    const QByteArray zip = zipOf({ { "manifest.json", "{}" } });
    const QByteArray shop = shopHash();
    CHECK(QRegularExpression(s("\\A[a-p]{32}\\z")).match(id).hasMatch());
    CHECK(webStoreKey().size() == 32);
    qint64 at = 0;
    const QByteArray good = crxOf(key, zip);
    SAME(verify(good, id, &at, shop), s(""));
    CHECK(good.mid(at) == zip);
    // Another extension, under its own name or this one's.
    CHECK(verify(good, storeIdOf(publicOf(other)), &at, shop).contains(s("another extension")));
    CHECK(verify(crxOf(other, zip), id, &at, shop).contains(s("another extension")));
    CHECK(verify(crxOf(other, zip, shopKey, idOf(key)), id, &at, shop).contains(s("isn't signed by this extension's maker")));
    // The store's signature missing, or someone else's: the Chrome Web
    // Store's is needed when no other store is named.
    CHECK(verify(crxOf(key, zip, nullptr), id, &at, shop).contains(s("isn't signed by the Chrome Web Store")));
    CHECK(verify(crxOf(key, zip, other), id, &at, shop).contains(s("isn't signed by the Chrome Web Store")));
    CHECK(verify(good, id, &at).contains(s("isn't signed by the Chrome Web Store")));
    CHECK(verify(good, id, &at, QByteArray()).contains(s("isn't signed by the Chrome Web Store")));
    {
        // Every signature counts, also one more than needed; keys are of the
        // kind their field says, and nothing more.
        const QByteArray data = field(1, idOf(key));
        const QByteArray all = signedPart(data, zip);
        const auto file = [&](const QByteArray &proofs) { return fileOf(proofs + field(10000, data), zip); };
        SAME(verify(file(proof(2, shopKey, all) + proof(2, key, all) + proof(2, other, all)), id, &at, shop), s(""));
        CHECK(verify(file(proof(2, shopKey, all) + proof(2, key, all) + proof(2, other, all + "x")), id, &at, shop).contains(s("changed on the way")));
        CHECK(verify(file(proof(2, shopKey, all) + proof(3, key, all)), id, &at, shop).contains(s("changed on the way")));
        CHECK(verify(file(proof(2, shopKey, all) + proof(2, key, all) + field(2, field(1, publicOf(other) + "x") + field(2, sign(other, all)))), id, &at, shop)
                      .contains(s("changed on the way")));
        QByteArray many;
        for (int i = 0; i < 8; ++i)
            many += proof(2, other, all);
        CHECK(verify(file(proof(2, shopKey, all) + proof(2, key, all) + many), id, &at, shop).contains(s("damaged")));
    }
    // Changed or cut short anywhere.
    QByteArray changed = good;
    changed[changed.size() - 5] = char(changed.at(changed.size() - 5) ^ 1);
    CHECK(verify(changed, id, &at, shop).contains(s("changed on the way")));
    for (const qsizetype size : { qsizetype(0), qsizetype(3), qsizetype(11), qsizetype(40), at - 1, good.size() - 1 })
        CHECK(!verify(good.left(size), id, &at, shop).isEmpty());
    for (int i = 4; i < 400; i += 3) { // a header that's nonsense
        QByteArray bad = good;
        bad[i] = char(bad.at(i) ^ 0xff);
        CHECK(!verify(bad, id, &at, shop).isEmpty() || i > 12);
    }
    CHECK(!verify("PK" + zip, id, &at, shop).isEmpty());
    // Newer keys are of another kind; they're in a field of their own.
    const QByteArray data = field(1, idOf(curve));
    const QByteArray all = signedPart(data, zip);
    SAME(verify(fileOf(proof(2, shopKey, all) + proof(3, curve, all) + field(10000, data), zip), storeIdOf(publicOf(curve)), &at, shop), s(""));
    CHECK(verify(fileOf(proof(2, shopKey, all) + proof(2, curve, all) + field(10000, data), zip), storeIdOf(publicOf(curve)), &at, shop).contains(s("changed on the way")));
    for (EVP_PKEY *k : { key, other, curve })
        EVP_PKEY_free(k);
}

static QString listed(const QString &folder)
{
    QStringList out;
    QDirIterator it(folder, QDir::Files | QDir::Hidden, QDirIterator::Subdirectories);
    while (it.hasNext())
        out.append(QDir(folder).relativeFilePath(it.next()));
    out.sort();
    return out.join(QLatin1Char(' '));
}

static void unpacking()
{
    QTemporaryDir dir;
    const QString to = dir.path() + s("/x/new");
    SAME(unpack(zipOf({ { "manifest.json", "{\"version\":\"2\"}" }, { "_locales/de/messages.json", "{}" }, { "bilder/größe.png", QByteArray(300000, 'g') }, { "empty", "" } }), to), s(""));
    SAME(listed(to), s("_locales/de/messages.json bilder/größe.png empty manifest.json"));
    CHECK(QFileInfo(to + s("/bilder/größe.png")).size() == 300000);
    SAME(manifestIn(to).value(s("version")).toString(), s("2"));
    CHECK(manifestIn(dir.path()).isEmpty() && manifestIn(QString()).isEmpty());
    // Nothing ends up anywhere else.
    int n = 0;
    for (const char *name : { "../out", "a/../../out", "/tmp/hermod-out", "a\\..\\..\\out", ".." })
        CHECK(!unpack(zipOf({ { name, "x" } }), dir.path() + s("/bad%1").arg(++n)).isEmpty());
    CHECK(!unpack(zipOf({ { "link", "/etc/passwd" } }, AE_IFLNK), dir.path() + s("/link")).isEmpty());
    CHECK(!unpack(zipOf({ { "a", "1" }, { "a", "2" } }), dir.path() + s("/twice")).isEmpty());
    CHECK(!QFileInfo::exists(dir.path() + s("/out")) && !QFileInfo::exists(s("/tmp/hermod-out")) && !QFileInfo(dir.path() + s("/link/link")).isSymLink());
    CHECK(!unpack("nonsense", dir.path() + s("/n")).isEmpty() && !unpack(QByteArray(), dir.path() + s("/e")).isEmpty());
    CHECK(!unpack(zipOf({ { "a", QByteArray(100000, 'a') + "b" } }).left(150), dir.path() + s("/cut")).isEmpty());
}

static void rights()
{
    CHECK(isNewer(s("1.10"), s("1.9")) && !isNewer(s("1.9"), s("1.9.0")) && isNewer(s("2"), s("1.99.99.99")) && !isNewer(s("1.0"), s("1.0.1")) && isNewer(s("4.9.135"), s("4.9.13")));
    const auto asks = [](const char *before, const char *after) {
        return newRights(QJsonDocument::fromJson(before).object(), QJsonDocument::fromJson(after).object()).join(s("; "));
    };
    SAME(asks(R"({"permissions":["storage","tabs"]})", R"({"permissions":["tabs","storage","alarms","scripting"]})"), s(""));
    SAME(asks(R"({"permissions":["storage","tabs"]})", R"({"permissions":["storage"]})"), s(""));
    SAME(asks(R"({"permissions":["storage"]})", R"({"permissions":["storage","history","tabs","somethingNew"]})"),
         s("Read and change your history; See the addresses of the pages you have open; Use “somethingNew”"));
    // Sites, wherever they're asked for.
    SAME(asks(R"({"host_permissions":["<all_urls>"]})", R"({"host_permissions":["*://*/*","https://a.example/*"],"content_scripts":[{"matches":["http://*/*","file:///*"]}]})"), s(""));
    SAME(asks(R"({"host_permissions":["https://a.example/*"]})", R"({"host_permissions":["https://a.example/*"],"content_scripts":[{"matches":["*://*/*"]}]})"),
         s("Read and change everything on every site"));
    SAME(asks(R"({"content_scripts":[{"matches":["*://*.example.com/shop*"]}]})", R"({"host_permissions":["https://www.example.com/*","http://example.com/*"]})"), s(""));
    SAME(asks(R"({"host_permissions":["https://example.com/*"]})", R"({"host_permissions":["https://*.example.com/*","https://b.example/*"]})"),
         s("Read and change what's on example.com and b.example"));
    SAME(asks(R"({"host_permissions":["https://example.com/*"]})", R"({"host_permissions":["http://example.com/*"]})"), s("Read and change what's on example.com"));
    SAME(asks("{}", R"({"host_permissions":["https://a.x/*","https://b.x/*","https://c.x/*","https://d.x/*","https://e.x/*"]})"),
         s("Read and change what's on a.x, b.x, c.x and 2 more sites"));
    SAME(asks(R"({"host_permissions":["https://notexample.com/*"]})", R"({"host_permissions":["https://*.example.com/*"]})"), s("Read and change what's on example.com"));
    // What's only asked for later, by the extension itself, isn't given here.
    SAME(asks("{}", R"({"optional_permissions":["history"],"optional_host_permissions":["*://*/*"]})"), s(""));

    bool ok = false;
    const auto offers = offersIn(R"(<?xml version="1.0"?><gupdate xmlns="http://www.google.com/update2/response" protocol="2.0"><daystart elapsed_days="1"/>
        <app appid="aaaa" status="ok"><updatecheck codebase="https://x.example/a.crx" hash_sha256="AB" status="ok" version="2.0"/></app>
        <app appid="bbbb" status="ok"><updatecheck status="noupdate"/></app><app appid="cccc" status="error-unknownApplication"/></gupdate>)", &ok);
    CHECK(ok && offers.size() == 1 && offers.value(0).storeId == s("aaaa") && offers.value(0).version == s("2.0") && offers.value(0).sha256 == "ab"
          && offers.value(0).from == QUrl(s("https://x.example/a.crx")));
    CHECK(offersIn("<html><body>Sign in to the Wi-Fi</body></html>", &ok).isEmpty() && !ok);
    CHECK(offersIn("", &ok).isEmpty() && !ok);
}

// The store: what it has, and what it was asked.
struct Shop : QTcpServer
{
    QHash<QString, QByteArray> files; // by path
    QByteArray answer;
    QStringList asked;
    Shop()
    {
        listen(QHostAddress::LocalHost);
        connect(this, &QTcpServer::newConnection, this, [this] {
            QTcpSocket *c = nextPendingConnection();
            connect(c, &QTcpSocket::readyRead, c, [this, c] {
                const QString path = QString::fromUtf8(c->readAll().split(' ').value(1));
                asked.append(path);
                const QByteArray body = path.startsWith(s("/update")) ? answer : files.value(path);
                c->write((body.isEmpty() ? QByteArray("HTTP/1.1 404 No\r\n") : QByteArray("HTTP/1.1 200 OK\r\n")) + "Connection: close\r\nContent-Length: "
                         + QByteArray::number(body.size()) + "\r\n\r\n" + body);
                c->disconnectFromHost();
            });
        });
    }
    QString address(const QString &path) const { return s("http://127.0.0.1:%1").arg(serverPort()) + path; }
    void offer(const QString &id, const QString &version, const QByteArray &crx, const QByteArray &hash = {})
    {
        const QString path = QLatin1Char('/') + id + QLatin1Char('-') + version;
        files[path] = crx;
        answer.replace("</gupdate>", "");
        if (answer.isEmpty())
            answer = "<gupdate>";
        answer += s("<app appid=\"%1\"><updatecheck status=\"ok\" version=\"%2\" codebase=\"%3\" hash_sha256=\"%4\"/></app></gupdate>")
                          .arg(id, version, address(path), QString::fromLatin1(hash.isEmpty() ? QCryptographicHash::hash(crx, QCryptographicHash::Sha256).toHex() : hash)).toUtf8();
    }
};

static void updates()
{
    QTemporaryDir dir;
    Shop shop;
    qputenv("HERMOD_EXTENSION_STORE", shop.address(s("/update")).toUtf8());
    qputenv("HERMOD_EXTENSION_STORE_KEY", shopHash().toHex());
    const QString waiting = dir.path() + s("/waiting");
    struct Thing { EVP_PKEY *key; QString id; QString path; QString version = s("1.0"); QString skip = {}; };
    const auto manifest = [](const QString &version, const char *more = "") {
        return Files { { "manifest.json", s("{\"manifest_version\":3,\"name\":\"X\",\"version\":\"%1\"%2}").arg(version, s(more)).toUtf8() }, { ("only-in-" + version.toUtf8()), "x" } };
    };
    const auto thing = [&](const char *name) {
        Thing t { EVP_RSA_gen(2048), {}, dir.path() + QLatin1Char('/') + s(name), s("1.0"), {} };
        t.id = storeIdOf(publicOf(t.key));
        CHECK(unpack(zipOf(manifest(s("1.0"))), t.path).isEmpty());
        return t;
    };
    Thing a = thing("a"), b = thing("b");
    ExtensionUpdates u(waiting);
    const auto tell = [&] {
        QVariantList list;
        for (const Thing &t : { a, b })
            list.append(QVariantMap { { s("storeId"), t.id }, { s("name"), t.path.section(QLatin1Char('/'), -1) }, { s("version"), t.version }, { s("path"), t.path }, { s("skip"), t.skip } });
        u.setInstalled(list);
    };
    const auto check = [&] {
        QSignalSpy spy(&u, &ExtensionUpdates::checked);
        shop.asked.clear();
        u.check();
        return (!spy.isEmpty() || spy.wait(10000)) && spy.first().first().toBool();
    };
    const auto ready = [&] {
        QStringList out;
        for (const QVariant &v : u.ready()) {
            const QVariantMap m = v.toMap();
            out.append(m.value(s("name")).toString() + QLatin1Char(' ') + m.value(s("from")).toString() + s("->") + m.value(s("version")).toString()
                       + (m.value(s("rights")).toStringList().isEmpty() ? QString() : s(" (") + m.value(s("rights")).toStringList().join(s("; ")) + QLatin1Char(')')));
        }
        out.sort();
        return out.join(s(", "));
    };

    // Nothing installed from the store: nobody is asked.
    CHECK(check() && shop.asked.isEmpty());
    tell();
    shop.answer = "<gupdate></gupdate>";
    CHECK(check() && u.ready().isEmpty() && shop.asked.size() == 1);
    CHECK(shop.asked.first().contains(s("&x=id%3D") + a.id + s("%26v%3D1.0%26uc")) && shop.asked.first().contains(s("&x=id%3D") + b.id));

    shop.offer(a.id, s("1.1"), crxOf(a.key, zipOf(manifest(s("1.1")))));
    shop.offer(b.id, s("2.0"), crxOf(b.key, zipOf(manifest(s("2.0"), ",\"permissions\":[\"history\"]"))));
    CHECK(check());
    SAME(ready(), s("a 1.0->1.1, b 1.0->2.0 (Read and change your history)"));
    // It's there already, also after a restart.
    CHECK(check() && shop.asked.size() == 1);
    {
        ExtensionUpdates again(waiting);
        CHECK(again.ready().isEmpty());
        again.setInstalled({ QVariantMap { { s("storeId"), a.id }, { s("name"), s("a") }, { s("version"), s("1.0") }, { s("path"), a.path } },
                             QVariantMap { { s("storeId"), b.id }, { s("name"), s("b") }, { s("version"), s("1.0") }, { s("path"), b.path } } });
        CHECK(again.ready().size() == 2);
    }

    // In place, back, and in place for good.
    CHECK(u.swap(a.id));
    SAME(listed(a.path), s("manifest.json only-in-1.1"));
    CHECK(u.swap(a.id));
    SAME(listed(a.path), s("manifest.json only-in-1.0"));
    CHECK(u.swap(a.id));
    u.drop(a.id);
    a.version = s("1.1");
    tell();
    SAME(ready(), s("b 1.0->2.0 (Read and change your history)"));
    CHECK(!QFileInfo::exists(waiting + QLatin1Char('/') + a.id) && !u.swap(a.id) && !u.swap(s("nobody")));
    // Not wanted: it goes, and isn't fetched again.
    b.skip = s("2.0");
    tell();
    CHECK(u.ready().isEmpty() && QDir(waiting).entryList(QDir::Dirs | QDir::NoDotAndDotDot).isEmpty());
    CHECK(check() && shop.asked.size() == 1);

    // Files that aren't what they should be leave everything as it is, and
    // don't keep the others from being updated.
    const auto bad = [&](const QByteArray &crx, const char *why, const QByteArray &hash = {}) {
        shop.answer.clear();
        shop.offer(a.id, s("1.2"), crx, hash);
        b.skip.clear();
        u.drop(b.id);
        tell();
        shop.offer(b.id, s("2.0"), crxOf(b.key, zipOf(manifest(s("2.0")))));
        CHECK(!check());
        if (!u.problem().contains(s(why)))
            std::printf("  wanted \"%s\", got \"%s\"\n", why, qPrintable(u.problem()));
        CHECK(u.problem().contains(s(why)));
        SAME(ready(), s("b 1.0->2.0"));
        SAME(listed(a.path), s("manifest.json only-in-1.1"));
        CHECK(QDir(waiting).entryList(QDir::Dirs | QDir::NoDotAndDotDot) == QStringList(b.id));
    };
    const QByteArray whole = crxOf(a.key, zipOf(manifest(s("1.2"))));
    bad(whole, "damaged", QByteArray(64, '0'));
    bad(whole.left(whole.size() - 20), "changed on the way");
    bad(crxOf(b.key, zipOf(manifest(s("1.2")))), "another extension");
    bad(crxOf(a.key, zipOf(manifest(s("1.3")))), "another version");
    bad(crxOf(a.key, zipOf({ { "manifest.json", "{\"manifest_version\":2,\"version\":\"1.2\"}" } })), "another system");
    bad(crxOf(a.key, zipOf({ { "../escaped", "x" } })), "doesn't belong");
    bad(crxOf(a.key, "no zip"), "damaged");
    bad(crxOf(a.key, zipOf({ { "inside/manifest.json", "{\"manifest_version\":3,\"version\":\"1.2\"}" } })), "damaged");
    bad(crxOf(a.key, zipOf(manifest(s("1.2"))), nullptr), "isn't signed by the Chrome Web Store");
    {
        // Without the made-up store's key (or with one that isn't one), only
        // the Chrome Web Store's counts.
        for (const QByteArray &key : { QByteArray(), QByteArray("abcd") }) {
            qputenv("HERMOD_EXTENSION_STORE_KEY", key);
            ExtensionUpdates plain(dir.path() + s("/plain"));
            shop.answer.clear();
            shop.offer(a.id, s("1.2"), whole);
            plain.setInstalled({ QVariantMap { { s("storeId"), a.id }, { s("name"), s("a") }, { s("version"), a.version }, { s("path"), a.path } } });
            QSignalSpy spy(&plain, &ExtensionUpdates::checked);
            plain.check();
            CHECK((!spy.isEmpty() || spy.wait(10000)) && !spy.first().first().toBool() && plain.problem().contains(s("isn't signed by the Chrome Web Store")));
            CHECK(plain.ready().isEmpty());
        }
        qputenv("HERMOD_EXTENSION_STORE_KEY", shopHash().toHex());
    }
    // Gone from the store's shelves, and addresses that could be anybody's.
    shop.answer.clear();
    shop.offer(a.id, s("1.2"), whole);
    shop.files.clear();
    CHECK(!check() && u.problem().contains(s("download failed")));
    shop.answer.replace("http://127.0.0.1", "http://localhost");
    CHECK(!check() && u.problem().contains(s("isn't secure")));
    shop.answer = "<html>Sign in</html>";
    CHECK(!check() && u.problem().contains(s("can't be read")));
    shop.close();
    CHECK(!check() && u.problem().contains(s("can't be reached")));
    // Removed meanwhile: what waited for it goes too.
    u.setInstalled({});
    CHECK(QDir(waiting).entryList(QDir::Dirs | QDir::NoDotAndDotDot).isEmpty());
    EVP_PKEY_free(a.key);
    EVP_PKEY_free(b.key);
}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    if (argc == 5 && qstrcmp(argv[1], "make") == 0)
        return make(QFile::decodeName(argv[2]), QFile::decodeName(argv[3]), QFile::decodeName(argv[4]));
    // extensions-test check <file.crx> <store id>
    if (argc == 4 && qstrcmp(argv[1], "check") == 0) {
        QFile f(QFile::decodeName(argv[2]));
        qint64 at = 0;
        const QString problem = f.open(QIODevice::ReadOnly) ? verify(f.readAll(), s(argv[3]), &at) : f.errorString();
        std::printf("%s\n", problem.isEmpty() ? "good" : qPrintable(problem));
        return problem.isEmpty() ? 0 : 1;
    }
    shopKey = EVP_RSA_gen(2048);
    signatures();
    unpacking();
    rights();
    updates();
    std::printf(failures ? "%d failed\n" : "all passed\n", failures);
    return failures ? 1 : 0;
}
