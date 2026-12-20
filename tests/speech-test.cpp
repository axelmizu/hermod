// Reading aloud: cutting text for a voice, reading espeak-ng's answer, and
// checked downloads from a made-up store.
#include "../src/speech.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QIODevice>
#include <QSignalSpy>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <cstdio>
#include <memory>

static int failures = 0;
#define CHECK(x) do { if (!(x)) { std::printf("FAILED line %d: %s\n", __LINE__, #x); ++failures; } } while (0)
static QString s(const char *t) { return QString::fromUtf8(t); }
#define SAME(a, b) do { const QString x_ = a, y_ = b; if (x_ != y_) { std::printf("FAILED line %d:\n  got  %s\n  want %s\n", __LINE__, qPrintable(x_), qPrintable(y_)); ++failures; } } while (0)
static QByteArray sha(const QByteArray &d) { return QCryptographicHash::hash(d, QCryptographicHash::Sha256).toHex(); }

// "text|mark text|mark", to compare with.
static QString shown(const char *text, const char *lang = "en")
{
    QStringList out;
    for (const Speech::Clause &c : Speech::clauses(s(text), s(lang)))
        out += c.text + QLatin1Char('|') + c.end;
    return out.join(QLatin1Char(' '));
}
static QString heard(const char *said, const QList<Speech::Clause> &clauses)
{
    QStringList out;
    for (const QVariant &v : Speech::read(QByteArray(said), clauses))
        out += v.toList()[0].toString() + v.toList()[1].toString();
    return out.join(QLatin1Char(' '));
}

// Answers GET from a list of files.
class Store : public QTcpServer
{
public:
    QHash<QByteArray, QByteArray> files;
    QList<QByteArray> asked;
    Store()
    {
        listen(QHostAddress::LocalHost);
        connect(this, &QTcpServer::newConnection, this, [this] {
            QTcpSocket *c = nextPendingConnection();
            connect(c, &QTcpSocket::readyRead, this, [this, c] {
                QByteArray all = c->property("read").toByteArray() + c->readAll();
                c->setProperty("read", all);
                if (!all.contains("\r\n\r\n"))
                    return;
                const QByteArray path = QByteArray::fromPercentEncoding(all.split(' ').value(1));
                asked += path;
                const bool there = files.contains(path);
                const QByteArray body = files.value(path);
                c->write(there ? "HTTP/1.1 200 OK\r\n" : "HTTP/1.1 404 Not Found\r\n");
                c->write("Connection: close\r\nContent-Length: " + QByteArray::number(body.size()) + "\r\n\r\n" + body);
                c->disconnectFromHost();
            });
        });
    }
};

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);

    // ---- cutting
    SAME(shown("Hello there"), s("Hello there|."));
    SAME(shown("Closed, because of rain; sorry!"), s("Closed,|, because of rain;|; sorry!|!"));
    SAME(shown("It cost 1,250.50 at 3:30."), s("It cost 1,250.50 at 3:30.|."));
    SAME(shown("Bread, e.g. rye, is Dr. Smith's."), s("Bread,|, e.g. rye,|, is Dr. Smith's.|."));
    SAME(shown("“What?!” they said."), s("“What?!”|? they said.|."));
    SAME(shown("Well… no—never – or 10–20?"), s("Well…|. no—|, never –|, or 10–20?|?"));
    CHECK(shown("— ... —").isEmpty());
    CHECK(shown("").isEmpty());
    SAME(shown("Wait — !"), s("Wait —|!"));
    SAME(shown("See [[h@l0U]] and\nthis\ttoo"), s("See h@l0U and this too|."));
    SAME(shown("Τι κάνεις; Καλά.", "el"), s("Τι κάνεις;|? Καλά.|."));
    SAME(shown("वह गया।", "hi"), s("वह गया।|."));
    SAME(shown("هل انتهى؟", "ar"), s("هل انتهى؟|?"));
    CHECK(Speech::clauses(QString(100000, QLatin1Char('a')), s("en")).first().text.size() == 2000);

    // ---- what espeak-ng answers
    using C = QList<Speech::Clause>;
    const C two { { s("one,"), s(",") }, { s("two"), s(".") } };
    SAME(heard("wˈʌn\n\ntˈuː\n\n", two), s("wˈʌn, tˈuː."));
    SAME(heard(" wˈʌn\nˈænd\n\ntˈuː\n\n", two), s("wˈʌn ˈænd, tˈuː."));
    SAME(heard("wˈʌn (de)tˈuː(en)\n", { two[1] }), s("wˈʌn tˈuː."));
    // More or fewer than asked: said in one go.
    SAME(heard("wˈʌn\n\nˈænd\n\ntˈuː\n", two), s("wˈʌn ˈænd tˈuː."));
    CHECK(heard("\n\n", two).isEmpty());
    CHECK(heard("", two).isEmpty());

    // ---- the voices Hermod has
    QTemporaryDir place;
    {
        Speech real(place.filePath(s("real")));
        CHECK(real.voices().size() > 40);
        QSet<QString> seen;
        for (const QVariant &v : real.voices()) {
            const QVariantMap m = v.toMap();
            CHECK(!seen.contains(m[s("id")].toString()));
            seen += m[s("id")].toString();
            CHECK(m[s("size")].toLongLong() > 20000000 && m[s("size")].toLongLong() < 100000000);
            CHECK(!m[s("licence")].toString().isEmpty() && !m[s("licence")].toString().contains(s("NC")));
            CHECK(m[s("source")].toString().startsWith(s("http")));
            CHECK(!m[s("installed")].toBool());
        }
        CHECK(real.speaks(s("de")) && real.speaks(s("nb")) && !real.speaks(s("xx")));
        CHECK(real.voiceFor(s("de"), QString()).isEmpty());
    }

    // ---- fetching, from a made-up store
    Store store;
    qputenv("HERMOD_SPEECH_STORE", "http://127.0.0.1:" + QByteArray::number(store.serverPort()));
    const QByteArray model(300000, 'm'), config("{}"), tone("tone");
    const auto line = [&](const char *id, const char *lang, const char *speaker, const QByteArray &m) {
        return QByteArray(id) + '\t' + lang + "\tName\tabout\t" + speaker + "\ten-us\t" + QByteArray::number(m.size()) + '\t' + sha(m) + "\t2\t" + sha(config)
            + "\t4\t" + sha(tone) + "\tCC0\thttps://x.example\n";
    };
    const QByteArray table = line("en_US-ann-medium", "en", "-1", model) + line("en_GB-bob-medium", "en", "1", model) + line("pt_PT-tugão-medium", "pt", "-1", model)
        + line("../../x-y-z", "en", "-1", model) + "nonsense\n";
    store.files["/voices/en/en_US/ann/medium/en_US-ann-medium.onnx"] = model;
    store.files["/voices/en/en_US/ann/medium/en_US-ann-medium.onnx.json"] = config;
    store.files["/voices/en/en_GB/bob/medium/en_GB-bob-medium.onnx"] = model + "more";
    store.files["/voices/en/en_GB/bob/medium/en_GB-bob-medium.onnx.json"] = config;
    store.files["/voices/en/en_GB/bob/medium/samples/speaker_1.mp3"] = tone;
    store.files[QByteArray("/voices/pt/pt_PT/tugão/medium/pt_PT-tugão-medium.onnx")] = QByteArray(300000, 'x');
    store.files[QByteArray("/voices/pt/pt_PT/tugão/medium/pt_PT-tugão-medium.onnx.json")] = config;

    const QString folder = place.filePath(s("speech"));
    QDir().mkpath(folder);
    const auto touch = [&](const QString &name) { QFile f(folder + QLatin1Char('/') + name); return f.open(QIODevice::WriteOnly) && f.write("left") == 4; };
    CHECK(touch(s("new-999999999-0")) && touch(s("new-%1-7").arg(QCoreApplication::applicationPid())));
    Speech speech(folder, nullptr, table);
    CHECK(!QFile::exists(folder + s("/new-999999999-0")));                                             // of one long gone
    CHECK(QFile::exists(folder + s("/new-%1-7").arg(QCoreApplication::applicationPid())));              // of one running
    CHECK(speech.voices().size() == 3);
    QSignalSpy fetched(&speech, &Speech::fetched), failed(&speech, &Speech::failed), sampled(&speech, &Speech::sampled);
    const auto leftovers = [&] { return QDir(folder).entryList({ s("new-*-[0-2]") }, QDir::Files).size(); };

    // Without the engine: nothing is kept.
    speech.fetch(s("en_US-ann-medium"));
    CHECK(speech.download()[s("active")].toBool());
    speech.fetch(s("en_GB-bob-medium"));   // one at a time
    CHECK(failed.size() == 1);
    CHECK(failed.wait(5000) && failed.size() == 2 && !failed.last()[1].toString().isEmpty());
    CHECK(!speech.installed(s("en_US-ann-medium")) && leftovers() == 0 && !speech.download()[s("active")].toBool());

    // With one of the right size in its place.
    QString engine;
    {
        const auto it = std::find_if(store.asked.cbegin(), store.asked.cend(), [](const QByteArray &a) { return a.startsWith("/engine/"); });
        CHECK(it != store.asked.cend());
        engine = folder + s("/engine-4b884c203b0f.wasm");
        QFile f(engine);
        CHECK(f.open(QIODevice::WriteOnly) && f.resize(14848852));
    }
    store.asked.clear();
    speech.fetch(s("en_US-ann-medium"));
    CHECK(fetched.wait(5000) && speech.installed(s("en_US-ann-medium")) && leftovers() == 0);
    CHECK(store.asked.size() == 2);
    CHECK(speech.voiceFor(s("en"), QString()) == s("en_US-ann-medium"));
    CHECK(speech.voiceFor(s("en"), s("en_GB-bob-medium")) == s("en_US-ann-medium"));
    CHECK(speech.voiceFor(s("pt"), QString()).isEmpty());
    speech.fetch(s("en_US-ann-medium"));   // it's here already
    CHECK(fetched.size() == 2 && store.asked.size() == 2);

    // More than it should be, and something else of the right size.
    failed.clear();
    speech.fetch(s("en_GB-bob-medium"));
    CHECK(failed.wait(5000) && !speech.installed(s("en_GB-bob-medium")) && leftovers() == 0 && !speech.download()[s("active")].toBool());
    speech.fetch(s("pt_PT-tugão-medium"));
    CHECK(failed.wait(5000) && !speech.installed(s("pt_PT-tugão-medium")) && leftovers() == 0);
    CHECK(store.asked.contains(QByteArray("/voices/pt/pt_PT/tugão/medium/pt_PT-tugão-medium.onnx")));
    // Cancelled: no words about it.
    failed.clear();
    speech.fetch(s("pt_PT-tugão-medium"));
    speech.cancel();
    CHECK(failed.size() == 1 && failed[0][1].toString().isEmpty() && leftovers() == 0);

    // Samples.
    speech.sample(s("en_GB-bob-medium"));
    CHECK(sampled.wait(5000) && sampled[0][1].toString().isEmpty());
    speech.sample(s("en_US-ann-medium"));  // not there
    CHECK(sampled.wait(5000) && !sampled[1][1].toString().isEmpty());

    // What the engine's page can open: its own files, and voices that are here.
    const auto opens = [&](const char *path) { std::unique_ptr<QIODevice> f(speech.open(s(path), nullptr)); return f ? f->readAll() : QByteArray(); };
    CHECK(opens("engine.html").contains("engine.js") && opens("worker.js").contains("ort") && !opens("ort.wasm.min.mjs").isEmpty());
    CHECK(opens("voices/en_US-ann-medium.onnx") == model && opens("voices/en_US-ann-medium.json") == config);
    CHECK(opens("voices/en_GB-bob-medium.onnx").isEmpty());
    CHECK(opens("samples/en_GB-bob-medium") == tone && opens("samples/en_US-ann-medium").isEmpty());
    CHECK(opens("voices/../engine-4b884c203b0f.wasm").isEmpty() && opens("../voices.txt").isEmpty() && opens("voices.txt").isEmpty() && opens("").isEmpty());

    // Removing the last one takes the engine along.
    speech.remove(s("en_US-ann-medium"));
    CHECK(!speech.installed(s("en_US-ann-medium")) && !QFile::exists(engine) && opens("voices/en_US-ann-medium.onnx").isEmpty());

    // ---- with espeak-ng, if it's installed
    QSignalSpy sounded(&speech, &Speech::sounded);
    speech.sounds(1, s("no-such-voice"), s("Hello"));
    CHECK(sounded.wait(5000) && !sounded[0][2].toString().isEmpty());
    if (speech.possible()) {
        speech.sounds(2, s("en_US-ann-medium"), s("Hello, [[w'3:ld]] again. $(touch x) -h --version\n@"));
        CHECK(sounded.wait(5000) && sounded[1][0].toInt() == 2 && sounded[1][2].toString().isEmpty());
        const QVariantList parts = sounded[1][1].toList();
        CHECK(parts.size() == 2 && parts[0].toList()[0].toString() == s("həlˈoʊ") && parts[0].toList()[1].toString() == s(","));
        speech.sounds(3, s("en_US-ann-medium"), s("— …"));
        CHECK(sounded.wait(5000) && sounded[2][1].toList().isEmpty() && sounded[2][2].toString().isEmpty());
    } else {
        std::printf("speech: espeak-ng isn't installed, so it wasn't asked\n");
    }

    if (failures)
        std::printf("%d failed\n", failures);
    else
        std::printf("speech: ok\n");
    return failures ? 1 : 0;
}
