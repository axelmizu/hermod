// Site apps: a site in a window of its own, with its own icon and entry in
// the app menu (DesktopApps), and the logins of the profile it was installed
// from. This finds a page's name and icon, and installs and removes them.
#pragma once

#include <QImage>
#include <QJsonArray>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QObject>
#include <QPointer>
#include <QUrl>
#include <QVariantList>

#include <functional>

class SiteApps : public QObject
{
    Q_OBJECT
    // This profile's: [{ id, name, url, icon }].
    Q_PROPERTY(QVariantList list READ list NOTIFY changed)

public:
    explicit SiteApps(const QString &profile, QObject *parent = nullptr);

    QVariantList list() const;
    // One of them, or {}.
    Q_INVOKABLE QVariantMap app(const QString &id) const;
    // Finds what an app of this page would be called, where it starts and its
    // icon; looked() tells. found is what the page says about itself:
    // { manifest, name, icons: [{ src, sizes, apple }] } as JSON.
    Q_INVOKABLE void look(const QString &page, const QString &title, const QString &found);
    // { id } or { error }. The same page again replaces its app.
    Q_INVOKABLE QVariantMap install(const QString &name, const QString &url, const QVariant &icon);
    Q_INVOKABLE bool remove(const QString &id);
    // Windows made from now on are this app's to the desktop ("": Hermod's).
    Q_INVOKABLE void nameWindows(const QString &id) const;

    struct Candidate
    {
        QUrl url;
        int size;
    };
    // The icons worth trying, best first.
    static QList<Candidate> candidates(const QJsonObject &manifest, const QUrl &manifestUrl, const QJsonArray &links, const QUrl &page);
    // Where the app starts: the manifest's address if it's this site's, or the page.
    static QUrl startAddress(const QJsonObject &manifest, const QUrl &manifestUrl, const QUrl &page);
    // PNG, JPEG, WebP or ICO (its largest picture); nothing else is tried.
    static QImage decode(const QByteArray &data);
    // May an app of this page fetch that? Never less safely than the page was.
    static bool mayFetch(const QUrl &page, const QUrl &url);

signals:
    void changed();
    // { page, name, url, icon (a data: address, or ""), size }
    void looked(const QVariantMap &details);

private:
    struct Search;
    void fetch(Search *search, const QUrl &url, qint64 limit, const std::function<void(const QByteArray &)> &done);
    void tryIcons(Search *search, qsizetype i);
    void finish(Search *search);

    QString m_profile;
    QNetworkAccessManager m_network;
    QPointer<QObject> m_search;
};
