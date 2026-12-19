#include "translator.h"

#include "langguess.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QPointer>
#include <QRegularExpression>
#include <QSaveFile>
#include <QThreadPool>
#include <QWebEngineUrlRequestJob>
#include <QWebEngineUrlScheme>
#include <QWebEngineUrlSchemeHandler>
#include <QWebEngineUrlRequestInfo>
#include <QWebEngineUrlRequestInterceptor>
#include <QtWebEngineQuick/QQuickWebEngineProfile>

#include <algorithm>
#include <cerrno>
#include <csignal>
#include <zstd.h>

namespace {

QString str(const char *s) { return QString::fromUtf8(s); }

constexpr const char *scheme = "hermod-translate";
// Mozilla's store of Firefox's language files ("Remote Settings").
constexpr const char *store = "https://firefox.settings.services.mozilla.com/v1/buckets/main/collections/translations-models-v2/records";
constexpr const char *storeFiles = "https://firefox-settings-attachments.cdn.mozilla.net/";
// The engine, bergamot-translator 3.0 (MPL-2.0). A program, so it's this very
// file or none; data/translate/bergamot.js belongs to it.
constexpr const char *engineLocation = "main-workspace/translations-wasm/05082c31-aee8-4249-9e01-c1865afd7520.wasm";
constexpr const char *engineSha = "a3a89d9ad0a4ed8f27bf3e403701b23f5709816f6376438503f2fa5b0182c2dc";
constexpr qint64 engineSize = 4960506;

constexpr qint64 largest = 400LL * 1024 * 1024;
const char *const types[] = { "model", "lex", "vocab", "srcvocab", "trgvocab" };

bool isType(const QString &type)
{
    return std::any_of(std::begin(types), std::end(types), [&](const char *t) { return type == str(t); });
}
bool isCode(const QString &code)
{
    static const QRegularExpression shape(str("^[a-z]{2,3}(-[A-Z][a-z]{3})?$"));
    return shape.match(code).hasMatch();
}
bool isHash(const QByteArray &hash)
{
    static const QRegularExpression shape(str("^[0-9a-f]{64}$"));
    return shape.match(QString::fromLatin1(hash)).hasMatch();
}
QByteArray sha(const QByteArray &data) { return QCryptographicHash::hash(data, QCryptographicHash::Sha256).toHex(); }

// Where a model is put together, apart for each Hermod running.
QString building(const QString &folder, const QString &pair)
{
    return folder + str("/new-%1-").arg(QCoreApplication::applicationPid()) + pair;
}

qint64 sizeOf(const QString &folder)
{
    qint64 bytes = 0;
    for (QDirIterator it(folder, QDir::Files); it.hasNext();)
        bytes += it.nextFileInfo().size();
    return bytes;
}

class Handler : public QWebEngineUrlSchemeHandler
{
public:
    explicit Handler(const Translator *translator) : QWebEngineUrlSchemeHandler(const_cast<Translator *>(translator)), m_translator(translator) {}
    void requestStarted(QWebEngineUrlRequestJob *job) override
    {
        const QString path = job->requestUrl().path();
        const QString file = job->requestMethod() == "GET" ? m_translator->fileFor(path) : QString();
        auto *f = file.isEmpty() ? nullptr : new QFile(file, job);
        if (!f || !f->open(QIODevice::ReadOnly)) {
            job->fail(QWebEngineUrlRequestJob::UrlNotFound);
            return;
        }
        job->setAdditionalResponseHeaders({ { "Content-Security-Policy", "default-src 'none'; script-src 'self' 'wasm-unsafe-eval'; worker-src 'self'; connect-src 'self'" } });
        job->reply(path.endsWith(str(".html")) ? "text/html; charset=utf-8" : path.endsWith(str(".js")) ? "text/javascript; charset=utf-8"
                   : path.endsWith(str(".wasm")) ? "application/wasm" : "application/octet-stream", f);
    }

private:
    const Translator *m_translator;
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

qint64 Translator::Model::size() const
{
    qint64 sum = 0;
    for (const File &f : files)
        sum += f.size;
    return sum;
}

Translator::Translator(const QString &folder, QObject *parent)
    : QObject(parent), m_folder(folder), m_server(str(store)), m_files(str(storeFiles))
{
    // Tests have a store of their own, on this computer.
    const QUrl other(qEnvironmentVariable("HERMOD_TRANSLATE_STORE"));
    if (other.scheme() == str("http") && other.host() == str("127.0.0.1")) {
        m_server = other.toString() + str("/records");
        m_files = other.toString() + str("/files/");
    }
    QFile pairs(str(":/translate/pairs.txt"));
    if (pairs.open(QIODevice::ReadOnly))
        for (const QString &line : QString::fromUtf8(pairs.readAll()).split(QLatin1Char('\n'))) {
            const QStringList parts = line.split(QLatin1Char(' '));
            if (parts.size() == 3 && isCode(parts[0]) && isCode(parts[1]))
                m_sizes.insert(parts[0] + QLatin1Char('-') + parts[1], parts[2].toLongLong());
        }
    // What a Hermod that stopped half-way left behind.
    QDir here(m_folder);
    for (const QString &left : here.entryList({ str("new-*") }, QDir::Dirs)) {
        const qint64 pid = left.section(QLatin1Char('-'), 1, 1).toLongLong();
        if (pid <= 0 || (::kill(pid_t(pid), 0) != 0 && errno == ESRCH))
            QDir(here.filePath(left)).removeRecursively();
    }
    look();
}

Translator::~Translator() { cancel(); }

void Translator::registerScheme()
{
    QWebEngineUrlScheme s(scheme);
    s.setSyntax(QWebEngineUrlScheme::Syntax::Host);
    s.setFlags(QWebEngineUrlScheme::SecureScheme | QWebEngineUrlScheme::CorsEnabled | QWebEngineUrlScheme::FetchApiAllowed);
    QWebEngineUrlScheme::registerScheme(s);
}

void Translator::attach(QObject *profile)
{
    auto *p = qobject_cast<QQuickWebEngineProfile *>(profile);
    if (!p || p->urlSchemeHandler(scheme))
        return;
    p->installUrlSchemeHandler(scheme, new Handler(this));
    p->setUrlRequestInterceptor(new OnlyOwn(this));
}

// The models here: a folder for each pair, "de-en".
void Translator::look()
{
    m_installed.clear();
    const QDir models(m_folder + str("/models"));
    for (const QString &pair : models.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        const QString path = models.filePath(pair);
        const auto there = [&](const char *type) { return QFile::exists(path + QLatin1Char('/') + str(type)); };
        if (there("model") && (there("vocab") || (there("srcvocab") && there("trgvocab"))))
            m_installed.insert(pair, sizeOf(path));
    }
    ++m_version;
    emit changed();
}

bool Translator::hasEngine() const { return QFileInfo(m_folder + str("/engine-") + QString::fromLatin1(engineHash().left(12)) + str(".wasm")).isFile(); }

QByteArray Translator::engineHash() { return engineSha; }

bool Translator::knows(const QString &code) const
{
    return code == str("en") || (m_sizes.contains(code + str("-en")) && m_sizes.contains(str("en-") + code));
}

QString Translator::name(const QString &code) const
{
    if (code == str("zh-Hans"))
        return str("Chinese (Simplified)");
    if (code == str("zh-Hant"))
        return str("Chinese (Traditional)");
    if (code == str("nb"))
        return str("Norwegian");
    if (code == str("tl"))
        return str("Filipino");
    const QLocale::Language language = QLocale::codeToLanguage(code);
    return language == QLocale::AnyLanguage ? code : QLocale::languageToString(language);
}

QVariantList Translator::languages() const
{
    QStringList codes = { str("en") };
    for (auto it = m_sizes.cbegin(); it != m_sizes.cend(); ++it)
        if (it.key().endsWith(str("-en")) && knows(it.key().chopped(3)))
            codes += it.key().chopped(3);
    QVariantList out;
    for (const QString &code : std::as_const(codes)) {
        const QString in = code + str("-en"), back = str("en-") + code;
        out += QVariantMap { { str("code"), code }, { str("name"), name(code) },
                             { str("installed"), m_installed.value(in) + m_installed.value(back) },
                             { str("size"), m_sizes.value(in) + m_sizes.value(back) } };
    }
    std::sort(out.begin(), out.end(), [](const QVariant &a, const QVariant &b) {
        return QString::localeAwareCompare(a.toMap().value(str("name")).toString(), b.toMap().value(str("name")).toString()) < 0;
    });
    return out;
}

QString Translator::systemLanguage() const
{
    for (const QString &tag : QLocale::system().uiLanguages())
        if (const QString code = plainLanguage(tag); knows(code))
            return code;
    return str("en");
}

QString Translator::languageOf(const QString &text, const QString &declared) const
{
    const QString guess = guessLanguage(text), said = plainLanguage(declared);
    if (guess.isEmpty() || guess == said)
        return said;
    // Too alike to tell apart by a few words: what the page says counts.
    for (const QStringList &alike : { QStringList { str("hr"), str("bs"), str("sr") }, QStringList { str("id"), str("ms") },
                                      QStringList { str("nb"), str("da") }, QStringList { str("gl"), str("pt") },
                                      QStringList { str("zh-Hans"), str("zh-Hant") } })
        if (alike.contains(guess) && alike.contains(said))
            return said;
    return guess;
}

bool Translator::speaks(const QString &code) const
{
    const auto base = [](const QString &c) { return c.section(QLatin1Char('-'), 0, 0); };
    const QStringList tags = QLocale::system().uiLanguages();
    return std::any_of(tags.cbegin(), tags.cend(), [&](const QString &tag) { return base(plainLanguage(tag)) == base(code); });
}

QStringList Translator::steps(const QString &from, const QString &to) const
{
    if (from == to || !knows(from) || !knows(to))
        return {};
    const QString direct = from + QLatin1Char('-') + to;
    if (m_sizes.contains(direct))
        return { direct };
    return { from + str("-en"), str("en-") + to };
}

QVariantMap Translator::route(const QString &from, const QString &to) const
{
    const QStringList pairs = steps(from, to);
    qint64 missing = 0;
    bool ready = !pairs.isEmpty();
    for (const QString &pair : pairs)
        if (!m_installed.contains(pair)) {
            missing += m_sizes.value(pair);
            ready = false;
        }
    if (!hasEngine()) {
        missing += engineSize;
        ready = false;
    }
    return { { str("possible"), !pairs.isEmpty() }, { str("steps"), pairs }, { str("ready"), ready }, { str("missing"), pairs.isEmpty() ? 0 : missing } };
}

QHash<QString, Translator::Model> Translator::parseList(const QByteArray &json)
{
    static const QRegularExpression place(str("^main-workspace/[A-Za-z0-9_-]+/[A-Za-z0-9_-]+(\\.[A-Za-z0-9]+)*$"));
    // The files of each pair, by version.
    QHash<QString, QHash<QString, Model>> all;
    for (const QJsonValue &v : QJsonDocument::fromJson(json).object().value(str("data")).toArray()) {
        const QJsonObject r = v.toObject(), file = r.value(str("attachment")).toObject();
        // Some are for phones, or being tried out.
        const QString only = r.value(str("filter_expression")).toString();
        if (!only.isEmpty() && only != str("env.appinfo.OS != 'Android'"))
            continue;
        Model m;
        m.from = r.value(str("sourceLanguage")).toString();
        m.to = r.value(str("targetLanguage")).toString();
        m.version = r.value(str("version")).toString();
        File f;
        f.type = r.value(str("fileType")).toString();
        f.location = file.value(str("location")).toString();
        f.hash = file.value(str("hash")).toString().toLatin1();
        f.unpackedHash = r.value(str("decompressedHash")).toString().toLatin1();
        f.size = file.value(str("size")).toInteger();
        f.unpackedSize = r.value(str("decompressedSize")).toInteger();
        if (!isCode(m.from) || !isCode(m.to) || !isType(f.type) || !place.match(f.location).hasMatch() || !isHash(f.hash)
            || !isHash(f.unpackedHash) || f.size <= 0 || f.size > largest || f.unpackedSize <= 0 || f.unpackedSize > largest)
            continue;
        Model &into = all[m.from + QLatin1Char('-') + m.to][m.version];
        if (into.version.isEmpty())
            into = m;
        const bool twice = std::any_of(into.files.cbegin(), into.files.cend(), [&](const File &x) { return x.type == f.type; });
        if (!twice)
            into.files += f;
    }
    const auto number = [](const QString &version) {
        const QStringList p = version.split(QLatin1Char('.'));
        return p.value(0).toInt() * 1000 + p.value(1).toInt();
    };
    QHash<QString, Model> out;
    for (auto pair = all.cbegin(); pair != all.cend(); ++pair)
        for (const Model &m : *pair) {
            const auto has = [&](const char *type) {
                return std::any_of(m.files.cbegin(), m.files.cend(), [&](const File &f) { return f.type == str(type); });
            };
            if (!has("model") || !(has("vocab") || (has("srcvocab") && has("trgvocab"))))
                continue;
            if (!out.contains(pair.key()) || number(out.value(pair.key()).version) < number(m.version))
                out.insert(pair.key(), m);
        }
    return out;
}

QByteArray Translator::unpack(const QByteArray &packed, qint64 size)
{
    if (size <= 0 || size > largest)
        return QByteArray();
    QByteArray out(size, Qt::Uninitialized);
    const size_t n = ZSTD_decompress(out.data(), size_t(out.size()), packed.constData(), size_t(packed.size()));
    return ZSTD_isError(n) || qint64(n) != size ? QByteArray() : out;
}

// ---- fetching

QNetworkReply *Translator::get(const QUrl &url)
{
    if (!m_network) {
        m_network = new QNetworkAccessManager(this);
        m_network->setRedirectPolicy(QNetworkRequest::NoLessSafeRedirectPolicy);
    }
    QNetworkRequest request(url);
    request.setTransferTimeout(60000);
    request.setHeader(QNetworkRequest::UserAgentHeader, str("Hermod/") + QCoreApplication::applicationVersion());
    request.setAttribute(QNetworkRequest::CookieLoadControlAttribute, QNetworkRequest::Manual);
    request.setAttribute(QNetworkRequest::CookieSaveControlAttribute, QNetworkRequest::Manual);
    return m_network->get(request);
}

void Translator::prepare(const QString &from, const QString &to)
{
    // Another profile may have fetched or removed some.
    if (!m_progress.value(str("active")).toBool())
        look();
    const QVariantMap way = route(from, to);
    if (!way.value(str("possible")).toBool()) {
        emit failed(from, to, str("This language can't be translated"));
        return;
    }
    if (way.value(str("ready")).toBool()) {
        emit prepared(from, to);
        return;
    }
    if (m_progress.value(str("active")).toBool()) {
        if (from != m_from || to != m_to)
            emit failed(from, to, str("Another language is being fetched. Try again when it's done."));
        return;
    }
    m_from = from;
    m_to = to;
    ++m_run;
    m_progress = { { str("active"), true }, { str("language"), from == str("en") ? to : from }, { str("received"), 0 },
                   { str("total"), way.value(str("missing")) } };
    emit downloadChanged();
    if (m_models.isEmpty())
        fetchList();
    else
        fetchFiles();
}

void Translator::fetchList()
{
    m_listReply = get(QUrl(m_server));
    connect(m_listReply, &QNetworkReply::downloadProgress, this, [reply = m_listReply](qint64 received, qint64) {
        if (received > 16 * 1024 * 1024)
            reply->abort();
    });
    connect(m_listReply, &QNetworkReply::finished, this, [this, reply = m_listReply] {
        reply->deleteLater();
        if (reply != m_listReply)
            return;
        m_listReply = nullptr;
        const QByteArray json = reply->error() == QNetworkReply::NoError ? reply->readAll() : QByteArray();
        m_models = parseList(json);
        if (m_models.isEmpty()) {
            finish(reply->error() == QNetworkReply::NoError ? str("Mozilla's list of languages couldn't be read")
                                                            : str("Mozilla's language store can't be reached"));
            return;
        }
        // The list in Hermod may have aged.
        m_sizes.clear();
        for (auto it = m_models.cbegin(); it != m_models.cend(); ++it)
            m_sizes.insert(it.key(), it->size());
        ++m_version;
        emit changed();
        fetchFiles();
    });
}

void Translator::fetchFiles()
{
    m_jobs.clear();
    for (const QString &pair : steps(m_from, m_to)) {
        if (m_installed.contains(pair))
            continue;
        for (const File &f : m_models.value(pair).files)
            m_jobs += Job { pair, f, building(m_folder, pair) + QLatin1Char('/') + f.type, 0, nullptr };
    }
    if (steps(m_from, m_to).isEmpty()) {
        finish(str("This language can't be translated"));
        return;
    }
    if (!hasEngine()) {
        File engine;
        engine.location = str(engineLocation);
        engine.hash = engineSha;
        engine.size = engineSize;
        m_jobs += Job { QString(), engine, m_folder + str("/engine-") + QString::fromLatin1(engineHash().left(12)) + str(".wasm"), 0, nullptr };
    }
    if (m_jobs.isEmpty()) {
        finish(QString());
        return;
    }
    m_left = int(m_jobs.size());
    progress();
    const int run = m_run;
    for (int i = 0; i < m_jobs.size() && run == m_run; ++i) {
        QNetworkReply *reply = get(QUrl(m_files + m_jobs[i].file.location));
        m_jobs[i].reply = reply;
        connect(reply, &QNetworkReply::downloadProgress, this, [this, i, run, reply](qint64 received, qint64) {
            if (run != m_run)
                return;
            // Never more than it says it is.
            if (received > m_jobs[i].file.size) {
                reply->abort();
                return;
            }
            m_jobs[i].received = received;
            progress();
        });
        connect(reply, &QNetworkReply::finished, this, [this, i, run, reply] {
            reply->deleteLater();
            if (run != m_run)
                return;
            m_jobs[i].reply = nullptr;
            if (reply->error() != QNetworkReply::NoError) {
                finish(str("The download stopped. Try again later."));
                return;
            }
            got(i, reply->readAll());
        });
    }
}

// Checked, unpacked and written out of the way of the windows.
void Translator::got(int index, const QByteArray &data)
{
    const Job job = m_jobs.at(index);
    const int run = m_run;
    QThreadPool::globalInstance()->start([self = QPointer<Translator>(this), job, data, run] {
        QString problem;
        QByteArray file;
        if (data.size() != job.file.size || sha(data) != job.file.hash) {
            problem = str("A file wasn't what it should be, so it wasn't kept. Try again later.");
        } else if (!job.file.unpackedHash.isEmpty()) {
            file = unpack(data, job.file.unpackedSize);
            if (file.isEmpty() || sha(file) != job.file.unpackedHash)
                problem = str("A file wasn't what it should be, so it wasn't kept. Try again later.");
        } else {
            file = data;
        }
        if (problem.isEmpty()) {
            QDir().mkpath(QFileInfo(job.target).path());
            QSaveFile out(job.target);
            if (!out.open(QIODevice::WriteOnly) || out.write(file) != file.size() || !out.commit())
                problem = str("The language couldn't be saved. Is the disk full?");
        }
        QMetaObject::invokeMethod(qApp, [self, run, problem] {
            if (!self || run != self->m_run)
                return;
            if (!problem.isEmpty())
                self->finish(problem);
            else if (--self->m_left == 0)
                self->finish(QString());
        });
    });
}

void Translator::progress()
{
    qint64 received = 0, total = 0;
    for (const Job &job : std::as_const(m_jobs)) {
        received += job.received;
        total += job.file.size;
    }
    m_progress.insert(str("received"), received);
    m_progress.insert(str("total"), total);
    emit downloadChanged();
}

// The end of it: complete models take their place, anything else goes.
void Translator::finish(const QString &problem)
{
    ++m_run;
    const QString from = m_from, to = m_to;
    QSet<QString> pairs;
    for (const Job &job : std::as_const(m_jobs)) {
        if (job.reply)
            job.reply->abort();
        if (!job.pair.isEmpty())
            pairs += job.pair;
    }
    m_jobs.clear();
    QString trouble = problem;
    for (const QString &pair : std::as_const(pairs)) {
        const QString fresh = building(m_folder, pair), place = m_folder + str("/models/") + pair;
        QDir().mkpath(m_folder + str("/models"));
        // Another profile may have fetched it meanwhile: either will do.
        look();
        if (problem.isEmpty() && !m_installed.contains(pair))
            QDir(place).removeRecursively();
        if (problem.isEmpty() && !QFile::exists(place) && !QDir().rename(fresh, place))
            trouble = str("The language couldn't be saved. Is the disk full?");
        QDir(fresh).removeRecursively();
    }
    m_progress = { { str("active"), false } };
    emit downloadChanged();
    look();
    if (trouble.isEmpty())
        emit prepared(from, to);
    else
        emit failed(from, to, trouble);
}

void Translator::cancel()
{
    if (!m_progress.value(str("active")).toBool())
        return;
    if (QNetworkReply *reply = std::exchange(m_listReply, nullptr))
        reply->abort();
    ++m_run;
    const QString from = m_from, to = m_to;
    for (const Job &job : std::as_const(m_jobs)) {
        if (job.reply)
            job.reply->abort();
        if (!job.pair.isEmpty())
            QDir(building(m_folder, job.pair)).removeRecursively();
    }
    m_jobs.clear();
    m_progress = { { str("active"), false } };
    emit downloadChanged();
    emit failed(from, to, QString());
}

void Translator::remove(const QString &code)
{
    if (!isCode(code))
        return;
    for (const QString &pair : { code + str("-en"), str("en-") + code })
        QDir(m_folder + str("/models/") + pair).removeRecursively();
    look();
}

// ---- the engine's page

QString Translator::fileFor(const QString &path) const
{
    static const QSet<QString> own = { str("engine.html"), str("engine.js"), str("worker.js"), str("bergamot.js") };
    const QString name = path.mid(1);
    if (name == str("worker.js")) {
        // Tests put one in its place that needs no models.
        const QString other = qEnvironmentVariable("HERMOD_TRANSLATE_WORKER");
        if (!other.isEmpty())
            return other;
    }
    if (own.contains(name))
        return str(":/translate/") + name;
    if (name == str("qwebchannel.js"))
        return str(":/qtwebchannel/qwebchannel.js");
    if (name == str("engine.wasm"))
        return hasEngine() ? m_folder + str("/engine-") + QString::fromLatin1(engineHash().left(12)) + str(".wasm") : QString();
    // models/de-en/vocab
    const QStringList parts = name.split(QLatin1Char('/'));
    if (parts.size() == 3 && parts[0] == str("models") && m_installed.contains(parts[1]) && isType(parts[2])) {
        const QString file = m_folder + QLatin1Char('/') + name;
        return QFile::exists(file) ? file : QString();
    }
    return QString();
}

int Translator::idleSeconds() const
{
    bool ok = false;
    const int seconds = qEnvironmentVariableIntValue("HERMOD_TRANSLATE_IDLE", &ok);
    return ok && seconds > 0 ? seconds : 180;
}

QString Translator::pageScript() const
{
    static const QString script = [] {
        QFile f(str(":/translate/page.js"));
        return f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.readAll()) : QString();
    }();
    return script;
}
