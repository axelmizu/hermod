// Encrypted DNS: the addresses asked, one's own typed in, and reading answers.
#include "../src/securedns.h"

#include <QCoreApplication>
#include <cstdio>

static int failures = 0;
#define CHECK(x) do { if (!(x)) { std::printf("FAILED line %d: %s\n", __LINE__, #x); ++failures; } } while (0)
static QString s(const char *t) { return QString::fromLatin1(t); }

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);

    const QVariantList all = SecureDns::providers();
    CHECK(all.size() >= 3);
    for (const QVariant &p : all) {
        const QVariantMap m = p.toMap();
        const QString at = SecureDns::address(m[s("id")].toString(), QString());
        CHECK(at.startsWith(s("https://")) && !at.contains(QLatin1Char('{')));
        CHECK(!m[s("name")].toString().isEmpty() && !m[s("about")].toString().isEmpty());
        CHECK(SecureDns::problem(at).isEmpty());
    }
    CHECK(SecureDns::address(QString(), s("https://dns.example/dns-query")).isEmpty());
    CHECK(SecureDns::address(s("nobody"), s("https://dns.example/dns-query")).isEmpty());

    // One's own, as it's typed in.
    const auto own = [](const char *t) { return SecureDns::address(s("custom"), s(t)); };
    CHECK(own("https://dns.example/dns-query") == s("https://dns.example/dns-query"));
    CHECK(own("  dns.example/dns-query ") == s("https://dns.example/dns-query"));
    CHECK(own("https://dns.example/dns-query{?dns}") == s("https://dns.example/dns-query"));
    CHECK(own("https://10.0.0.2:8443/q?id=me") == s("https://10.0.0.2:8443/q?id=me"));
    for (const char *wrong : { "", " ", "http://dns.example/dns-query", "https://dns.example", "https://dns.example/", "dns.example", "tls://dns.example/x",
                               "https://", "https://me:secret@dns.example/q", "https://dns.example/{other}", "https://dns.example/q#x", "two words/q", "javascript:alert(1)" }) {
        CHECK(own(wrong).isEmpty());
        CHECK(!SecureDns::problem(s(wrong)).isEmpty());
    }

    // The question for www.gstatic.com, as RFC 1035 has it.
    CHECK(SecureDns::question("www.gstatic.com").toHex() == "0000010000010000000000000377777707677374617469630363" "6f6d0000010001");

    const auto answer = [](const char *hex) { return SecureDns::judge(QByteArray::fromHex(hex)); };
    CHECK(answer("000081800001000100000000") == s("works"));
    CHECK(answer("000081830001000000000000") == s("unusable"));   // no such name
    CHECK(answer("000081800001000000000000") == s("unusable"));   // no address
    CHECK(answer("000081820001000100000000") == s("unusable"));   // the server has a problem
    CHECK(answer("000001000001000100000000") == s("silent"));     // a question, not an answer
    CHECK(answer("") == s("silent"));
    CHECK(answer("0000818000") == s("silent"));
    CHECK(SecureDns::judge("<html>Not found</html>") == s("silent"));

    // Nothing to ask.
    SecureDns dns;
    dns.check(QString(), QString());
    CHECK(dns.state().isEmpty());

    std::printf(failures ? "%d failed\n" : "securedns: ok\n", failures);
    return failures ? 1 : 0;
}
