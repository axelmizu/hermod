#include "passwordcheck.h"

#include "netproblem.h"
#include "passwords.h"
#include "sitedata.h"

#include <algorithm>

#include <QCryptographicHash>
#include <QDateTime>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QRandomGenerator>
#include <QSet>

namespace {

QString str(const char *s) { return QString::fromUtf8(s); }

constexpr int atOnce = 6;

// "P@ssw0rd" as "password": what people change doesn't make it harder.
QString plain(const QString &password)
{
    QString out = password.toLower();
    static const QList<std::pair<char, char>> swaps { { '0', 'o' }, { '1', 'i' }, { '3', 'e' }, { '4', 'a' }, { '5', 's' }, { '7', 't' }, { '@', 'a' }, { '$', 's' }, { '!', 'i' } };
    for (const auto &[from, to] : swaps)
        out.replace(QLatin1Char(from), QLatin1Char(to));
    return out;
}

// How many characters are left when each row ("3456", "qwerty", "aaaa")
// counts as one.
int withoutRows(const QString &password)
{
    static const QStringList keys { str("qwertyuiop"), str("asdfghjkl"), str("zxcvbnm"), str("qwertzuiop"), str("azertyuiop"), str("yxcvbnm") };
    const QString p = password.toLower();
    const auto step = [](QChar a, QChar b) { // 1, -1 or 0 if b follows a somewhere, else 9
        const int by = b.unicode() - a.unicode();
        if (by == 0 || (a.isLetterOrNumber() && b.isLetterOrNumber() && (by == 1 || by == -1)))
            return by;
        for (const QString &row : keys) {
            const qsizetype x = row.indexOf(a), y = row.indexOf(b);
            if (x >= 0 && y >= 0 && qAbs(y - x) == 1)
                return int(10 * (y - x)); // along the keyboard, another kind of row
        }
        return 9;
    };
    int left = 0;
    for (qsizetype i = 0; i < p.size();) {
        qsizetype end = i + 1;
        if (end < p.size()) {
            const int by = step(p.at(i), p.at(end));
            while (by != 9 && end < p.size() && step(p.at(end - 1), p.at(end)) == by)
                ++end;
        }
        if (end - i >= 3) {
            ++left;
            i = end;
        } else {
            ++left;
            ++i;
        }
    }
    return left;
}

bool repeats(const QString &p)
{
    for (qsizetype n = 1; n <= p.size() / 2; ++n)
        if (p.size() % n == 0 && p == p.left(n).repeated(p.size() / n))
            return true;
    return false;
}

} // namespace

// ---- the rules

QString PasswordRules::weakness(const QString &password, const QString &username, const QString &site)
{
    const qsizetype size = password.size();
    if (size < 8)
        return str("Short");
    if (size < 16 && std::all_of(password.begin(), password.end(), [](QChar c) { return c.isDigit(); }))
        return str("Only numbers");
    if (repeats(password) && size < 24)
        return str("The same thing over and over");
    if (withoutRows(password) < 6)
        return str("Letters or numbers in a row");
    // What's left of it besides a word that's easily guessed.
    const QString p = plain(password);
    const auto mostly = [&p](const QString &word) { return word.size() >= 3 && p.contains(word) && p.size() - word.size() < 6; };
    const QString name = plain(username.section(QLatin1Char('@'), 0, 0));
    if (name.size() >= 4 && mostly(name))
        return str("Made of the username");
    const QString place = plain(site.section(QLatin1Char('.'), 0, 0));
    if (mostly(place))
        return str("Made of the site's name");
    static const QStringList common { str("password"), str("passwort"), str("welcome"), str("iloveyou"), str("letmein"), str("monkey"), str("dragon"),
                                      str("football"), str("baseball"), str("superman"), str("batman"), str("princess"), str("sunshine"), str("shadow"),
                                      str("master"), str("admin"), str("login"), str("changeme"), str("secret"), str("computer"), str("internet"),
                                      str("samsung"), str("pokemon"), str("starwars"), str("charlie"), str("summer"), str("winter"), str("hello"), str("qwerty") };
    for (const QString &word : common)
        if (mostly(plain(word)))
            return str("A common word");
    const bool oneKind = std::all_of(password.begin(), password.end(), [](QChar c) { return c.isLower(); })
            || std::all_of(password.begin(), password.end(), [](QChar c) { return c.isUpper(); });
    if (oneKind && size < 11)
        return str("Short for only letters");
    return QString();
}

QByteArray PasswordRules::leakName(const QString &password)
{
    return QCryptographicHash::hash(password.toUtf8(), QCryptographicHash::Sha1).toHex().toUpper();
}

int PasswordRules::leaksIn(const QByteArray &answer, const QByteArray &name)
{
    // "0018A45C4D1DEF81644B54AB7F969B88D65:10", a line for each; the ones with
    // 0 only make every answer about as long as the others.
    const QByteArray rest = name.mid(5);
    int lines = 0;
    for (const QByteArray &line : answer.split('\n')) {
        const QByteArray l = line.trimmed();
        if (l.isEmpty())
            continue;
        bool number = false;
        const int count = int(qMin<qulonglong>(l.mid(36).toULongLong(&number), 2000000000));
        if (l.size() < 37 || l.at(35) != ':' || !number)
            return -1;
        ++lines;
        if (l.left(35).toUpper() == rest)
            return count;
    }
    return lines > 0 ? 0 : -1;
}

// ---- the check

PasswordCheck::PasswordCheck(Passwords *passwords, QObject *parent)
    : QObject(parent), m_passwords(passwords), m_server(str("https://api.pwnedpasswords.com/range/"))
{
    // For the tests: a made-up service on this computer.
    const QUrl server(qEnvironmentVariable("HERMOD_LEAK_SERVER"));
    if (server.host() == QLatin1String("127.0.0.1"))
        m_server = server;
    connect(passwords, &Passwords::changed, this, [this] {
        if (!m_logins.isEmpty())
            emit changed();
    });
}

void PasswordCheck::start(bool leaks)
{
    clear();
    const QList<Passwords::Readable> logins = m_passwords->readAll();
    if (!m_passwords->problem().isEmpty() && logins.isEmpty()) {
        m_problem = m_passwords->problem();
        emit changed();
        return;
    }
    QHash<QString, int> numbers;
    for (const Passwords::Readable &l : logins) {
        const QUrl url(l.origin);
        QString site = SiteData::siteOf(url.host());
        if (site.isEmpty())
            site = url.host();
        const int number = numbers.contains(l.password) ? numbers.value(l.password) : int(numbers.size()) + 1;
        numbers.insert(l.password, number);
        m_logins.append({ l.id, l.origin, site, l.username, PasswordRules::weakness(l.password, l.username, site), number, l.sealed });
    }
    if (leaks) {
        QSet<QByteArray> starts;
        for (auto it = numbers.cbegin(); it != numbers.cend(); ++it) {
            const QByteArray name = PasswordRules::leakName(it.key());
            m_names.insert(it.value(), name);
            starts.insert(name.left(5));
        }
        m_queue = starts.values();
        // Not in the order of the list.
        std::shuffle(m_queue.begin(), m_queue.end(), *QRandomGenerator::global());
        m_total = int(m_queue.size());
    }
    if (m_queue.isEmpty())
        return over();
    emit changed();
    for (int i = 0; i < atOnce; ++i)
        next();
}

void PasswordCheck::next()
{
    if (m_queue.isEmpty())
        return;
    const QByteArray start = m_queue.takeFirst();
    if (!m_network) {
        m_network = new QNetworkAccessManager(this);
        m_network->setRedirectPolicy(QNetworkRequest::ManualRedirectPolicy);
    }
    QNetworkRequest request(QUrl(m_server.toString() + QString::fromLatin1(start)));
    request.setTransferTimeout(20000);
    request.setRawHeader("Add-Padding", "true");
    request.setHeader(QNetworkRequest::UserAgentHeader, str("Hermod"));
    request.setAttribute(QNetworkRequest::CookieLoadControlAttribute, QNetworkRequest::Manual);
    request.setAttribute(QNetworkRequest::CookieSaveControlAttribute, QNetworkRequest::Manual);
    QNetworkReply *reply = m_network->get(request);
    ++m_waiting;
    connect(reply, &QNetworkReply::finished, this, [this, reply, start, run = m_run] {
        reply->deleteLater();
        if (run != m_run)
            return;
        --m_waiting;
        const QByteArray answer = reply->error() == QNetworkReply::NoError
                && reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() == 200 ? reply->readAll() : QByteArray();
        bool good = true;
        for (auto it = m_names.cbegin(); it != m_names.cend(); ++it) {
            if (!it.value().startsWith(start))
                continue;
            const int count = PasswordRules::leaksIn(answer, it.value());
            good = good && count >= 0;
            if (count > 0)
                m_leaked.insert(it.key(), count);
        }
        if (!good) {
            ++m_failed;
            m_problem = reply->error() == QNetworkReply::NoError ? str("Have I Been Pwned sent something that isn't an answer.")
                                                                 : str("Have I Been Pwned can't be reached: %1").arg(netProblem(reply));
            // It won't get better with the rest of them.
            if (m_failed >= 3)
                m_queue.clear();
        } else {
            ++m_done;
        }
        if (!m_queue.isEmpty())
            next();
        if (!busy())
            return over();
        emit changed();
    });
}

void PasswordCheck::over()
{
    m_names.clear();
    m_time = double(QDateTime::currentMSecsSinceEpoch());
    emit changed();
}

void PasswordCheck::stop()
{
    if (!busy())
        return;
    ++m_run;
    m_queue.clear();
    m_waiting = 0;
    m_problem = str("You stopped it before all were looked up.");
    over();
}

void PasswordCheck::clear()
{
    ++m_run;
    m_logins.clear();
    m_leaked.clear();
    m_names.clear();
    m_queue.clear();
    m_waiting = m_done = m_total = m_failed = 0;
    m_time = 0;
    m_problem.clear();
    emit changed();
}

QVariantList PasswordCheck::findings() const
{
    if (m_logins.isEmpty())
        return {};
    const QHash<int, QByteArray> now = m_passwords->sealedNow();
    QHash<int, QStringList> sites; // with the same password
    QList<One> still;
    for (const One &l : m_logins) {
        if (now.value(l.id) != l.sealed)
            continue;
        still.append(l);
        if (!sites[l.same].contains(l.site))
            sites[l.same].append(l.site);
    }
    QVariantList out;
    for (const One &l : std::as_const(still)) {
        QStringList others = sites.value(l.same);
        others.removeOne(l.site);
        const int leaked = m_leaked.value(l.same);
        if (!leaked && others.isEmpty() && l.weak.isEmpty())
            continue;
        out.append(QVariantMap { { str("id"), l.id }, { str("origin"), l.origin }, { str("site"), l.site }, { str("username"), l.username },
                                 { str("leaked"), leaked }, { str("shared"), others }, { str("weak"), l.weak } });
    }
    std::stable_sort(out.begin(), out.end(), [](const QVariant &a, const QVariant &b) {
        const auto rank = [](const QVariant &v) {
            const QVariantMap m = v.toMap();
            return (m.value(str("leaked")).toInt() > 0 ? 4 : 0) + (m.value(str("shared")).toStringList().isEmpty() ? 0 : 2) + (m.value(str("weak")).toString().isEmpty() ? 0 : 1);
        };
        const int x = rank(a), y = rank(b);
        return x != y ? x > y : a.toMap().value(str("site")).toString() < b.toMap().value(str("site")).toString();
    });
    return out;
}
