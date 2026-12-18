#include "spellcheck.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QLibraryInfo>
#include <QLocale>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>

namespace {

QString str(const char *text) { return QString::fromUtf8(text); }

QString dataDir() { return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation); }
QString personalFile() { return dataDir() + str("/personal-words.txt"); }

// Where Hunspell dictionaries are installed (HERMOD_HUNSPELL_DIRS for tests).
QStringList hunspellDirs()
{
    if (qEnvironmentVariableIsSet("HERMOD_HUNSPELL_DIRS"))
        return qEnvironmentVariable("HERMOD_HUNSPELL_DIRS").split(QLatin1Char(':'), Qt::SkipEmptyParts);
    return { str("/usr/share/hunspell"), str("/usr/share/myspell"), str("/usr/share/myspell/dicts"),
             QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + str("/hunspell") };
}

QString converter()
{
    return QLibraryInfo::path(QLibraryInfo::LibraryExecutablesPath) + str("/qwebengine_convert_dict");
}

// Hermod's own words, so the personal dictionary is never a single word
// (which the converter refuses).
const QStringList ownWords { str("Hermod"), str("ValkyrieOS") };

} // namespace

SpellCheck::SpellCheck(QObject *parent) : QObject(parent)
{
    QFile f(personalFile());
    if (f.open(QIODevice::ReadOnly)) {
        for (const QString &line : QString::fromUtf8(f.readAll()).split(QLatin1Char('\n'))) {
            const QString word = line.trimmed();
            if (validWord(word) && !m_personal.contains(word))
                m_personal << word;
        }
    }
    m_personal.sort(Qt::CaseInsensitive);
    m_personalReady = !m_personal.isEmpty()
            && QFileInfo::exists(dictionariesDir() + QLatin1Char('/') + QLatin1String(personalName) + str(".bdic"));
}

QString SpellCheck::dictionariesDir()
{
    if (qEnvironmentVariableIsSet("QTWEBENGINE_DICTIONARIES_PATH"))
        return qEnvironmentVariable("QTWEBENGINE_DICTIONARIES_PATH");
    return dataDir() + str("/dictionaries");
}

void SpellCheck::prepareEnvironment()
{
    if (qEnvironmentVariableIsSet("QTWEBENGINE_DICTIONARIES_PATH"))
        return;
    const QString dir = dictionariesDir();
    QDir().mkpath(dir);
    qputenv("QTWEBENGINE_DICTIONARIES_PATH", QFile::encodeName(dir));
}

QString SpellCheck::codeFor(const QString &hunspellName)
{
    static const QRegularExpression plain(str("^([a-z]{2,3})(?:_([A-Z]{2}))?$"));
    const auto m = plain.match(hunspellName);
    if (!m.hasMatch())
        return QString();
    return m.captured(2).isEmpty() ? m.captured(1) : m.captured(1) + QLatin1Char('-') + m.captured(2);
}

bool SpellCheck::validWord(const QString &word)
{
    static const QRegularExpression bad(str("[\\s/]"));
    return !word.isEmpty() && word.toUtf8().size() <= 99 && !word.contains(bad);
}

void SpellCheck::refresh()
{
    if (m_process)
        return;
    const QString dir = dictionariesDir();
    QDir().mkpath(dir);
    QStringList found;
    for (const QString &hunspell : hunspellDirs()) {
        const QFileInfoList files = QDir(hunspell).entryInfoList({ str("*.dic") }, QDir::Files | QDir::Readable, QDir::Name);
        for (const QFileInfo &dic : files) {
            const QString code = codeFor(dic.completeBaseName());
            const QFileInfo aff(dic.absolutePath() + QLatin1Char('/') + dic.completeBaseName() + str(".aff"));
            if (code.isEmpty() || found.contains(code) || !aff.exists())
                continue;
            found << code;
            const QFileInfo out(dir + QLatin1Char('/') + code + str(".bdic"));
            if (!out.exists() || out.lastModified() < qMax(dic.lastModified(), aff.lastModified()))
                m_jobs.append({ dic.absoluteFilePath(), aff.absoluteFilePath(), out.absoluteFilePath() });
        }
    }
    // The user's words, if their dictionary is missing or older than them.
    const QFileInfo personal(dir + QLatin1Char('/') + QLatin1String(personalName) + str(".bdic"));
    if (!m_personal.isEmpty() && (!personal.exists() || personal.lastModified() < QFileInfo(personalFile()).lastModified()))
        m_personalQueued = true;
    // Dictionaries whose Hunspell files were removed go too, in Hermod's own folder.
    if (QFileInfo(dir) == QFileInfo(dataDir() + str("/dictionaries"))) {
        for (const QFileInfo &bdic : QDir(dir).entryInfoList({ str("*.bdic") }, QDir::Files)) {
            const QString code = bdic.completeBaseName();
            if (code != QLatin1String(personalName) && !found.contains(code))
                QFile::remove(bdic.absoluteFilePath());
        }
    }
    runNext();
}

void SpellCheck::runNext()
{
    if (m_jobs.isEmpty()) {
        finishScan();
        return;
    }
    const Job job = m_jobs.takeFirst();
    // Written beside the old one, then put in its place: a page's process
    // may be reading the old file.
    const QString temporary = job.out + str(".new");
    QFile::remove(temporary);
    m_process = new QProcess(this);
    m_process->setProcessChannelMode(QProcess::MergedChannels);
    connect(m_process, &QProcess::finished, this, [this, job, temporary](int code, QProcess::ExitStatus status) {
        const QString output = QString::fromUtf8(m_process->readAll());
        m_process->deleteLater();
        m_process = nullptr;
        const bool ok = status == QProcess::NormalExit && code == 0 && output.contains(str("Success")) && QFileInfo::exists(temporary);
        if (ok) {
            QFile::remove(job.out);
            QFile::rename(temporary, job.out);
        } else {
            QFile::remove(temporary);
            qWarning("spell check: couldn't convert %s: %s", qPrintable(job.dic), qPrintable(output.trimmed().right(200)));
        }
        if (job.out.endsWith(QLatin1String(personalName) + str(".bdic"))) {
            m_personalReady = ok;
            ++m_version;
            emit personalChanged();
            emit personalBuilt();
        }
        runNext();
    });
    connect(m_process, &QProcess::errorOccurred, this, [this, job](QProcess::ProcessError error) {
        if (error != QProcess::FailedToStart)
            return;
        qWarning("spell check: %s can't be run", qPrintable(converter()));
        m_process->deleteLater();
        m_process = nullptr;
        m_jobs.clear();
        finishScan();
    });
    m_process->start(converter(), { job.dic, temporary });
}

void SpellCheck::finishScan()
{
    QVariantList languages;
    for (const QFileInfo &bdic : QDir(dictionariesDir()).entryInfoList({ str("*.bdic") }, QDir::Files, QDir::Name)) {
        const QString code = bdic.completeBaseName();
        if (code == QLatin1String(personalName))
            continue;
        const QLocale locale(QString(code).replace(QLatin1Char('-'), QLatin1Char('_')));
        QString name = QLocale::languageToString(locale.language());
        if (code.contains(QLatin1Char('-')))
            name += str(" (") + QLocale::territoryToString(locale.territory()) + QLatin1Char(')');
        if (locale.language() == QLocale::C)
            name = code;
        languages.append(QVariantMap { { str("code"), code }, { str("name"), name } });
    }
    if (languages != m_languages) {
        m_languages = languages;
        emit languagesChanged();
    }
    if (m_personalQueued) {
        m_personalQueued = false;
        buildPersonal();
    }
}

QString SpellCheck::systemLanguage() const
{
    const QString name = QLocale::system().name();
    return name == str("C") ? QString() : QString(name).replace(QLatin1Char('_'), QLatin1Char('-'));
}

QString SpellCheck::bestFor(const QString &code) const
{
    QString sameLanguage;
    const QString language = code.section(QLatin1Char('-'), 0, 0);
    for (const QVariant &v : m_languages) {
        const QString c = v.toMap().value(str("code")).toString();
        if (c == code)
            return c;
        if (sameLanguage.isEmpty() && c.section(QLatin1Char('-'), 0, 0) == language)
            sameLanguage = c;
    }
    return sameLanguage;
}

bool SpellCheck::addWord(const QString &word)
{
    const QString w = word.trimmed();
    if (!validWord(w))
        return false;
    if (!m_personal.contains(w)) {
        m_personal << w;
        m_personal.sort(Qt::CaseInsensitive);
        savePersonal();
    }
    return true;
}

void SpellCheck::removeWord(const QString &word)
{
    if (m_personal.removeAll(word) > 0)
        savePersonal();
}

void SpellCheck::savePersonal()
{
    QDir().mkpath(dataDir());
    QSaveFile f(personalFile());
    if (f.open(QIODevice::WriteOnly)) {
        f.write(m_personal.join(QLatin1Char('\n')).toUtf8() + "\n");
        f.commit();
    }
    emit personalChanged();
    buildPersonal();
}

void SpellCheck::buildPersonal()
{
    if (m_process) {
        m_personalQueued = true;
        return;
    }
    const QString out = dictionariesDir() + QLatin1Char('/') + QLatin1String(personalName) + str(".bdic");
    if (m_personal.isEmpty()) {
        QFile::remove(out);
        m_personalReady = false;
        ++m_version;
        emit personalChanged();
        emit personalBuilt();
        return;
    }
    // A Hunspell dictionary of the words, with no rules.
    const QString source = dataDir() + str("/dictionaries-source");
    QDir().mkpath(source);
    QStringList words = ownWords;
    for (const QString &w : std::as_const(m_personal))
        if (!words.contains(w))
            words << w;
    QFile dic(source + str("/personal.dic")), aff(source + str("/personal.aff"));
    if (!dic.open(QIODevice::WriteOnly | QIODevice::Truncate) || !aff.open(QIODevice::WriteOnly | QIODevice::Truncate))
        return;
    dic.write(QByteArray::number(words.size()) + '\n' + words.join(QLatin1Char('\n')).toUtf8() + '\n');
    aff.write("SET UTF-8\nTRY esianrtolcdugmphbyfvkwzESIANRTOLCDUGMPHBYFVKWZ\n");
    dic.close();
    aff.close();
    m_jobs.append({ dic.fileName(), aff.fileName(), out });
    runNext();
}
