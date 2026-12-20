// Saved passwords in the sync. What's known of each login (when it was last
// changed, by which computer, and a fingerprint of its password) is kept in
// the passwords' own database, beside what it describes, so that one
// transaction changes both. A login is a site and a username; the latest
// change of it wins everywhere, deleting included. The passwords go into this
// computer's "state" file, which is sealed with the sync's code (SyncWire).
//
// Never kept unencrypted here: passwords, or deleted logins' sites and names
// (only until the next look). What another computer's change replaces or
// deletes stays for a while in "replaced" (Passwords::replaced).
#pragma once

#include <QByteArray>
#include <QHash>
#include <QJsonObject>
#include <QList>
#include <QSqlDatabase>
#include <QString>
#include <QVariantList>

class SyncLogins
{
public:
    struct Outcome
    {
        QString error;
        int taken = 0;    // logins that are new, changed or deleted here
        int replaced = 0; // of them, how many had another password here or are gone
    };
    static constexpr qint64 day = 24 * 3600 * 1000LL;
    static constexpr qint64 goneKept = 400 * day;    // as SyncData's
    static constexpr qint64 replacedKept = 30 * day;

    // connection: an open QSQLITE connection to the passwords' database.
    // secret: Hermod's, from the keyring. names: SyncWire::Keys::names.
    SyncLogins(const QString &connection, const QByteArray &secret, const QByteArray &names);

    // False if nothing is known yet, or of another sync: then all of the
    // other computers' files have to be read (merge with every one of them).
    // Nothing is deleted or replaced by an older password when that's done.
    bool isReady() const;
    QString begin();
    // Forgets the sync. Every login stays.
    static void end(const QString &connection);

    // Notes what changed here since the last time.
    QString absorb(qint64 now, const QString &me);
    // absorb, then what the other computers have ("logins" of their files).
    Outcome merge(const QList<QJsonObject> &theirs, qint64 now, const QString &me);
    // This computer's "logins".
    QJsonObject content() const;

private:
    struct Item
    {
        bool alive = true;
        qint64 time = 0;
        QString by;
        QByteArray print;
    };
    struct Row
    {
        int id = 0;
        QString origin, username, password;
        QByteArray sealed;
        qint64 created = 0, changed = 0;
        bool readable = false;
    };
    bool exec(const QString &sql, const QVariantList &values = {}) const;
    QSqlDatabase db() const { return QSqlDatabase::database(m_connection, false); }
    QString keyOf(const QString &origin, const QString &username) const;
    QByteArray printOf(const QString &password) const;
    QHash<QString, Item> known() const;
    QHash<QString, Row> rows() const;
    void note(const QString &key, const Item &item) const;
    void look(QHash<QString, Item> &items, const QHash<QString, Row> &rows, qint64 now, const QString &me);
    QString finish();

    QString m_connection;
    QByteArray m_key;       // Passwords'
    QByteArray m_printKey;
    QByteArray m_names;
    QString m_mark;         // which sync this is
    mutable QString m_error;
};
