// GLib's headers before Qt's: both use the word "signals".
#include <gio/gio.h>
#include <gio/gdesktopappinfo.h>

#include "otherbrowsers.h"

#include <algorithm>

#include <QUrl>
#include <QVariantMap>

namespace {

struct Browser { QString id, name; };

bool isBrowser(GAppInfo *app)
{
    const char *id = g_app_info_get_id(app);
    if (!id || !G_IS_DESKTOP_APP_INFO(app) || !g_app_info_should_show(app) || !g_app_info_supports_uris(app))
        return false;
    // Hermod, its site apps and its little window.
    if (QByteArray(id).startsWith("org.valkyrieos.Browser."))
        return false;
    const char *categories = g_desktop_app_info_get_categories(G_DESKTOP_APP_INFO(app));
    if (!categories || !QByteArray(categories).split(';').contains("WebBrowser"))
        return false;
    // From its own entry: mimeinfo.cache isn't always up to date.
    for (const char **type = g_app_info_get_supported_types(app); type && *type; ++type)
        if (qstrcmp(*type, "x-scheme-handler/https") == 0)
            return true;
    return false;
}

QList<Browser> find()
{
    QList<Browser> out;
    GList *all = g_app_info_get_all();
    for (GList *at = all; at; at = at->next) {
        auto *app = static_cast<GAppInfo *>(at->data);
        if (isBrowser(app))
            out.append({ QString::fromUtf8(g_app_info_get_id(app)), QString::fromUtf8(g_app_info_get_display_name(app)).simplified().left(40) });
    }
    g_list_free_full(all, g_object_unref);

    QString standard;
    if (GAppInfo *app = g_app_info_get_default_for_type("x-scheme-handler/https", TRUE)) {
        standard = QString::fromUtf8(g_app_info_get_id(app));
        g_object_unref(app);
    }
    std::sort(out.begin(), out.end(), [&standard](const Browser &a, const Browser &b) {
        if ((a.id == standard) != (b.id == standard))
            return a.id == standard;
        return a.name.localeAwareCompare(b.name) < 0;
    });
    return out;
}

} // namespace

QVariantList OtherBrowsers::list()
{
    QVariantList out;
    for (const Browser &b : find())
        out.append(QVariantMap { { QStringLiteral("id"), b.id }, { QStringLiteral("name"), b.name } });
    return out;
}

bool OtherBrowsers::open(const QString &id, const QString &url)
{
    const QUrl address(url);
    const QString scheme = address.scheme();
    if (!address.isValid() || address.host().isEmpty() || (scheme != QLatin1String("https") && scheme != QLatin1String("http")))
        return false;
    const QList<Browser> known = find();
    if (std::none_of(known.begin(), known.end(), [&id](const Browser &b) { return b.id == id; }))
        return false;
    GDesktopAppInfo *app = g_desktop_app_info_new(id.toUtf8().constData());
    if (!app)
        return false;
    // What Hermod set for its own engine, and tests for this Hermod, isn't for it.
    GAppLaunchContext *context = g_app_launch_context_new();
    for (const QByteArray &entry : { QByteArray("QT_QUICK_CONTROLS_STYLE"), QByteArray("QTWEBENGINE_CHROMIUM_FLAGS"),
                                     QByteArray("QTWEBENGINE_DICTIONARIES_PATH"), QByteArray("QT_WAYLAND_DISABLED_INTERFACES") })
        g_app_launch_context_unsetenv(context, entry.constData());
    gchar **names = g_listenv();
    for (gchar **name = names; name && *name; ++name)
        if (g_str_has_prefix(*name, "HERMOD_"))
            g_app_launch_context_unsetenv(context, *name);
    g_strfreev(names);

    const QByteArray encoded = address.toEncoded();
    GList *uris = g_list_append(nullptr, const_cast<char *>(encoded.constData()));
    const bool ok = g_app_info_launch_uris(G_APP_INFO(app), uris, context, nullptr);
    g_list_free(uris);
    g_object_unref(context);
    g_object_unref(app);
    return ok;
}
