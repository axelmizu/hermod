# Hermod — Browser

A web browser for [ValkyrieOS](https://valkyrieos.org), built with Qt WebEngine
(Chromium) and QML. It follows the ValkyrieOS theme live, and has tabs in the
title bar, private windows, built-in ad blocking and Chrome Web Store installs.
The new-tab page shows the desktop wallpaper, including live Wallpaper Engine
and video wallpapers. Sites' notifications appear on the desktop, tabs out of
sight go to sleep to save memory and battery, F12 opens the developer tools,
and bookmarks and history can be imported from Firefox, Chrome and most other
Linux browsers, and exported for any other. It asks every site for a secure connection, remembers each
site's zoom and permissions, prints through the desktop's print dialog, lets
you drag tabs to reorder them or into a window of their own, and tells you
when a download finishes. Open tabs are saved as you go, so they can come
back after a crash; tabs can be pinned and searched; dark mode can be turned
on for the websites you choose; other sites' cookies are blocked and sites
are asked not to sell your data (Global Privacy Control). Bookmarks can be
kept in folders; reader view (F9) shows an article alone, and a reading list
keeps pages for later, text and pictures, to read without a connection too
(in the room you choose; copies of read pages go after a month);
Ctrl+Shift+S takes a screenshot of the page, and pointing at a tab shows a
preview of it. Spelling is checked as you type, in
the languages whose Hunspell dictionaries are installed, and the media keys
and the desktop's media controls work on the tab playing sound. Bookmarks can
be dragged to reorder them, into folders, or onto each other to make a
folder. Hermod can save passwords, encrypted with a key in the desktop's
keyring, fill them in when you pick one, and import them from other browsers.
When you sign up somewhere it can make up a strong one that follows the site's
rules, and keeps it for you. A check shows which of your saved passwords have
leaked, are used on more than one site or are easy to guess.
Tabs can be put in named, coloured groups, and listed down the side instead of
along the top. Profiles keep separate sets of history, logins and settings, and
any site can be installed as an app with its own window and menu entry.
Gná sends links, notes and files between Hermod and your phone over your own
network: the phone scans a code and opens a page, with nothing to install. You
set it up at home first, and it stays closed on every other network, and to
phones that come in from elsewhere through a VPN. Picture-in-picture
(Ctrl+Alt+P) puts a page's video in a little window that stays above the
others while you do something else. Pages and selected text can be translated
between 58 languages on your own computer: the text is never sent anywhere.
Hermod warns you before known scam and malware sites, with lists it checks on
your computer, and signs in with security keys. You choose what browsing data
to clear and how far back, and typing `w bridges` searches Wikipedia. Two tabs
can be shown side by side (Ctrl+Alt+S, or drag a tab to the side of a page),
and videos with sound don't start by themselves, except on sites you allow.
Site names can be looked up over an encrypted connection (DNS over HTTPS) with
a provider you choose, or your own server; it's off until you choose one.
Pages and selected text can be read aloud in 36 languages, by natural
voices that run on your own computer: switch it on in Settings and pick a voice.
Bookmarks, the reading list, history and open tabs can be the same on all your
computers. Hermod has no server for that: you choose a folder that something
like Syncthing or Nextcloud keeps the same, or a WebDAV server, and Hermod
encrypts everything before it goes there. It's off until you set it up, and
saved passwords have a switch of their own. Extensions from the Chrome Web Store
are kept up to date, and one that wants to do more than before asks you first.
When a page wants to see your screen, you choose between a window and the whole
screen. While it's shared every Hermod window says so, with a button to stop.
On the first start a short welcome brings bookmarks, history and passwords over
from another browser, and asks about the search engine and the looks; every
step can be skipped. Every button and panel can be reached with the keyboard
(Tab, the arrow keys, F6 between the address bar and the page), and screen
readers like Orca are told what each one is. "Report a problem" in the menu
opens a report on GitHub with Hermod's version and the system filled in, for
you to finish and send. Two fingers sideways on the touchpad go back and forward,
with an arrow at the side of the page that shows it's about to happen; pages
and parts of them that scroll sideways keep the movement. Downloads can go to
another folder than Downloads, or Hermod can ask where to save each one, and a
download cut off by quitting or a crash can be continued at the next start.
Every keyboard shortcut can be changed or switched off in Settings, and things
that have none can be given one. "Memory and processor" in the menu (Shift+Esc)
shows what each tab and extension uses, with buttons to put a tab to sleep or
close it. The tab menu can duplicate a tab or bookmark all tabs at once, file
dialogs are the desktop's own, and with a wallpaper of its own on each screen,
the new-tab page shows the one of the screen it's on.

Named after Hermóðr, the messenger of the gods, who rode between the worlds.
Until 0.1.0 it was called Heimdall, which is also the name of the ValkyrieOS
lock screen; on its first start Hermod takes over Heimdall's settings,
history and bookmarks.

## Build and install

Needs Qt 6 (base, declarative, webengine, multimedia, svg, webchannel), GLib (gio-unix), libpsl, OpenSSL (libcrypto), NSS, libqrencode, zstd, libarchive, meson and a C++17 compiler.
`meson test -C build` checks the wallpaper rules, the importer, HTTPS-only
mode's rules, the paper choice for printing, the cookie site rules, reader
view's page, the spelling dictionaries, moving bookmarks, saved passwords,
making up strong ones and finding the ones to change, extensions' signatures
and new versions, profiles, site apps, what phones may do and on which networks, what
picture-in-picture asks of the window manager, telling languages apart and
fetching them for translation (from a made-up store), and the addresses and
answers of encrypted DNS, cutting text for the voices and fetching them, and
keeping several computers the same through a folder and a small WebDAV server,
and seeing and ending screen sharing (with dbus-daemon and a made-up portal).
On Wayland no program can put its own window above the others. Hermod asks
ValkyrieOS's window manager to do it for picture-in-picture; on other Wayland
desktops, use the window's own menu (its name is `org.valkyrieos.Browser.Pip`).
Gná recognises your network best with NetworkManager. It needs the phone and
the computer on the same network, and a firewall has to let TCP ports 47600 to 47699 in (ValkyrieOS has none by default).
Sharing the screen on Wayland needs PipeWire and a portal that offers it
(xdg-desktop-portal, with the part for your desktop).
Saving passwords and syncing need a keyring with the Secret Service (KWallet,
GNOME Keyring, KeePassXC). Spell checking uses the Hunspell
dictionaries installed (hunspell-en_us, hunspell-de, ...). Reading aloud needs
the program espeak-ng.

```sh
meson setup build --prefix /usr
ninja -C build
sudo ninja -C build install   # or install for yourself only with --prefix ~/.local
```

This installs `valkyrie-browser`, the `hermod` alias, the desktop entry
`org.valkyrieos.Browser.desktop`, a hidden one for picture-in-picture's window, and the icon. In ValkyrieOS, install the
`hermod-browser` package instead.

Hermod's lists of scam sites catch less than Firefox's Safe Browsing, so keep
another browser for banking. See [DESIGN.md](DESIGN.md) for how it works and what
Qt WebEngine's extension support can and can't do, and [SECURITY.md](SECURITY.md)
for reporting a security problem and checking that a release is signed.

## License

Apache License 2.0, see [LICENSE](LICENSE). The ad-blocking filter lists are
AdGuard's (GPL-3.0), the lists of scam and malware sites are Phishing.Database's
(MIT) and the URLhaus filter's (CC0); Hermod downloads them at run time and
doesn't ship them.
Reader view uses Mozilla's [Readability](https://github.com/mozilla/readability)
0.6.0, unchanged in `data/readability` (Apache License 2.0, Copyright (c) 2010
Arc90 Inc; see [its license](data/readability/LICENSE.md)).
Translation uses Mozilla's [Bergamot translator](https://github.com/mozilla/translations),
as Firefox does. Its loader is unchanged in `data/translate/bergamot.js` (Mozilla
Public License 2.0; see [its license](data/translate/LICENSE.md)); the engine and
the language models (also MPL-2.0) are downloaded from Mozilla when a language is
first used, and not shipped.
Reading aloud uses [ONNX Runtime](https://github.com/microsoft/onnxruntime) (MIT),
and voices of the [Piper project](https://huggingface.co/rhasspy/piper-voices),
which Hermod fetches when you choose one; each voice's licence and source are in
data/speech/voices.txt.
The phone's page uses [noble-ciphers](https://github.com/paulmillr/noble-ciphers)
2.5.0, four of its files unchanged in `data/gna/noble` (MIT License, Copyright
(c) 2022 Paul Miller, (c) 2016 Thomas Pornin; see [its license](data/gna/noble/LICENSE)).
