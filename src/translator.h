// Offline translation: the languages there are, getting their models, and
// handing them to the engine. Nothing to translate ever leaves this computer.
//
// The models and the engine (Bergamot, a WebAssembly program) are Mozilla's,
// as Firefox uses them, from Mozilla's public store. They're fetched the
// first time a language is wanted, checked against their SHA-256, and kept
// for every profile. The engine runs in a hidden page of its own
// (qml/TranslateEngine.qml) that gets its files from here by the
// hermod-translate: scheme, which no other page can open.
#pragma once

#include <QHash>
#include <QJsonArray>
#include <QList>
#include <QObject>
#include <QSet>
#include <QUrl>
#include <QVariantList>
#include <QVariantMap>

class QNetworkAccessManager;
class QNetworkReply;

class Translator : public QObject
{
    Q_OBJECT
    // Every language: [{ code, name, installed (bytes on disk), size (to fetch) }], by name.
    Q_PROPERTY(QVariantList languages READ languages NOTIFY changed)
    // { active, language, received, total }: what's being fetched.
    Q_PROPERTY(QVariantMap download READ download NOTIFY downloadChanged)
    // Goes up when models come or go.
    Q_PROPERTY(int version READ version NOTIFY changed)

public:
    // folder: where the models are kept.
    explicit Translator(const QString &folder, QObject *parent = nullptr);
    ~Translator() override;

    // Before the web engine starts.
    static void registerScheme();
    // Gives that profile (the engine's own) the hermod-translate: scheme.
    Q_INVOKABLE void attach(QObject *profile);

    QVariantList languages() const;
    QVariantMap download() const { return m_progress; }
    int version() const { return m_version; }

    // The system's language as one of ours ("en" if it isn't).
    Q_INVOKABLE QString systemLanguage() const;
    // It's one of the system's languages: no need to offer translating it.
    Q_INVOKABLE bool speaks(const QString &code) const;
    Q_INVOKABLE QString name(const QString &code) const;
    Q_INVOKABLE bool knows(const QString &code) const;
    // The language of a page: what its text looks like, or else what it says
    // (lang). "" if neither tells.
    Q_INVOKABLE QString languageOf(const QString &text, const QString &declared) const;

    // How to get from one to the other: { possible, steps: ["de-en", "en-es"], ready, missing (bytes) }.
    Q_INVOKABLE QVariantMap route(const QString &from, const QString &to) const;
    // Looks again at what's here (another profile may have removed some).
    Q_INVOKABLE void refresh() { look(); }
    // Fetches what's missing for it; then prepared() or failed().
    Q_INVOKABLE void prepare(const QString &from, const QString &to);
    Q_INVOKABLE void cancel();
    // Deletes a language's models (both directions).
    Q_INVOKABLE void remove(const QString &code);

    // How long the engine stays loaded with nothing to do.
    Q_INVOKABLE int idleSeconds() const;
    // What's run in the page translated (data/translate/page.js).
    Q_INVOKABLE QString pageScript() const;

    // For the scheme's handler: a file of the engine's page; "" if there's none.
    QString fileFor(const QString &path) const;

    // One file of a model, as the store's list has it.
    struct File {
        QString type;       // model, lex, vocab, srcvocab or trgvocab
        QString location;   // in the store
        QByteArray hash;    // SHA-256 of what's fetched, in hex
        QByteArray unpackedHash;
        qint64 size = 0;
        qint64 unpackedSize = 0;
    };
    struct Model {
        QString from, to, version;
        QList<File> files;
        qint64 size() const;
    };
    // The newest complete model of each pair in the store's list, without
    // anything odd. Static for the tests.
    static QHash<QString, Model> parseList(const QByteArray &json);
    // Unpacks Zstandard data of a known size; empty if it's anything else.
    static QByteArray unpack(const QByteArray &packed, qint64 size);
    static QByteArray engineHash();

signals:
    void changed();
    void downloadChanged();
    void prepared(const QString &from, const QString &to);
    // message: what to tell the user ("" when it was cancelled).
    void failed(const QString &from, const QString &to, const QString &message);

private:
    struct Job {
        QString pair;      // "de-en", or "" for the engine
        File file;
        QString target;    // the file it becomes
        qint64 received = 0;
        QNetworkReply *reply = nullptr;
    };

    void look();
    bool hasEngine() const;
    QStringList steps(const QString &from, const QString &to) const;
    void fetchList();
    void fetchFiles();
    void got(int index, const QByteArray &data);
    void progress();
    void finish(const QString &problem);
    QNetworkReply *get(const QUrl &url);

    QString m_folder;
    QString m_server, m_files;         // of the store
    QNetworkAccessManager *m_network = nullptr;
    QHash<QString, qint64> m_sizes;    // of every pair there is, to fetch
    QHash<QString, qint64> m_installed; // of the ones here, on disk
    QHash<QString, Model> m_models;    // the store's list, once fetched
    int m_version = 0;

    QString m_from, m_to;              // being prepared
    QList<Job> m_jobs;
    int m_left = 0;
    int m_run = 0;                     // tells answers of a cancelled one apart
    QNetworkReply *m_listReply = nullptr;
    QVariantMap m_progress;
};
