// Profiles: separate sets of everything Hermod keeps (history, bookmarks,
// cookies, passwords, extensions, settings). Each runs as a process of its
// own with folders of its own: the first one's are "hermod", the others'
// "hermod-profile-<id>", so nothing is shared by accident. The list is
// profiles.json in the first one's data folder; every process reads it.
#pragma once

#include <QFileSystemWatcher>
#include <QObject>
#include <QString>
#include <QVariantList>

class Profiles : public QObject
{
    Q_OBJECT
    // [{ id, name, color, current }], the first one (id "") first.
    Q_PROPERTY(QVariantList list READ list NOTIFY changed)
    // The profile this process runs: its id ("" is the first one's).
    Q_PROPERTY(QString current READ current CONSTANT)

public:
    explicit Profiles(const QString &current = QString(), QObject *parent = nullptr);

    QVariantList list() const;
    QString current() const { return m_current; }

    // A new profile; { id } or { error }.
    Q_INVOKABLE QVariantMap add(const QString &name, const QString &color);
    // A new name or colour ("" keeps it); an error, or "".
    Q_INVOKABLE QString change(const QString &id, const QString &name, const QString &color);
    // Deletes the profile and everything it keeps; an error, or "". Not the
    // first one, nor one that's open.
    Q_INVOKABLE QString remove(const QString &id);
    // A window of that profile: its running process opens it, or a new one starts.
    Q_INVOKABLE void open(const QString &id) const;
    // A window of this profile is in front: links from other programs open
    // in the profile used last, while it runs.
    Q_INVOKABLE void used();

    // ---- before and without the object, for main()

    // "hermod" or "hermod-profile-<id>", the name of its folders.
    static QString applicationName(const QString &id);
    // The local socket its process listens on.
    static QString serverName(const QString &id);
    static bool isRunning(const QString &id);
    // The id of a profile given by id or name (any case; "default" is the
    // first one's); ok is false if there is none.
    static QString find(const QString &idOrName, bool *ok);
    // Where links from other programs go without --profile.
    static QString forLinks();
    static bool validId(const QString &id);

signals:
    void changed();

private:
    void watch();
    QString m_current;
    QFileSystemWatcher m_watcher;
    bool m_noted = false;
};
