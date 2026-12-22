#pragma once

#include <QDBusContext>
#include <QHash>
#include <QObject>
#include <QStringList>
#include <QVariantMap>

// Files to open or save and folders to choose, asked of the desktop's own file
// chooser through xdg-desktop-portal (org.freedesktop.portal.FileChooser), so
// Hermod shows the one the desktop's other programs show: GNOME's, KDE's,
// ValkyrieOS's. Where there is no portal, or it has no file chooser,
// FilePicker.qml shows Qt's dialog instead (`unavailable`).
class FileChooser : public QObject, protected QDBusContext
{
    Q_OBJECT
public:
    explicit FileChooser(QObject *parent = nullptr);

    // options: mode ("open", "openMany", "save" or "folder"), title, folder
    // (a path or file: URL to start in), name (the name suggested to save
    // as), filters (Qt's way: "Bookmarks files (*.html *.htm)"). Returns the
    // request's number; chosen, cancelled or unavailable follows with it.
    Q_INVOKABLE int ask(QObject *window, const QVariantMap &options);
    // False once the portal has failed, or with HERMOD_FILE_DIALOG=qt.
    Q_INVOKABLE bool usable() const;

    struct Filter {
        QString name;
        QStringList patterns;
    };
    // "Bookmarks files (*.html *.htm)" -> { "Bookmarks files", [*.html, *.htm] }.
    static QList<Filter> parseFilters(const QStringList &qtFilters);
    // The handle the portal gives a request: /org/freedesktop/portal/desktop/
    // request/SENDER/TOKEN, the sender without ':' and with '_' for '.'.
    static QString requestPath(const QString &uniqueName, const QString &token);

signals:
    void chosen(int request, const QStringList &urls);
    void cancelled(int request);
    void unavailable(int request);

private slots:
    void response(uint code, const QVariantMap &results);

private:
    void listen(const QString &path, int request);
    void forget(const QString &path);

    QHash<QString, int> m_pending; // request object path -> request number
    int m_next = 1;
    bool m_broken = false;
};
