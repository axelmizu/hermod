// The menu entries of site apps (SiteApps): one .desktop file each, in
// ~/.local/share/applications. They are the only list there is: a site app
// is gone when its file is.
#pragma once

#include <QList>
#include <QString>

struct SiteApp
{
    QString id;      // "mail-3fa9c1"
    QString name;
    QString url;     // where it starts
    QString profile; // the id of the profile it runs in, "" for the first one
    QString icon;    // a picture's full path
};

namespace DesktopApps {

// "org.valkyrieos.Browser.<id>": the file's name, and its windows' app id.
QString appId(const QString &id);
// The same site in the same profile always gets the same id.
QString makeId(const QString &name, const QString &url, const QString &profile);
bool validId(const QString &id);

QList<SiteApp> list();
// id is "" if there's no such site app.
SiteApp find(const QString &id);
// An error, or "".
QString write(const SiteApp &app);
// Only ever a site app's own file.
bool remove(const QString &id);
void removeAllOf(const QString &profile);

// One line of plain text, at most max characters long.
QString plainName(const QString &name, int max);

} // namespace DesktopApps
