// New versions of the extensions that came from the Chrome Web Store: asks
// Google's update server as Chrome does, fetches what's newer, and keeps it
// ready, unpacked, in a folder of its own. Putting one in place is Main.qml's
// part, since the web engine has to let go of the old one first
// (updateExtension). See DESIGN.md (0.3.3).
#pragma once

#include <QHash>
#include <QList>
#include <QObject>
#include <QString>
#include <QUrl>
#include <QVariantList>

#include "extensionpackage.h"

class QNetworkAccessManager;
class QNetworkReply;
class QThread;

class ExtensionUpdates : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    // Why the last check didn't work ("" if it did).
    Q_PROPERTY(QString problem READ problem NOTIFY changed)
    // Fetched and waiting: [{ storeId, name, from, version, rights: [words] }].
    // rights: what it may do that the installed one can't.
    Q_PROPERTY(QVariantList ready READ ready NOTIFY changed)
public:
    explicit ExtensionUpdates(const QString &folder, QObject *parent = nullptr);
    ~ExtensionUpdates() override;

    bool busy() const { return m_busy; }
    QString problem() const { return m_problem; }
    QVariantList ready() const { return m_ready; }

    // What's installed: [{ storeId, name, version, path, skip }]. skip: a
    // version that isn't wanted. What was waiting for others is deleted.
    Q_INVOKABLE void setInstalled(const QVariantList &installed);
    // Ends with checked.
    Q_INVOKABLE void check();
    // Puts the waiting version in the extension's folder, and the one that was
    // there where it was waiting: a second call undoes it. False if it can't.
    Q_INVOKABLE bool swap(const QString &storeId);
    // What's still waiting for this one (or, after swap, the old one) goes.
    Q_INVOKABLE void drop(const QString &storeId);

signals:
    void changed();
    void checked(bool worked);

private:
    struct Installed
    {
        QString storeId, name, version, path, skip;
    };
    QString folderOf(const QString &storeId) const { return m_folder + QLatin1Char('/') + storeId; }
    const Installed *find(const QString &storeId) const;
    QNetworkReply *get(const QUrl &url, int timeout);
    void look();
    void fetchNext();
    void finish(const QString &problem);

    QString m_folder;
    QUrl m_server;
    bool m_testing = false;
    QByteArray m_storeKey = ExtensionPackage::webStoreKey(); // whose signature an update needs too
    QList<Installed> m_installed;
    QList<ExtensionPackage::Offer> m_offers;
    QVariantList m_ready;
    QString m_problem;
    QString m_failed; // of one extension; the others are still tried
    bool m_busy = false;
    QNetworkAccessManager *m_network = nullptr;
    QThread *m_thread = nullptr;
};
