// Printing through the desktop's print dialog (the freedesktop print
// portal, org.freedesktop.portal.Print): the dialog picks the printer,
// copies, pages and paper; Hermod renders the page as a PDF on that paper
// and the portal sends it to the printer.
#pragma once

#include <QHash>
#include <QObject>
#include <QString>
#include <QVariantMap>

#include <functional>

// Receives the Response signal of one portal request object.
class PortalResponse : public QObject
{
    Q_OBJECT
public:
    std::function<void(uint, const QVariantMap &)> then;
public slots:
    void response(uint code, const QVariantMap &results);
};

class Printer : public QObject
{
    Q_OBJECT

public:
    explicit Printer(QObject *parent = nullptr);
    ~Printer() override;

    // Opens the print dialog for a page with this title and returns the job's
    // number. Ends with prepared (the user chose Print) or done.
    Q_INVOKABLE int prepare(const QString &title);
    // Where to render job's page as a PDF before print.
    Q_INVOKABLE QString tempFile(int job) const;
    // Sends job's rendered PDF to the printer. Ends with done.
    Q_INVOKABLE void print(int job);
    // Drops a job whose page couldn't be rendered.
    Q_INVOKABLE void cancel(int job);

    // A QPageSize id for the portal's page setup (A4 if it isn't one).
    static int pageSizeId(const QVariantMap &pageSetup);
    static bool landscape(const QVariantMap &pageSetup);

signals:
    // Render the page as a PDF to tempFile(job) on this paper.
    void prepared(int job, int pageSizeId, bool landscape);
    // ok: sent to the printer. Otherwise message says why, or is empty if
    // the user cancelled.
    void done(int job, bool ok, const QString &message);

private:
    struct Job
    {
        QString title;
        uint token = 0;
    };
    // Calls a portal method that answers with a Response signal on a request
    // object, and runs then with its code and results.
    void request(const QString &method, const QVariantList &arguments, QVariantMap options,
                 std::function<void(uint, const QVariantMap &)> then);
    void finish(int job, bool ok, const QString &message);

    QString m_dir;
    QHash<int, Job> m_jobs;
    int m_lastJob = 0;
    int m_lastRequest = 0;
    // The last choices in the dialog, offered again next time.
    QVariantMap m_settings;
    QVariantMap m_pageSetup;
};
