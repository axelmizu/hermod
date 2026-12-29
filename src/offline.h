// Pages of the reading list kept on the computer, to read without a
// connection: the article reader view finds (data/readability) and its
// pictures, in AppDataLocation/offline/<id>/ (id: a hash of the address).
// Main.qml fetches them (keepForOffline); this keeps them, within the space
// chosen, and shows them through the hermod-saved: scheme, which serves a
// kept page's pictures to that page alone.
#pragma once

#include <QHash>
#include <QObject>
#include <QSet>
#include <QStringList>
#include <QVariantMap>
#include <QWebEngineUrlSchemeHandler>

class Offline;

class OfflineSchemeHandler : public QWebEngineUrlSchemeHandler
{
    Q_OBJECT
public:
    explicit OfflineSchemeHandler(Offline *offline);
    void requestStarted(QWebEngineUrlRequestJob *job) override;

private:
    Offline *m_offline;
};

class Offline : public QObject
{
    Q_OBJECT
    Q_PROPERTY(double used READ usedBytes NOTIFY changed)
    Q_PROPERTY(int version READ version NOTIFY changed)

public:
    // dir: where the pages go (empty: AppDataLocation/offline).
    explicit Offline(const QString &dir = QString(), QObject *parent = nullptr);

    // Before QtWebEngineQuick::initialize().
    static void registerScheme();
    static const char *schemeName() { return "hermod-saved"; }
    static constexpr int maxPictures = 60;
    static constexpr qint64 maxPictureBytes = 12 * 1000 * 1000;
    // What's left free on the disk, beyond which nothing more is kept (for
    // tests, HERMOD_OFFLINE_RESERVE in bytes, so a small disk fills for real).
    static constexpr qint64 reserveBytes = 64 * 1000 * 1000;

    Q_INVOKABLE void attach(QObject *profile);
    Q_INVOKABLE QString idFor(const QString &url) const;
    // Where its kept copy is shown: hermod-saved://<id>/.
    Q_INVOKABLE QString keptAddress(const QString &url) const;
    // { state, bytes, at, readAt, pictures }; state: "kept", "keeping", "none"
    // (no article), "limit" (the space chosen is full), "disk" (the disk is),
    // "failed", or "" (never kept).
    Q_INVOKABLE QVariantMap status(const QString &url) const;
    // The pictures of the article to keep (absolute http(s) addresses, the
    // size a srcset offers closest to 1600 pixels wide), at most maxPictures.
    Q_INVOKABLE QStringList picturesIn(const QString &html, const QString &pageUrl) const;
    // Keeping one: begin, a picture at a time (a data: URL; returns "" when
    // kept, "skip" when it isn't a picture or is too big, "limit", "disk" or
    // "failed" when keeping has to stop), then finish or fail.
    Q_INVOKABLE bool begin(const QString &url, double limitBytes);
    Q_INVOKABLE QString addPicture(const QString &url, int index, const QString &dataUrl, double limitBytes);
    Q_INVOKABLE QVariantMap finish(const QString &url, const QVariantMap &article, double limitBytes);
    Q_INVOKABLE void fail(const QString &url, const QString &state);
    // The kept page for reader view, with these colours; empty if there's none.
    Q_INVOKABLE QString page(const QString &url, const QVariantMap &look) const;
    // Its page made ready to be shown, at the address returned
    // (hermod-saved://<id>/, "" without a copy): a page there has an origin
    // of its own, so its pictures can come from there and nowhere else.
    Q_INVOKABLE QString show(const QString &url, const QVariantMap &look);
    QByteArray shown(const QString &id) const { return m_shown.value(id); }
    // read: when it was marked read (ms), so the copy goes readDays after.
    Q_INVOKABLE void markRead(const QString &url, bool read, double now);
    Q_INVOKABLE void forget(const QString &url);
    Q_INVOKABLE void forgetAll();
    // Copies read more than readDays ago go, then, if they take more than
    // limitBytes, read ones and then unread ones, oldest first. Returns the
    // addresses whose copies went.
    Q_INVOKABLE QStringList cleanup(double now, double limitBytes, int readDays);

    qint64 usedBytes() const;
    int version() const { return m_version; }
    QString dir() const { return m_dir; }
    // A kept picture's file and type, for the scheme handler.
    bool picture(const QString &id, int index, QString *file, QByteArray *type) const;

    // For tests: the article's HTML with the pictures kept pointing at
    // p/<n>, the others without an address, and no <source> elements.
    static QString rewrite(const QString &html, const QString &pageUrl, const QStringList &pictures, const QSet<int> &kept);
    static QString chosenPicture(const QString &tag, const QString &pageUrl);

signals:
    void changed();

private:
    struct Entry {
        QString url;
        QString state;
        qint64 bytes = 0;
        qint64 at = 0;
        qint64 readAt = 0;
        int pictures = 0;
    };
    struct Keeping {
        QStringList types;   // by picture
        QSet<int> kept;
        qint64 bytes = 0;
    };
    void load();
    void save();
    void touch();
    void setState(const QString &id, const QString &url, const QString &state);
    void removeCopy(const QString &id);
    QString diskOrFailed(qint64 needed) const;
    bool roomFor(qint64 bytes) const;
    QString pathOf(const QString &id) const;

    QString m_dir;
    QHash<QString, Entry> m_index;     // by id
    QHash<QString, Keeping> m_keeping; // by id
    QHash<QString, QByteArray> m_shown; // pages being shown, by id
    OfflineSchemeHandler *m_handler;
    qint64 m_reserve = reserveBytes;
    int m_version = 0;
};
