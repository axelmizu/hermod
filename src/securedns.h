// Encrypted DNS: the engine looks names up with a provider the user chose,
// over https (DNS over HTTPS), instead of asking the network's own server.
#pragma once

#include <QObject>
#include <QVariantList>

class QNetworkAccessManager;
class QNetworkReply;

class SecureDns : public QObject
{
    Q_OBJECT
    // What check() found: "" (nothing asked), "checking", "works", "silent"
    // (no answer, or not a DNS server's), or "unusable": it answers, but not
    // for the name the engine tries a server with, so the engine only uses
    // it when it's strict.
    Q_PROPERTY(QString state READ state NOTIFY stateChanged)
    // { id, name, about } of those to choose from.
    Q_PROPERTY(QVariantList providers READ providers CONSTANT)
public:
    using QObject::QObject;

    static QVariantList providers();
    // The address questions go to: a provider's, or the user's own ("custom").
    // Empty if there's none.
    static QString address(const QString &provider, const QString &custom);

    // What's wrong with an address typed in, or "".
    Q_INVOKABLE static QString problem(const QString &custom);
    // From now on for every page; an empty provider switches it off. strict:
    // never ask the network's server instead. False if the engine refused.
    Q_INVOKABLE bool use(const QString &provider, const QString &custom, bool strict);

    // Asks the provider something, to see whether it works. state says so.
    Q_INVOKABLE void check(const QString &provider, const QString &custom);
    QString state() const { return m_state; }

    // A question for a name's address, and what a server's answer comes to:
    // a state as above.
    static QByteArray question(const QByteArray &name);
    static QString judge(const QByteArray &answer);

signals:
    void stateChanged();

private:
    void setState(const QString &state);

    QNetworkAccessManager *m_network = nullptr;
    QNetworkReply *m_reply = nullptr;
    QString m_state;
};
