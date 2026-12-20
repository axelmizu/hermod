// Reading pages aloud: the voices there are, getting them, and turning text
// into the sounds a voice speaks. The text never leaves this computer.
//
// The voices are Piper's, from its public store (data/speech/voices.txt says
// which, with their SHA-256). One is fetched when the user asks for it, and
// kept for every profile. They're run by ONNX Runtime, a WebAssembly program
// that's fetched with the first voice, in a hidden page of its own
// (qml/SpeechEngine.qml) that gets its files by the hermod-speech: scheme.
// What the sounds are is asked of the espeak-ng program, if it's installed.
#pragma once

#include <QCryptographicHash>
#include <QHash>
#include <QList>
#include <QObject>
#include <QVariantList>
#include <QVariantMap>

class QFile;
class QIODevice;
class QNetworkAccessManager;
class QNetworkReply;

class Speech : public QObject
{
    Q_OBJECT
    // Every voice: { id, lang, language, name, about, licence, source, size
    // (to fetch), installed }, by language.
    Q_PROPERTY(QVariantList voices READ voices NOTIFY changed)
    // The languages of the voices: { code, name, installed (voices here) }, by name.
    Q_PROPERTY(QVariantList languages READ languages NOTIFY changed)
    // { active, voice, received, total }: what's being fetched.
    Q_PROPERTY(QVariantMap download READ download NOTIFY downloadChanged)

public:
    // folder: where voices are kept. table: the voices (the tests have their own).
    explicit Speech(const QString &folder, QObject *parent = nullptr, const QByteArray &table = QByteArray());
    ~Speech() override;

    // Before the web engine starts.
    static void registerScheme();
    // Gives that profile (the engine's own) the hermod-speech: scheme.
    Q_INVOKABLE void attach(QObject *profile);

    QVariantList voices() const;
    QVariantList languages() const;
    QVariantMap download() const { return m_progress; }

    // espeak-ng is installed.
    Q_INVOKABLE bool possible() const;
    Q_INVOKABLE bool speaks(const QString &lang) const;
    Q_INVOKABLE bool installed(const QString &id) const;
    // A language's voice: the chosen one if it's here, or else one that is;
    // "" if there's none here.
    Q_INVOKABLE QString voiceFor(const QString &lang, const QString &chosen) const;
    Q_INVOKABLE QVariantMap voice(const QString &id) const;

    // Fetches a voice (and the engine with the first): fetched() or failed().
    Q_INVOKABLE void fetch(const QString &id);
    Q_INVOKABLE void cancel();
    Q_INVOKABLE void remove(const QString &id);
    // Looks again at what's here (another profile may have changed it).
    Q_INVOKABLE void refresh() { look(); }
    // Fetches a few seconds of a voice, to hear what it's like: sampled().
    Q_INVOKABLE void sample(const QString &id);

    // What a voice is to say for a text: sounded() with that job, and a list
    // of [sounds, punctuation].
    Q_INVOKABLE void sounds(int job, const QString &id, const QString &text);

    // How long the engine stays loaded with nothing to do.
    Q_INVOKABLE int idleSeconds() const;
    // What's run in the page that's read (data/speech/page.js).
    Q_INVOKABLE QString pageScript() const;

    // For the scheme's handler: a file of the engine's page, or nullptr.
    QIODevice *open(const QString &path, QObject *parent) const;

    // A text in parts, each with the mark that ends it (one a voice knows:
    // . , ; : ? !). Static for the tests, as the next.
    struct Clause {
        QString text, end;
        bool operator==(const Clause &o) const { return text == o.text && end == o.end; }
    };
    static QList<Clause> clauses(const QString &text, const QString &lang);
    // What espeak-ng said for them.
    static QVariantList read(const QByteArray &output, const QList<Clause> &clauses);

signals:
    void changed();
    void downloadChanged();
    void fetched(const QString &id);
    // message: what to tell the user ("" when it was cancelled).
    void failed(const QString &id, const QString &message);
    // problem: "" if it's there.
    void sampled(const QString &id, const QString &problem);
    void sounded(int job, const QVariantList &parts, const QString &problem);

private:
    struct Voice {
        QString id, lang, name, about, espeak, licence, source;
        int speaker = -1;   // of a voice with several
        qint64 size = 0, configSize = 0, sampleSize = 0;
        QByteArray hash, configHash, sampleHash;
        QString path() const;   // in the store, without ".onnx"
    };
    struct Job {
        QString url, target;
        QByteArray hash;
        qint64 size = 0, received = 0;
        QFile *file = nullptr;
        QCryptographicHash *sum = nullptr;
        QNetworkReply *reply = nullptr;
    };

    const Voice *find(const QString &id) const;
    void look();
    QString fileOf(const QString &id, const char *ending) const;
    QString enginePath() const;
    QNetworkReply *get(const QString &url);
    bool write(Job &job);
    void ended(int index);
    void progress();
    void finish(const QString &problem);
    void drop();

    QString m_folder;
    QString m_store, m_engineStore;
    QNetworkAccessManager *m_network = nullptr;
    QList<Voice> m_voices;
    QHash<QString, bool> m_installed;
    QHash<QString, QByteArray> m_samples;
    QHash<QString, QNetworkReply *> m_sampling;

    QString m_fetching;
    QList<Job> m_jobs;
    QVariantMap m_progress;
};
