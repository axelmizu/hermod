// Where the files of a sync are: a folder that reaches the other computers by
// itself (Syncthing, Nextcloud's or Dropbox's program, a network drive), or a
// WebDAV server (Nextcloud, a NAS, one's own). Hermod keeps to one folder in
// it, "HermodSync". Everything here waits for its answer, so it's for a
// thread of its own (Sync's).
#pragma once

#include <memory>

#include <QByteArray>
#include <QList>
#include <QString>
#include <QUrl>

class QNetworkAccessManager;
class QNetworkReply;

class SyncPlace
{
public:
    struct File
    {
        QString name;
        QString tag; // changes when the file does
        qint64 size = 0;
    };
    // text is for the user, and empty if all went well.
    struct Trouble
    {
        QString text;
        bool missing = false; // the file or folder isn't there
        bool wrong() const { return !text.isEmpty(); }
    };
    struct Settings
    {
        QString kind;    // "folder" or "webdav"
        QString address; // the folder, or the server's address
        QString user;
        QString password;
    };

    virtual ~SyncPlace() = default;

    // For what the user typed. Null if it can't be one (*problem says why).
    static std::unique_ptr<SyncPlace> make(const Settings &settings, QString *problem);

    // The first time: finds the HermodSync folder, or where it would be.
    // *found: there is one. Afterwards address() is where it is.
    virtual Trouble look(bool *found) = 0;
    // Makes the folder that look() didn't find.
    virtual Trouble create() = 0;
    virtual Trouble list(QList<File> *files) = 0;
    virtual Trouble get(const QString &name, QByteArray *content) = 0;
    virtual Trouble put(const QString &name, const QByteArray &content) = 0;
    virtual Trouble remove(const QString &name) = 0;
    // Deletes the folder itself, if nothing else is in it.
    virtual Trouble removeAll() = 0;
    virtual QString address() const = 0;

    static constexpr const char *folderName = "HermodSync";
};

class FolderPlace : public SyncPlace
{
public:
    explicit FolderPlace(const QString &folder) : m_folder(folder) {}
    Trouble look(bool *found) override;
    Trouble create() override;
    Trouble list(QList<File> *files) override;
    Trouble get(const QString &name, QByteArray *content) override;
    Trouble put(const QString &name, const QByteArray &content) override;
    Trouble remove(const QString &name) override;
    Trouble removeAll() override;
    QString address() const override { return m_folder; }

private:
    QString m_folder;
};

class DavPlace : public SyncPlace
{
public:
    DavPlace(const QUrl &url, const QString &user, const QString &password);
    ~DavPlace() override;
    Trouble look(bool *found) override;
    Trouble create() override;
    Trouble list(QList<File> *files) override;
    Trouble get(const QString &name, QByteArray *content) override;
    Trouble put(const QString &name, const QByteArray &content) override;
    Trouble remove(const QString &name) override;
    Trouble removeAll() override;
    QString address() const override { return m_url.toString(); }

    // The address typed in, whole; empty with *problem set if it can't be used.
    static QUrl whole(const QString &typed, QString *problem);
    // What a server's answer lists: names with their tags; *folder if it's a
    // folder at all.
    static QList<File> parseList(const QByteArray &xml, bool *folder);

private:
    struct Answer
    {
        int status = 0;
        QByteArray body;
        QUrl elsewhere;  // where it sent us
        QString error;   // no answer at all
    };
    Answer ask(const QByteArray &method, const QUrl &url, const QByteArray &body = {}, const QByteArray &type = {});
    Answer listAt(const QUrl &url, QList<File> *files, bool *folder);
    static Trouble trouble(const Answer &answer);
    QUrl inside(const QString &name) const;

    QUrl m_url;
    QString m_user;
    QString m_password;
    std::unique_ptr<QNetworkAccessManager> m_network;
};
