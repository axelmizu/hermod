// Looks through the saved passwords for ones that should be changed: leaked
// ones, ones used on more than one site, and weak ones. Only when the user
// asks. Leaks are looked up at Have I Been Pwned, which gets the first five
// characters of a password's SHA-1 and answers with every leaked one that
// starts with them (some hundreds): which one was meant, it can't tell. The
// rest is done here. See DESIGN.md (0.3.3).
#pragma once

#include <QByteArray>
#include <QHash>
#include <QList>
#include <QObject>
#include <QString>
#include <QUrl>
#include <QVariantList>

class Passwords;
class QNetworkAccessManager;

namespace PasswordRules {

// Why it's easy to guess, for the user ("Short", "Only numbers"), or "".
QString weakness(const QString &password, const QString &username = QString(), const QString &site = QString());

// Its SHA-1 in capital hex letters, as the leak lists have it.
QByteArray leakName(const QString &password);
// How often a password was leaked, from the service's answer to the first
// five letters of name. -1: that's no such answer.
int leaksIn(const QByteArray &answer, const QByteArray &name);

} // namespace PasswordRules

class PasswordCheck : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    // Once it's done: when (milliseconds since 1970), else 0.
    Q_PROPERTY(double time READ time NOTIFY changed)
    // Leaks: passwords looked up so far, and all of them.
    Q_PROPERTY(int done READ done NOTIFY changed)
    Q_PROPERTY(int total READ total NOTIFY changed)
    // Why leaks weren't looked up, or not all.
    Q_PROPERTY(QString problem READ problem NOTIFY changed)
    // [{ id, origin, site, username, leaked (how often), shared (the other
    // sites with it), weak (why) }], the worst first. A login leaves the list
    // when it's deleted or gets another password.
    Q_PROPERTY(QVariantList findings READ findings NOTIFY changed)
public:
    explicit PasswordCheck(Passwords *passwords, QObject *parent = nullptr);

    bool busy() const { return m_waiting > 0 || !m_queue.isEmpty(); }
    double time() const { return m_time; }
    int done() const { return m_done; }
    int total() const { return m_total; }
    QString problem() const { return m_problem; }
    QVariantList findings() const;

    // leaks: ask the service too.
    Q_INVOKABLE void start(bool leaks);
    Q_INVOKABLE void stop();
    // Forgets what was found.
    Q_INVOKABLE void clear();

signals:
    void changed();

private:
    struct One // a login, without its password
    {
        int id = 0;
        QString origin, site, username;
        QString weak;
        int same = 0;      // logins with the same password have the same number
        QByteArray sealed; // as it was saved: differs once it's changed
    };
    void next();
    void over();

    Passwords *m_passwords;
    QUrl m_server;
    QNetworkAccessManager *m_network = nullptr;
    QList<One> m_logins;
    QHash<int, int> m_leaked;             // by One::same
    QHash<int, QByteArray> m_names;       // by One::same, while it runs
    QList<QByteArray> m_queue;            // the five letters to ask for
    double m_time = 0;
    int m_run = 0;                        // answers to an earlier one don't count
    int m_waiting = 0;
    int m_done = 0;
    int m_total = 0;
    int m_failed = 0;
    QString m_problem;
};
