// What's the same on all of somebody's computers: bookmarks and their
// folders, the reading list and history. Each computer writes files of its
// own (SyncData::files) and reads the others' (merge), so two computers never
// write the same one. Every part of an item has the time it was changed and
// by whom, and the latest one wins everywhere: in whatever order the files
// arrive, all computers end up with the same. See DESIGN.md (0.3.0).
//
// It's all in Hermod's own database (Store.qml's), beside what it describes,
// so that one transaction changes both.
#pragma once

#include <QByteArray>
#include <QHash>
#include <QJsonArray>
#include <QJsonObject>
#include <QList>
#include <QMap>
#include <QSqlDatabase>
#include <QString>
#include <QStringList>
#include <QVariantList>

namespace SyncWire {

// What's written in a file, and the version of it this Hermod understands.
constexpr int version = 1;
// Larger files aren't read.
constexpr qint64 largest = 64 * 1024 * 1024;

// The code that joins a computer: 136 random bits and a check, as
// "ABCD-EFGH-…", without letters that look alike.
QString newCode();
// As newCode writes it, however it was typed; "" if it can't be one.
QString tidyCode(const QString &typed);

struct Keys
{
    QByteArray files; // seals the files
    QByteArray names; // turns addresses into names that say nothing
    bool isValid() const { return !files.isEmpty(); }
};
Keys keysOf(const QString &code);

// A file's name is bound to what's in it: one can't be given out as another.
QByteArray pack(const Keys &keys, const QString &name, const QJsonObject &content);
bool unpack(const Keys &keys, const QString &name, const QByteArray &sealed, QJsonObject *content);

// "0123456789abcdef-state": a computer's id and what the file is ("state",
// "tabs", or "w2921", the pages of a week). False if it isn't Hermod's.
bool splitName(const QString &name, QString *computer, QString *kind);

} // namespace SyncWire

class SyncData
{
public:
    // When a part was changed, and by which computer.
    struct Stamp
    {
        qint64 time = 0;
        QString by;
        bool operator<(const Stamp &o) const { return time != o.time ? time < o.time : by < o.by; }
        bool operator==(const Stamp &o) const { return time == o.time && by == o.by; }
    };
    struct Item
    {
        QChar kind;          // f: a folder, b: a bookmark, r: on the reading list
        bool alive = true;
        Stamp aliveAt;
        QString name;
        Stamp nameAt;
        QString parent;      // the folder's key; "" is the bookmarks bar
        double pos = 0;      // its place there; on the reading list: 1 if read
        Stamp placeAt;
        QString url;
        qint64 added = 0;
    };
    using Items = QHash<QString, Item>;

    // A file of another computer. content is empty if it couldn't be read.
    struct File
    {
        QString name;
        QString tag;
        QJsonObject content;
    };
    struct Outcome
    {
        QString error;
        bool bookmarks = false;
        bool reading = false;
        bool history = false;
        bool removedMe = false; // another computer took this one out
    };

    static constexpr qint64 day = 24 * 3600 * 1000LL;
    static constexpr qint64 historyKept = 90 * day;    // older pages stay where they are
    static constexpr qint64 goneKept = 400 * day;      // how long deleting is remembered
    static constexpr qint64 computerKept = 365 * day;  // one that's been away longer isn't listened to
    static constexpr int manyRemoved = 10;             // bookmarks, from which a copy is kept first

    // connection: an open QSQLITE connection to Store.qml's database.
    // backups: the folder for copies of the bookmarks.
    SyncData(const QString &connection, const QString &backups);

    QString setting(const QString &key, const QString &otherwise = QString()) const;
    void set(const QString &key, const QString &value);
    void setKeys(const SyncWire::Keys &keys) { m_keys = keys; }

    QString me() const { return setting(QStringLiteral("me")); }
    bool wantsBookmarks() const { return setting(QStringLiteral("bookmarks"), QStringLiteral("1")) == QLatin1String("1"); }
    bool wantsHistory() const { return setting(QStringLiteral("history"), QStringLiteral("1")) == QLatin1String("1"); }
    bool wantsTabs() const { return setting(QStringLiteral("tabs"), QStringLiteral("1")) == QLatin1String("1"); }
    // Passwords are SyncLogins' part, and off until they're switched on.
    bool wantsPasswords() const { return setting(QStringLiteral("passwords"), QStringLiteral("0")) == QLatin1String("1"); }
    // Switching one off forgets what was known, and on starts it as if this
    // computer had just joined: nothing is deleted by it.
    void want(const QString &what, bool yes);

    // A new id for this computer, and nothing known yet. joining: the other
    // computers' data comes first, and nothing here is taken away.
    void begin(bool joining);
    // Another computer has this one's id (Hermod's folder was copied): a new one.
    void becomeAnother();
    // Forgets everything about the sync. Bookmarks and history stay.
    void end();

    // Notes what changed here since the last time.
    QString absorb(qint64 now);
    // absorb, then what the other computers changed.
    Outcome merge(const QList<File> &files, qint64 now);
    // This computer's files, as they should be now.
    QMap<QString, QJsonObject> files(qint64 now) const;

    // The tag another computer's file had when it was read ("" if never).
    QString knownTag(const QString &name) const;
    // Every file of the others is read again the next time.
    void readAgain();
    // Of files just read: the "logins" of computers that are listened to.
    // *removedMe: one of them took this computer out.
    QList<QJsonObject> loginsIn(const QList<File> &files, qint64 now, bool *removedMe) const;
    // The others' files there were; what's gone is forgotten.
    void keepOnly(const QStringList &names);
    // What was last written to a file of this computer (a hash), and noting it.
    QByteArray written(const QString &name) const;
    void setWritten(const QString &name, const QByteArray &hash);
    QStringList writtenNames() const;

    // [{ id, name, seen, me, tabs: [{ url, title }] }], this one first.
    QVariantList computers() const;
    void setTabs(const QJsonArray &tabs, qint64 now);
    void removeComputer(const QString &id, qint64 now);
    bool isRemoved(const QString &id) const;

    // Copies of the bookmarks: [{ file, time, count }], the newest first.
    QVariantList backups() const;
    QString backUp(qint64 now);
    // Adds those of a copy that aren't there now. How many, or -1.
    int restore(const QString &file);

    // For the tests.
    Items items() const;
    static Item itemFrom(const QString &key, const QJsonObject &o, qint64 now);

private:
    struct Row // a folder or bookmark as it is in the database
    {
        QString key;
        qint64 id = 0; // a folder's
        QString name;
        QString url;
        QString parent;
        double pos = 0;
        qint64 added = 0;
    };
    struct Local
    {
        QHash<QString, Row> rows;
        QMap<QString, QStringList> order; // by folder, what's in it
        QHash<QString, qint64> folderIds;
    };

    bool exec(const QString &sql, const QVariantList &values = {}) const;
    QSqlDatabase db() const { return QSqlDatabase::database(m_connection, false); }
    QString key(QChar kind, const QString &url) const;
    void save(const Items &before, const Items &after);
    qint64 tick(const Items &items, qint64 now) const;

    bool joined() const { return setting(QStringLiteral("joined")) == QLatin1String("1"); }
    bool joining() const { return setting(QStringLiteral("joined")) == QLatin1String("0"); }
    Local readLocal(bool first);
    void absorbItems(Items &items, qint64 now, Local *local);
    static void place(Items &items, const QString &folder, const QStringList &order, const Stamp &stamp);
    static void mergeItem(Items &items, const QString &key, const Item &theirs);
    static Items clamped(Items items, qint64 now);
    void repair(Items &items, qint64 now) const;
    void apply(const Items &items, const Local &local, qint64 now, Outcome *outcome);

    void absorbHistory(qint64 now, QHash<QByteArray, QString> *urls);
    void mergeHistory(const QList<File> &files, qint64 now, QHash<QByteArray, QString> &urls, Outcome *outcome);

    QString m_connection;
    QString m_backups;
    SyncWire::Keys m_keys;
    mutable QString m_error; // of the first statement that failed
};
