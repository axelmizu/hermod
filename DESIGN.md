# Hermod — Browser (ValkyrieOS)

Name: Hermod (Hermóðr), the messenger of the gods, who rode between the
worlds. Follows the OS convention "<Norse name> — <function>". App id and
desktop file: org.valkyrieos.Browser. Program: valkyrie-browser, with the
alias hermod (like valkyrie-music and bragi). Logo rune: ᚼ (U+16BC, h).
The shell already uses runes, e.g. ᚹ.

Until 0.1.0 it was called Heimdall, which is also the name of the
ValkyrieOS lock screen (valkyrie-lock installs /usr/bin/heimdall). On its
first start Hermod moves ~/.config/valkyrieos/heimdall.conf and
~/.local/share/valkyrieos/heimdall (with QtWebEngine/heimdall inside) to the
new name, unless a Heimdall is still open. The history and bookmarks
database keeps its old name "heimdall", since its file name comes from it.

## Theme (from valkyrie-settings and quickshell/Theme.qml)
Read ~/.config/valkyrie/settings.conf (key=value) and watch it:
theme, accent, text_size (percent), window_opacity (percent).
Order of each palette: bg, surface, raised, border, text, subtext.
- dark (default): #0D0F14 #161A22 #222834 #2E3440 #ECEFF4 #A3B1C2
- aurora: #0F1B22 #142630 #1D3440 #2A4652 #ECEFF4 #A9C6C6
- light: #ECEFF4 #E5E9F0 #D8DEE9 #C3CCDA #2E3440 #4C566A (inferred)
- high contrast: #000000 #1A1A1A #262626 #FFFFFF #FFFFFF #E6E6E6 (inferred)
Accents: ice #88C0D0, aurora #8FBCBB, green #A3BE8C, amber #EBCB8B,
ember #D08770, crimson #BF616A, violet #B48EAD.
Fonts: Inter when it is installed, otherwise Noto Sans; JetBrainsMono Nerd Font
for mono. Radii 8/10/12, font sizes 11-13 px, rows 28-30 px, animations
140/240/340 ms. Apps are frameless and draw their own header.

## Plan
C++ main plus QML, built with meson. Qt 6.12 and qt6-webengine.
No changes to the engine.
- main.cpp: QtWebEngineQuick::initialize, setDesktopFileName, single
  instance over QLocalServer (forwards URLs), a Backend QObject (moc)
  with osSettings and a watcher, clearCookies(profile) and
  urlFromInput(text).
- QML: frameless window with tabs in the header and min/max/close;
  startSystemMove/startSystemResize; address bar with lock icon and
  suggestions (history and bookmarks in LocalStorage SQLite); QML
  new-tab page; bookmarks bar; history, bookmarks and downloads panels;
  find in page; zoom; themed context menu; fullscreen; private window
  (off-the-record profile); settings in QtCore Settings (search engine,
  default DuckDuckGo; startup page).
- Safety: permission prompts denied by default (answers remembered since
  0.1.3, see below); certificate errors rejected, with "continue" only behind
  Advanced. There is no Safe Browsing (since 0.2.4 there are lists, see
  below), so tell the user to keep Firefox for banking.
- Installs bin/valkyrie-browser, the bin/hermod alias,
  share/applications/org.valkyrieos.Browser.desktop and a hicolor icon
  (in ValkyrieOS from its pacman package, under /usr). Do not set it as
  the default browser without asking.

## Extensions (added 2026-12-17)

Qt WebEngine 6.10+ has `QWebEngineExtensionManager` (`profile.extensionManager`):
install from a .zip or folder (Hermod also unpacks .crx), Manifest V3 only,
not in off-the-record profiles. Installed extensions load **switched off** at
every start, so Hermod keeps the ids switched on in `enabledExtensions`
(hermod.conf) and switches them back on as they load. Popups: the
extension's `actionPopupUrl` in a WebEngineView with the same profile.

What the engine provides (checked with a probe extension, Qt WebEngine 6.140.1):
alarms, declarativeNetRequest (see below), i18n, management, offscreen, runtime,
storage, tabs (only `update`), webRequest. Missing: tabs (rest), windows,
action, contextMenus, scripting, userScripts, webNavigation, cookies, permissions.

declarativeNetRequest is present but broken in 6.140.1, so no MV3 ad blocker
works (tested with AdGuard 5.6.3 chrome-mv3.zip and a minimal probe):
- static rulesets from the manifest never switch on (`getEnabledRulesets()` → []);
- `updateEnabledRulesets` and `updateDynamicRules` never resolve;
- `updateSessionRules` crashes the browser process (SIGSEGV in libQt6WebEngineCore).
The Extensions panel warns on extensions that ask for declarativeNetRequest.
AdGuard additionally stops at startup on `chrome.tabs.onUpdated` (missing).
Re-test after Qt WebEngine updates.

Test hooks: HERMOD_INSTALL_EXTENSION=<zip|crx|folder> installs at startup;
HERMOD_DEBUG_CONSOLE=1 prints pages' console messages;
HERMOD_SCREENSHOT_DELAY=<ms>; HERMOD_SCREENSHOT_PANEL=extensions|extpopup.
Note: if your DNS already blocks ad domains (Pi-hole and the like), map
them to real IPs to test blocking, with Chromium's
"--host-resolver-rules=MAP host ip,..." (quoted inside QTWEBENGINE_CHROMIUM_FLAGS).

## Ad blocking and Chrome Web Store (added 2026-12-17)

**Ad blocking is built in** (src/adblock.cpp), because extensions can't block
here (declarativeNetRequest is broken in Qt WebEngine 6.140.1, see above).
- `AdBlocker` is a `QWebEngineUrlRequestInterceptor` on both profiles. It
  never blocks the page itself. Third-party checks use libpsl.
- Lists come from AdGuard (GPL-3.0), filters.adtidy.org/extension/chromium/filters/<id>.txt.
  Base (2) and Tracking Protection (3) are on by default. Social (4),
  Cookie Notices (18), Popups (19) and Other Annoyances (21) are optional.
  They are cached in ~/.local/share/valkyrieos/hermod/adblock, checked 3 s
  after start and then every 6 h, and downloaded again when older than 4 days.
- Supported rules: `||host^`, patterns with `* ^ | ||`, `@@` exceptions,
  types, `third-party`, `domain=`, `important`, `badfilter`, page exceptions
  (`$document`, `$generichide`, `$elemhide`, `$specifichide`, `$urlblock`),
  and `##`, `#@#`, `#$#` hiding rules.
- Skipped: regex rules, redirect, removeparam, csp, `$$`, `#?#`
  extended CSS, and `#%#` scriptlets. So no YouTube video ads.
- Hiding is one constructed style sheet, added in an isolated world at
  document creation. If the page loaded before the lists, it is added late.
- Measured with Base + Tracking: 672k rules, 0.5 s to load on a worker
  thread, about 51 MB, about 20 µs per request. Requests wait for the first
  load (at most 3 s).
- Settings are in hermod.conf `[adblock]`: enabled, lists, allowedSites,
  updated/<id>.
- AdGuard's own lists switch off generic hiding on 127.0.0.1 and localhost.
  To test hiding, map a made-up name: `MAP adtest.example 127.0.0.1` in
  `--host-resolver-rules`.
- Result: the 9-script ad test went from 0/9 (no blocking, or the AdGuard
  extension) to 9/9 blocked, and jQuery still loads.

**Chrome Web Store.** On chromewebstore.google.com/detail/... pages, StoreBar
offers "Add to Hermod".
- `Backend::downloadStoreExtension` fetches the CRX the way Chrome does
  (clients2.google.com/service/update2/crx, prodversion = engine's Chromium
  version). It is then installed like a file.
- Qt gives the extension its own id. `Prefs.storeExtensions` maps
  storeId:extensionId.
- Updates: see "Safer passwords, extensions kept up to date (0.3.3)".
- Store items Google no longer serves (for example Manifest V2 uBlock
  Origin) get a clear error. The bar is hidden on the store's /error pages.
- Tested: Dark Reader installs, but it doesn't run. It needs Chrome
  extension features Qt lacks.
- Test hook: HERMOD_INSTALL_EXTENSION=<32-letter store id>. The screenshot
  panel "shield" opens the shield popup.
- Toolbar (after user feedback): the ad blocking shield is its own toolbar
  button with a count badge. It is always shown, and its popup has the main
  on/off switch plus the per-site switch. A puzzle-piece button opens a menu
  with "Chrome Web Store" and "Manage extensions" (hidden in private
  windows). There is also a store button at the top of the Extensions panel
  and a "Chrome Web Store" row in the ☰ menu.
- **The store's own button works** (data/store-shim.js).
  - Why the store said "Item currently unavailable": it installs through
    `chrome.webstorePrivate`, which only Google Chrome has (and Edge, Brave,
    Opera, which reimplement it). The store also sees the brand "Chromium",
    not "Google Chrome".
  - On chromewebstore.google.com, Hermod adds a stand-in in the page's
    main world at document creation. It is not added in private windows.
  - Stand-in answers: getExtensionStatus, getFullChromeVersion,
    isInIncognitoMode, getReferrerChain, shouldShowEnterprisePromotionBanner,
    beginInstallWithManifest3 and completeInstall. It also replaces
    `chrome.management` getAll, get and uninstall with store ids, and the
    onInstalled/onUninstalled/onEnabled/onDisabled events. The store waits
    for onInstalled before its button turns into "Remove from Chrome".
  - Talking to Hermod: the stand-in sends console messages. Tab accepts
    them only from `userscript:hermod-store` on the store host. Hermod
    replies with runJavaScript, calling `__hermodStore.reply`.
  - Every install or removal needs the user's click in StoreBar. A
    completeInstall that wasn't approved in Hermod is refused.
  - If the store doesn't call getExtensionStatus within 4 s (Google changed
    something), StoreBar falls back to its own "Add to Hermod" button.
  - Tested: add, cancel, remove; the store's button state follows along.
- Testing: test copies must get their own TMPDIR. Otherwise they find the
  user's running Hermod (single-instance socket /tmp/hermod-<uid>) and
  open their URL there.

## Wallpaper on the new-tab page (0.1.1)

The new-tab page shows the desktop wallpaper of every desktop that has none
of its own (`wallpaper_desktop_N` is not followed: Hermod doesn't know which
desktop it is on). src/wallpaper.cpp follows valkyrie-core/src/wallpaper.rs,
which the lock screen also uses, reading `wallpaper`, `dynamic_wallpaper`,
`wallpaper_folder` (it may repeat) and `wallpaper_options` from
~/.config/valkyrie/settings.conf:
- a picture path: that picture;
- `dynamic_wallpaper=true`: the time-of-day picture (morning 5-8,
  day 9-16, evening 17-20, night 21-4);
- `slideshow:{...}`: the slide the desktop shows now, with the same
  interval, offset, pause and shuffle (xorshift permutation) rules, from its
  folder or from the gallery (system wallpapers, ~/Pictures/Wallpapers, then
  the `wallpaper_folder`s);
- `wallpaper-engine:{...}`: the project's preview (`preview.gif` plays as
  an animation); a video project also plays live;
- `video:"..."`: the video plays live.
The still under a video is the Wallpaper Engine preview, or the desktop's
freedesktop thumbnail (~/.cache/thumbnails/large/<md5 of the file URI>.png,
only when its Thumb::MTime matches the video), or the default wallpaper.
Anything missing falls back to /usr/share/backgrounds/valkyrieos/fjord-aurora.jpg.

Live video: Qt Multimedia's MediaPlayer with no audio output (silent),
looping, and only while the page is showing; a hidden page drops the source,
so background tabs hold no decoder. When live wallpapers are paused in
Settings (`wallpaper_options.paused`), only the still shows. The battery and
full-screen pause options are not followed. A 60 s timer picks up the next
time of day, slide or thumbnail.

Testing: `meson test -C build` (28 checks; the shuffle and thumbnail name
were computed with a separate Python port of the Rust code). Offscreen
screenshots need `QT_QUICK_BACKEND=rhi QSG_RHI_BACKEND=opengl`: the offscreen
platform's default software scene graph can't draw video. The settings file
is read from $HOME, so tests use a throwaway HOME.

## Notifications, sleeping tabs, developer tools, import (0.1.2)

**Site notifications** (src/notifier.cpp): each profile's presentNotification
goes to the freedesktop notification service over D-Bus (valkyrie-notify on
ValkyrieOS) as app "Hermod" with the hint desktop-entry=org.valkyrieos.Browser,
so a click brings Hermod forward. The site's icon is saved to
~/.cache/valkyrieos/hermod/notifications (emptied at start) and sent as
image-path; the site's host is the body's last line. A notification with the
same origin and tag replaces the earlier one (replaces_id). A click
(ActionInvoked "default") tells the page and shows a tab of that site; closing
it on the desktop tells the page; a page that closes its notification takes
it off the desktop (CloseNotification). Permission is asked per site as
before (remembered since 0.1.3).

**Sleeping tabs** (Tab.rest, every minute): a tab out of sight for 5 minutes
is frozen (its scripts pause), and after an hour unloaded (Discarded; it
reloads when shown, keeping its address, title and history). Never past
Qt's recommendedState, which keeps a page playing sound active and only
allows Discarded after Frozen. Hermod adds its own rules: a site allowed to
send notifications or to use the camera, microphone or screen (it may be
in a call), or a tab with its developer tools open, isn't touched;
and a page with text typed but not sent (a changed field or choice, or a
focused editor with text, checked just before freezing, in the main frame
only) is frozen but never unloaded. Settings → Tabs turns it off. A sleeping
tab's chip fades. BrowserWindow.activate sets a tab Active before it shows,
as Qt requires.

**Developer tools** (DevTools.qml): Chromium's inspector in a window of its
own, using the tab's profile (so a private tab's tools keep nothing). F12 or
Ctrl+Shift+I opens or closes them; "Inspect" in the page menu opens them at
that element. They close with their tab.

**Import** (src/importer.cpp, ImportView.qml; Settings → Other browsers):
bookmarks and history from Firefox, LibreWolf, Floorp, Waterfox, Zen and
Mullvad Browser (profiles.ini, places.sqlite; Firefox 147+ keeps them in
~/.config/mozilla/firefox), Chrome, Chromium, Brave, Vivaldi, Edge, Opera,
Yandex and Thorium (Local State, Bookmarks, History), Falkon, qutebrowser,
GNOME Web (history only: its bookmarks file is GVDB) and Konqueror (XBEL),
including Flatpak and Snap folders; or any exported bookmarks file (Netscape
HTML or XBEL). Databases are read from copies (browsers lock them while they
run), the newest 50,000 history entries at most, pages only (http, https,
file). Hermod's bookmarks are a flat list, so folders are flattened in the
other browser's order (Firefox: toolbar, menu, other, mobile; tags left out),
after Hermod's own; bookmarks Hermod has are skipped. A page in both keeps
Hermod's title and takes the larger visit count and later visit, so importing
twice changes nothing. Written straight into Store.qml's SQLite file (the MD5
of "heimdall") on a worker thread. Saved passwords aren't imported.
A browser installed (a program in PATH, a Flatpak or a Snap) but never opened
has no profile yet: the import page names it and says to open it first, and
looks again whenever Hermod comes back to the front.

Testing: `meson test -C build` runs the importer on made-up profiles of each
kind (tests/import-test.cpp). Switches for offscreen runs: HERMOD_TAB_SLEEP=
freeze,unload (seconds), HERMOD_TEST_GRANT=notifications (no prompt),
HERMOD_SCREENSHOT_TAB=n, HERMOD_SCREENSHOT_PANEL=import|devtools,
HERMOD_IMPORT=<browser name>, and HERMOD_DEBUG_CONSOLE=1 logs [sleep] and
[devtools] lines. Offscreen screenshots don't capture web content (only
Hermod's own QML), so pages are checked through their console. Notifications
were tested on a private bus (dbus-run-session) against a stand-in server.

## Site permissions, tab dragging, zoom per site, printing, HTTPS-only, download notifications (0.1.3)

**Site permissions** (PermissionsView.qml; Settings → Privacy → Site
permissions): the normal profile's persistentPermissionsPolicy is
StoreOnDisk, so answers to the permission bar outlive Hermod
(~/.local/share/valkyrieos/hermod/QtWebEngine/hermod/permissions.json);
private windows keep them in memory, for their session. Qt only stores some kinds
(QWebEnginePermission::isPersistent): notifications, location, the
clipboard and local fonts. The camera, microphone, screen sharing and
mouse lock are asked for every time, as before. The page lists
profile.listAllPermissions() by site, with a switch (grant/deny) and a
button to forget (reset: the site asks again). A WebEnginePermission held
in QML doesn't follow later changes, so its state is read again with
profile.queryPermission whenever the page refreshes.

**Tab dragging** (TabChip.qml, BrowserWindow.tabDropped): a chip dragged
along the strip moves by whole tabs; dragged more than 60 px above or below
the strip, the tab moves to a new window of the same kind
(app.moveTabToNewWindow: detachTab then adoptTab), keeping its page, history
and state without a reload. The window's last tab can't be dragged out.
Ctrl+Shift+Page Up/Down moves the current tab. The drag distance is measured
from the press point in scene coordinates, and copied as plain numbers
before the offset is reset: a point read from a QML property is a live
reference to it.

**Zoom per site** (Store.zoomFor/setZoom, table zoom(host, factor)): the zoom
of a site (host) is saved and every tab of that site follows a change;
Ctrl+0 deletes the row. It's applied when the address changes and when the
page has loaded, not when loading starts (that redraws the old page at the
new size). Private windows start from the saved level and share their own
changes in memory for their session, never saved.

**Printing** (src/printer.cpp; Ctrl+P, the menu, the page menu, or a page's
window.print()): through the desktop's print portal
(org.freedesktop.portal.Print), which on ValkyrieOS shows the GTK print
dialog. PreparePrint opens the dialog; its page setup chooses the paper
(by size in mm, then by PPD name; "B5" is the Japanese size, ISO B5 is
"ISOB5"; else A4) and orientation; the page is printed to a PDF in
~/.cache/valkyrieos/hermod/print (emptied at start and exit) with that paper,
and the PDF goes to Print as a file descriptor with the dialog's token.
Hermod remembers the printer and settings for the next dialog while it runs.
Without a print service it says printing isn't available. "Save page as PDF"
is still in the menu.

**HTTPS-only mode** (Settings → Privacy → Always use secure connections, on by
default; Tab.qml onNavigationRequested, HttpsWarning.qml): a main-frame
http:// navigation without form data is held back and asked for over https://
instead (port 80 becomes 443; other ports are kept). If the https:// load
fails, has a bad certificate or is redirected back to http://, the tab shows a
warning with Go back (or Close tab) and "Continue to the unsecured site",
which allows that host over http:// until Hermod closes (from a private
window: for its session, and not in normal windows). The tab title and
address bar show the http:// address that was held back. Left alone: hosts on
the user's computer or network (src/https.cpp: loopback, private, link-local
and 100.64.0.0/10 addresses, names without a dot, and .localhost, .local,
.lan, .home.arpa and .internal), and forms posted to http:// (not
re-sent). The https:// load starts after the navigation request returns:
starting it inside the request handler stops the web engine.

**Download notifications** (Notifier.downloadFinished): when a download
finishes or fails and no Hermod window is in front, a desktop notification
says so, with Open and "Show in folder", or for a failure the reason and
"Show downloads". A download whose connection breaks is Interrupted but not
isFinished (it could be resumed), so the end is watched on the state as well.
Qt's own text for interrupt reason 38 says the user canceled it, so Hermod
words the reasons itself (Main.failureText).

**Private sessions** (Main.startPrivateSession/endPrivateSession): all
private windows share one off-the-record WebEngineProfile, made when the
first one opens (by a WebEngineProfilePrototype of its own, as Qt wants since
6.9; destroying the prototype destroys its profile). When the last one closes
the session ends: the profile is destroyed (with it go its cookies, site storage, cache, permissions and
visited links; Qt has no call to clear site storage, so the profile itself
goes), and its private zoom levels, "Continue" choices and notifications
on the desktop are dropped. The next private window gets a new profile.
Before 0.1.3 one private profile lived until Hermod quit, though the
private new-tab page already said closing them all forgets everything.
A window is given its profile when it's made (BrowserWindow.profile is
required), so a closing window's tabs never switch profile. The old profile
is destroyed a second later, once windows and developer tools are gone; a
private download still running (or paused) keeps it until the download ends.
Its downloads then leave the downloads list (the files stay in Downloads).

**Import page** (from PR #3, between 0.1.2 and 0.1.3): a browser installed but
never opened is named, with a note to open it first; the page looks again
when Hermod comes back to the front.

Testing: `meson test -C build` also checks the local-host rules, the https://
address and the paper choice (tests/https-print-test.cpp). Offscreen runs:
HERMOD_TEST_STEPS="ms:action:argument;..." runs actions in the first window
at set times (click:x,y, drag:x1,y1,x2,y2, zoom:1, printPage,
moveCurrentTab:-1, selectTab:n, togglePanel:<page>, navigate:<url>,
openPrivate:<url>, closePrivate, and private.<action> for the newest
private window; press:<label> clicks the button with that text, tip or name,
scrolling it into sight first; swipe:dx,dy,steps,ms[,back[,stay]] is a made-up
touchpad movement over the page, and recordKeys:<action> makes Settings'
keyboard shortcuts wait for keys); mouse
input goes through qt_handleMouseEvent, as Qt's own tests do (events sent
straight to the window lose the moves). HERMOD_TEST_GRANT=download-
notifications notifies even with Hermod in front. HERMOD_DEBUG_CONSOLE=1 logs
[tabs], [https], [print], [private] and [downloads] lines. These were tested on a
private bus whose config has no service directories (so nothing real is
started) with stand-in notification and print portal services; HTTPS-only
through a local proxy that sends every host to 127.0.0.1 (Chromium's
--host-resolver-rules can't be used: QTWEBENGINE_CHROMIUM_FLAGS is split on
spaces).

## Saving tabs as you go, pinned tabs, tab search, dark mode for websites, privacy (0.1.4)

**Saving tabs as you go** (Store.saveSession, Main.saveSessionSoon): the tabs
of every normal window (address, title, pinned, the window's current tab, and
which window) are saved 1.5 s after a change, when a normal window closes, and
when Hermod quits. Before 0.1.4 they were saved only when the last window
closed, so a crash lost them. Ctrl+Q, the menu and SIGTERM, SIGINT or SIGHUP
all quit the same way: every window is saved first, then they close. A signal
handler can't call Qt, so main.cpp writes a byte to a socket pair and
Backend.quitRequested is sent from the event loop. "Continue where you left
off" reopens every window. Private windows are never saved.

**Restore after a crash**: Store's table state holds running=1 while Hermod
runs (startRun at start, endRun when it quits). If it's still 1 at the next
start, the last run didn't end properly (a crash, kill -9, power loss). With
"Open a new tab" at start, Hermod then offers "Restore N tabs" in a notice at
the bottom of the window; with "Continue where you left off" the tabs open
anyway.

**Pinned tabs** (right-click a tab → Pin tab; BrowserWindow.pinTab): a pinned
tab is a 40 px icon at the start of the strip. It moves only among pinned
tabs, and new tabs never open among them. Pinned tabs come back at every
start, whatever the start setting, in the first window. A window that becomes
the only normal window again (Hermod started private, or the last normal
window closed while a private one stayed open) gets them too, so its first
save doesn't drop them. The tab menu also mutes a tab, moves it to a new
window or closes it. Private tabs can be pinned but aren't saved.

**Tab search** (TabSearch.qml; Ctrl+Shift+A, the search button next to +, or
the menu): lists the tabs of every window of the same kind (this window's
first) and the recently closed tabs. Typed words filter by title and address.
Enter or a click goes to the tab (raising its window) or reopens a closed one.

**Dark mode for websites** (Settings → Dark mode for websites; Tab.darkMode,
WebEngineSettings.forceDarkMode): Chromium's automatic dark mode, which
darkens a light page's colours. It's a choice, not automatic. "Only on sites
I choose" (the default) turns it on per site with the switch in the menu or
the site popup. "On every site, except ones I turn it off for" turns it on
everywhere, and the same switch turns it off for a site. Choices are saved
per host in the table dark(host, dark); a choice equal to the default is
deleted. Private windows start from the saved choices and keep their own
changes in memory for the session. Pages aren't told the user prefers dark
(prefers-color-scheme stays light), so a site's own dark theme isn't chosen
for it.

**Global Privacy Control** (Settings → Privacy → Ask sites not to sell or
share my data; on by default): every request carries "Sec-GPC: 1", set in
AdBlock's request interceptor, which sees every request even with ad blocking
off. Pages see navigator.globalPrivacyControl = true, from a user script that
runs at document creation in every frame.

**Other sites' cookies** (Settings → Privacy → Block other sites' cookies; on
by default; src/sitedata.cpp): the cookie store's filter refuses a cookie
when Chromium marks the request third-party (a frame or resource from another
site), unless the page's site is in the exceptions list
(thirdPartyCookieSites, set with "Block other sites' cookies here" in the
site popup). Before 0.1.4 Hermod kept Qt's default and allowed them. A site
is the registrable domain from libpsl (www.bbc.co.uk → bbc.co.uk). An address
is its own site: libpsl reads 127.0.0.1 as a name, whose "site" would be 0.1.

**Clear cookies and site data** (the site popup): deletes the cookies of the
page's site (the domain and every name under it), then clears the page
origin's localStorage, sessionStorage, IndexedDB, Cache Storage and service
workers by a script in an isolated world, and reloads. Qt deletes cookies
only one by one, so SiteData keeps each profile's cookie list from
cookieAdded/cookieRemoved (until 0.2.4 that was all, and cookies from before
Hermod's last start were left; see "Clearing browsing data"). Qt has no call to clear one site's storage, so
storage of other names under the site (another subdomain) is left.

Testing: `meson test -C build` also checks the site rules
(tests/sitedata-test.cpp). Offscreen runs, besides the 0.1.3 actions:
togglePin, showTabSearch, type:<text> ("\\n" is Enter), tabMenu:n,
closeCurrent, toggleSiteDark, clearSiteData, openWindow:<url> and closeNormal;
HERMOD_DEBUG_CONSOLE=1 adds [session], [dark], [sitedata] and [tabs] search
lines. The crash offer was tested by killing Hermod with SIGKILL, a normal end
with SIGTERM. Dark mode was checked on pixels from a screenshot of the page
through Chromium's remote debugging (QTWEBENGINE_REMOTE_DEBUGGING). GPC was
checked with a local server that reports the header in a page and its frame.
Other sites' cookies were checked with a frame from https://secure.test
through the local proxy.

## Importing from Chrome signed in to Google, and encrypted bookmarks (0.1.5)

**Account bookmarks**: since mid-to-late 2025, a Chrome profile signed in to
a Google account keeps the account's bookmarks in AccountBookmarks, often
with no Bookmarks file at all; Hermod read only Bookmarks, so such a profile
gave no bookmarks. Both files are now read, in that order, without repeats
(Firefox fixed the same gap in its version 159: Mozilla bug 2071625).

**Encrypted bookmarks** (src/safestorage.cpp): Chromium's kEncryptBookmarks
(on by default) writes an encrypted copy of each file: EncryptedBookmarks2
and EncryptedAccountBookmarks2. Its default stage writes both copies; the
next stage writes only the encrypted one and deletes the clear file. The
whole JSON is encrypted as one blob by os_crypt: "v10" plus AES-128-CBC
with the key every Chromium knows ("peanuts"), or "v11" with a secret from
the desktop's keyring (Secret Service, attribute application=chrome,
chromium or brave; for other browsers every entry of the schema
chrome_libsecret_os_crypt_password_v2 is tried); the key is PBKDF2-SHA1 of the
secret with salt "saltysalt", one round, 16 bytes, and the IV is 16 spaces.
Hermod reads the clear file when there is one, and only otherwise asks the
keyring, once per import; a locked keyring shows the desktop's unlock prompt.
A wrong key sometimes decrypts to well-padded garbage, so a result counts only
if it is JSON with "roots". If the bookmarks can't be read, the import page
says so after what was imported (Importer's "note"). The same secret opens
Chrome's saved passwords, for a later password import. Not handled: Chrome
using KWallet directly on KDE Plasma (it keeps the secret there rather than
in the Secret Service), and the Secret portal some Flatpaks can use.

Testing: tests/import-test.cpp builds made-up profiles (account bookmarks only,
both files, encrypted only with v11 and v10) and passes made-up secrets; it
points DBUS_SESSION_BUS_ADDRESS nowhere so no real keyring is asked. Offscreen,
Hermod imported a made-up signed-in profile whose encrypted files were made
with the openssl tool, from a stand-in Secret Service on the test bus (locked,
unlock accepted, and unlock cancelled).

## Bookmark folders, reader view, reading list, screenshots, tab previews (0.1.6)

**Bookmark folders** (Store.qml): bookmarks gained a folder (0 is the top,
which is what the bookmarks bar shows) and a position; a folders table holds
each folder's name, parent and position. Folders and bookmarks of one folder
share the positions, so they can be mixed and moved up or down; old bookmarks
without a position keep the order they were added in (COALESCE(pos, added)).
The database is changed in place at start (ALTER TABLE), and the importer
does the same, since it can run before Store ever opened the file. A folder
on the bookmarks bar opens a menu of what's in it, with "Open all in new
tabs". The bookmarks panel became a manager: a path to go back up, a new
folder button, a search through every folder, and a menu on each row (open,
edit or rename, move up or down, delete; a folder's menu says what is deleted
with it, which serves as the confirmation). The star and Ctrl+D bookmark the
page at once (into the bookmarks bar) and open BookmarkEditor below the star:
name, address and folder, a new folder in place, and Remove. Imports keep the
other browser's folders, under one folder named "From <browser>" (or after
the file); the other browser's bookmarks toolbar is the top of that folder,
and folders of the same name are used again on a later import. Firefox's
menu, other and mobile roots become "Bookmarks menu", "Other bookmarks" and
"Mobile bookmarks"; Chromium's take the name stored in the file.

**Reader view** (Tab.openReader, ReaderView.qml, src/reader.cpp): Mozilla
Readability 0.6.0 (data/readability, bundled through hermod.qrc) runs in
WebEngineScript.ApplicationWorld, a JavaScript world of Hermod's own: it sees
the page's document but not the page's scripts, which can't see or change it.
700 ms after a page loads (or a web app changes its address),
isProbablyReaderable decides whether the book button shows in the address bar.
Opening it parses a copy of the document; Reader::page puts the article (its
title, site, byline and minutes to read, at 230 words a minute) into a page of
Hermod's colours, which a second WebEngineView over the tab loads with
loadHtml and the page's address as its base. The article is the page's own
HTML, so: JavaScript is off in that view (Qt's setting stops the page's
world only, so Hermod's world still changes the font), its
Content-Security-Policy lets nothing but pictures and media load, and
Reader::clean takes out scripts, frames, plug-ins and meta, base and link
elements (a meta refresh would take the view elsewhere). The view takes no
navigation once loaded: a clicked link is rejected and opened in the tab
itself, which closes reader view. loadHtml makes a base64 data: URL and
Chromium takes URLs up to 2 MiB, so the page must stay under 1.5 MB: pictures
inside the article (data: URLs) are dropped first, then reader view says the
page is too long. Text size is the view's zoom and the font a data attribute
on the page, both kept in Prefs for every page. Reader view isn't kept with
the session; going to another page closes it.

**Reading list** (ReadingListView.qml, Store's reading table): pages kept to
read later, unread first. Add the current page from the panel or the page's
menu, or a link from its menu. Opening one marks it read; its row menu also
opens it in reader view (the tab loads the page, then opens reader view,
Tab.readerWanted). Adding a page that's there already makes it unread again.

**Screenshots** (ScreenshotOverlay.qml, Backend.saveScreenshot): an overlay
over the tab darkens it; drag over a part, or take all that shows (the
button, or Enter). The tab is grabbed with grabToImage at the screen's pixel
ratio, cut to the part in C++, saved as "Screenshot <date time> <site>.png"
in Downloads (never over another file) and copied to the clipboard. The
grab is of the Tab item, so reader view, the new-tab page and warnings are
taken as they show; the overlay isn't in it. Qt can't draw the part of a page
that is scrolled out of sight, so there is no full-page screenshot.

**Tab previews** (TabPreview.qml, Tab.captureThumbnail): Chromium doesn't
draw a page that isn't showing, so the picture is taken while the tab shows:
1.2 s after it loads or is shown, every 15 s, and as it is switched away
from; a 360 px grabToImage, kept as the grab result (its image:// URL works
as long as it lives), in memory only, so private tabs leave nothing behind.
The card shows after the pointer rests 600 ms on a tab, then follows it from
tab to tab at once; a click hides it until the pointer leaves. The current
tab's card has no picture. With "Show a preview when pointing at a tab" off,
the plain tooltip comes back.

Testing: Store's folder functions in the panels, offscreen, with made-up
folders (move up, delete with contents, a bookmark moved into a new folder
from the editor); tests/import-test.cpp checks the folder paths read from
Firefox, Chromium, XBEL and HTML files and the folders written, and
tests/reader-test.cpp the reader page (escaping, cleaning, colours, the size
limit). Reader view, the reading list and the link click were checked
offscreen through the DevTools protocol: the page's handlers didn't run in
reader view, a link opened in the tab. Offscreen grabs leave out web pages,
so previews and screenshots were checked with Hermod as a client of a
headless Weston (GL renderer): the saved PNG was the part dragged over, at
the right size.

## Spell checking, media keys (0.1.7)

**Spell checking** (src/spellcheck.cpp, Main.applySpellCheck): Chromium checks
words against Hunspell dictionaries in its own .bdic form, from the folder in
QTWEBENGINE_DICTIONARIES_PATH. main.cpp points that at
~/.local/share/valkyrieos/hermod/dictionaries before Qt WebEngine starts, and
SpellCheck converts the system's Hunspell dictionaries (/usr/share/hunspell,
/usr/share/myspell, ~/.local/share/hunspell; files named like en_US.dic and
en_US.aff, not en_US-large) with Qt's qwebengine_convert_dict when they're new
or newer than the .bdic (at start and when Settings opens), writing beside the
old file and renaming, since a page's process may have the old one mapped.
Dictionaries whose Hunspell files are gone are removed. By default the
system's language is checked (or the nearest dictionary of the same language);
Settings turns checking off and ticks languages. Both the normal and the
private profiles get the same languages.

Qt has no way to add a word to Chromium's own custom word list (it reads
"Custom Dictionary.txt" only at start), so the user's words are a dictionary
of their own: personal-words.txt in Hermod's data folder becomes
hermod-personal.bdic (always with "Hermod" and "ValkyrieOS" too: the converter
refuses a dictionary of one word), and setting the profiles' language list
again makes Chromium load it. Words with spaces or slashes, or over 99 bytes,
aren't taken. Chromium checks a word again only when it's edited, so after
"Add to the dictionary" the word is replaced by itself
(replaceMisspelledWord), once the dictionary is loaded and only if that word
is still what's selected. Setting the language list to an empty list first
would wipe every underline in the page, so it's set to the new list directly.

**Media keys** (src/mpris.cpp, Main.mediaStarted, Tab's hermod-media script):
ValkyrieOS's window manager sends the media keys through playerctl, and
Quick Settings' media card and the lock screen read MPRIS players too, so
Hermod is one (org.mpris.MediaPlayer2.hermod, Identity Hermod, DesktopEntry
org.valkyrieos.Browser) while a tab of a normal window has media: from the
moment a tab becomes audible (recentlyAudible) until it's closed, or has no
media for 3 s. Main asks the tab every second what plays: a script in the
page's own world (it must be, to call the page's handlers) wraps
MediaSession.setActionHandler at document creation so the page's next,
previous, play, pause and seek handlers can be called, and reports the media
session's metadata (or the page's title and site), the playing element's
position and length, and the largest artwork. Play, pause, stop and seeking
fall back to the playing element. Position is extrapolated between reports;
a jump sends Seeked. Raise shows the window and the tab. Only https: and
data: artwork is passed on. Private windows are left out, so what they play
never reaches the desktop or the lock screen. Settings can turn it off.

Chromium in Qt WebEngine has an MPRIS player of its own
(org.mpris.MediaPlayer2.chromium.instanceN): it called itself "hermod", had
no desktop entry and couldn't raise the window, and it played private
windows' media to the desktop too (so 0.1.6 did). main.cpp switches it off
with --disable-features=HardwareMediaKeyHandling in QTWEBENGINE_CHROMIUM_FLAGS
(merged into a --disable-features list already there).

Testing: tests/spellcheck-test.cpp converts made-up dictionaries in a
throwaway folder (names, stale files, best match, the personal dictionary and
its words file). With Hermod as a client of a headless Weston and made-up
dictionaries (HERMOD_HUNSPELL_DIRS), the red underlines showed, the menu gave
"world" for "wrld", and an added word lost its underline while the others kept
theirs; Settings ticked languages and removed a word. MPRIS was tested on a
test bus with playerctl and gdbus against a page playing a near-silent sound
(Chromium's audio output off): metadata and artwork, next and previous
through the page's handlers, play and pause, seeking, PropertiesChanged,
Raise, the player going when its tab closed, none for a private window or
with the setting off, and Chromium's own player gone.

## Moving bookmarks, saved passwords (0.1.8)

**Moving bookmarks** (BookmarkDragArea.qml, BrowserWindow's
startBookmarkDrag..dropBookmarkOn, Store.moveBeside/moveInto/groupInFolder):
bookmarks and folders are dragged in the bookmarks bar, in the Bookmarks
panel, and between the two. One label per window follows the pointer, and
DropAreas take it: the edge of an item means before or after it (a line shows
where), the middle of a folder means into it, and the middle of a bookmark
makes a folder of the two in its place and asks for its name. Breadcrumbs
take drops into their folder, and empty space puts the item last. A folder
can't go into itself or its subfolders, and a folder over a bookmark goes
only before or after it. Search results have no order, so they take drops
only onto them. Both lists are Flickables with Repeaters: a ListView would
drop the dragged row's delegate when it scrolls away.

**Saved passwords** (src/passwords.cpp): logins are in passwords.sqlite
(readable only by the user) in Hermod's data folder. Each password is
encrypted with AES-256-GCM and a random nonce, with its site bound to it, so
it can't be moved to another site's row. The key is made once and is only in
the desktop's keyring, over the Secret Service (src/safestorage.cpp,
"Hermod Safe Storage"; KWallet on ValkyrieOS). Without a keyring nothing is
saved: there's no fallback to a key in a file. A closed KWallet finds nothing
when searched, so the keyring is unlocked and searched again before a key is
made; a second key would make every saved password unreadable. Sites and
usernames aren't encrypted, so lists work with the keyring locked.

*In pages* (data/passwords.js, Tab's passwordBridge): the script runs in
WebEngineScript.ApplicationWorld, which the page's scripts can't reach, only
in the page itself (not in its frames), and talks to Hermod over Qt
WebChannel. It reports logins being sent and clicks on login fields. A form's
submit asks at once; a button or Enter outside one asks only when the
password field goes away or the page moves on, so a wrong password that
leaves the form there isn't offered. A name sent by itself is remembered for
10 minutes for logins that ask for the password on the next page. A new
password sent without a name (pages to change it) updates the site's login if
there's only one.

*Filling in* happens only when the user picks a login, from the field or from
the key in the address bar: filling by itself would let any script injected
in a page collect passwords. The script checks the page's origin again before
it fills. Logins of the same site's other hosts (by the public suffix list)
are listed after the page's own, with their host; a page without https is
never given one saved with it. Private windows can fill in, but save nothing
and don't count uses. Copied passwords are marked as such
(x-kde-passwordManagerHint), which clipboard histories leave out, and are
cleared after a minute if still there.

*Import*: Chrome and browsers built on it (Login Data, decrypted with their
key from the keyring), Firefox and browsers built on it, and CSV files. A
login already here keeps its password. Firefox's logins need NSS, which
Chromium also uses inside Hermod, so a helper process reads them
(`valkyrie-browser --firefox-logins PROFILE`; a Primary Password goes in over
its input, never its arguments). Export writes Chrome's CSV format, readable
only by the user, after a warning.

Not done: logins inside frames, HTTP authentication. Strong passwords came in
0.3.2, passkeys in 0.2.4.

Testing: tests/store-test moves bookmarks in a throwaway database;
tests/passwords-test covers encryption, what's offered, matching, CSV, export
and import from made-up Chrome and Firefox profiles. Dragging and the whole
password flow were tried in Hermod itself with made-up pages and a stand-in
keyring on a test bus (open, closed and refused): forms, script-driven
logins, email first, sign-up, changing a password, Never here, private
windows, the setting off, and import with a wrong and a right Primary
Password.

## Tab groups, tabs down the side, profiles, site apps (0.1.9)

**Tab groups** (BrowserWindow's groups and stripItems, TabGroupChip,
TabGroupEditor): a tab has its group's id, and a group's tabs are always
beside each other. What the strip shows is worked out from the two: a group's
name, then its tabs unless it's folded away. One function, placeItem, decides
what a drop means. A tab joins a group when it's put on its name, right after
the name or between two of its tabs, and leaves its own when it's put past
them. A whole group never lands inside another. Pinned tabs aren't in groups.
The open tab is never folded away: folding its group opens the nearest tab
outside. A link's new tab joins the group it came from; Ctrl+T's doesn't.
Groups are saved with the session (a tabgroup column, added to older
databases).

**Tabs down the side** (TabSidebar, Prefs.verticalTabs): TabStrip is the same
component in both directions. The title bar goes and the toolbar takes its
place, with the window buttons. The sidebar can show only icons.

**Profiles** (src/profiles.cpp, ProfilesView): each profile is a process of
its own with its own application name, so Qt and Chromium keep its data,
cache and settings in other folders (hermod-profile-<id>) and nothing can be
shared by mistake. The first profile stays "hermod". The list is
profiles.json in the first one's folder, changed under a lock. Each process
has its own socket. A link from another program goes to the profile used last
while that one runs, or else to the first. Deleting a profile deletes only
the folders of a listed id, and never one that's open. Profiles keep things
apart, but they are no protection from each other: all belong to the same
user, and the key for saved passwords in the keyring is the same.

**Site apps** (src/siteapps.cpp, src/desktopapps.cpp, SiteAppBar,
SiteAppsView): an app is a .desktop file, org.valkyrieos.Browser.<id>, and
those files are the only list. It opens with `--site-app ID`, in the profile
it was installed from, so it has that profile's logins. Its windows have that
name as their app id, which is how the desktop gives them their icon: Qt
reads the name when a window is made, so it's set just around that. Its name,
address and icon come from the web manifest (the address only if it's the
same site's), or else the page. Icons are fetched without cookies, over https
unless they're the page's own, and only PNG, JPEG, WebP and ICO are read,
going by their first bytes. What the page shows as the icon is what's saved.

An app's window has one page. Links that want a new tab open in a normal
window, unless they're the same site's; pop-ups are windows of the app, which
logins need. A plain link to another site stays, with the site's name in the
title bar. App windows aren't in the session. If Hermod starts only as an app,
the session, and whether the last run crashed, are left for the first normal
window.

Not done: moving tabs between profiles, notifications under an app's own
name, SVG icons, opening links to an app's site in the app.

Testing: tests/store-test saves and reads groups; tests/profiles-test and
tests/siteapps-test cover names, ids, what's deleted, the menu entries, icons
and downloads, with made-up homes and a small web server. Tried in Hermod
itself with made-up pages: dragging tabs and groups in both directions,
sessions with groups, two profiles side by side, installing, opening and
removing an app, its links and pop-ups, and the app ids on a test Wayland
desktop.

## Gná: your phone (0.2.0)

Links, notes and files between Hermod and a phone (src/gna.cpp, GnaView). It's
named after the goddess Frigg sends on errands between the worlds; the name is
only in Gna::title. The phone needs no app: it scans a code and opens a page
that Hermod itself serves (data/gna). An app could take the page's place later,
speaking what's described here.

**Where it works** (src/networks.cpp): nowhere, until the user has set it up by
choosing the network they're on. On all others it's closed. A network is known
by two things together: its router's hardware address, and which saved
connection of NetworkManager it is. A network's name proves nothing, since
anyone can give theirs the same one. For Wi-Fi with a password, the saved
connection means the network knew it. Without NetworkManager only the router
counts, which is weaker: hardware addresses can be copied. Wi-Fi without a
password can't be chosen, and a chosen one that loses its password is closed.
Cable and Wi-Fi at home count as two networks, and so does a new router. The
kernel tells (netlink) when links, addresses or routes change; what's gone is
closed at once, and a network is open only after it was recognised again. VPN
tunnels are never considered.

**The network** (GnaServer in src/gnawire.cpp): a small HTTP server for this
one use. It listens only while there's a connected phone or a code on show,
only at this computer's address on a chosen network, on a port from 47600 to
47699 that it keeps. It answers only addresses of that same network. That
alone isn't enough (0.2.0): a computer at home that passes traffic on, such as
a VPN server, puts its own home address on it, and then a phone far away seems
to be at home. Every computer that passes a packet on lowers its time to live,
so since 0.2.1 packets that arrive with less than 64 are dropped by the
kernel, and answers leave with 1, which gets no further than the network
itself. What this can't tell apart is a program on a computer at home that
takes the connection itself and makes one of its own (a web proxy). It
answers only requests that name this computer by its number (against DNS
rebinding) and come from its own page (Origin). One request per connection,
with limits on their number, size and time. The files it serves are a fixed
list in the program.

**Connecting**: the code is `http://ADDRESS:PORT/#DEVICE.KEY`. Browsers never
send what's after the #. That key is good for one thing, for five minutes: the
first page that uses it gets the key the phone keeps, and the code is over as
soon as the phone has used that one. So a photo of the code is of no use
afterwards. The page takes the key out of the address and keeps its own in
localStorage. "New code" does the same again for a phone that's already
listed, which is needed when the computer's address changes.

**Requests** are `POST /api/DEVICE`. The body is a 12-byte random nonce and
then ChaCha20-Poly1305 of: the head's length (4 bytes, big-endian), the head
(JSON), and bytes. The associated data is "gna1 phone" for requests and
"gna1 hermod" plus the request's nonce for answers, so an answer fits one
question only. What doesn't open gets 403 and no reason. The page can't use
the browser's own cryptography, which needs https, hence noble-ciphers.

- `hello` {name}: starts a session. Gives `s` (the session), `rev`, `chunk`
  (the largest part of a file), `computer`, `title` and the last 100 messages.
- All others have `s` and an `id` used once, so a recorded request can't be
  sent again. The error "session" means: say hello again. "removed" means the
  phone was disconnected.
- `poll` {since}: the messages changed after revision `since`; held for up to
  25 seconds if there are none.
- `text` {uid, text}. `file` {uid, name, size, type}, then `chunk` {uid,
  offset} with bytes; both say how much was `received`, so a file goes on
  after a lost connection. `uid` is the phone's own id for the message:
  sending it twice makes one. `cancel` {uid}.
- `get` {message, offset} and `thumb` {message}: a file's bytes, and a small
  picture of it. Only files that are in the messages, by their number, and
  only while their size is still the same.
- `delete` {message}, `leave`.

**Files** from the phone go to Downloads under a hidden name until they're
complete, then under a cleaned name, never over another file or through a
link. Files to the phone aren't copied; the message points at them. The limits
are 4 GB from the phone, and 500 MB to it, because the page has to hold a file
in memory. The messages (the last 500) and the phones' keys are in gna.sqlite,
which only the user can read. Deleting a message never deletes a file.

**What it doesn't protect from.** The page itself comes over plain http, as
there's no certificate for an address at home. Someone who only listens on the
network sees when and how much is sent, not what. Someone who can change the
network's traffic (a hostile router, say) could change the page while the
phone loads it, and so get its key. An app wouldn't have that gap. Others on
the same network can also see that a Hermod is there. That's why it works only
on networks the user chose as their own.

Private windows offer nothing of it. Not done: phones outside the network (it
would need a server in between), discovery without a code, sending from the
phone's share menu, and the phone's home screen on iPhones, where a page added
there has storage of its own and so no key.

Testing: tests/gna-test has the standard's example for the cipher, what the
server refuses, setting up, other networks, pairing, replays, odd file names,
links in the folder, interrupted files and removed phones. The whole exchange was also run between
two browsers in an isolated network, with Hermod itself and with Firefox as
the phone, at a phone's size, and the code was read back from a picture of the
window. There the computer was also taken to other networks and back: other
addresses, the same addresses with another router, the same router with another
saved connection (with a stand-in for NetworkManager), and none. In another, a
far phone came in through a relay with address translation: 0.2.0 answers it,
0.2.1 doesn't, and a phone at home is answered by both.

## Picture-in-picture (0.2.2)

Started from the address bar's button (shown when the page has a video),
Ctrl+Alt+P, the menu, or a right-click on a video. One at a time.

**Why it's Hermod's own**: Qt WebEngine has Chromium's picture-in-picture
switched off. `document.pictureInPictureEnabled` is false,
`requestPictureInPicture()` is refused, and there is no
`documentPictureInPicture`. Sites therefore don't offer their own button.

**The page moves, not the video** (Main.openPip, PipWindow): the tab's
WebEngineView is put in the little window, as it is when a tab is dragged to
another window, and a note takes its place in the tab. It is the same live
page, so any video works, also protected or cross-site ones, and nothing
reloads. The cost: the tab can't be read while its video is out.

**The video is lifted over its page** (data/pip.js, run through PipPage in the
isolated world): made a manual popover, so it is in the browser's top layer,
where no parent can clip, scale or cover it; and styled, by a constructed
style sheet (which a page's content policy doesn't stop), to sit at the top
left at exactly the window's size. The view itself keeps the size it had in the
tab and the window shows its top-left part. So the page sees no resize, keeps
its layout and its scroll position, and players keep their quality. All of it
is undone when it ends.

**Videos in frames**: each frame is asked for its best video (the one
right-clicked, else one that plays, else the largest). The video fills its
frame, and each frame around it is lifted the same way. A frame finds its
number in `parent[i]`, which also works across sites and shows the pages
nothing. `QWebEngineFrame.runJavaScript(script, world)` without a callback
takes the world for the callback and runs in the page's own world: always pass
one.

**While it lasts**: PipWindow asks what plays twice a second. If the page swaps
its video (after an advert), the new one is lifted; if none comes within two
seconds, or the tab goes to another page or closes, the window closes. The tab
isn't put to sleep. The address bar's button isn't shown for silent clips that
loop or start by themselves (decoration).

**Playing sound** needs a press on the page. A press on play or unmute in the
little window is one, so it is passed on as F24, a key no page uses, if the
page never had one (Backend.pressForPage). The view's
playbackRequiresUserGesture setting wasn't used then; since 0.2.5
AutoplayGuard sets it.

**Staying on top** (src/pip.cpp): Wayland has no request for it. On ValkyrieOS
Hermod reads odin-wm's window list (`$XDG_RUNTIME_DIR/odin-workspaces`) and
sends `above ID` and `all-workspaces ID` to its socket, as the overview does.
These switch, so they're only sent for what is off. The window has its own
name, `org.valkyrieos.Browser.Pip`, because odin-wm keeps window sizes by name
(browser windows would open as small as the video otherwise), with a hidden
desktop entry for its icon in the dock. On X11 the StaysOnTop flag does it.
Wayland also doesn't let a program choose where its window opens.

**Not there**: subtitles a site draws itself, next to its video (YouTube's);
those that are the video's own tracks show. Videos in a frame inside a shadow
root, or in a closed shadow root, aren't found.

Checked in headless Weston with made-up pages (a clipped, rotated and faded
player; a portrait one in a shadow root; one two cross-site frames deep; one
that swaps its video; one whose frame goes away; full screen; 150% zoom), and
on YouTube, on its own page and embedded. The commands to odin-wm were checked
against a stand-in, not in a real session.

## Offline translation (0.2.3)

From the address bar's button (shown when a page is in another language than
the system's), the menu, or a right-click; selected text gets a little card.
Nothing is translated by itself, unless "Always translate German" was chosen
for a language that has been fetched already.

**The engine and its languages are Mozilla's**, the ones Firefox uses:
Bergamot, a WebAssembly program, and a model of 14 to 48 MB for each
direction between a language and English. Two other languages go by way of
English. Nobody is asked anything until a language is wanted; then
(src/translator.cpp) Mozilla's public list of models is read, and that
language's files are fetched, without cookies.

**What's fetched is checked**: the engine is a program, so its SHA-256 is in
the source and only that very file is taken. It belongs to
data/translate/bergamot.js: update them together (`engineLocation`,
`engineSha`, `engineSize`). Models are checked against the hashes in the list,
packed and unpacked, with limits on their sizes. Their names on disk are
Hermod's own, and a place in the list must look like one in the store. A model
is put together in a folder `new-<process>-…` and moved into place when it's
complete. They are in the first profile's folder, `translation/`, for every
profile.

**Where it runs** (TranslateEngine): in a page nobody sees, in a worker for
each way between two languages (the last two are kept), with a profile of its
own that's kept in memory. Its files come by the `hermod-translate:` scheme,
which only that profile knows. The scheme's answers have a content policy, and
a request interceptor refuses every other address, so the text has no way
out. After three idle minutes it's all unloaded.

On the laptop it was written on it does about 1000 characters a second, and
the first text changes about two seconds after asking. The engine's process
takes about 400 MB while it's loaded.

**The page's side** (data/translate/page.js, in the isolated world) finds
text and puts text back:
- A unit is a run of text with its inline elements, so that a sentence with a
  link in it is translated as one. It's sent as `<a i="1">…</a>` for an
  element with text and `<img i="2">` for what stays as it is.
- What comes back is read by a few lines of its own and only ever becomes text
  nodes, never HTML. The engine loses spaces beside marks ("the command
  <code>rm</code>is"); `mend` puts them back where the source has them.
- The page's own nodes are kept and reordered within their parent, so scripts
  holding on to them keep working, and "Show original" restores the very same
  nodes. The page's changes are followed; a place it changed is put back and
  translated again.
- What shows comes first, then a screen and a half below it. The rest waits
  until it's scrolled to or shown, to spare the battery.
- Code, editable text, `translate="no"` and text in the target language
  already are left alone. Form fields can hide a form's own properties
  (`<input name="lang">`), so those are asked of the prototypes.
- Each frame in the page runs a script of its own (since 0.2.6), also frames
  inside frames and those of other sites. Once a second every frame that shows
  is asked (`visit`): first what language it's in, and once it's started, for
  text. One in another language than the one being translated is left alone;
  hardly any text ("12 comments") counts as the page's. A frame can't tell
  where it is in the page, but an IntersectionObserver in it says whether it
  shows. No frame is waited for: a busy one only holds up itself.
- A page with hardly any text (a frameset) is in the language of the frame
  with the most. If the page itself is in the right language already, but a
  frame that takes up a quarter of it or more isn't, that's offered too, and
  then only frames are translated.

**Which language** (src/langguess.cpp): the writing first, then the commonest
words, among the 58. On the opening lines of 1081 random Wikipedia articles:
973 right, 75 unsure (then what the page says counts), 33 wrong, of which 25
were Bosnian taken for Croatian. A page that says something else than its text
looks like is believed only if the two are alike. Web apps bring their text
after the page has loaded, so a page with little text is looked at again after
1, 2, 4, … 32 seconds.

**Tests**: tests/translate-test.cpp has a made-up store. `HERMOD_TRANSLATE_STORE`
(only on 127.0.0.1) takes the store's place, `HERMOD_TRANSLATE_WORKER` the
engine's (tests/translate-worker.js answers in capitals, without models), and
`HERMOD_TRANSLATE_IDLE` is the idle time in seconds.

## Scam warnings, security keys, clearing data, search shortcuts (0.2.4)

**Known scam and malware sites** get a warning instead of the page
(ScamWarning), on by default. Two public lists are downloaded whole, to
~/.local/share/valkyrieos/hermod/scamlists, shared by all profiles
(src/scamcheck.cpp): Phishing.Database's active domains (MIT, about 393,000,
once a day) and the URLhaus filter's online domains (CC0, about 2,200, twice a
day). They're only fetched again if they changed (ETag). Hosts are looked up
here, so nobody is told which sites are opened. A download that isn't a list
(a hotel's sign-in page, an error) leaves the old one in place. Reading both
takes 0.1 s on a thread of its own; the first page waits for it.

- A host matches if it, or a name it's under up to its registered domain, is
  listed (src/scamlist.cpp). The lists have whole hosts only: a scam page on a
  service where everybody shares one name (sites.google.com) isn't found.
- The phishing list has popular sites by mistake (gravatar.com, amazon.ie,
  mercadolibre.com.ar …). data/wellknown.txt, written by hand, says which are
  never flagged: a company with everything under it, or a hosting service's own
  name, whose customers' pages still are. With it, of the 10,000 most visited
  sites (Tranco, 2026-12-18) only googll.store is flagged.
- Checked in Tab's onNavigationRequested, so also after a redirect, for forms,
  new tabs, private windows and frames (which are just left out), and for
  downloads (Main.refuseDownload). Pictures and scripts a page takes from a
  listed host aren't checked.
- "Open it anyway" allows the host until Hermod closes (from a private window,
  until the last one closes).

**Security keys and passkeys on them** (SecurityKeyDialog): Qt WebEngine does
the work, but asks the browser for the windows (webAuthUxRequested). Without
them a page that asked for a key waited for ever, and a second try failed. Now
there is one for plugging in and touching the key, its PIN (also a first one),
the account, and why it failed. Not tried yet: a real key, and passkeys kept on
a phone or in a password manager. The engine doesn't end the request
when the site's own time is up; Cancel does.

**Clearing browsing data** (ClearDataView, Ctrl+Shift+Del): history, the list
of downloads, cookies, cached files; from the last hour to everything. History
has one row for each page, with the last visit, so a page opened both before
and after is forgotten. The cache can only be cleared whole. Cookies by time
need the time they were made, which Qt doesn't tell: it's read from Chromium's
cookie file, from a copy made by cp (if Hermod opened and closed the file
itself, SQLite's lock on it, held in the same process, would be lost).
QWebEngineCookieStore.loadAllCookies() brings no cookies in Qt 6.12, so the
file is also where "Clear cookies and site data" finds the older ones.

**Search shortcuts** (Prefs.shortcuts, ShortcutsView): "w bridges". The same
words as an ordinary search are always the next suggestion.

**Tests**: tests/scamlist-test.cpp (with a folder of real lists as argument it
also reads those), and more in sitedata-test and store-test.
`HERMOD_SCAM_STORE` (only on 127.0.0.1) takes the lists' place. New steps:
press:<label> clicks the button that says so, securityKey:<file>,<state> shows
the window with a made-up request (tests/security-key.qml).

## Split view, videos that start by themselves (0.2.5)

**Split view** (BrowserWindow: pair, unpair, useSide; SplitFrame.qml): two tabs
side by side. There is no separate kind of tab: each of the two has the other
as its `partner`, with `onRight` and the left side's `share` of the width.
Opening either shows both; `currentTab` is the side used last, so the toolbar,
the panels and the shortcuts didn't need to know. There can be several pairs,
and a third tab hides the pair until one of them is opened again.

- Each Tab places itself, with SplitFrame's numbers; SplitFrame draws the
  frames (the accent colour on the side in use), the divider (drag it;
  double-click for half and half) and where a dragged tab will go.
- A press anywhere in the other side makes it the one in use. A PointHandler
  over the tab sees it, and takes nothing from the page. If what was pressed
  doesn't take the keyboard, the page does, so typing never goes to the side
  that isn't in use.
- Started with Ctrl+Alt+S or the menu (a new tab beside this one), "Show
  beside this page" in another tab's menu, "Open link beside this page", or by
  dragging a tab onto the left or right third of the page. Pressing a tab opens
  it, so the page it goes beside is the one open before (`tabBefore`).
- The two are put next to each other in the strip, in one group; dragging one
  elsewhere in the strip doesn't end the split. Closing one, or moving it to
  another window, leaves the other alone in its window. A group moved to a new
  window keeps its pairs.
- A page in full screen covers both; the other side keeps its size meanwhile.
- Saved in the session (column `split`: { id, right, share }), unless one side
  is an empty new tab.
- A side can be 216 px wide, so the permission and password bars wrap and put
  their buttons below, and the warnings scroll.

**Videos that start by themselves** (AutoplayGuard.qml, one in each Tab).
Measured with Qt 6.12, where a page is "pressed" once it had a click or key:

| playbackRequiresUserGesture | not set (Chromium's default) | true | false |
|---|---|---|---|
| video with sound, first page of a site | waits | waits | starts |
| same, next page after a click on the site | starts | waits | starts |
| sound made later on a page in use | plays | blocked | plays |
| Web Audio in the page itself, not pressed | blocked | plays | plays |
| frame of another site, without permission | blocked | blocked | starts |

None is right by itself, and QML can't go back to "not set". So:

1. `true` from when a page starts loading until it has been pressed, then
   `false`: messages' sounds and voices in a call work on a page in use.
2. Until it's pressed the page is also muted, for Web Audio. Only once it has
   taken over (its address shows), so a click on a download doesn't silence
   what plays. `Tab.muted` is the user's own choice; the view's audioMuted is
   either.
3. A script in frames of other sites stops what they start with sound, unless
   the page allows them (`allow="autoplay"`), as Chromium does by default. It
   can't see sound without a `<video>` or `<audio>` in the frame's document.

Backend.pagePressed (an event filter) tells that a press goes to a page; then
the page is asked `navigator.userActivation.hasBeenActive`, so what counts is
Chromium's own answer. Pages allowed by the user (Prefs.autoplaySites, or
Main.privateAutoplay for private windows) have `false` from the start. The
desktop's play key counts as a press. Silent videos always start.

Since 0.3.1: a player made while the setting is `true` keeps its lock for good,
also when it gets its picture or sound only later, and with `false` even silent
ones then don't start. In a call, that was one's own camera or the others'
voices. So `false` is set as soon as a press is on its way, and unlockScript
frees the page's empty players during the press. Players that have something to
play already still wait. Not covered: one that isn't in the document, made
before the first press.

**Quitting** (main.cpp, endPages): a page that ends answers what it was last
asked with runJavaScript. When that came after the QML engine had begun to go,
Hermod crashed (Qt doesn't check): 4 of 24 quits of 0.2.4 with a private window
and pages still loading. The pages are now ended first: 0 of 32.

## Encrypted DNS (0.2.6)

Off unless the user picks a provider (Settings, Privacy): Quad9, DNS4EU,
Cloudflare, AdGuard or an address of their own (src/securedns.cpp, Main's
applySecureDns). The engine does the asking (QWebEngineGlobalSettings::
setDnsMode), for every profile at once.

- "With fallback" is the engine's word for: the provider first, then the
  network's own DNS for a name the provider doesn't know, or while it can't be
  reached. So `nas.home.arpa` and the like keep working, but the provider is
  asked about them too. Single words (`nas`) only go to the network.
- "Never ask your network instead" (secureDnsStrict) is the engine's
  SecureOnly: nothing opens while the provider is away, and home names don't
  work. Only the provider's own name is then asked of the network.
- With a fallback, the engine uses a provider only after it has given an
  address for `www.gstatic.com`, and asks it for that some 5 seconds after
  starting (measured; Chromium's DnsOverHttpsProbeRunner). What's opened until
  then, like the tabs of the last session, would be looked up with the network.
  So for the first 7 seconds (Main.dnsStarting) the mode is SecureOnly. It ends
  early if the provider doesn't answer Hermod's own question (SecureDns.check),
  or if a page's name isn't found: that page is loaded once more (Tab.dnsHeld).
- A provider changed while Hermod is running has no such head start: the
  network may be asked for a few seconds.
- A server that blocks `www.gstatic.com` would never be used by the engine,
  without a word. Settings says so.
- What Hermod fetches for itself (ad blocking and scam lists, models for
  translation, extensions from the store, the manifest and icon of a site being
  installed as an app) goes through Qt, which asks the system's DNS. Only the
  last one has to do with the sites visited.

Measured in a made-up network (its own namespace, with a DNS server, a DoH
server and a website that says how it was reached): provider fine, refusing,
hanging, answering errors, with a wrong certificate, changed while running, and
pages opened 1 to 10 seconds after starting.

## Reading aloud (0.2.6)

Off until it's switched on in Settings (Prefs.readAloud). Then "Read aloud" is
in the menu (Ctrl+Alt+A), and in the right-click menu of a page, a selection
and reader view. Nothing is ever read by itself, and nothing is loaded or
fetched before it's asked for.

**The voices** are Piper's (data/speech/voices.txt, 54 in 36 languages), which
sound natural; espeak-ng's own don't. Only voices whose recordings anyone may
use for anything, and that weren't made from a voice with less freedom: many of
Piper's are for research or non-commercial use only, or were trained on from
one that is ("lessac", "ryan"). "Medium" quality: the "high" ones take as long
to make as to say. The list has each file's SHA-256, at one revision of the
store, and only those very files are taken; most voices are 63 MB, once. "Hear"
fetches the store's sample of about 100 KB. Chinese and Japanese voices need
sounds that espeak-ng doesn't make.

**From text to sound**:
1. data/speech/page.js (in the isolated world) finds the part with the text,
   leaves out menus, adverts' places, footnote marks and captions, and cuts it
   into sentences (Intl.Segmenter; "Dr. Miller" and "Nov. 28" stay whole). It
   changes nothing in the page: the sentence being read is marked with the CSS
   Custom Highlight API. It scrolls along, unless the user just scrolled.
2. Speech::sounds cuts a sentence at its marks and asks the program `espeak-ng`
   for the sounds. That's a process of its own, since it reads what any page
   says: little time and memory, and no writing of files. The text goes in by
   stdin, without brackets (`[[…]]` is a way to spell sounds).
3. SpeechEngine runs the voice with ONNX Runtime (WebAssembly; its SHA-256 is in
   src/speech.cpp, and it belongs to the two .mjs files in data/speech) in a page
   nobody sees, as the translator does: a profile of its own kept in memory,
   files by the `hermod-speech:` scheme, every other address refused. The
   scheme's headers make the page cross-origin isolated, for two threads.
4. The page plays the sentences one after the other. Two are made ahead.

On the laptop it was written on, the first sound comes 3 seconds after asking
(nearly all of it loading the voice), and a voice then makes 6 seconds of speech
in one. Its process takes about 600 MB; it's unloaded after two idle minutes, or
ten while paused.

**One reader for all windows** (ReadAloud.qml, app.reader): its bar is in the
window of the tab it reads, also while another tab is open. It stops when that
page goes. A tab that's read stays awake. The media keys control it (not for
private windows, as with sound). Text selected in a frame is read from the
selection, without marking it.

**Reader view** used to be in a Loader. A Loader takes the view's QML context
away before the view itself, and an answer to runJavaScript that comes in between
crashes Qt WebEngine (6.12). Tab now creates and destroys it, as it does with
tabs. Never put a view that's asked things in a Loader.

**Tests**: tests/speech-test.cpp has a made-up store. `HERMOD_SPEECH_STORE` (only
on 127.0.0.1) takes the stores' place, and `HERMOD_SPEECH_IDLE` is the idle time
in seconds. What was said was recorded from a pretend loudspeaker and written
down by a speech recogniser.

## Sync (0.3.0)

Off until it's set up (Settings, Your other computers). Nothing is added to the
database, watched or asked for before that. Bookmarks with their folders, the
reading list, the last 90 days of history and the open tabs; each can be left
out on each computer. Saved passwords too, if they're switched on (0.3.3). Never
settings, or anything of a private window.

**The place** is the user's choice, since Hermod has no server (src/syncplace.cpp):
a folder that another program or the network keeps the same, or a WebDAV server.
Hermod only touches `HermodSync` in it. Given just a Nextcloud's address, it
finds the WebDAV part itself. `http://` is taken only for this computer and
addresses on one's own network, and redirects aren't followed: either could
give the server's password away.

**The code** is 136 random bits and a check against typing mistakes. Two keys
come from it: one seals the files (ChaCha20-Poly1305, as in Gná; the file's name
is bound to what's in it), one turns addresses of deleted pages into names that
say nothing. The code and the server's password are kept encrypted with Hermod's
key in the desktop's keyring, as saved passwords are. Without a keyring there's
no sync. What the place can still see: how many computers there are, when they
write, how large the files are and which week of history each is for.

**No file has two writers** (src/syncdata.cpp). Each computer writes only
`<its id>-state`, `-tabs` and `-w<week>`, and reads the others', so programs
like Syncthing never make conflict copies. Each item has three parts: whether
it's there, its name, and its place. Each part carries the time it was changed
and by which computer, and the latest wins. So the order in which files arrive
doesn't matter, and renaming here while moving there keeps both.

- **Joining deletes nothing.** What's only here is added after what's there.
  Folders with the same name in the same place become one.
- **Deleting is remembered** for 400 days. A computer away for more than 365 is
  not listened to any more, so it can't bring back what was deleted.
- **Copies** of the bookmarks are made before joining, and before another
  computer's changes take away 10 or more. The newest 10 stay (bookmark-copies in
  Hermod's data folder). Bringing one back adds what's missing.
- **Taking a computer out** deletes its files there, and it stops by itself when
  it sees that. It still knows the code, so that isn't enough for a stolen one:
  Hermod says to change the place's password or start anew with another code.
- **A copied profile** (a disk image, a restored backup) would write the same
  files as the original. A computer's state gets a new random number each time
  it's written; one that finds a number it didn't write takes a new id.

**When**: 5 seconds after a bookmark changes, a minute after a page or tab, every
5 minutes, 2 seconds after the folder changes, and when Hermod comes to the
front. After a failure it waits 1, 2, 5, then 15 minutes. It works in a thread of
its own (src/sync.cpp). With 5000 bookmarks and 60 000 pages on the laptop it was
written on: 1.2 seconds the first time, 1.7 to join, 0.7 for each round after,
and 1.1 MB in the place (`sync-test speed`).

**Tests**: tests/sync-test.cpp has up to four made-up computers, also with random
changes in random order (`sync-test N FROM` for more of them), and a small WebDAV
server. `HERMOD_SYNC_PACE=10` makes Hermod ten times as quick to sync.

## Sharing the screen (0.3.1)

Until 0.3.0 the permission bar asked, and the engine then always took "a screen":
the desktop's own list never offered windows, nothing showed that sharing was
on, and only the page could stop it.

**Asking** (ShareBar.qml, `desktopMediaRequested`). On Wayland programs can't see
which windows there are. Hermod asks "a window" or "the whole screen" (the engine
can't ask the desktop for both at once), and the desktop's portal then lists
them; in ValkyrieOS that's valkyrie-screencast-picker. What the portal can do is
asked first (AvailableSourceTypes), so there's no button that can't work. On X11
the engine has the lists, and they're in the bar.

The engine then also asks for the permission. It's given without another question
if it's for the page that was named. A page inside that page is asked about in
the permission bar, by its own name.

A request must be answered before its page goes (ShareBar.refuse): the engine
answers one that's deleted, and crashes if the page was deleted first. That
includes quitting.

**Knowing that it's on, and ending it** (src/screenshare.cpp). The engine offers
neither. But it speaks to the portal over GLib's shared connection to the session
bus, and that is one per process, so Hermod sees the same messages:

- It begins with the answer to `OpenPipeWireRemote`, which has the socket the
  picture comes from. Which tab it's for is known from the order: the next
  `CreateSession` after a tab was allowed is that tab's.
- It has ended when that socket isn't open in this process any more (looked at
  twice a second, only while sharing). That covers the page stopping it, leaving
  the page, closing the tab and the desktop ending it.
- The engine never closes the portal's session, so the desktop may go on showing
  that the screen is shared. Hermod closes it.
- "Stop sharing" closes the session, so the desktop gives no more pictures. The
  desktop doesn't announce that to the one who asked for it, so the engine gets
  the desktop's `Closed` message from Hermod: the page is told, as if the desktop
  had ended it. If it's still on after 3 seconds, the page is reloaded.
- Something that begins without having been asked for is shown all the same.

On X11 there's no portal, and nobody to tell when it ends. There the strip says
"until you leave it", and stopping reloads the page.

**Showing it**: ShareStrip in every window, a mark on the tab, and the tab stays
awake. In other windows a private window's page goes without its name. Sound isn't
shared (the engine has none to offer on Linux), so the question doesn't mention it.

**Tests**: tests/screenshare-test.cpp has a made-up portal on a bus of its own.

## Strong passwords (0.3.2)

An empty field for a new password offers one when it's clicked
(NewPasswordCard). It's never filled in without "Use it". Any password field
can have one from its right-click menu, and from the key in the address bar.

**Which fields** (data/passwords.js, newFields). `autocomplete="new-password"`
says it. Without that: two password fields are the new one and the same again,
unless the first is called old or current, or only the second is called new;
with three the first is the old one. A single one is a new one if it's called
that, or its form's button, the form or the page's address speak of signing up,
in that order, and none before it of logging in. In doubt nothing is offered:
people mostly log in.

**Making it up** (src/newpassword.cpp, from the system's random source). The
usual one is three groups of six letters and digits with lines between them
(about 104 bits), without the characters that are easily mixed up. Followed are
minlength, maxlength and the `passwordrules` attribute. For a `pattern`, several
kinds are made up and the first that fits is taken; the page's own process does
the matching, so a pattern that takes forever can't hold up Hermod. If there's
no room for 45 bits (a PIN), none is offered.

**Not losing it.** Nobody has seen or noted this password, so a form Hermod
doesn't notice being sent would lock people out. So it's kept before it's filled
in, encrypted like the others, in its own table (`suggested`). If that fails (no
keyring, or it stays locked), it isn't filled in.

- Seen being sent with a new login, it's saved without another question, and
  leaves the table. Sent again with another username (the first was taken), that
  login gets the new name.
- For a login that's already saved, Hermod asks "Update?" as always: the page may
  have refused it, and then the old one is still right.
- Not seen being sent, it stays in the table. Saved passwords lists it on top,
  with Save and Remove, and the menu of the site's login fields has it too.
  Nothing removes it by itself. Export leaves these out.
- If the page changes what's filled in (cuts it, say), the fields are emptied
  again and the user is told.

Private windows save nothing, so the card says that there and has a Copy button.
Where saving is off, or the site is one for "Never here", a click offers nothing;
asked for from the menu, the card comes with the same warning.

Not done: fields in frames, and pages that only write down their rules as text.

**Tests**: tests/newpassword-test.cpp has the rules, tests/passwords-test.cpp the
table.

## Safer passwords, extensions kept up to date (0.3.3)

### Passwords on all the computers

A switch of its own in Sync, off at first and on each computer. Whoever has the
sync's code and can reach the place could read them, so switching it on says so.

They travel in each computer's `-state` file, sealed like the rest; Hermod 0.3.2
and older leave them alone. On disk each computer keeps them in passwords.sqlite,
encrypted with its own keyring's key, as before (src/loginseal.cpp).

**Who's right** (src/synclogins.cpp). A login is a site and a username. Each has
the time it was last changed and by which computer, and the latest wins, also
over a deletion. Another username is another login.

- What's known of each login is in tables of its own in passwords.sqlite, only
  while this is on: a keyed fingerprint of site and username, the time, and a
  fingerprint of the password. Changes are found by comparing, so an older
  Hermod, an import or a restored file can change logins too. Triggers note what
  was deleted or renamed, with the time.
- **Joining deletes nothing.** Two passwords for one login: the one changed last.
- **What another computer replaces or deletes** is put in the table `replaced`,
  encrypted, for 30 days. Saved passwords shows them, with Bring back.
- **A locked keyring** stops the round before anything is read or written: logins
  that can't be read would look like changed or deleted ones. Single rows that
  can't be decrypted (a lost key) are never sent, and another computer's copy
  mends them.
- Times from a clock that's ahead are taken as now, so a wrong clock doesn't win
  for years.
- Switched off, the tables go and the logins stay, here and elsewhere.

Not synced: sites never to save for, suggested passwords, when one was last used.

### Checking the saved passwords

A page in Saved passwords (src/passwordcheck.cpp). Nothing happens until the
button is pressed, and what's found is only in memory.

- **Leaked**: Have I Been Pwned's range service gets the first 5 of the 40
  characters of a password's SHA-1 and answers with about 800 to choose from;
  the comparing is done here. `Add-Padding` hides the answer's size, the order is
  random, the same password is asked for once, no cookies. After three failures
  it stops and says how many were looked up. The switch on the page leaves this
  part out.
- **Shared**: the same password on sites that aren't the same one (sitedata's
  rule, so `login.` and `www.` of one site count as one).
- **Weak**: short, rows of keys, a known word, or the site's or user's name with
  little else. A rough rule, meant to have few false alarms.

### Extensions from the Chrome Web Store

Once a day, if there are any, Hermod asks Google's update server as Chrome does,
with the ids and versions (so Google sees which ones are installed; the Extensions
panel says so, and has the switch). Those installed from a file or folder aren't
in it.

**Trust** (src/extensionpackage.cpp). A store id is made from the developer's
public key. A CRX3 has to be signed with the key its id comes from, and (since
0.3.7) by the Chrome Web Store's own key too, or it's refused; that's checked
when installing from the store too. Unpacking
(libarchive) refuses paths that lead outside, links, and more than 1 GB. The
manifest's version must be the one offered, and newer.

**More rights.** Hermod compares what both manifests ask for. If the new one
wants more, it waits for "Allow and update" or "Keep version": a notice, a dot on
the puzzle button, and the rights in words in the panel. A version that isn't
wanted isn't offered again, the next one is.

**Putting it in place** (Main.updateExtension). Qt makes an extension's id from
its folder's path, so the folder has to stay for the settings to stay. While
Hermod runs: unload, swap the two folders in one step (`renameat2`,
RENAME_EXCHANGE), load. Replacing the files between two starts isn't enough, the
old background script would run on. If the new one doesn't load, the folders are
swapped back and that version is left out. None goes in while the extension's
popup or one of its pages is open; asked for by hand, its pages load again.

### Tests

tests/sync-test.cpp has computers with logins, also with random changes against
the rule "what was done last wins" (`sync-test N FROM`).
tests/extensions-test.cpp has signatures, unpacking, rights and the server's
answers; `extensions-test make FOLDER KEY.pem OUT.crx` makes a signed extension
and prints its id, `check FILE.crx ID` checks one. For the whole thing, only on
127.0.0.1: `HERMOD_EXTENSION_STORE` takes the update server's place (with
`HERMOD_EXTENSION_STORE_KEY` for its key, since 0.3.7) and
`HERMOD_LEAK_SERVER` (ending in `/range/`) Have I Been Pwned's. New steps:
`extensions`, `passwordCheck`, `replaced`, `saveLogin`, `removeLogin`, `hasLogin`.

## A welcome, the keyboard and screen readers, reporting a problem (0.3.4)

### The welcome

qml/Welcome.qml, on the new-tab page of the first window of a profile's first
start. Six steps: hello; bring things over (each browser found, its bookmarks
and history with Importer, then its passwords with Passwords, one button); open
links with Hermod (left out when it already does); the search engine; the looks
(tabs at the top or down the side, the bookmarks bar, dark mode for websites);
and what's there but off until chosen (encrypted DNS, reading aloud, sync, Gná).

- Every step can be skipped. The cross, Escape and "Not now" end it; "Show the
  welcome again" in Settings → About starts it over.
- The step reached is kept in the database's state table (`welcome`), so a
  welcome left halfway, by quitting or by opening a page in its tab, comes back
  at that step at the next start. Ended, it's `done`.
- A profile that was used before 0.3.4 (the state table already says whether
  the last run ended properly) never gets it by itself.
- A Firefox locked with a Primary Password: its passwords are left for
  Settings → Passwords → Import, which asks for it.
- `HERMOD_TEST_WELCOME=skip` leaves it out, for tests in new profiles.

### The keyboard and screen readers

Qt Quick has no focus order or names for screen readers of its own: every
control says what it is (`Accessible` role, name, state) and takes the keyboard
focus. Shared pieces carry it, so the views stay as they were:

- Btn, IconButton (named after its tip), ToggleSwitch, MenuRow, ChoiceRow (a
  radio button), ToggleRow (a line with a switch) and Pressable, a MouseArea
  for everything else that's clicked: Tab reaches it, Space or Enter presses
  it, the context menu key or Shift+F10 opens its menu.
- FocusRing draws the accent ring around the focused control, only after Tab,
  F6, Up or Down (Backend.keyboardNavigation); a click hides it again.
- Tabs: only the open one is a Tab stop, the arrow keys go to the others, Delete
  closes one. F6 goes from the address bar to the page and back; Tab goes from
  the toolbar into the page, through its links, and out again.
- Menus and popups put the focus on their first line or control, and give it
  back when closed with Escape. A side panel does the same, closes with Escape,
  and scrolls to whatever has the focus.
- Bars, warnings and notices that appear on their own are read out
  (`Accessible.announce`, qml/Spoken.qml), and so are the suggestion or tab
  picked with Up and Down in the address bar and tab search.

Checked by reading the AT-SPI tree, what Orca reads, on a private accessibility
bus: no control showing without a name, in a new tab, the welcome, Settings and
the menu. Pages' own content is Chromium's and was accessible before.

Not done: moving the split view's divider with the keyboard.

### Reporting a problem

"Report a problem…" in the menu and in Settings → About open a page in the side
panel that shows what will be filled in: Hermod's, Qt's and the engine's
versions, the system and the desktop (Backend.problemDetails), nothing about
the person or the pages open. "Write the report on GitHub" opens GitHub's form
for a new report on axelmizu/hermod (.github/ISSUE_TEMPLATE/problem.yml) in a
tab, with that filled in. The person writes the rest and sends it there, with
their own GitHub account; reports there are public. Nothing is sent by Hermod.

## Swiping, downloads, your own shortcuts, what tabs use (0.3.5)

### Swiping back and forward

src/swipe.cpp. On Wayland a touchpad's two-finger scrolling comes as wheel
events with phases: the compositor says the source is a finger, sends the
movement in pixels and a stop when the fingers lift (Odin forwards all three,
odin-wm/src/input.rs), and Qt makes them ScrollBegin, ScrollUpdate and
ScrollEnd. A mouse wheel's events have no phase and are never a swipe.

- SwipeWatcher filters one window's wheel events and passes every one on: the
  page always gets them. SwipeTracker decides from them alone: after 12 px it's
  sideways when it went more than twice as far sideways as up or down, and
  stays a scroll otherwise for the whole gesture. Scrolling left (a positive
  x, toward the start of the page) goes back, right goes forward, whichever
  way the touchpad is set to scroll, as in Chrome.
- 240 px goes; less than that goes only as a quick flick (a third of the way,
  at 1 px/ms or more over the last 100 ms). Moving back before lifting makes
  it less; lifting short of the line does nothing. A compositor that never
  sends the stop: 400 ms of nothing ends it the same way.
- Before the arrow shows, the window asks the page (ApplicationWorld) whether
  anything under the pointer, or the page itself, can still scroll that way
  (overflow-x auto or scroll and room left, right-to-left pages too). A script
  in every page (Tab.applySwipeScript) notes when the page itself prevented a
  sideways wheel event (a map that pans, a slider): asked every 150 ms during
  the swipe and once more at the end. Either one means the page keeps it, and
  the swipe is dropped. No arrow either when there's nowhere to go (Chromium
  skips pages that went on without the person doing anything).
- The arrow slides in from the side of the page with the fingers and fills in
  with the accent colour once letting go would go.
- Settings → Touchpad switches it off. HERMOD_DEBUG_CONSOLE=1 logs every
  touchpad wheel event ([swipe] wheel phase …), to see what a touchpad sends.

### Where downloads go, and continuing them

- Settings → Downloads: another folder (Prefs downloadFolder), or ask where
  to save each file (askWhereToSave). A folder that's gone or can't be written
  to: the download goes to Downloads and the notice says why.
- Asking: the engine wants an answer at once, so the file starts downloading
  into the usual folder while the desktop's file chooser asks, and is moved
  where it was told when it's done (or at once if it already was). Cancelling
  the question cancels the download.
- Cut off: Chromium writes a download to <name>.download and deletes it when
  Hermod quits. Before that (onAboutToQuit) Hermod keeps a hard link (or a
  copy) as <name>.part, and the Store's unfinished table has its address,
  size and the page it came from (private windows' downloads are never kept).
  After a crash the .download itself is still there and becomes the .part.
- At the next start these are in Downloads as "Stopped at … of …", with
  Continue. src/downloadfiles.cpp asks the site for the rest from 64 KB before
  the end of what it has, with the site's cookies (SiteData.cookieHeader, from
  the profile's Cookies file, whose values are now read too), and compares
  those 64 KB: a file that changed meanwhile, a site that sends all of it or
  ignores the range starts again from the beginning. A page instead of the
  file, a refusal (401, 403) or a file that's gone (404, 410) leave the .part
  and say so; a full disk too. Cookies set just before a crash may not be in
  the Cookies file yet (Chromium writes it now and then).

### The desktop's file chooser

src/filechooser.cpp and qml/FilePicker.qml: every file and folder dialog
(import, extensions, Gná, passwords, sync, downloads) asks the desktop through
the org.freedesktop.portal.FileChooser portal (OpenFile, SaveFile; folders,
filters, a name and a folder to start in). Without the portal, or when it
fails, Qt's own dialog is used as before. HERMOD_FILE_DIALOG=qt always uses
Qt's.

### Your own keyboard shortcuts

qml/KeyMap.qml lists every shortcut (53 at present) with the keys it starts
with; the window's Shortcut items, the menu's hints and buttons' tips all take
their keys from it. Changes are kept in Prefs keyboardShortcuts as JSON
(id → keys, [] for one switched off), only for the ones changed.

- Settings → Keyboard shortcuts (qml/KeysView.qml): Change waits for keys
  (Keys.onShortcutOverride takes them before the window's shortcuts), the
  cross switches one off, the arrow puts it back. "Duplicate the tab", "Pin or
  unpin the tab", "Mute the tab" and "Bookmark all tabs" have none at first.
- New keys need Ctrl, Alt or Super, or are a function key. Tab, Escape, Enter,
  Space, the arrows, Delete and Backspace stay as they are.
- Keys another shortcut has: it says which, with "Use it here" (taken from
  there) or "Keep it there". Putting one back takes its keys from whichever
  has them now, and says so under it.

### Memory and processor

The menu and Shift+Esc open a page in the side panel (qml/UsageView.qml).
src/usage.cpp reads /proc: Hermod's process and every one under it, the kind
of each from its command line (Chromium rewrites it as one line with spaces),
its memory as PSS (smaps_rollup: memory shared between processes is split
between them, statm's resident pages without it) and processor time between
two samples (as top counts it: 100% is one core).

- Tabs are grouped by their page's process (WebEngineView.renderProcessPid):
  pages of one site can share one, and the system can only count them
  together. Every two seconds the numbers change in place; what's listed is
  made again when tabs come or go, and sorted again at most every 10 s, not
  while the pointer or the focus is on it.
- QtWebEngine doesn't mark extensions' processes: they are the page processes
  no tab has, counted together with service workers and developer tools in one
  line, with each extension that's on and a button to turn it off.
- Sleep unloads a tab (Tab.sleepNow), or only pauses it when it has text typed
  in it; a tab in sight can't sleep. Memory shared with other tabs is freed
  when they sleep too, and the note says so. Close closes the tab.
- Checked against top and smaps_rollup over the same ten seconds, with a page
  holding 300 MB and one keeping a core busy: the same within 1 MB and 1%.

### Duplicate a tab, bookmark all tabs

Two lines in the tab menu. The copy opens next to the tab (after both halves
of a split view), in its group, pinned if it was, muted if it was; it loads the
address again without the tab's history, since QtWebEngine crashes when a
QWebEngineHistory is read into a view made in QML. "Bookmark all tabs…" puts
every open page without a bookmark in a new folder "Tabs, 22 December" (with
the time when that name is taken); pages already bookmarked stay where they
are, and the notice says how many.

### Each screen's wallpaper

ValkyrieOS can give each screen a wallpaper of its own (wallpaper_screen_<name>
in settings.conf, the screen's connector name). The new-tab page shows the one
of the screen its window is on (QScreen::name), else the one of every screen,
and follows changes while it shows.

### Tests

- tests/filechooser-test.cpp: the portal's requests and answers, with a stand-in
  portal on a private bus; no portal, cancelling, the desktop failing.
- tests/downloadfiles-test.cpp: keeping parts, crash leftovers, free names, and
  continuing from a little server in the test: unchanged, changed, no ranges,
  a name taken meanwhile, refusals and a page instead of the file.
- tests/usage-test.cpp: a made-up /proc with Hermod's processes and others.
- tests/swipe-test.cpp: made-up touchpad movements: slow, a quick flick, taken
  back, up and down, diagonal, a mouse wheel, momentum, no end.
- In the browser, headless: swipes on plain, wide, carousel and map pages;
  downloads to another folder, a missing one, asked with a stand-in portal,
  quit or killed halfway and continued; shortcuts changed, clashing, put back;
  the memory page against top with heavy pages, sleeping, closing, an extension
  turned off; duplicates in groups, pinned, split and private windows.
- Not tried: a real touchpad (only made-up wheel events), a full disk.


## Passwords that fit, and Odin's window icons (0.3.6)

### Passwords for pages that take only some marks

src/newpassword.cpp. A page whose pattern takes only a few marks, such as
only "_", often got no suggestion: each password with a mark drew its marks
from the whole list, so none fitted the pattern. After the usual
suggestions come ones with a single kind of mark, for each mark and length;
the page's pattern (data/passwords.js `fitting`) picks the first that fits,
so the first suggestion is the same as before. Making them all still takes
about a millisecond: the random numbers for a try come at once (scaled as
QRandomGenerator::bounded does, so with the same odds) and the needed sets
are checked as bits.

### Odin's window icons

src/odinicon.cpp. Since odin-wm 0.7.0-31, Odin offers xdg_toplevel_icon_v1,
and the toolkit it is made with (smithay 0.4.4) cuts off a program that
destroys the icon object and then its picture, which Qt 6.12 does right
after setting the icon and the protocol allows. Hermod was cut off as it
opened its first window. On Odin, so when its runtime folder has
odin-version (written as Odin opens its display, nested or not) or
odin.sock (a session of its own), Hermod adds xdg_toplevel_icon_manager_v1
to QT_WAYLAND_DISABLED_INTERFACES before Qt starts, keeping what was in it.
The icon still comes from the desktop file (app ID org.valkyrieos.Browser).
Programs Hermod starts inherit the variable, which keeps them from being
cut off too. It can go once Odin is fixed.

### Tests

- tests/newpassword-test: three patterns with a single mark (failed every
  time before the fix); 100 runs in a row pass.
- tests/odinicon-test: the variable's value (empty, others kept, a comma at
  the end, already there, a longer name) and when it's set (no Odin, the
  version file, the socket, twice).
- Tested: the installed odin-wm 0.7.0-31 nested in a headless Weston: Hermod
  0.3.5 is cut off at its first window; with this, its window opens and the
  icon interface isn't bound, also with another interface already in the
  variable. On Weston alone the variable isn't touched.
- Not tried: a real Odin session (only nested), Odin 0.7.0-32 (its program
  has the same code), other desktops that offer window icons.

## Signed releases and the store's signature (0.3.7)

From Soren's security audit of ValkyrieOS (Dec 24), which couldn't see
Hermod's code: anyone who could push a tag to this repository could have had
ValkyrieOS build and sign it, and Hermod trusted a store file signed by its
developer alone.

**Signed releases.** Tags are signed with the maintainer's OpenPGP key from 0.3.7
on (SECURITY.md has its fingerprint). ValkyrieOS's PKGBUILD builds from the
signed tag (`#tag=v…?signed`, `validpgpkeys`) and keeps a checksum of it, so
makepkg stops when the tag isn't signed with that key or isn't the one checked.

**The store's signature** (src/extensionpackage.cpp). Chrome wants two signatures
on a file from the Chrome Web Store: the developer's, whose key the id comes
from, and the store's, from a key Chromium names by its SHA-256
(`kPublisherKeyHash` in components/crx_file/crx_verifier.cc). Hermod now wants
both, as Chrome does, and also as Chrome:

- every signature in the file has to be right, not only the two that are needed;
- a key in the RSA field has to be an RSA key, and one in the ECDSA field an EC
  key, with nothing after it;
- at most 8 signatures (each one means reading the whole file again).

Installing and updating both check it. For tests only, with
`HERMOD_EXTENSION_STORE` on 127.0.0.1, `HERMOD_EXTENSION_STORE_KEY` (64 hex
digits) names the made-up store's key; anywhere else, or when it isn't a key,
only the Chrome Web Store's counts.

**SECURITY.md** says how to report a problem privately, how to check a release,
and what Hermod protects and doesn't, as far as it was checked against the code.

### Tests

- Tested: meson test (all suites). tests/extensions-test.cpp signs files as a
  made-up store: the store's signature missing, someone else's, or the made-up
  store's when Google's is wanted; a third signature that's wrong; keys in the
  wrong field or with bytes after them; nine signatures; an update without the
  store's signature; HERMOD_EXTENSION_STORE_KEY left out or not a key. Three real
  files from the Chrome Web Store (uBlock Origin Lite, Bitwarden, Dark Reader)
  pass `extensions-test check`.
- Not tried: installing from the store and updating in the running browser with
  this version (the same check, called from both); a file signed with ECDSA by
  the real store.

## Tabs in colours, tracking out of links, hiding parts of pages, forgetting sites (0.3.8)

### Tabs in colours

Main.qml (`containers`), ColoursView.qml. Each colour is a WebEngineProfile of
its own (storage name `hermod-c-<id>`, made when a tab of it first needs it,
set up as the normal profile is: spelling, downloads, notifications,
SiteData, AdBlock), so its cookies, site storage, cache and permissions are
its own. A tab has a `container`; BrowserWindow.newTab gives it the colour's
profile instead of the window's, so tabs of any colour share a window. A
link's tab and a page's pop-up get the colour of the tab they're from (a
pop-up has to: the engine opens it in a view of the same profile). Colours
are in `Prefs.containers` ([{ id, name, color }], Personal and Work to start
with); the session keeps each tab's (a column of Store's session table).

A site can always open in a colour (`Prefs.containerSites`, by site as
SiteData.siteOf gives it). Opened in a tab without a colour, Tab's
onNavigationRequested turns the page away and BrowserWindow.reopenInContainer
opens it in a tab of that colour, in its place; the first tab closes if it
never showed a page (a typed address in a new tab), and stays otherwise. Tabs
that already have a colour, and pop-ups, aren't moved: the colour was chosen,
or the opener needs its pop-up.

Deleting a colour closes its tabs and deletes its cookies and cache at once;
its profile lives on till Hermod closes (pages being closed still use it),
and its folders (beside the normal profile's, data and cache) are removed at
the next start, before any profile of that name can exist
(SiteData::removeStorage, which takes only `hermod-c-` and letters and
digits). Ids are random, never one waiting to be removed.

Shared by all colours: history, bookmarks, saved passwords (filled in and
offered for saving in any tab), settings, zoom, the ad blocking lists.
Clearing browsing data clears every colour's cookies and cache; the
permissions panel shows those of the open tab's colour. Extensions work only
in tabs without a colour: they're loaded into the normal profile, and their
buttons work on it. Private windows and site apps have no colours.

### Tracking out of links

src/linkclean.cpp, AdBlock. AdGuard's URL Tracking list (list 17, downloaded
with the ad blocking lists, 2748 rules) as AdGuard reads `$removeparam`:
without a type, a rule is for pages only; `@@…$removeparam` turns all off for
those addresses, `@@…$removeparam=x` only that one; a `/regex/` value is matched
against `name=value`. Plain names that apply everywhere are a set looked up
for each parameter; the others are kept by the host they're for. Reading the
list takes 3 ms; an address with tracking takes 0.02 ms to clean, one without
a parameter 14 ns.

Where: AdBlock's interceptor redirects a page's GET (not a form's) to the
clean address and remembers what went; a server's redirect to an address
with tracking is turned away in Tab's onNavigationRequested and the clean one
opened (redirecting there from the interceptor fails with ERR_FAILED). Copy
link address and Send link to phone copy or send the clean link. A site in
the shield's switch keeps its links (`keepLinksSites`); the shield says what
was taken out of the page's address, and switching it off opens the address
as it was.

### Hiding parts of a page

data/picker.js, HideBar.qml, AdBlock (`hidden.json`). "Hide this part of the
page…" (a right click) or the shield starts the picker in an isolated world:
the part under the pointer gets an outline in a closed shadow root, Bigger and
Smaller pick the part around it or inside it, and nothing is hidden before
Hide. Only events the person made count (`isTrusted`), so the page can't
choose for them. The selector it keeps has an id, or classes that don't look
made up, or positions, and has to match that part alone. Hidden parts are kept
by site and hidden from the start of each page of it (a style sheet adopted at
document creation, so parts made later are hidden too); the shield and the ad
blocking panel list them to show again. Selectors with `{`, `}` or `;` aren't
kept.

### Forgetting sites when their last tab closes

Main.qml (`forgetLeftSites`), SiteData::forgetSites. Off at first; "only the
sites I choose" (also from the site's popup) or "every site except those I
keep". When a tab closes, a window closes or Hermod quits, the sites no tab of
that profile shows any more lose their cookies: those made in this run, and
at the start or after the choice changed also those in the engine's file. Qt
can't clear one site's storage, so the origins of a forgotten site that were
opened (kept in Store, so a crash loses nothing) are cleared by a hidden page
with that origin's address, made of a few words of HTML (`loadHtml`, which
asks nothing of the site): local and session storage, IndexedDB, caches and
service workers. What a quit or a crash left is cleared at the next start,
before the windows open (at most 3 s), so tabs opened again come back logged
out. Every colour's sites are forgotten in their own profile.

Limits: a site inside another site's page counts as left once no tab shows it
itself; its storage there is kept apart by the engine for that page's site and
isn't cleared. Cookies a site sets from another site's page (third-party ones,
when they're let through) go with that site, not the page's.

### Tests

- tests/linkclean-test.cpp: made-up rules (names, regex values, exceptions,
  domains, types), and the real list's speed when given it.
- tests/sitedata-test.cpp: which sites are forgotten in each choice, which
  cookies go with a site still open, and which folder names a colour can have.
- tests/store-test.qml: the session with tabs' colours.
- In the browser, headless, with a made-up site on 127.0.0.1 and localhost:
  - links: a click, a server's redirect, a typed address and a new tab's link
    cleaned (the server got the clean address); a GET form, a kept site and
    the switch off left alone;
  - hiding: a part hidden, Bigger, Undo, a page that makes the part again,
    a reload, Escape, and nothing else on the page hidden;
  - forgetting: the last tab of a site closed with others open, quitting and
    a crash then a start that opens the tabs again (logged out, storage gone),
    a site not chosen kept, a site inside another site's page;
  - colours: logged in as two people on one site at once and as none in a
    third colour, a link's tab, a site that always opens in a colour, the
    tabs and logins after a restart, ad blocking and a saved password filled
    and a new one saved in a colour's tab, forgetting in a colour, deleting a
    colour (its tabs closed, its folders gone at the next start).
- Not tried: real sites with logins (only the made-up one), extensions in
  colour tabs, a forgotten site's storage inside another site's page.

## Reading the reading list offline (0.3.9)

src/offline.cpp (`Offline`), Main.qml (`keepForOffline`). A page added to the
reading list is kept on the computer as reader view finds it: the article's
HTML (Readability, as for reader view) and its pictures, in
`~/.local/share/valkyrieos/hermod/offline/<id>/` (`article.json`, `p/<n>`),
with `index.json` saying what's kept, since when, its size and when it was
read. The id is the first 32 hex digits of the address's SHA-256. A copy is
made in `<id>.part` and takes the old one's place only when it's whole;
`.part` folders and ones the index doesn't know go at the next start, and a
page being kept when Hermod closed is marked as failed.

The article comes from the tab when it's the page added (its page as it is,
logged in or not), otherwise from a hidden view (in Main's `forgetterHost`
window, never shown) with the profile of the tab it was added from: the page
loads, has 1.5 seconds for its scripts, and Readability runs in Hermod's own
world. The pictures (`Offline::picturesIn`: at most 60, from `src` or the
`srcset` size closest to 1600 pixels wide, no `data:` or `javascript:`) are
each opened on their own in that view and read there with fetch
(`cache: 'force-cache'`), so they come as the page's did: the profile's
cookies, ad blocking, encrypted DNS and the engine's cache. One that isn't a
picture, is over 12 MB or doesn't come in 20 seconds is left out; the page
keeps its text either way. Downloads the hidden view starts are cancelled,
and its permission requests, dialogs, pop-ups and full screen are refused.

Space: Settings → Reading list (100 MB to 2 GB, 500 MB to start with). When a
copy doesn't fit, copies of read pages go, the one read longest ago first;
unread ones are never pushed out by a new one, which then isn't kept
("the room for kept pages is full"). Copies of pages read more than 30 days
ago go (at start and every 6 hours), and when the room is made smaller, read
ones go first, then the oldest unread. Nothing more is kept when the disk
has less than 64 MB free, and a write that fails on a full disk says so
("the disk is full"); what was written of that copy goes. Private windows
keep nothing. Turning it off deletes every copy. Removing a page from the
list deletes its copy; marking it read or unread is noted for the clean-up.

Reading: a tab whose page can't be reached (no connection, the name not
found, refused, timed out: Main's `offlineErrors`) shows its kept copy in
reader view, with a bar saying when it was kept and "Try again"; the
reading list's "Read the kept copy" opens it while online too. A kept copy
is shown from `hermod-saved://<id>/`, a scheme of Hermod's own: the page
there has that origin (not a local scheme's, which has none), its CSP lets
pictures come only from it (`img-src 'self' data:`, no scripts, media,
frames or forms), and OfflineSchemeHandler serves the page only while Hermod
shows it and its pictures only to that same origin. A page of the web that
asks for one is refused (it can't read it anyway: the scheme has no CORS nor
fetch). The reading list says what's kept of each page and how much room
they take.

## Signing in to Google (0.3.10)

**Not reliable (found after the release).** The table of tries below was too
small: with the very same Hermod 0.3.10 and new profiles, Google sometimes
accepts the email and sometimes answers "This browser or app may not be
secure", and a person signing in with a real account was refused right after
the email. Also hiding navigator.userAgentData and the short Sec-CH-UA headers
(what still says Chromium) didn't visibly help: 1 of 3 tries accepted with
either, 2 of 3 as shipped. A pop-up gets the same user agent as a tab, so
that isn't the cause. Google started showing a captcha, so don't test this
with many tries from one address.

src/siteagent.cpp (`SiteAgent`). Google's sign-in (accounts.google.com)
answered "Couldn't sign you in. This browser or app may not be secure" at the
email step, before looking the account up, although Hermod's user agent has
no "QtWebEngine" in it. What was tried (December 2026, with a made-up
`@example.com` address, so nothing reached a real account): Chrome 140's user
agent (the engine's) and Chrome 159's (Chrome's newest then), each with and
without the detailed Client Hints headers, and Firefox 162's with them, were
all turned away; Firefox 162's without them got through ("Couldn't find this
account", the answer for an address with no account). So Google trusts a
browser saying it's Firefox, and checks what one saying it's Chrome can do.

Only that site gets Firefox's user agent: in its requests' User-Agent header
(AdBlocker::interceptRequest, on every profile) and for its scripts
(navigator.userAgent and appVersion, from a profile script run in every
frame before the page's own; it does nothing on other sites). The header
alone wasn't enough: the page's scripts read navigator.userAgent too. Google's
sign-in in a pop-up or in a frame on another site gets it as well. Every
other site, the Chrome Web Store and Google's other sites included, keeps
Hermod's own (Chrome's). The detailed Client Hints headers
(Sec-CH-UA-Full-Version-List, -Platform-Version, -Arch...), which a site gets
only when it asks, are off on every profile: they'd say Chromium where the
user agent says Firefox, and they're one more thing to tell computers apart
by; the short Sec-CH-UA ones and navigator.userAgentData stay. Firefox's
version is set in siteagent.cpp; move it on with Hermod's releases now and
then.

## Leaving full screen (0.3.11)

A maximized window that went full screen (a video, or F11) came back in Odin
at its place from before it was maximized, with the maximized size and no
longer maximized. Qt's showFullScreen() takes the maximized state away, and
showMaximized() asks for it again *before* leaving full screen; Odin turns
that down while the window is full screen (`toggle_maximize`). So
Backend::setFullScreen only adds or removes Qt::WindowFullScreen and leaves
the maximized state alone: the window manager remembers where the window
belongs. Seen with WAYLAND_DEBUG=client in a nested Odin, from F11's function
and from a page's own requestFullscreen, and on a real desktop.

## When Google turns Hermod away (0.3.12)

Google's sign-in still refuses Hermod some of the time (see "Signing in to
Google"), so the page where it does (`accounts.google.com/v3/signin/rejected`,
SiteAgent::refused) gets a bar over it (SignInBar.qml): it's Google's doing,
and the site can be opened in another browser. Only that page's address
counts, never what a page says; Google's other error pages don't show it.

What opens is the site the person was signing in to, not Google's page: a
login only counts in the browser where its button was pressed. That's the
page that opened the pop-up, or the last page in the tab that wasn't Google's
sign-in, or else the address's own `continue`, believed only for google.com
and youtube.com over https (SiteAgent::startAgainAt).

The browsers (src/otherbrowsers.cpp, GIO) are the menu entries with the
category WebBrowser that open https pages, the default one first, without
Hermod and its site apps. They're started without the variables Hermod sets
for its own engine. Nothing opens until a button is pressed.

Tested without asking Google anything: the DevTools protocol's Fetch domain
answers for github.com and accounts.google.com with made-up pages.

## Addresses (0.3.13)

src/addresses.cpp has both directions. **Shown**: without a user name
(`google.com@evil.example` is evil.example), with characters that can't be
seen or that turn the text around as %XX, and with a name in its own letters
only if it can't pass for another: one alphabet per part, and not all letters
that look Latin under a Latin ending. Otherwise its xn-- form shows. Messages
use Backend.siteName; Backend.host stays as it was, because settings and
permissions are kept under it. **Typed**: a name is an address if it ends in
something on the public suffix list, is at home (`nas.lan`, `.local`, `.test`,
a number), or has a port; `node.js` and `file: not found` are searches. Things
at home open over http, except on ports only used with https.

## Closing (0.3.13)

What a person closes (a tab, a group, a window, Quit) goes through
Tab.askToLeave, which has the engine run the page's beforeunload. Several tabs
are asked one after the other, and one "Stay" calls it all off. A page that
doesn't answer in 1.5 seconds is closed. A signal (the computer shutting down)
doesn't ask. A page that calls window.close() closes, and the tab that opened
it shows again.

Full screen belongs to one tab (BrowserWindow.fullScreenTab) and ends when
another tab opens or that one closes or crashes.

## Pages' dialogs (0.3.13)

PageDialog.qml replaces Qt's own for alert, confirm, prompt, leaving, and HTTP
and proxy sign-in. It covers its tab only, so a page can't lock the browser. A
page waiting for an answer runs nothing, so a dialog that's taken away must be
answered too: reloading during an alert hung the page until it was.

## Reopening a closed window (0.3.14)

Ctrl+Shift+T opens the tab the window closed last, or a window closed since
then, whichever is newer. A window comes back as openSavedTabs opens a saved
one (pins, groups, split views, colours, the open tab), with its own list of
closed tabs. The last ten are kept in memory only (Main.closedWindows), never
private windows or site apps, and clearing the history clears them too. At a
start that doesn't continue where you left off, they are the last run's
windows. In a window with only an empty tab the tabs open right there. With
nothing to reopen (a window with only new tabs isn't kept), a notice says so. The
menu and the tab search list them. A window that closed with its last tab
brings back that tab.

## Exporting bookmarks (0.3.15)

The bookmarks panel's menu, or Settings, saves every bookmark as a Netscape
HTML file (Import::writeBookmarksFile), the format all browsers import:
folders, order and when each was added. What's on Hermod's bar is in the folder
marked PERSONAL_TOOLBAR_FOLDER, which other browsers put on theirs. The desktop's file
chooser asks where. The reading list isn't in it.
