#include "sync.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QFileSystemWatcher>
#include <QJsonDocument>
#include <QMessageAuthenticationCode>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QSysInfo>
#include <QTimer>

#include "gnawire.h"

namespace {

QString str(const char *s) { return QString::fromLatin1(s); }

constexpr qint64 second = 1000;
constexpr qint64 minute = 60 * second;

QByteArray hashOf(const QJsonObject &o)
{
    return QCryptographicHash::hash(QJsonDocument(o).toJson(QJsonDocument::Compact), QCryptographicHash::Sha256);
}

} // namespace

SyncWorker::SyncWorker(const QString &databaseFile, const QString &passwords, const QString &backups, SecretSource secret, double pace)
    : m_databaseFile(databaseFile), m_passwordsFile(passwords), m_backups(backups), m_secret(std::move(secret)), m_pace(pace)
{
}

SyncWorker::~SyncWorker()
{
    m_data.reset();
    m_logins.reset();
    for (const QString &connection : { m_connection, m_loginsConnection }) {
        if (connection.isEmpty())
            continue;
        QSqlDatabase::database(connection, false).close();
        QSqlDatabase::removeDatabase(connection);
    }
}

// What's asked while a server is being waited for has to wait too.
void SyncWorker::run(std::function<void()> what)
{
    if (m_busy) {
        m_later.append(std::move(what));
        return;
    }
    m_busy = true;
    what();
    while (!m_later.isEmpty() && !quitting())
        m_later.takeFirst()();
    m_busy = false;
}

bool SyncWorker::openData(bool create)
{
    if (m_data)
        return true;
    if (m_connection.isEmpty()) {
        m_connection = str("hermod-sync-%1").arg(quintptr(this), 0, 16);
        QSqlDatabase db = QSqlDatabase::addDatabase(str("QSQLITE"), m_connection);
        db.setDatabaseName(m_databaseFile);
        db.setConnectOptions(str("QSQLITE_BUSY_TIMEOUT=10000"));
    }
    QSqlDatabase db = QSqlDatabase::database(m_connection, false);
    if (!db.isOpen() && !db.open())
        return false;
    // The database stays as it was for who never uses this.
    if (!create && !db.tables().contains(str("sync_settings")))
        return false;
    m_data = std::make_unique<SyncData>(m_connection, m_backups);
    return true;
}

bool SyncWorker::openKeys(bool create, QString *problem)
{
    if (m_settingsKey.isEmpty()) {
        const QByteArray secret = m_secret(create, problem);
        if (secret.isEmpty()) {
            if (problem->isEmpty())
                *problem = str("The keyring didn't give Hermod's key.");
            return false;
        }
        m_hermodSecret = secret;
        m_settingsKey = QMessageAuthenticationCode::hash("hermod sync: settings", secret, QCryptographicHash::Sha256);
    }
    if (!m_keys.isValid() && !create) {
        m_code = openSecret(m_data->setting(str("code")));
        m_keys = SyncWire::keysOf(m_code);
        if (!m_keys.isValid()) {
            *problem = str("The keyring has another key than the one sync was set up with. Stop syncing, and join again with your code.");
            return false;
        }
    }
    if (m_data)
        m_data->setKeys(m_keys);
    return true;
}

// The saved passwords have a database of their own.
bool SyncWorker::openLoginsFile()
{
    if (m_loginsConnection.isEmpty()) {
        m_loginsConnection = str("hermod-sync-logins-%1").arg(quintptr(this), 0, 16);
        QSqlDatabase db = QSqlDatabase::addDatabase(str("QSQLITE"), m_loginsConnection);
        db.setDatabaseName(m_passwordsFile);
        db.setConnectOptions(str("QSQLITE_BUSY_TIMEOUT=10000"));
    }
    QSqlDatabase db = QSqlDatabase::database(m_loginsConnection, false);
    return !m_passwordsFile.isEmpty() && (db.isOpen() || db.open()) && db.tables().contains(str("logins"));
}

bool SyncWorker::openLogins(QString *problem)
{
    if (!m_data->wantsPasswords()) {
        m_logins.reset();
        return true;
    }
    if (!openLoginsFile()) {
        *problem = str("The saved passwords can't be opened.");
        return false;
    }
    if (!m_logins)
        m_logins = std::make_unique<SyncLogins>(m_loginsConnection, m_hermodSecret, m_keys.names);
    if (!m_logins->isReady()) {
        *problem = m_logins->begin();
        m_data->readAgain();
    }
    return problem->isEmpty();
}

void SyncWorker::endLogins()
{
    m_logins.reset();
    if (openLoginsFile())
        SyncLogins::end(m_loginsConnection);
}

QByteArray SyncWorker::sealSecret(const QString &text) const
{
    return GnaWire::seal(m_settingsKey, { {}, text.toUtf8() }, "hermod sync settings").toBase64();
}

QString SyncWorker::openSecret(const QString &sealed) const
{
    GnaWire::Packet packet;
    return GnaWire::open(m_settingsKey, QByteArray::fromBase64(sealed.toLatin1()), "hermod sync settings", &packet) ? QString::fromUtf8(packet.body) : QString();
}

SyncPlace::Settings SyncWorker::settingsOf(const QVariantMap &place)
{
    return { place.value(str("kind")).toString(), place.value(str("address")).toString(), place.value(str("user")).toString().trimmed(),
             place.value(str("password")).toString() };
}

std::unique_ptr<SyncPlace> SyncWorker::place(QString *problem) const
{
    return SyncPlace::make({ m_data->setting(str("kind")), m_data->setting(str("address")), m_data->setting(str("user")),
                             openSecret(m_data->setting(str("password"))) }, problem);
}

// ---- setting it up

void SyncWorker::open()
{
    run([this] {
        m_timer = new QTimer(this);
        m_timer->setSingleShot(true);
        connect(m_timer, &QTimer::timeout, this, [this] { run([this] { round(); }); });
        openData(false);
        report();
        // Pages the user asked for come first.
        if (on()) {
            watch();
            wake(3 * second);
        }
    });
}

void SyncWorker::look(const QVariantMap &where)
{
    run([this, where] {
        QString problem;
        bool found = false;
        if (const auto there = SyncPlace::make(settingsOf(where), &problem))
            problem = there->look(&found).text;
        emit looked({ { str("found"), found }, { str("problem"), problem } });
    });
}

void SyncWorker::start(const QVariantMap &where, const QString &typed)
{
    run([this, where, typed] {
        const auto fail = [this](const QString &problem) {
            m_code.clear();
            m_keys = {};
            emit begun(problem);
            report();
        };
        if (!openData(true))
            return fail(str("Hermod's database can't be opened."));
        if (on())
            return fail(str("Sync is on already."));
        QString problem;
        SyncPlace::Settings settings = settingsOf(where);
        const auto there = SyncPlace::make(settings, &problem);
        bool found = false;
        if (there)
            problem = there->look(&found).text;
        if (!problem.isEmpty())
            return fail(problem);
        settings.address = there->address();

        // What's there may be another sync's, or a new one's.
        const bool joining = !typed.trimmed().isEmpty();
        QList<SyncPlace::File> files;
        if (found)
            problem = there->list(&files).text;
        if (!problem.isEmpty())
            return fail(problem);
        files.removeIf([](const SyncPlace::File &f) { return !f.name.endsWith(QLatin1String("-state")); });
        if (joining && files.isEmpty())
            return fail(str("There's no sync in that place. Choose the place your other computer uses, or start a new sync without a code."));
        if (!joining && !files.isEmpty())
            return fail(str("There's a sync in that place already. Type its code to join it, or choose another place."));
        m_code = joining ? SyncWire::tidyCode(typed) : SyncWire::newCode();
        m_keys = SyncWire::keysOf(m_code);
        if (!m_keys.isValid())
            return fail(str("That isn't a whole code, or there's a typing mistake in it."));
        if (joining) {
            bool fits = false;
            for (const SyncPlace::File &f : std::as_const(files)) {
                QByteArray sealed;
                QJsonObject content;
                const SyncPlace::Trouble t = there->get(f.name, &sealed);
                if (t.wrong() && !t.missing)
                    return fail(t.text);
                fits = fits || SyncWire::unpack(m_keys, f.name, sealed, &content);
                if (fits)
                    break;
            }
            if (!fits)
                return fail(str("That code is for another sync, not the one in that place."));
        }
        // The code is kept like saved passwords are.
        m_settingsKey.clear();
        if (!openKeys(true, &problem))
            return fail(str("Hermod keeps the code in the desktop's keyring. ") + problem);
        if (!found)
            problem = there->create().text;
        if (!problem.isEmpty())
            return fail(problem);

        m_data->begin(joining);
        m_data->set(str("kind"), settings.kind);
        m_data->set(str("address"), settings.address);
        m_data->set(str("user"), settings.user);
        m_data->set(str("password"), QString::fromLatin1(sealSecret(settings.password)));
        m_data->set(str("code"), QString::fromLatin1(sealSecret(m_code)));
        if (m_data->setting(str("name")).isEmpty())
            m_data->set(str("name"), QSysInfo::machineHostName());
        m_data->set(str("last"), QString());
        m_data->set(str("on"), str("1"));
        m_left.clear();
        m_failures = 0;
        m_locked = false;
        emit begun(QString());
        watch();
        round();
    });
}

void SyncWorker::stop(bool everywhere)
{
    run([this, everywhere] {
        if (!on())
            return;
        m_state = str("busy");
        report();
        QString problem;
        QList<SyncPlace::File> files;
        if (openKeys(false, &problem)) {
            if (const auto there = place(&problem)) {
                problem = there->list(&files).text;
                const QString mine = m_data->me() + QLatin1Char('-');
                for (const SyncPlace::File &f : std::as_const(files))
                    if (problem.isEmpty() && (everywhere || f.name.startsWith(mine)))
                        problem = there->remove(f.name).text;
                if (problem.isEmpty() && everywhere)
                    problem = there->removeAll().text;
            }
        }
        // Deleting everything is a promise; stopping here always works.
        if (everywhere && !problem.isEmpty()) {
            m_state = str("problem");
            m_problem = str("Nothing was stopped, because not everything could be deleted. ") + problem;
            report();
            return;
        }
        leave(QString());
    });
}

void SyncWorker::leave(const QString &why)
{
    if (m_data->wantsPasswords())
        endLogins();
    m_data->end();
    m_code.clear();
    m_keys = {};
    m_state.clear();
    m_problem.clear();
    m_left = why;
    m_timer->stop();
    watch();
    report();
}

// ---- when

void SyncWorker::syncNow()
{
    if (m_waiting)
        return;
    m_waiting = true;
    run([this] {
        m_waiting = false;
        m_asked = true;
        round();
    });
}

void SyncWorker::changed(const QString &what)
{
    if (!on() || !m_timer)
        return;
    // "back": somebody's at the computer again. What the others did since?
    if (what == QLatin1String("back") && QDateTime::currentMSecsSinceEpoch() - m_data->setting(str("last")).toLongLong() < minute)
        return;
    wake(what == QLatin1String("items") ? 5 * second : what == QLatin1String("back") ? second : minute);
}

void SyncWorker::setTabs(const QVariantList &tabs)
{
    run([this, tabs] {
        if (!on() || !m_data->wantsTabs())
            return;
        QJsonArray list;
        for (const QVariant &v : tabs) {
            const QVariantMap t = v.toMap();
            const QString url = t.value(str("url")).toString();
            if (url.startsWith(QLatin1String("http://")) || url.startsWith(QLatin1String("https://")))
                list.append(QJsonArray { url, t.value(str("title")).toString() });
        }
        m_data->setTabs(list, QDateTime::currentMSecsSinceEpoch());
        wake(minute);
    });
}

// In that time at the latest.
void SyncWorker::wake(qint64 ms)
{
    const int wait = int(double(ms) / m_pace);
    if (m_timer && (!m_timer->isActive() || m_timer->remainingTime() > wait))
        m_timer->start(wait);
}

// A folder says when something in it changes; a server is asked now and then.
void SyncWorker::watch()
{
    delete m_watcher;
    m_watcher = nullptr;
    if (!on() || m_data->setting(str("kind")) != QLatin1String("folder"))
        return;
    m_watcher = new QFileSystemWatcher({ m_data->setting(str("address")) }, this);
    connect(m_watcher, &QFileSystemWatcher::directoryChanged, this, [this] { wake(2 * second); });
}

void SyncWorker::round()
{
    if (!on() || quitting() || (m_locked && !m_asked))
        return;
    m_state = str("busy");
    report();
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    m_locked = false;
    const QString problem = syncOnce(now);
    m_asked = false;
    if (quitting() || !on())
        return;
    m_problem = problem;
    m_state = problem.isEmpty() ? str("ok") : str("problem");
    if (problem.isEmpty()) {
        m_failures = 0;
        m_data->set(str("last"), QString::number(now));
        if (m_watcher && m_watcher->directories().isEmpty())
            watch();
        wake(5 * minute);
    } else {
        static constexpr int pauses[] = { 1, 2, 5, 15 };
        wake(pauses[std::min(m_failures++, 3)] * minute);
    }
    report();
}

// ---- once

// Is the file with this computer's id still the one it wrote? If Hermod's
// folder was copied to another computer, both would write it.
QString SyncWorker::checkOwn(SyncPlace &there, const QList<SyncPlace::File> &files, const QString &name)
{
    const auto file = std::find_if(files.begin(), files.end(), [&name](const SyncPlace::File &f) { return f.name == name; });
    if (file == files.end() || file->tag == m_data->setting(str("runTag")))
        return {};
    QByteArray sealed;
    const SyncPlace::Trouble t = there.get(name, &sealed);
    if (t.wrong())
        return t.missing ? QString() : t.text;
    QJsonObject content;
    if (!SyncWire::unpack(m_keys, name, sealed, &content)) {
        m_data->setWritten(name, {}); // cut short: written again
        return {};
    }
    const QString run = content.value(str("run")).toString();
    if (run == m_data->setting(str("run")) || run == m_data->setting(str("nextRun"))) {
        m_data->set(str("runTag"), file->tag);
        return {};
    }
    m_data->becomeAnother();
    m_data->set(str("name"), QSysInfo::machineHostName());
    m_data->set(str("runTag"), QString());
    return {};
}

QString SyncWorker::syncOnce(qint64 now)
{
    // Everything goes by the time. 2025-12-01: this is newer.
    if (now < 1764547200000)
        return str("This computer's clock is wrong, so sync waits.");
    QString problem;
    if (!openKeys(false, &problem)) {
        m_locked = true;
        return problem;
    }
    // Also while offline: so that it's known when something changed.
    problem = m_data->absorb(now);
    if (problem.isEmpty() && openLogins(&problem) && m_logins)
        problem = m_logins->absorb(now, m_data->me());
    if (!problem.isEmpty())
        return problem;
    const auto there = place(&problem);
    if (!there)
        return problem;
    QList<SyncPlace::File> files;
    problem = there->list(&files).text;
    if (problem.isEmpty())
        problem = checkOwn(*there, files, m_data->me() + str("-state"));
    if (!problem.isEmpty())
        return problem;

    // What the others wrote since the last time. A newer Hermod may read what
    // this one couldn't, so the tag has the version too.
    const QString version = QString::number(SyncWire::version) + QLatin1Char('|');
    const QString me = m_data->me();
    QStringList names;
    QList<SyncData::File> theirs;
    for (const SyncPlace::File &f : std::as_const(files)) {
        QString computer, kind;
        SyncWire::splitName(f.name, &computer, &kind);
        names.append(f.name);
        if (computer == me)
            continue;
        if (m_data->isRemoved(computer)) {
            there->remove(f.name);
            continue;
        }
        if (m_data->knownTag(f.name) == version + f.tag || f.size > SyncWire::largest)
            continue;
        QByteArray sealed;
        const SyncPlace::Trouble t = there->get(f.name, &sealed);
        if (t.missing)
            continue;
        if (t.wrong())
            return t.text;
        SyncData::File file { f.name, version + f.tag, {} };
        if (SyncWire::unpack(m_keys, f.name, sealed, &file.content) && kind == QLatin1String("state"))
            m_data->set(str("newer"), file.content.value(str("v")).toInt() > SyncWire::version ? str("1") : str("0"));
        theirs.append(file);
    }
    if (quitting())
        return {};
    // Passwords first: merge then notes the files as read.
    bool removedMe = false;
    const QList<QJsonObject> logins = m_data->loginsIn(theirs, now, &removedMe);
    if (m_logins && !removedMe) {
        const SyncLogins::Outcome stored = m_logins->merge(logins, now, me);
        if (!stored.error.isEmpty())
            return stored.error;
        if (stored.taken > 0)
            emit storedPasswords(stored.replaced);
    }
    const SyncData::Outcome outcome = m_data->merge(theirs, now);
    if (outcome.removedMe) {
        for (const SyncPlace::File &f : std::as_const(files))
            if (f.name.startsWith(me + QLatin1Char('-')))
                there->remove(f.name);
        leave(str("This computer was taken out of the sync on another one. Your bookmarks and history are still here."));
        return {};
    }
    if (!outcome.error.isEmpty())
        return outcome.error;
    if (outcome.bookmarks || outcome.reading || outcome.history)
        emit stored(outcome.bookmarks, outcome.reading, outcome.history);
    m_data->keepOnly(names);

    // This computer's files that changed.
    QMap<QString, QJsonObject> mine = m_data->files(now);
    if (m_logins)
        mine[me + str("-state")].insert(str("logins"), m_logins->content());
    for (auto it = mine.begin(); it != mine.end(); ++it) {
        const bool state = it.key().endsWith(QLatin1String("-state"));
        // The hash stays here unencrypted. With a key, it's no help in
        // guessing a password.
        QByteArray hash = hashOf(it.value());
        if (state && m_logins)
            hash = QMessageAuthenticationCode::hash(hash, m_settingsKey, QCryptographicHash::Sha256);
        // Once a day in any case, so that the others know it's still around.
        const bool due = state && now - m_data->setting(str("written")).toLongLong() > SyncData::day;
        if (m_data->written(it.key()) == hash && !due)
            continue;
        QJsonObject content = it.value();
        if (state) {
            const QString run = QString::fromLatin1(GnaWire::randomBytes(8).toHex());
            m_data->set(str("nextRun"), run);
            content.insert(str("run"), run);
            content.insert(str("seen"), double(now));
        }
        const SyncPlace::Trouble t = there->put(it.key(), SyncWire::pack(m_keys, it.key(), content));
        if (t.wrong())
            return t.text;
        m_data->setWritten(it.key(), hash);
        if (state) {
            m_data->set(str("run"), m_data->setting(str("nextRun")));
            m_data->set(str("written"), QString::number(now));
        }
    }
    const QStringList written = m_data->writtenNames();
    for (const QString &name : written) {
        if (mine.contains(name))
            continue;
        const SyncPlace::Trouble t = there->remove(name);
        if (t.wrong())
            return t.text;
        m_data->setWritten(name, {});
    }
    return {};
}

// ---- the rest

void SyncWorker::want(const QString &what, bool yes)
{
    run([this, what, yes] {
        if (!on() || (what != QLatin1String("bookmarks") && what != QLatin1String("history") && what != QLatin1String("tabs")
                      && what != QLatin1String("passwords")))
            return;
        // Without what was known of the sync it starts over, as if joining.
        if (what == QLatin1String("passwords"))
            endLogins();
        m_data->want(what, yes);
        report();
        wake(second);
    });
}

void SyncWorker::rename(const QString &name)
{
    run([this, name] {
        if (!on() || name.trimmed().isEmpty())
            return;
        m_data->set(str("name"), name.trimmed().left(60));
        report();
        wake(second);
    });
}

void SyncWorker::removeComputer(const QString &id)
{
    run([this, id] {
        if (!on() || id == m_data->me())
            return;
        m_data->removeComputer(id, QDateTime::currentMSecsSinceEpoch());
        report();
        round();
    });
}

void SyncWorker::restore(const QString &file)
{
    run([this, file] {
        const int count = m_data ? m_data->restore(file) : -1;
        if (count > 0) {
            emit stored(true, false, false);
            wake(second);
        }
        emit restored(count);
    });
}

void SyncWorker::report()
{
    QVariantMap out { { str("on"), on() }, { str("left"), m_left }, { str("backups"), m_data ? m_data->backups() : QVariantList() } };
    if (on()) {
        out.insert(str("state"), m_state);
        out.insert(str("problem"), m_problem);
        out.insert(str("last"), m_data->setting(str("last")).toDouble());
        for (const char *key : { "kind", "address", "user", "name" })
            out.insert(str(key), m_data->setting(str(key)));
        out.insert(str("code"), m_code);
        out.insert(str("bookmarks"), m_data->wantsBookmarks());
        out.insert(str("history"), m_data->wantsHistory());
        out.insert(str("tabs"), m_data->wantsTabs());
        out.insert(str("passwords"), m_data->wantsPasswords());
        out.insert(str("newer"), m_data->setting(str("newer")) == QLatin1String("1"));
        out.insert(str("computers"), m_data->computers());
    }
    emit info(out);
}

// ---- for QML

Sync::Sync(const QString &backups, SyncWorker::SecretSource secret, QObject *parent)
    : QObject(parent), m_backups(backups), m_secret(std::move(secret))
{
}

Sync::~Sync()
{
    // A server that's being waited for is let go: QThread::quit ends that loop too.
    m_thread.requestInterruption();
    m_thread.quit();
    m_thread.wait();
}

template<typename F> void Sync::ask(F &&what)
{
    if (m_worker)
        QMetaObject::invokeMethod(m_worker, std::forward<F>(what), Qt::QueuedConnection);
}

void Sync::open()
{
    if (m_worker)
        return;
    const double pace = qEnvironmentVariable("HERMOD_SYNC_PACE", str("1")).toDouble();
    m_worker = new SyncWorker(m_databaseFile, m_passwordsFile, m_backups, m_secret, pace >= 1 ? pace : 1);
    m_worker->moveToThread(&m_thread);
    connect(&m_thread, &QThread::finished, m_worker, &QObject::deleteLater);
    connect(m_worker, &SyncWorker::info, this, [this](const QVariantMap &info) {
        if (info == m_info)
            return;
        m_info = info;
        emit infoChanged();
    });
    connect(m_worker, &SyncWorker::looked, this, &Sync::looked);
    connect(m_worker, &SyncWorker::begun, this, &Sync::begun);
    connect(m_worker, &SyncWorker::stored, this, &Sync::stored);
    connect(m_worker, &SyncWorker::storedPasswords, this, &Sync::storedPasswords);
    connect(m_worker, &SyncWorker::restored, this, &Sync::restored);
    m_thread.start(QThread::LowPriority);
    ask([w = m_worker] { w->open(); });
}

void Sync::look(const QVariantMap &place) { ask([=, w = m_worker] { w->look(place); }); }
void Sync::start(const QVariantMap &place, const QString &code) { ask([=, w = m_worker] { w->start(place, code); }); }
void Sync::stop(bool everywhere) { ask([=, w = m_worker] { w->stop(everywhere); }); }
void Sync::syncNow() { ask([w = m_worker] { w->syncNow(); }); }
void Sync::want(const QString &what, bool yes) { ask([=, w = m_worker] { w->want(what, yes); }); }
void Sync::rename(const QString &name) { ask([=, w = m_worker] { w->rename(name); }); }
void Sync::removeComputer(const QString &id) { ask([=, w = m_worker] { w->removeComputer(id); }); }
void Sync::restore(const QString &file) { ask([=, w = m_worker] { w->restore(file); }); }
void Sync::changed(const QString &what)
{
    if (on())
        ask([=, w = m_worker] { w->changed(what); });
}
void Sync::setTabs(const QVariantList &tabs)
{
    if (on())
        ask([=, w = m_worker] { w->setTabs(tabs); });
}
