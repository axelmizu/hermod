# Hermod — Browser

A web browser for [ValkyrieOS](https://valkyrieos.org), built with Qt WebEngine
(Chromium) and QML. It follows the ValkyrieOS theme live, and has tabs in the
title bar, private windows, built-in ad blocking and Chrome Web Store installs.
The new-tab page shows the desktop wallpaper, including live Wallpaper Engine
and video wallpapers. Sites' notifications appear on the desktop, tabs out of
sight go to sleep to save memory and battery, F12 opens the developer tools,
and bookmarks and history can be imported from Firefox, Chrome and most other
Linux browsers. It asks every site for a secure connection, remembers each
site's zoom and permissions, prints through the desktop's print dialog, lets
you drag tabs to reorder them or into a window of their own, and tells you
when a download finishes.

Named after Hermóðr, the messenger of the gods, who rode between the worlds.
Until 0.1.0 it was called Heimdall, which is also the name of the ValkyrieOS
lock screen; on its first start Hermod takes over Heimdall's settings,
history and bookmarks.

## Build and install

Needs Qt 6 (base, declarative, webengine, multimedia, svg), libpsl, meson and a C++17 compiler.
`meson test -C build` checks the wallpaper rules, the importer, HTTPS-only
mode's rules and the paper choice for printing.

```sh
meson setup build --prefix /usr
ninja -C build
sudo ninja -C build install   # or install for yourself only with --prefix ~/.local
```

This installs `valkyrie-browser`, the `hermod` alias, the desktop entry
`org.valkyrieos.Browser.desktop` and its icon. In ValkyrieOS, install the
`hermod-browser` package instead.

Hermod has no scam-site check like Firefox's Safe Browsing, so keep another
browser for banking. See [DESIGN.md](DESIGN.md) for how it works and what
Qt WebEngine's extension support can and can't do.

## License

Apache License 2.0, see [LICENSE](LICENSE). The ad-blocking filter lists are
AdGuard's (GPL-3.0); Hermod downloads them at run time and doesn't ship them.
