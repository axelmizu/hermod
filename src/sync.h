// The same bookmarks, reading list, history and open tabs (and passwords, if
// they're switched on) on somebody's computers, through a place they chose
// (SyncPlace). Off until it's set up. Everything is sealed with a code before
// it leaves this computer, so the place can't read it. What to keep from whom is SyncData's and, for
// passwords, SyncLogins'; this is when.
//
// Sync is for the pages of Hermod itself (QML). The work is done in a thread
// of its own by SyncWorker, since it waits for disks and servers.
#pragma once

#include <functional>
#include <memory>

#include <QObject>
#include <QThread>
#include <QVariantList>
#include <QVariantMap>

#include "syncdata.h"
#include "synclogins.h"
#include "syncplace.h"

class QFileSystemWatcher;
class QTimer;

class SyncWorker : public QObject
{
    Q_OBJECT
public:
    // secret gives the keyring's secret for Hermod (SafeStorage::hermodSecret;
    // a test passes a made-up one). pace: how many times faster than usual.
    using SecretSource = std::function<QByteArray(bool create, QString *error)>;
    // passwords: the file with the saved passwords.
    SyncWorker(const QString &databaseFile, const QString &passwords, const QString &backups, SecretSource secret, double pace = 1);
    ~SyncWorker() override;

public slots:
    void open();
    void look(const QVariantMap &place);
    void start(const QVariantMap &place, const QString &code);
    // everywhere: deletes what all computers have there, too.
    void stop(bool everywhere);
    void syncNow();
    // "items" (bookmarks, the reading list) or "pages" changed here, or the
    // user is "back".
    void changed(const QString &what);
    void setTabs(const QVariantList &tabs);
    void want(const QString &what, bool yes);
    void rename(const QString &name);
    void removeComputer(const QString &id);
    void restore(const QString &file);

signals:
    void info(const QVariantMap &info);
    void looked(const QVariantMap &result);  // { found, problem }
    void begun(const QString &problem);
    void stored(bool bookmarks, bool reading, bool history);
    // Logins were added, changed or deleted here; replaced: of how many
    // another password or the only one was put aside (Passwords::replaced).
    void storedPasswords(int replaced);
    void restored(int count);

private:
    void run(std::function<void()> what);
    bool openData(bool create);
    bool openKeys(bool create, QString *problem);
    bool openLogins(QString *problem);
    void endLogins();
    bool openLoginsFile();
    QByteArray sealSecret(const QString &text) const;
    QString openSecret(const QString &sealed) const;
    bool on() const { return m_data && m_data->setting(QStringLiteral("on")) == QLatin1String("1"); }
    std::unique_ptr<SyncPlace> place(QString *problem) const;
    static SyncPlace::Settings settingsOf(const QVariantMap &place);

    void round();
    // One try; what went wrong, or "".
    QString syncOnce(qint64 now);
    QString checkOwn(SyncPlace &place, const QList<SyncPlace::File> &files, const QString &name);
    void wake(qint64 ms);
    void leave(const QString &why);
    void report();
    void watch();
    bool quitting() const { return QThread::currentThread()->isInterruptionRequested(); }

    QString m_databaseFile;
    QString m_passwordsFile;
    QString m_backups;
    QString m_connection;
    QString m_loginsConnection;
    SecretSource m_secret;
    double m_pace;
    std::unique_ptr<SyncData> m_data;
    std::unique_ptr<SyncLogins> m_logins; // while passwords are synced
    QByteArray m_hermodSecret;
    QByteArray m_settingsKey;
    SyncWire::Keys m_keys;
    QString m_code;
    QTimer *m_timer = nullptr;
    QFileSystemWatcher *m_watcher = nullptr;
    QString m_state;   // "", "busy", "ok", "problem"
    QString m_problem;
    QString m_left;    // why it ended by itself
    int m_failures = 0;
    bool m_asked = false;    // the user did, so the keyring may ask for its password
    bool m_locked = false;   // the keyring stayed locked: it's not asked again by itself
    bool m_busy = false;
    bool m_waiting = false; // a syncNow is in m_later already
    QList<std::function<void()>> m_later;
};

class Sync : public QObject
{
    Q_OBJECT
    // { on, state ("busy", "ok" or "problem"), problem, left, last, kind,
    //   address, user, code, name, bookmarks, history, tabs, passwords, newer,
    //   computers (SyncData::computers), backups (SyncData::backups) }
    Q_PROPERTY(QVariantMap info READ info NOTIFY infoChanged)
    Q_PROPERTY(bool on READ on NOTIFY infoChanged)
public:
    Sync(const QString &backups, SyncWorker::SecretSource secret, QObject *parent = nullptr);
    ~Sync() override;
    void setDatabaseFile(const QString &file) { m_databaseFile = file; }
    void setPasswordsFile(const QString &file) { m_passwordsFile = file; }

    QVariantMap info() const { return m_info; }
    bool on() const { return m_info.value(QStringLiteral("on")).toBool(); }

    // Once Store.qml has its database.
    Q_INVOKABLE void open();
    // place: { kind, address, user, password }. Ends with looked.
    Q_INVOKABLE void look(const QVariantMap &place);
    // With the code of the sync that's there, or "" for a new one. Ends with begun.
    Q_INVOKABLE void start(const QVariantMap &place, const QString &code);
    Q_INVOKABLE void stop(bool everywhere);
    Q_INVOKABLE void syncNow();
    Q_INVOKABLE void changed(const QString &what);
    Q_INVOKABLE void setTabs(const QVariantList &tabs);
    Q_INVOKABLE void want(const QString &what, bool yes);
    Q_INVOKABLE void rename(const QString &name);
    Q_INVOKABLE void removeComputer(const QString &id);
    Q_INVOKABLE void restore(const QString &file);
    Q_INVOKABLE static bool codeFits(const QString &typed) { return !SyncWire::tidyCode(typed).isEmpty(); }

signals:
    void infoChanged();
    void looked(const QVariantMap &result);
    void begun(const QString &problem);
    void stored(bool bookmarks, bool reading, bool history);
    void storedPasswords(int replaced);
    void restored(int count);

private:
    template<typename F> void ask(F &&what);

    QString m_databaseFile;
    QString m_passwordsFile;
    QString m_backups;
    SyncWorker::SecretSource m_secret;
    QThread m_thread;
    SyncWorker *m_worker = nullptr;
    QVariantMap m_info;
};
