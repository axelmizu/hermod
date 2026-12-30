// Web addresses as they're shown and typed (src/addresses.cpp).
#include "../src/addresses.h"

#include <QCoreApplication>
#include <QDir>
#include <cstdio>

static int failures = 0;

static void is(const QString &got, const char *wanted, const char *what)
{
    const bool ok = got == QString::fromUtf8(wanted);
    std::printf("%s  %s\n", ok ? "ok  " : "FAIL", what);
    if (!ok) {
        std::printf("      got \"%s\", wanted \"%s\"\n", qPrintable(got), wanted);
        ++failures;
    }
}

static QString u(const char *s) { return QString::fromUtf8(s); }

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    using namespace Addresses;

    // Shown
    is(shown(u("https://example.com/")), "example.com", "a site, without https:// and the last slash");
    is(shown(u("http://example.com:8080/a%20b?q=1#x")), "example.com:8080/a b?q=1#x", "a page, with its port, query and place");
    is(shown(u("https://example.com/caf%C3%A9/")), "example.com/café", "its path is readable");
    is(shown(u("https://google.com@evil.example/")), "evil.example", "no user name that looks like a site");
    is(shown(u("https://google.com%2Flogin:pw@evil.example/x")), "evil.example/x", "nor one with a password");
    is(editable(u("https://google.com@evil.example/x?y#z")), "https://evil.example/x?y#z", "nor while it's edited");
    is(shown(u("https://xn--80ak6aa92e.com/")), "xn--80ak6aa92e.com", "Cyrillic that passes for apple.com is given away");
    is(editable(u("https://xn--80ak6aa92e.com/a")), "https://xn--80ak6aa92e.com/a", "while it's edited too");
    is(siteName(u("https://www.xn--80ak6aa92e.com/a")), "xn--80ak6aa92e.com", "and in messages");
    is(safeHost(u("gооgle.com")), "xn--ggle-55da.com", "Latin mixed with Cyrillic");
    is(safeHost(u("ıcloud.com")), "xn--cloud-m4a.com", "a dotless i");
    is(shown(u("https://xn--mnchen-3ya.de/")), "münchen.de", "German stays readable");
    is(safeHost(u("пример.рф")), "пример.рф", "so does Russian");
    is(safeHost(u("ра.рф")), "ра.рф", "even letters like Latin ones, where the ending is Russian");
    is(safeHost(u("правда.com")), "правда.com", "and Russian under .com that can't be taken for Latin");
    is(safeHost(u("日本語.jp")), "日本語.jp", "Japanese");
    is(safeHost(u("例え-abc.jp")), "例え-abc.jp", "Japanese with Latin letters");
    is(safeHost(u("한국.kr")), "한국.kr", "Korean");
    is(safeHost(u("مثال.com")), "مثال.com", "Arabic");
    is(safeHost(u("192.168.1.1")), "192.168.1.1", "a number");
    is(shown(u("http://[::1]:3000/x")), "[::1]:3000/x", "a long number");
    is(shown(u("https://evil.example/%E2%80%AEmoc.elgoog")), "evil.example/%E2%80%AEmoc.elgoog", "nothing that turns the text around");
    is(shown(u("https://evil.example/%E2%80%8B%E3%80%80x")), "evil.example/%E2%80%8B%E3%80%80x", "no characters nobody sees");
    is(shown(u("file:///home/me/a%20b.html")), "/home/me/a b.html", "a file");
    is(shown(u("about:blank")), "about:blank", "about:");
    is(shown(QString()), "", "nothing");
    is(editable(u("mailto:a@example.com")), "mailto:a@example.com", "other links are left alone");
    is(siteName(u("https://www.example.com/x")), "example.com", "a site's name in messages");

    is(siteName(u("xn--80ak6aa92e.com")), "xn--80ak6aa92e.com", "or a bare one");

    // Typed
    is(typed(u("shop.test/x")), "http://shop.test/x", "a website being made");
    is(typed(u("example.com")), "https://example.com", "a site");
    is(typed(u(" example.com/a?b=c#d ")), "https://example.com/a?b=c#d", "a page of one");
    is(typed(u("example.co.uk:8080/x")), "https://example.co.uk:8080/x", "with a port");
    is(typed(u("https://example.com/a b")), "https://example.com/a%20b", "a full address");
    is(typed(u("münchen.de")), "https://xn--mnchen-3ya.de", "a German site");
    is(typed(u("пример.рф/x")), "https://xn--e1afmkfd.xn--p1ai/x", "a Russian site");
    is(typed(u("node.js")), "", "node.js is words");
    is(typed(u("config.yaml")), "", "so is a file's name");
    is(typed(u("node.js:3000")), "http://node.js:3000", "unless it has a port");
    is(typed(u("1.5")), "", "a number is words");
    is(typed(u("1.2.3.400")), "", "and one that can't be an address");
    is(typed(u("two words.com")), "", "words");
    is(typed(u("file: command not found")), "", "words after file:");
    is(typed(u("data: structures in c")), "", "after data:");
    is(typed(u("data:text/html,hi")), "data:text/html,hi", "a data: address");
    is(typed(u("about:blank")), "about:blank", "about:");
    is(typed(u("javascript:alert(1)")), "", "never javascript:");
    is(typed(u("nas.lan")), "http://nas.lan", "something at home, without a certificate");
    is(typed(u("raspberrypi.local/x")), "http://raspberrypi.local/x", "another");
    is(typed(u("192.168.1.1")), "http://192.168.1.1", "by number");
    is(typed(u("localhost:3000")), "http://localhost:3000", "this computer");
    is(typed(u("nas.lan:8443")), "https://nas.lan:8443", "https where the port is for that");
    is(typed(u("[::1]:3000/x")), "http://[::1]:3000/x", "a long number");
    is(typed(u("/tmp/a b")), "file:///tmp/a%20b", "a file");
    is(typed(u("~/x")), (QStringLiteral("file://") + QDir::homePath() + QStringLiteral("/x")).toUtf8().constData(), "one at home");

    if (failures)
        std::fprintf(stderr, "%d failed\n", failures);
    else
        std::printf("addresses: all passed\n");
    return failures ? 1 : 0;
}
