#include "speech.h"

#include <QBuffer>
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QLocale>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QProcess>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QTimer>
#include <QUrl>
#include <QWebEngineUrlRequestInfo>
#include <QWebEngineUrlRequestInterceptor>
#include <QWebEngineUrlRequestJob>
#include <QWebEngineUrlScheme>
#include <QWebEngineUrlSchemeHandler>
#include <QtWebEngineQuick/QQuickWebEngineProfile>

#include <algorithm>
#include <cerrno>
#include <csignal>
#include <sys/resource.h>
#include <utility>

namespace {

const char scheme[] = "hermod-speech";

// The voices, at the revision data/speech/voices.txt was made from.
const char store[] = "https://huggingface.co/rhasspy/piper-voices/resolve/c6f97394e50f7b497d4c739188a49a0f1b532767/";
// The engine belongs to data/speech/ort.wasm.min.mjs and
// ort-wasm-simd-threaded.mjs: update them together.
const char engineStore[] = "https://cdn.jsdelivr.net/npm/onnxruntime-web@1.31.1/dist/";
const char engineFile[] = "ort-wasm-simd-threaded.wasm";
const char engineSha[] = "4b884c203b0fa48d057be3332c65513ff85aa3c5bddd6946acc0fab7ecda001d";
const qint64 engineSize = 14848852;

// A sentence longer than this is nobody's (page.js cuts them shorter).
const int longest = 2000;

const char wrong[] = "A file wasn't what it should be, so it wasn't kept. Try again later.";

QString str(const char *s) { return QString::fromUtf8(s); }

class Handler : public QWebEngineUrlSchemeHandler
{
public:
    explicit Handler(Speech *speech) : QWebEngineUrlSchemeHandler(speech), m_speech(speech) {}
    void requestStarted(QWebEngineUrlRequestJob *job) override
    {
        const QString path = job->requestUrl().path();
        QIODevice *file = job->requestMethod() == "GET" ? m_speech->open(path.mid(1), job) : nullptr;
        if (!file) {
            job->fail(QWebEngineUrlRequestJob::UrlNotFound);
            return;
        }
        // The last three let it use several threads.
        job->setAdditionalResponseHeaders({ { "Content-Security-Policy", "default-src 'none'; script-src 'self' 'wasm-unsafe-eval'; worker-src 'self'; connect-src 'self'" },
                                            { "Cross-Origin-Opener-Policy", "same-origin" },
                                            { "Cross-Origin-Embedder-Policy", "require-corp" },
                                            { "Cross-Origin-Resource-Policy", "same-origin" } });
        job->reply(path.endsWith(str(".html")) ? "text/html; charset=utf-8" : path.endsWith(str("js")) ? "text/javascript; charset=utf-8"
                   : path.endsWith(str(".wasm")) ? "application/wasm" : "application/octet-stream", file);
    }

private:
    const Speech *m_speech;
};

// The engine's page has its own files and nothing else: no network.
class OnlyOwn : public QWebEngineUrlRequestInterceptor
{
public:
    using QWebEngineUrlRequestInterceptor::QWebEngineUrlRequestInterceptor;
    void interceptRequest(QWebEngineUrlRequestInfo &info) override
    {
        if (info.requestUrl().scheme() != str(scheme))
            info.block(true);
    }
};

} // namespace

QString Speech::Voice::path() const
{
    // en_US-kristin-medium: en/en_US/kristin/medium/en_US-kristin-medium
    const QStringList p = id.split(QLatin1Char('-'));
    return p[0].section(QLatin1Char('_'), 0, 0) + QLatin1Char('/') + p[0] + QLatin1Char('/') + p[1] + QLatin1Char('/') + p[2] + QLatin1Char('/') + id;
}

Speech::Speech(const QString &folder, QObject *parent, const QByteArray &table)
    : QObject(parent), m_folder(folder), m_store(str(store)), m_engineStore(str(engineStore))
{
    // Tests have a store of their own, on this computer.
    const QUrl other(qEnvironmentVariable("HERMOD_SPEECH_STORE"));
    if (other.scheme() == str("http") && other.host() == str("127.0.0.1")) {
        m_store = other.toString() + str("/voices/");
        m_engineStore = other.toString() + str("/engine/");
    }
    QByteArray lines = table;
    if (QFile f(str(":/speech/voices.txt")); lines.isEmpty() && f.open(QIODevice::ReadOnly))
        lines = f.readAll();
    static const QRegularExpression plain(str("^[a-z]{2,3}_[A-Z]{2}-[^-/.\\s]+-[a-z_]+$"));
    for (const QString &line : QString::fromUtf8(lines).split(QLatin1Char('\n'))) {
        const QStringList c = line.split(QLatin1Char('\t'));
        if (c.size() != 14 || !plain.match(c[0]).hasMatch())
            continue;
        Voice v;
        v.id = c[0];
        v.lang = c[1];
        v.name = c[2];
        v.about = c[3];
        v.speaker = c[4].toInt();
        v.espeak = c[5];
        v.size = c[6].toLongLong();
        v.hash = c[7].toLatin1();
        v.configSize = c[8].toLongLong();
        v.configHash = c[9].toLatin1();
        v.sampleSize = c[10].toLongLong();
        v.sampleHash = c[11].toLatin1();
        v.licence = c[12];
        v.source = c[13];
        m_voices += v;
    }
    // What a Hermod that stopped half-way left behind.
    QDir here(m_folder);
    for (const QString &left : here.entryList({ str("new-*") }, QDir::Files)) {
        const qint64 pid = left.section(QLatin1Char('-'), 1, 1).toLongLong();
        if (pid <= 0 || (::kill(pid_t(pid), 0) != 0 && errno == ESRCH))
            here.remove(left);
    }
    look();
}

Speech::~Speech() { drop(); }

void Speech::registerScheme()
{
    QWebEngineUrlScheme s(scheme);
    s.setSyntax(QWebEngineUrlScheme::Syntax::Host);
    s.setFlags(QWebEngineUrlScheme::SecureScheme | QWebEngineUrlScheme::CorsEnabled | QWebEngineUrlScheme::FetchApiAllowed);
    QWebEngineUrlScheme::registerScheme(s);
}

void Speech::attach(QObject *profile)
{
    auto *p = qobject_cast<QQuickWebEngineProfile *>(profile);
    if (!p || p->urlSchemeHandler(scheme))
        return;
    p->installUrlSchemeHandler(scheme, new Handler(this));
    p->setUrlRequestInterceptor(new OnlyOwn(this));
}

// ---- the voices

const Speech::Voice *Speech::find(const QString &id) const
{
    const auto it = std::find_if(m_voices.cbegin(), m_voices.cend(), [&id](const Voice &v) { return v.id == id; });
    return it == m_voices.cend() ? nullptr : &*it;
}

QString Speech::fileOf(const QString &id, const char *ending) const { return m_folder + str("/voices/") + id + str(ending); }
QString Speech::enginePath() const { return m_folder + str("/engine-") + str(engineSha).left(12) + str(".wasm"); }

void Speech::look()
{
    m_installed.clear();
    if (QFileInfo(enginePath()).size() == engineSize)
        for (const Voice &v : std::as_const(m_voices))
            if (QFileInfo(fileOf(v.id, ".onnx")).size() == v.size && QFileInfo(fileOf(v.id, ".json")).size() == v.configSize)
                m_installed.insert(v.id, true);
    emit changed();
}

static QString nameOf(const QString &code)
{
    if (code == str("nb"))
        return str("Norwegian");
    const QLocale::Language language = QLocale::codeToLanguage(code);
    return language == QLocale::AnyLanguage ? code : QLocale::languageToString(language);
}

QVariantMap Speech::voice(const QString &id) const
{
    const Voice *v = find(id);
    if (!v)
        return {};
    return { { str("id"), v->id }, { str("lang"), v->lang }, { str("language"), nameOf(v->lang) }, { str("name"), v->name }, { str("about"), v->about },
             { str("licence"), v->licence }, { str("source"), v->source }, { str("speaker"), v->speaker },
             { str("size"), v->size + v->configSize + (QFileInfo(enginePath()).size() == engineSize ? 0 : engineSize) },
             { str("installed"), m_installed.contains(v->id) } };
}

QVariantList Speech::voices() const
{
    QVariantList out;
    for (const Voice &v : m_voices)
        out += voice(v.id);
    return out;
}

QVariantList Speech::languages() const
{
    QVariantList out;
    for (const Voice &v : m_voices) {
        auto it = std::find_if(out.begin(), out.end(), [&v](const QVariant &l) { return l.toMap().value(str("code")) == v.lang; });
        if (it == out.end()) {
            out += QVariantMap { { str("code"), v.lang }, { str("name"), nameOf(v.lang) }, { str("installed"), 0 } };
            it = out.end() - 1;
        }
        QVariantMap l = it->toMap();
        l[str("installed")] = l[str("installed")].toInt() + (m_installed.contains(v.id) ? 1 : 0);
        *it = l;
    }
    std::sort(out.begin(), out.end(), [](const QVariant &a, const QVariant &b) {
        return QString::localeAwareCompare(a.toMap().value(str("name")).toString(), b.toMap().value(str("name")).toString()) < 0;
    });
    return out;
}

bool Speech::possible() const { return !QStandardPaths::findExecutable(str("espeak-ng")).isEmpty(); }

bool Speech::speaks(const QString &lang) const
{
    return std::any_of(m_voices.cbegin(), m_voices.cend(), [&lang](const Voice &v) { return v.lang == lang; });
}

bool Speech::installed(const QString &id) const { return m_installed.contains(id); }

QString Speech::voiceFor(const QString &lang, const QString &chosen) const
{
    QString some;
    for (const Voice &v : m_voices) {
        if (v.lang != lang || !m_installed.contains(v.id))
            continue;
        if (v.id == chosen)
            return v.id;
        if (some.isEmpty())
            some = v.id;
    }
    return some;
}

// ---- fetching

QNetworkReply *Speech::get(const QString &url)
{
    if (!m_network) {
        m_network = new QNetworkAccessManager(this);
        m_network->setRedirectPolicy(QNetworkRequest::NoLessSafeRedirectPolicy);
    }
    QNetworkRequest request { QUrl(url) };
    request.setTransferTimeout(60000);
    request.setHeader(QNetworkRequest::UserAgentHeader, str("Hermod/") + QCoreApplication::applicationVersion());
    request.setAttribute(QNetworkRequest::CookieLoadControlAttribute, QNetworkRequest::Manual);
    request.setAttribute(QNetworkRequest::CookieSaveControlAttribute, QNetworkRequest::Manual);
    return m_network->get(request);
}

void Speech::fetch(const QString &id)
{
    const Voice *v = find(id);
    if (!v || id == m_fetching)
        return;
    if (!m_fetching.isEmpty()) {
        emit failed(id, str("Another voice is being fetched. Try again when it's done."));
        return;
    }
    look();
    if (m_installed.contains(id)) {
        emit fetched(id);
        return;
    }
    if (!QDir().mkpath(m_folder + str("/voices"))) {
        emit failed(id, str("The voice couldn't be saved."));
        return;
    }
    m_fetching = id;
    const auto want = [this](const QString &url, const QString &target, const QByteArray &hash, qint64 size) {
        if (QFileInfo(target).size() != size)
            m_jobs += Job { url, target, hash, size, 0, nullptr, nullptr, nullptr };
    };
    want(m_engineStore + str(engineFile), enginePath(), engineSha, engineSize);
    want(m_store + v->path() + str(".onnx.json"), fileOf(id, ".json"), v->configHash, v->configSize);
    want(m_store + v->path() + str(".onnx"), fileOf(id, ".onnx"), v->hash, v->size);
    for (int i = 0; i < m_jobs.size(); ++i) {
        Job &job = m_jobs[i];
        job.file = new QFile(m_folder + str("/new-%1-%2").arg(QCoreApplication::applicationPid()).arg(i), this);
        if (!job.file->open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            finish(str("The voice couldn't be saved. Is the disk full?"));
            return;
        }
        job.sum = new QCryptographicHash(QCryptographicHash::Sha256);
    }
    progress();
    for (int i = 0; i < m_jobs.size(); ++i) {
        QNetworkReply *reply = m_jobs[i].reply = get(m_jobs[i].url);
        connect(reply, &QNetworkReply::readyRead, this, [this, i, reply] {
            // A redirect's own words aren't the file.
            if (reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() == 200)
                if (!write(m_jobs[i])) {
                    finish(str(wrong));
                    return;
                }
            progress();
        });
        connect(reply, &QNetworkReply::finished, this, [this, i] { ended(i); });
    }
}

// False if it's more than it should be.
bool Speech::write(Job &job)
{
    const QByteArray data = job.reply->readAll();
    job.received += data.size();
    if (job.received > job.size)
        return false;
    job.sum->addData(data);
    job.file->write(data);
    return true;
}

void Speech::ended(int index)
{
    Job &job = m_jobs[index];
    QNetworkReply *reply = job.reply;
    if (reply->error() != QNetworkReply::NoError) {
        finish(str("The download stopped. Try again later."));
        return;
    }
    if (!write(job) || job.received != job.size || job.sum->result().toHex() != job.hash) {
        finish(str(wrong));
        return;
    }
    if (!job.file->flush() || job.file->error() != QFileDevice::NoError) {
        finish(str("The voice couldn't be saved. Is the disk full?"));
        return;
    }
    job.reply = nullptr;
    reply->deleteLater();
    if (std::all_of(m_jobs.cbegin(), m_jobs.cend(), [](const Job &j) { return !j.reply; }))
        finish(QString());
}

void Speech::progress()
{
    qint64 received = 0, total = 0;
    for (const Job &job : std::as_const(m_jobs)) {
        received += job.received;
        total += job.size;
    }
    m_progress = { { str("active"), true }, { str("voice"), m_fetching }, { str("received"), received }, { str("total"), total } };
    emit downloadChanged();
}

// The end of it: checked files take their place, anything else goes.
void Speech::finish(const QString &problem)
{
    QString trouble = problem;
    if (trouble.isEmpty())
        for (Job &job : m_jobs) {
            job.file->close();
            QFile::remove(job.target);
            if (!job.file->rename(job.target))
                trouble = str("The voice couldn't be saved. Is the disk full?");
        }
    const QString id = m_fetching;
    drop();
    look();
    if (trouble.isEmpty())
        emit fetched(id);
    else
        emit failed(id, trouble);
}

// Ends what's being fetched; files not in their place go.
void Speech::drop()
{
    const QList<Job> jobs = std::exchange(m_jobs, {});
    for (const Job &job : jobs) {
        if (job.reply) {
            job.reply->disconnect(this);
            job.reply->abort();
            job.reply->deleteLater();
        }
        if (job.file && job.file->fileName().startsWith(m_folder + str("/new-")))
            job.file->remove();
        delete job.file;
        delete job.sum;
    }
    if (std::exchange(m_fetching, QString()).isEmpty())
        return;
    m_progress = { { str("active"), false } };
    emit downloadChanged();
}

void Speech::cancel()
{
    const QString id = m_fetching;
    if (id.isEmpty())
        return;
    drop();
    emit failed(id, QString());
}

void Speech::remove(const QString &id)
{
    if (!find(id) || id == m_fetching)
        return;
    QFile::remove(fileOf(id, ".onnx"));
    QFile::remove(fileOf(id, ".json"));
    look();
    // The engine is of no use without a voice.
    if (m_installed.isEmpty() && m_fetching.isEmpty())
        QFile::remove(enginePath());
}

void Speech::sample(const QString &id)
{
    const Voice *v = find(id);
    if (!v || m_sampling.contains(id))
        return;
    if (m_samples.contains(id)) {
        emit sampled(id, QString());
        return;
    }
    const QString path = v->path();
    QNetworkReply *reply = get(m_store + path.left(path.lastIndexOf(QLatin1Char('/'))) + str("/samples/speaker_%1.mp3").arg(qMax(0, v->speaker)));
    m_sampling.insert(id, reply);
    const qint64 size = v->sampleSize;
    connect(reply, &QNetworkReply::downloadProgress, reply, [reply, size](qint64 received, qint64) {
        if (received > size)
            reply->abort();
    });
    connect(reply, &QNetworkReply::finished, this, [this, reply, id, hash = v->sampleHash] {
        m_sampling.remove(id);
        reply->deleteLater();
        const QByteArray data = reply->error() == QNetworkReply::NoError ? reply->readAll() : QByteArray();
        const bool right = QCryptographicHash::hash(data, QCryptographicHash::Sha256).toHex() == hash;
        if (right)
            m_samples.insert(id, data);
        emit sampled(id, right ? QString() : str("The sample couldn't be fetched."));
    });
}

// ---- text to sounds

QList<Speech::Clause> Speech::clauses(const QString &text, const QString &lang)
{
    // What each mark is to a voice.
    static const QHash<char16_t, char16_t> marks = {
        { u',', u',' }, { u'،', u',' }, { u'、', u',' }, { u'，', u',' }, { u'—', u',' }, { u'–', u',' },
        { u';', u';' }, { u'؛', u';' }, { u'·', u';' }, { u':', u':' },
        { u'?', u'?' }, { u'؟', u'?' }, { u'!', u'!' },
        { u'.', u'.' }, { u'…', u'.' }, { u'।', u'.' }, { u'॥', u'.' }, { u'۔', u'.' },
    };
    static const QString closing = str("\"'”’»›“)]}");
    QString s;
    for (const QChar c : text.left(longest))
        // espeak-ng reads [[…]] as sounds, and a line at a time.
        s += c.category() == QChar::Other_Control || c.category() == QChar::Other_Format || c.isSpace() || c == u'[' || c == u']' ? QChar(u' ') : c;
    s = s.simplified();

    QList<Clause> out;
    qsizetype from = 0;
    const auto cut = [&](qsizetype to, char16_t mark) {
        const QString part = s.mid(from, to - from).trimmed();
        from = to;
        if (part.isEmpty())
            return;
        if (std::any_of(part.cbegin(), part.cend(), [](QChar c) { return c.isLetterOrNumber() || c.isSurrogate(); }))
            out += Clause { part, QString(QChar(mark)) };
        else if (!out.isEmpty() && QStringView(u".?!").contains(QChar(mark)))
            out.last().end = QChar(mark);
    };
    for (qsizetype i = 0; i < s.size(); ++i) {
        const char16_t c = s[i].unicode();
        if (!marks.contains(c))
            continue;
        // Marks and closing quotes after it belong to it: "What?!" she said.
        qsizetype next = i + 1;
        while (next < s.size() && (marks.contains(s[next].unicode()) || closing.contains(s[next])))
            ++next;
        const bool last = next >= s.size();
        const bool dash = c == u'—' || (c == u'–' && i > 0 && s[i - 1].isSpace());
        // 1,250 and 3:30 and a.b aren't ends, and neither is the full stop of
        // "e.g." within a sentence (a text is mostly one sentence).
        if (!last && !dash && (!s[next].isSpace() || c == u'.'))
            continue;
        char16_t mark = marks.value(c);
        if (c == u';' && lang == str("el"))
            mark = u'?';
        for (qsizetype k = i; k < next; ++k)
            if (const char16_t m = marks.value(s[k].unicode()); m == u'?' || m == u'!') {
                mark = m;
                break;
            }
        cut(next, mark);
        i = next - 1;
    }
    cut(s.size(), u'.');
    return out;
}

// For each part it says one line or more, and an empty one for the empty line
// that follows the part.
QVariantList Speech::read(const QByteArray &output, const QList<Clause> &clauses)
{
    // Where it changes to another language's sounds: "(en)".
    static const QRegularExpression change(str("\\([a-z-]+\\)"));
    QStringList groups;
    bool open = false;
    for (const QString &line : QString::fromUtf8(output).split(QLatin1Char('\n'))) {
        const QString said = QString(line).remove(change).simplified();
        if (said.isEmpty()) {
            open = false;
            continue;
        }
        if (open)
            groups.last() += QLatin1Char(' ') + said;
        else
            groups += said;
        open = true;
    }
    if (groups.isEmpty() || clauses.isEmpty())
        return {};
    const auto part = [](const QString &sounds, const QString &end) { return QVariant(QVariantList { sounds, end }); };
    QVariantList out;
    if (groups.size() == clauses.size())
        for (qsizetype i = 0; i < groups.size(); ++i)
            out += part(groups[i], clauses[i].end);
    else
        out += part(groups.join(QLatin1Char(' ')), clauses.last().end);
    return out;
}

void Speech::sounds(int job, const QString &id, const QString &text)
{
    const Voice *v = find(id);
    const QString program = QStandardPaths::findExecutable(str("espeak-ng"));
    const QList<Clause> parts = v ? clauses(text, v->lang) : QList<Clause>();
    if (!v || program.isEmpty() || parts.isEmpty()) {
        const QString problem = !v ? str("There's no such voice.") : program.isEmpty() ? str("Reading aloud needs the program espeak-ng.") : QString();
        QTimer::singleShot(0, this, [this, job, problem] { emit sounded(job, {}, problem); });
        return;
    }
    QByteArray said;
    for (const Clause &c : parts)
        said += c.text.toUtf8() + "\n\n";
    auto *p = new QProcess(this);
    p->setProgram(program);
    p->setArguments({ str("-q"), str("--ipa"), str("-b"), str("1"), str("-v"), v->espeak });
    p->setStandardErrorFile(QProcess::nullDevice());
    // It reads what any page says: it gets little time and room, and can't
    // write files.
    QProcess::UnixProcessParameters how;
    how.flags = QProcess::UnixProcessFlag::UseVFork | QProcess::UnixProcessFlag::CloseFileDescriptors | QProcess::UnixProcessFlag::ResetSignalHandlers;
    p->setUnixProcessParameters(how);
    p->setChildProcessModifier([] {
        const rlimit time { 5, 5 }, room { 512 << 20, 512 << 20 }, none { 0, 0 };
        setrlimit(RLIMIT_CPU, &time);
        setrlimit(RLIMIT_AS, &room);
        setrlimit(RLIMIT_FSIZE, &none);
        setrlimit(RLIMIT_CORE, &none);
    });
    const auto done = [this, p, job, parts] {
        p->disconnect(this);
        p->deleteLater();
        const bool well = p->exitStatus() == QProcess::NormalExit && p->exitCode() == 0 && p->error() == QProcess::UnknownError;
        emit sounded(job, well ? read(p->readAllStandardOutput(), parts) : QVariantList(), well ? QString() : str("espeak-ng couldn't say a sentence."));
    };
    connect(p, &QProcess::finished, this, done);
    connect(p, &QProcess::errorOccurred, this, [done](QProcess::ProcessError e) {
        if (e == QProcess::FailedToStart)
            done();
    });
    QTimer::singleShot(10000, p, &QProcess::kill);
    p->start();
    p->write(said);
    p->closeWriteChannel();
}

// ---- the engine's page

QIODevice *Speech::open(const QString &path, QObject *parent) const
{
    static const QStringList own = { str("engine.html"), str("engine.js"), str("worker.js"), str("ort.wasm.min.mjs"), str("ort-wasm-simd-threaded.mjs") };
    QString file;
    if (own.contains(path))
        file = str(":/speech/") + path;
    else if (path == str("qwebchannel.js"))
        file = str(":/qtwebchannel/qwebchannel.js");
    else if (path == str(engineFile))
        file = enginePath();
    else if (const QString name = path.section(QLatin1Char('/'), 1); path.startsWith(str("samples/")) && m_samples.contains(name)) {
        auto *b = new QBuffer(parent);
        b->setData(m_samples.value(name));
        b->open(QIODevice::ReadOnly);
        return b;
    } else if (path.startsWith(str("voices/"))) {
        for (const char *ending : { ".onnx", ".json" })
            if (name.endsWith(str(ending)) && m_installed.contains(name.chopped(5)))
                file = fileOf(name.chopped(5), ending);
    }
    if (file.isEmpty())
        return nullptr;
    auto *f = new QFile(file, parent);
    if (f->open(QIODevice::ReadOnly))
        return f;
    delete f;
    return nullptr;
}

int Speech::idleSeconds() const
{
    bool ok = false;
    const int seconds = qEnvironmentVariableIntValue("HERMOD_SPEECH_IDLE", &ok);
    return ok && seconds > 0 ? seconds : 120;
}

QString Speech::pageScript() const
{
    static const QString script = [] {
        QFile f(str(":/speech/page.js"));
        return f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.readAll()) : QString();
    }();
    return script;
}
