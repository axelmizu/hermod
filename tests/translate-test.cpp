// Offline translation without the engine: telling languages apart, the
// store's list, and fetching models from a made-up store on this computer.
#include "../src/langguess.h"
#include "../src/translator.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QTimer>

#include <cstdio>
#include <zstd.h>

static int failures = 0;

static void check(bool ok, const char *what)
{
    std::printf("%s %s\n", ok ? "ok  " : "FAIL", what);
    failures += !ok;
}

static QString str(const char *s) { return QString::fromUtf8(s); }
static QByteArray sha(const QByteArray &data) { return QCryptographicHash::hash(data, QCryptographicHash::Sha256).toHex(); }
static QByteArray pack(const QByteArray &data)
{
    QByteArray out(qsizetype(ZSTD_compressBound(size_t(data.size()))), Qt::Uninitialized);
    out.resize(qsizetype(ZSTD_compress(out.data(), size_t(out.size()), data.constData(), size_t(data.size()), 3)));
    return out;
}
static void write(const QString &path, const QByteArray &data)
{
    QDir().mkpath(QFileInfo(path).path());
    QFile f(path);
    if (f.open(QIODevice::WriteOnly))
        f.write(data);
}

// A store: its files by path, and what it was asked for.
struct Store {
    QTcpServer server;
    QHash<QString, QByteArray> files;
    QStringList asked;
    QByteArray headers;
    bool silent = false;   // takes the question and never answers

    Store()
    {
        server.listen(QHostAddress::LocalHost);
        QObject::connect(&server, &QTcpServer::newConnection, &server, [this] {
            while (QTcpSocket *s = server.nextPendingConnection()) {
                QObject::connect(s, &QTcpSocket::disconnected, s, &QObject::deleteLater);
                QObject::connect(s, &QTcpSocket::readyRead, s, [this, s] {
                    const QByteArray all = s->property("got").toByteArray() + s->readAll();
                    s->setProperty("got", all);
                    if (!all.contains("\r\n\r\n"))
                        return;
                    s->setProperty("got", QByteArray());
                    const QString path = QString::fromUtf8(all.split(' ').value(1));
                    asked += path;
                    headers += all;
                    if (silent)
                        return;
                    const QByteArray body = files.value(path);
                    s->write((files.contains(path) ? "HTTP/1.1 200 OK" : "HTTP/1.1 404 Not Found") + QByteArray("\r\nConnection: close\r\nContent-Length: ")
                             + QByteArray::number(body.size()) + "\r\n\r\n" + body);
                    s->disconnectFromHost();
                });
            }
        });
    }
    QString url() const { return str("http://127.0.0.1:%1").arg(server.serverPort()); }

    QJsonArray list;
    // A file of a model, with its line in the list.
    QJsonObject add(const char *from, const char *to, const char *type, const QByteArray &data, const char *version = "3.0")
    {
        const QByteArray packed = pack(data);
        const QString location = str("main-workspace/translations-models-v2/%1-%2-%3-%4.zst").arg(str(from), str(to), str(type), QString::number(list.size()));
        files.insert(str("/files/") + location, packed);
        const QJsonObject line { { str("sourceLanguage"), str(from) }, { str("targetLanguage"), str(to) }, { str("version"), str(version) },
                                 { str("fileType"), str(type) }, { str("filter_expression"), QString() },
                                 { str("decompressedHash"), QString::fromLatin1(sha(data)) }, { str("decompressedSize"), data.size() },
                                 { str("attachment"), QJsonObject { { str("location"), location }, { str("hash"), QString::fromLatin1(sha(packed)) },
                                                                    { str("size"), packed.size() } } } };
        list += line;
        return line;
    }
    QByteArray json() const { return QJsonDocument(QJsonObject { { str("data"), list } }).toJson(); }
    void publish() { files.insert(str("/records"), json()); }
};

// Waits for prepared() or failed(): "ok", or the message ("-" if it's empty).
static QString prepare(Translator &t, const char *from, const char *to, int cancelAfter = -1)
{
    QString result = str("nothing happened");
    QEventLoop loop;
    const auto a = QObject::connect(&t, &Translator::prepared, &loop, [&] { result = str("ok"); loop.quit(); });
    const auto b = QObject::connect(&t, &Translator::failed, &loop, [&](const QString &, const QString &, const QString &message) {
        result = message.isEmpty() ? str("-") : message;
        loop.quit();
    });
    QTimer::singleShot(15000, &loop, &QEventLoop::quit);
    if (cancelAfter >= 0)
        QTimer::singleShot(cancelAfter, &loop, [&] { t.cancel(); });
    QTimer::singleShot(0, &loop, [&] { t.prepare(str(from), str(to)); });
    loop.exec();
    QObject::disconnect(a);
    QObject::disconnect(b);
    return result;
}

static void languages()
{
    const struct { const char *code, *text; } samples[] = {
        { "en", "The old bridge was closed for repairs, and the people who live on the other side had to take the long way round." },
        { "de", "Die alte Brücke wurde wegen Bauarbeiten gesperrt, und die Leute auf der anderen Seite mussten einen langen Umweg nehmen." },
        { "fr", "Le vieux pont était fermé pour des travaux, et les gens qui habitent de l'autre côté devaient faire un long détour." },
        { "es", "El puente viejo estaba cerrado por obras y los vecinos que viven al otro lado tenían que dar una vuelta muy larga." },
        { "pt", "A ponte velha estava fechada para obras e as pessoas que moram do outro lado tinham que dar uma volta muito longa." },
        { "it", "Il vecchio ponte era chiuso per lavori e le persone che abitano dall'altra parte dovevano fare un giro molto lungo." },
        { "nl", "De oude brug was gesloten voor herstel en de mensen die aan de andere kant wonen moesten een lange omweg maken." },
        { "sv", "Den gamla bron var stängd för reparation och de som bor på andra sidan var tvungna att ta en lång omväg." },
        { "pl", "Stary most był zamknięty z powodu remontu, a ludzie, którzy mieszkają po drugiej stronie, musieli jechać na około." },
        { "tr", "Eski köprü onarım için kapatıldı ve karşı tarafta yaşayan insanlar çok daha uzun bir yol gitmek zorunda kaldı." },
        { "ru", "Старый мост был закрыт на ремонт, и люди, которые живут на другом берегу, должны были ехать в объезд." },
        { "uk", "Старий міст був закритий на ремонт, і люди, які живуть на іншому березі, мусили їхати в об'їзд." },
        { "el", "Η παλιά γέφυρα ήταν κλειστή για επισκευές." },
        { "he", "הגשר הישן היה סגור לתיקונים ותושבי הצד השני נאלצו לעקוף." },
        { "ar", "كان الجسر القديم مغلقا من أجل الإصلاح وكان على الناس في الجانب الآخر أن يسلكوا طريقا أطول." },
        { "ja", "古い橋は修理のために閉鎖され、向こう側に住む人々は遠回りをしなければならなかった。" },
        { "ko", "오래된 다리가 수리를 위해 폐쇄되어 건너편에 사는 사람들은 먼 길로 돌아가야 했다." },
        { "zh-Hans", "旧桥因维修而关闭,住在对岸的人们不得不绕远路。这个问题还没有解决。" },
        { "zh-Hant", "舊橋因維修而關閉,住在對岸的人們不得不繞遠路。這個問題還沒有解決。" },
        { "hi", "पुराना पुल मरम्मत के लिए बंद था और दूसरी ओर रहने वाले लोगों को लंबा रास्ता लेना पड़ा।" },
        { "th", "สะพานเก่าถูกปิดเพื่อซ่อมแซม" },
    };
    for (const auto &s : samples) {
        const QString got = guessLanguage(str(s.text));
        if (got != str(s.code))
            std::printf("     %s was taken for \"%s\"\n", s.code, qPrintable(got));
        check(got == str(s.code), s.code);
    }
    check(guessLanguage(str("OK")).isEmpty() && guessLanguage(QString()).isEmpty(), "too little text: unsure");
    check(guessLanguage(str("1234 5678 +++ 99.50 € 2026-12-19")).isEmpty(), "numbers: unsure");
    check(guessLanguage(str("Lorem ipsum dolor sit amet consectetur adipiscing elit sed eiusmod tempor incididunt labore dolore magna aliqua")).isEmpty(),
          "made-up Latin: unsure");
    check(plainLanguage(str("pt-BR")) == str("pt") && plainLanguage(str("en_GB")) == str("en") && plainLanguage(str("no")) == str("nb"), "a page's lang");
    check(plainLanguage(str("zh-TW")) == str("zh-Hant") && plainLanguage(str("zh")) == str("zh-Hans") && plainLanguage(str("zh-Hant-HK")) == str("zh-Hant"), "Chinese, both ways");
    check(plainLanguage(str("\"><script>")).isEmpty() && plainLanguage(str("x")).isEmpty() && plainLanguage(QString()).isEmpty(), "a lang that's no language");
}

static void theList()
{
    Store s;
    s.add("de", "en", "model", "old model", "2.0");
    s.add("de", "en", "vocab", "old vocab", "2.0");
    s.add("de", "en", "model", "new model", "10.0");
    s.add("de", "en", "lex", "new lex", "10.0");
    s.add("de", "en", "vocab", "new vocab", "10.0");
    s.add("de", "en", "model", "half a model", "11.0");
    s.add("en", "ja", "model", "m");
    s.add("en", "ja", "srcvocab", "a");
    s.add("en", "ja", "trgvocab", "b");
    QHash<QString, Translator::Model> m = Translator::parseList(s.json());
    check(m.size() == 2 && m.value(str("de-en")).version == str("10.0") && m.value(str("de-en")).files.size() == 3, "the newest complete model");
    check(m.value(str("en-ja")).files.size() == 3, "a vocabulary for each side");

    const auto without = [](const char *key, const QJsonValue &value, bool inAttachment) {
        Store x;
        QJsonObject line = x.add("de", "en", "model", "m");
        x.add("de", "en", "vocab", "v");
        if (inAttachment) {
            QJsonObject a = line.value(str("attachment")).toObject();
            a.insert(str(key), value);
            line.insert(str("attachment"), a);
        } else {
            line.insert(str(key), value);
        }
        x.list.replace(0, line);
        return Translator::parseList(x.json()).isEmpty();
    };
    check(!without("filter_expression", QString(), false) && !without("filter_expression", str("env.appinfo.OS != 'Android'"), false), "ones for computers are taken");
    check(without("filter_expression", str("env.appinfo.OS == 'Android'"), false) && without("filter_expression", str("env.channel == \"nightly\""), false),
          "ones for phones or trials aren't");
    check(without("sourceLanguage", str("../x"), false) && without("targetLanguage", str("en/.."), false) && without("fileType", str("../../evil"), false),
          "names that aren't languages or kinds of file");
    check(without("location", str("../../etc/passwd"), true) && without("location", str("main-workspace/../../x/y"), true)
              && without("location", str("//evil.example/main-workspace/a/b"), true) && without("location", str("main-workspace/a/b?x=1"), true), "places outside the store");
    check(without("hash", str("abc"), true) && without("decompressedHash", QString(), false), "no proper hash");
    check(without("size", 0, true) && without("size", 5e12, true) && without("decompressedSize", 5e12, false) && without("decompressedSize", -1, false), "impossible sizes");
    check(Translator::parseList("").isEmpty() && Translator::parseList("{\"data\":7}").isEmpty() && Translator::parseList("[1]").isEmpty(), "not a list at all");

    const QByteArray data(100000, 'x');
    check(Translator::unpack(pack(data), data.size()) == data, "unpacking");
    check(Translator::unpack(pack(data), data.size() - 1).isEmpty() && Translator::unpack(pack(data), data.size() + 1).isEmpty(), "unpacking to another size");
    check(Translator::unpack("not packed", 10).isEmpty() && Translator::unpack(pack(data).left(8), data.size()).isEmpty(), "unpacking what isn't packed");
}

static void fetching()
{
    QTemporaryDir home;
    const QString folder = home.path() + str("/translation");
    const QString engine = folder + str("/engine-") + QString::fromLatin1(Translator::engineHash().left(12)) + str(".wasm");
    Store s;
    qputenv("HERMOD_TRANSLATE_STORE", s.url().toUtf8());
    const QByteArray model(300000, 'm');
    s.add("de", "en", "model", model);
    s.add("de", "en", "lex", "lex");
    s.add("de", "en", "vocab", "vocab");
    s.add("en", "de", "model", "back");
    s.add("en", "de", "vocab", "vocab");
    s.add("en", "fr", "model", "fr");
    s.add("en", "fr", "srcvocab", "1");
    s.add("en", "fr", "trgvocab", "2");
    s.add("fr", "en", "model", "fr");
    s.add("fr", "en", "vocab", "v");
    s.publish();

    Translator t(folder);
    check(s.asked.isEmpty() && t.languages().size() > 50, "every language is listed without asking anyone");
    check(t.route(str("de"), str("en")).value(str("missing")).toLongLong() > 10000000 && !t.route(str("de"), str("en")).value(str("ready")).toBool(), "what a language takes");
    check(t.route(str("de"), str("fr")).value(str("steps")).toStringList() == QStringList({ str("de-en"), str("en-fr") }), "by way of English");
    check(!t.route(str("de"), str("de")).value(str("possible")).toBool() && !t.route(str("eo"), str("en")).value(str("possible")).toBool()
              && t.route(str("eo"), str("en")).value(str("missing")).toInt() == 0, "what can't be done");
    check(prepare(t, "eo", "en") == str("This language can't be translated") && s.asked.isEmpty(), "asking for it anyway");

    // The engine isn't what it should be: nothing is kept.
    s.files.insert(str("/files/main-workspace/translations-wasm/05082c31-aee8-4249-9e01-c1865afd7520.wasm"), QByteArray(4960506, 'e'));
    const QString refused = prepare(t, "de", "en");
    check(refused.startsWith(str("A file wasn't what it should be")) && !QFile::exists(engine) && !t.route(str("de"), str("en")).value(str("ready")).toBool(), "another engine is refused");
    check(QDir(folder + str("/models")).entryList(QDir::Dirs | QDir::NoDotAndDotDot).isEmpty() && QDir(folder).entryList({ str("new-*") }).isEmpty(), "and nothing of it stays");

    write(engine, "a stand-in");
    s.asked.clear();
    s.headers.clear();
    qint64 most = 0, total = 0;
    QObject::connect(&t, &Translator::downloadChanged, &t, [&] {
        most = qMax(most, t.download().value(str("received")).toLongLong());
        total = qMax(total, t.download().value(str("total")).toLongLong());
    });
    check(prepare(t, "de", "en") == str("ok") && t.route(str("de"), str("en")).value(str("ready")).toBool(), "a language is fetched");
    QFile got(folder + str("/models/de-en/model"));
    check(got.open(QIODevice::ReadOnly) && got.readAll() == model, "unpacked as it was");
    check(s.asked.size() == 3 && !s.asked.contains(str("/records")), "the list is fetched once, and only this language's files");
    check(most > 0 && most == total && !t.download().value(str("active")).toBool(), "telling how far it is");
    check(!s.headers.toLower().contains("cookie") && !s.headers.toLower().contains("accept-language: de"), "without cookies");
    s.asked.clear();
    check(prepare(t, "de", "en") == str("ok") && s.asked.isEmpty(), "not again once it's here");
    check(prepare(t, "de", "fr") == str("ok") && s.asked.size() == 3 && t.route(str("de"), str("fr")).value(str("ready")).toBool(), "only the half that's missing");

    // The engine's page gets these files and no others.
    check(t.fileFor(str("/models/de-en/model")) == folder + str("/models/de-en/model") && t.fileFor(str("/engine.wasm")) == engine
              && t.fileFor(str("/engine.html")) == str(":/translate/engine.html"), "files for the engine");
    write(folder + str("/models/de-en/secret"), "x");
    write(home.path() + str("/model"), "x");
    check(t.fileFor(str("/models/de-en/secret")).isEmpty() && t.fileFor(str("/models/../model")).isEmpty() && t.fileFor(str("/models/de-en/../../../model")).isEmpty()
              && t.fileFor(str("/pairs.txt")).isEmpty() && t.fileFor(str("/")).isEmpty() && t.fileFor(QString()).isEmpty() && t.fileFor(str("/models/fr-en/model")).isEmpty(), "and nothing else");

    // Damaged, longer than it says, or missing.
    const QString place = str("/files/") + s.list.at(8).toObject().value(str("attachment")).toObject().value(str("location")).toString();
    const QByteArray good = s.files.value(place);
    QByteArray bad = good;
    bad[bad.size() - 1] = char(bad.back() ^ 1);
    s.files.insert(place, bad);
    check(prepare(t, "fr", "en").startsWith(str("A file wasn't what it should be")) && !QFile::exists(folder + str("/models/fr-en")), "a damaged file");
    s.files.insert(place, good + QByteArray(5000000, 'x'));
    check(prepare(t, "fr", "en") != str("ok") && !QFile::exists(folder + str("/models/fr-en")), "a file longer than it says");
    s.files.remove(place);
    check(prepare(t, "fr", "en") == str("The download stopped. Try again later.") && !QFile::exists(folder + str("/models/fr-en")), "a file that's gone");
    s.files.insert(place, good);

    s.silent = true;
    check(prepare(t, "fr", "en", 200) == str("-") && !t.download().value(str("active")).toBool(), "cancelled");
    s.silent = false;
    check(prepare(t, "fr", "en") == str("ok"), "and then fetched after all");

    const auto installed = [&](Translator &of, const char *code) {
        for (const QVariant &l : of.languages())
            if (l.toMap().value(str("code")).toString() == str(code))
                return l.toMap().value(str("installed")).toLongLong();
        return qint64(-1);
    };
    check(installed(t, "de") > 300000 && installed(t, "fr") > 0 && installed(t, "es") <= 0, "what's here, with its size");
    // Another profile, on the same folder; and what one that died left.
    write(folder + str("/new-999999999-it-en/model"), "x");
    write(folder + str("/new-%1-it-en/model").arg(QCoreApplication::applicationPid()), "x");
    Translator other(folder);
    check(installed(other, "de") == installed(t, "de"), "every profile has it");
    check(!QFile::exists(folder + str("/new-999999999-it-en")) && QFile::exists(folder + str("/new-%1-it-en").arg(QCoreApplication::applicationPid())),
          "leftovers go, but not one still being fetched");
    t.remove(str("../.."));
    t.remove(str("de"));
    check(installed(t, "de") == 0 && installed(t, "fr") > 0 && QFile::exists(engine), "a language is removed, and only that");
    s.asked.clear();
    check(prepare(other, "de", "en") == str("ok") && s.asked.size() == 4, "another profile notices, and fetches it again");

    // No store at all.
    Store gone;
    qputenv("HERMOD_TRANSLATE_STORE", gone.url().toUtf8());
    gone.server.close();
    Translator alone(home.path() + str("/elsewhere"));
    check(prepare(alone, "de", "en") == str("Mozilla's language store can't be reached"), "no connection");
    // Only this computer's can take the store's place.
    Store none;
    none.files.insert(str("/records"), "<html>");
    qputenv("HERMOD_TRANSLATE_STORE", none.url().toUtf8());
    Translator odd(home.path() + str("/odd"));
    check(prepare(odd, "de", "en") == str("Mozilla's list of languages couldn't be read"), "an answer that's no list");

    check(t.languageOf(QString(), str("de-AT")) == str("de") && t.languageOf(str("Die alte Brücke wurde wegen Bauarbeiten gesperrt, und die Leute auf der anderen Seite mussten einen Umweg nehmen."), str("en")) == str("de"),
          "a page's language: its text comes before what it says");
    check(t.languageOf(str("På grund af arbejde er den gamle bro lukket, og det er ikke til at komme over åen for dem som bor der nu."), str("no")) == str("nb"), "unless the two are too alike");
}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    languages();
    theList();
    fetching();
    std::printf("%s\n", failures == 0 ? "all good" : "something failed");
    return failures == 0 ? 0 : 1;
}
