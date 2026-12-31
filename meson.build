project('hermod', 'cpp',
  version: '0.3.15',
  meson_version: '>= 1.0',
  default_options: ['cpp_std=c++17', 'buildtype=release', 'warning_level=2'])

qt6 = import('qt6')
qt_dep = dependency('qt6', modules: ['Core', 'Gui', 'Network', 'Qml', 'Quick', 'DBus', 'Sql',
                                     'WebEngineCore', 'WebEngineQuick'])
psl_dep = dependency('libpsl')
# Saved passwords, and decrypting Chromium's bookmarks and passwords
# (src/passwords.cpp, src/safestorage.cpp).
crypto_dep = dependency('libcrypto')
# Reading Firefox's saved passwords (src/firefoxlogins.cpp).
nss_dep = dependency('nss')
# QR codes (src/gna.cpp).
qr_dep = dependency('libqrencode')
# Unpacking the translation models (src/translator.cpp).
zstd_dep = dependency('libzstd')
# Seeing and ending screen sharing (src/screenshare.cpp).
gio_dep = dependency('gio-unix-2.0')

# Unpacking new versions of extensions (src/extensionpackage.cpp).
archive_dep = dependency('libarchive')

app_id = 'org.valkyrieos.Browser'

moc = qt6.compile_moc(headers: ['src/backend.h', 'src/adblock.h', 'src/notifier.h', 'src/importer.h', 'src/printer.h', 'src/sitedata.h', 'src/safestorage.h', 'src/spellcheck.h', 'src/mpris.h', 'src/passwords.h', 'src/profiles.h', 'src/siteapps.h',
                                'src/gna.h', 'src/gnawire.h', 'src/networks.h', 'src/pip.h', 'src/translator.h', 'src/scamcheck.h', 'src/securedns.h', 'src/speech.h', 'src/sync.h', 'src/screenshare.h', 'src/filechooser.h', 'src/downloadfiles.h', 'src/usage.h', 'src/swipe.h',
                                'src/passwordcheck.h', 'src/extensionupdates.h', 'src/offline.h'],
  dependencies: qt_dep)
resources = qt6.compile_resources(sources: 'hermod.qrc')

executable('valkyrie-browser',
  'src/main.cpp', 'src/backend.cpp', 'src/adblock.cpp', 'src/siteagent.cpp', 'src/addresses.cpp', 'src/otherbrowsers.cpp', 'src/linkclean.cpp', 'src/wallpaper.cpp', 'src/notifier.cpp',
  'src/importer.cpp', 'src/printer.cpp', 'src/https.cpp', 'src/sitedata.cpp', 'src/safestorage.cpp', 'src/reader.cpp',
  'src/spellcheck.cpp', 'src/mpris.cpp', 'src/passwords.cpp', 'src/newpassword.cpp', 'src/firefoxlogins.cpp', 'src/profiles.cpp',
  'src/siteapps.cpp', 'src/desktopapps.cpp', 'src/pictures.cpp', 'src/gna.cpp', 'src/gnawire.cpp', 'src/networks.cpp', 'src/pip.cpp', 'src/odinicon.cpp',
  'src/translator.cpp', 'src/langguess.cpp', 'src/scamlist.cpp', 'src/scamcheck.cpp', 'src/securedns.cpp', 'src/speech.cpp',
  'src/sync.cpp', 'src/syncdata.cpp', 'src/syncplace.cpp', 'src/screenshare.cpp', 'src/filechooser.cpp', 'src/downloadfiles.cpp', 'src/usage.cpp', 'src/swipe.cpp', 'src/loginseal.cpp', 'src/synclogins.cpp',
  'src/passwordcheck.cpp', 'src/extensionpackage.cpp', 'src/extensionupdates.cpp', 'src/offline.cpp', moc, resources,
  dependencies: [qt_dep, psl_dep, crypto_dep, nss_dep, qr_dep, zstd_dep, gio_dep, archive_dep],
  cpp_args: ['-DHERMOD_VERSION="@0@"'.format(meson.project_version()),
             '-DQT_NO_CAST_FROM_ASCII'],
  install: true)

conf = configuration_data()
conf.set('BINDIR', get_option('prefix') / get_option('bindir'))
configure_file(
  input: 'data/' + app_id + '.desktop.in',
  output: app_id + '.desktop',
  configuration: conf,
  install: true,
  install_dir: get_option('datadir') / 'applications')

# The little window of picture-in-picture goes by a name of its own (src/pip.h).
install_data('data/' + app_id + '.Pip.desktop',
  install_dir: get_option('datadir') / 'applications')

install_data('data/' + app_id + '.svg',
  install_dir: get_option('datadir') / 'icons/hicolor/scalable/apps')

# The alias, as the other ValkyrieOS apps have one (valkyrie-music and bragi).
install_symlink('hermod',
  pointing_to: 'valkyrie-browser',
  install_dir: get_option('bindir'))

# The wallpaper rules, checked against ValkyrieOS's (meson test -C build).
wallpaper_test = executable('wallpaper-test', 'tests/wallpaper-test.cpp', 'src/wallpaper.cpp',
  dependencies: dependency('qt6', modules: ['Core', 'Gui']),
  cpp_args: ['-DQT_NO_CAST_FROM_ASCII'],
  install: false)
test('wallpaper', wallpaper_test)

# Importing from other browsers, on made-up profiles of each kind.
import_test = executable('import-test', 'tests/import-test.cpp', 'src/importer.cpp', 'src/safestorage.cpp',
  qt6.compile_moc(headers: ['src/importer.h', 'src/safestorage.h'], dependencies: dependency('qt6', modules: ['Core', 'Sql', 'DBus'])),
  dependencies: [dependency('qt6', modules: ['Core', 'Sql', 'DBus']), crypto_dep],
  cpp_args: ['-DQT_NO_CAST_FROM_ASCII'],
  install: false)
test('import', import_test)

# HTTPS-only mode's rules, and reading the paper from the print dialog.
https_print_test = executable('https-print-test', 'tests/https-print-test.cpp', 'src/https.cpp', 'src/printer.cpp',
  qt6.compile_moc(headers: 'src/printer.h', dependencies: dependency('qt6', modules: ['Core', 'Gui', 'DBus'])),
  dependencies: dependency('qt6', modules: ['Core', 'Gui', 'Network', 'DBus']),
  cpp_args: ['-DQT_NO_CAST_FROM_ASCII'],
  install: false)
test('https-print', https_print_test)

# Taking tracking parameters out of addresses (src/linkclean.cpp).
linkclean_test = executable('linkclean-test', 'tests/linkclean-test.cpp', 'src/linkclean.cpp',
  dependencies: [qt_dep],
  cpp_args: ['-DQT_NO_CAST_FROM_ASCII'],
  install: false)
test('linkclean', linkclean_test)

# The user agent sites that turn Hermod's engine away get (src/siteagent.cpp).
siteagent_test = executable('siteagent-test', 'tests/siteagent-test.cpp', 'src/siteagent.cpp',
  dependencies: [qt_dep],
  cpp_args: ['-DQT_NO_CAST_FROM_ASCII'],
  install: false)
test('siteagent', siteagent_test)

# Addresses as they're shown (nothing that passes for another site) and typed.
addresses_test = executable('addresses-test', 'tests/addresses-test.cpp', 'src/addresses.cpp', 'src/https.cpp',
  dependencies: [qt_dep, psl_dep],
  cpp_args: ['-DQT_NO_CAST_FROM_ASCII'],
  install: false)
test('addresses', addresses_test)

# Finding the other browsers, among made-up ones, and opening a page in one.
otherbrowsers_test = executable('otherbrowsers-test', 'tests/otherbrowsers-test.cpp', 'src/otherbrowsers.cpp',
  dependencies: [dependency('qt6', modules: ['Core']), gio_dep],
  cpp_args: ['-DQT_NO_CAST_FROM_ASCII'],
  install: false)
test('otherbrowsers', otherbrowsers_test)

# Sites, which cookies belong to one, and refusing other sites' cookies.
sitedata_test = executable('sitedata-test', 'tests/sitedata-test.cpp', 'src/sitedata.cpp',
  qt6.compile_moc(headers: 'src/sitedata.h', dependencies: qt_dep),
  dependencies: [qt_dep, psl_dep],
  cpp_args: ['-DQT_NO_CAST_FROM_ASCII'],
  install: false)
test('sitedata', sitedata_test)

# Reader view's page.
reader_test = executable('reader-test', 'tests/reader-test.cpp', 'src/reader.cpp',
  dependencies: [qt_dep],
  cpp_args: ['-DQT_NO_CAST_FROM_ASCII'],
  install: false)
test('reader', reader_test)

# Pages of the reading list kept to read offline (src/offline.cpp). With
# "full <folder>", it fills a small disk at that folder (see the test).
offline_test = executable('offline-test', 'tests/offline-test.cpp', 'src/offline.cpp', 'src/reader.cpp',
  qt6.compile_moc(headers: 'src/offline.h', dependencies: qt_dep),
  dependencies: [qt_dep],
  cpp_args: ['-DQT_NO_CAST_FROM_ASCII'],
  install: false)
test('offline', offline_test)

# Spell checking's dictionaries (needs Qt's qwebengine_convert_dict).
spellcheck_test = executable('spellcheck-test', 'tests/spellcheck-test.cpp', 'src/spellcheck.cpp',
  qt6.compile_moc(headers: 'src/spellcheck.h', dependencies: qt_dep),
  dependencies: [qt_dep],
  cpp_args: ['-DQT_NO_CAST_FROM_ASCII'],
  install: false)
test('spellcheck', spellcheck_test)

# Extension files: signatures, unpacking, rights, and fetching updates from a
# made-up store.
extensions_test = executable('extensions-test', 'tests/extensions-test.cpp', 'src/extensionpackage.cpp', 'src/extensionupdates.cpp',
  qt6.compile_moc(headers: 'src/extensionupdates.h', dependencies: qt_dep),
  dependencies: [qt_dep, dependency('qt6', modules: 'Test'), crypto_dep, archive_dep],
  cpp_args: ['-DQT_NO_CAST_FROM_ASCII'],
  install: false)
test('extensions', extensions_test)

# Saved passwords, with made-up logins, profiles and keyring key.
passwords_test = executable('passwords-test', 'tests/passwords-test.cpp', 'src/passwords.cpp', 'src/loginseal.cpp', 'src/passwordcheck.cpp', 'src/newpassword.cpp', 'src/firefoxlogins.cpp',
  'src/safestorage.cpp', 'src/importer.cpp', 'src/sitedata.cpp',
  qt6.compile_moc(headers: ['src/passwords.h', 'src/passwordcheck.h', 'src/safestorage.h', 'src/importer.h', 'src/sitedata.h'], dependencies: qt_dep),
  dependencies: [qt_dep, psl_dep, crypto_dep, nss_dep],
  cpp_args: ['-DQT_NO_CAST_FROM_ASCII'],
  install: false)
test('passwords', passwords_test)

# Making up strong passwords that follow a page's rules.
newpassword_test = executable('newpassword-test', 'tests/newpassword-test.cpp', 'src/newpassword.cpp',
  dependencies: [qt_dep],
  cpp_args: ['-DQT_NO_CAST_FROM_ASCII'],
  install: false)
test('newpassword', newpassword_test)

# Profiles: their list, names and folders, in a throwaway home.
profiles_test = executable('profiles-test', 'tests/profiles-test.cpp', 'src/profiles.cpp', 'src/desktopapps.cpp',
  qt6.compile_moc(headers: 'src/profiles.h', dependencies: dependency('qt6', modules: ['Core', 'Network'])),
  dependencies: dependency('qt6', modules: ['Core', 'Network']),
  cpp_args: ['-DQT_NO_CAST_FROM_ASCII'],
  install: false)
test('profiles', profiles_test)

# Site apps: their menu entries, and finding a page's name and icon.
siteapps_test = executable('siteapps-test', 'tests/siteapps-test.cpp', 'src/siteapps.cpp', 'src/desktopapps.cpp', 'src/pictures.cpp',
  qt6.compile_moc(headers: 'src/siteapps.h', dependencies: dependency('qt6', modules: ['Core', 'Gui', 'Network'])),
  dependencies: dependency('qt6', modules: ['Core', 'Gui', 'Network']),
  cpp_args: ['-DQT_NO_CAST_FROM_ASCII'],
  install: false)
test('siteapps', siteapps_test)

# Links, notes and files to and from a phone: sealing, pairing, what's refused.
gna_test = executable('gna-test', 'tests/gna-test.cpp', 'src/gna.cpp', 'src/gnawire.cpp', 'src/networks.cpp', 'src/pictures.cpp', resources,
  qt6.compile_moc(headers: ['src/gna.h', 'src/gnawire.h', 'src/networks.h'], dependencies: dependency('qt6', modules: ['Core', 'Gui', 'Network', 'Sql', 'DBus'])),
  dependencies: [dependency('qt6', modules: ['Core', 'Gui', 'Network', 'Sql', 'DBus']), crypto_dep, qr_dep],
  cpp_args: ['-DQT_NO_CAST_FROM_ASCII'],
  install: false)
test('gna', gna_test)

# Picture-in-picture: what's asked of ValkyrieOS's window manager.
pip_test = executable('pip-test', 'tests/pip-test.cpp', 'src/pip.cpp',
  qt6.compile_moc(headers: 'src/pip.h', dependencies: dependency('qt6', modules: ['Core', 'Gui', 'Network'])),
  dependencies: dependency('qt6', modules: ['Core', 'Gui', 'Network']),
  cpp_args: ['-DQT_NO_CAST_FROM_ASCII'],
  install: false)
test('pip', pip_test)

# Offline translation: languages, the store's list, and checked downloads
# from a made-up store.
translate_test = executable('translate-test', 'tests/translate-test.cpp', 'src/translator.cpp', 'src/langguess.cpp', resources,
  qt6.compile_moc(headers: 'src/translator.h', dependencies: qt_dep),
  dependencies: [qt_dep, zstd_dep],
  cpp_args: ['-DQT_NO_CAST_FROM_ASCII'],
  install: false)
test('translate', translate_test)

# Reading aloud: cutting text, espeak-ng's answers, and checked downloads
# from a made-up store.
speech_test = executable('speech-test', 'tests/speech-test.cpp', 'src/speech.cpp', resources,
  qt6.compile_moc(headers: 'src/speech.h', dependencies: qt_dep),
  dependencies: [qt_dep, dependency('qt6', modules: ['Test'])],
  cpp_args: ['-DQT_NO_CAST_FROM_ASCII'],
  install: false)
test('speech', speech_test)

# The lists of scam and malware sites: which hosts they cover.
scamlist_test = executable('scamlist-test', 'tests/scamlist-test.cpp', 'src/scamlist.cpp', 'src/sitedata.cpp', resources,
  qt6.compile_moc(headers: 'src/sitedata.h', dependencies: qt_dep),
  dependencies: [qt_dep, psl_dep],
  cpp_args: ['-DQT_NO_CAST_FROM_ASCII'],
  install: false)
test('scamlist', scamlist_test)

# Encrypted DNS: the addresses, and what a server's answer comes to.
securedns_test = executable('securedns-test', 'tests/securedns-test.cpp', 'src/securedns.cpp',
  qt6.compile_moc(headers: 'src/securedns.h', dependencies: qt_dep),
  dependencies: [qt_dep],
  cpp_args: ['-DQT_NO_CAST_FROM_ASCII'],
  install: false)
test('securedns', securedns_test)

# Sync: several made-up computers, changes at the same time, the files, and
# a folder and a WebDAV server to keep them in.
sync_test = executable('sync-test', 'tests/sync-test.cpp', 'src/sync.cpp', 'src/syncdata.cpp', 'src/syncplace.cpp', 'src/gnawire.cpp',
  'src/synclogins.cpp', 'src/loginseal.cpp',
  qt6.compile_moc(headers: ['src/sync.h', 'src/gnawire.h'], dependencies: dependency('qt6', modules: ['Core', 'Network', 'Sql'])),
  dependencies: [dependency('qt6', modules: ['Core', 'Network', 'Sql', 'Test']), crypto_dep],
  cpp_args: ['-DQT_NO_CAST_FROM_ASCII'],
  install: false)
test('sync', sync_test, timeout: 90)

# Screen sharing: whose it is, when it ends, and ending it, with a stand-in for
# the desktop's portal on a bus of its own.
screenshare_test = executable('screenshare-test',
  'tests/screenshare-test.cpp', 'src/screenshare.cpp',
  qt6.compile_moc(headers: 'src/screenshare.h', dependencies: dependency('qt6', modules: ['Core', 'DBus'])),
  dependencies: [dependency('qt6', modules: ['Core', 'DBus']), gio_dep],
  cpp_args: '-DQT_NO_CAST_FROM_ASCII')
test('screenshare', screenshare_test)

# The desktop's file chooser (src/filechooser.cpp), with a stand-in for its
# portal on a bus of its own.
filechooser_test = executable('filechooser-test',
  'tests/filechooser-test.cpp', 'src/filechooser.cpp',
  qt6.compile_moc(headers: 'src/filechooser.h', sources: 'tests/filechooser-test.cpp',
                  dependencies: dependency('qt6', modules: ['Core', 'DBus', 'Gui'])),
  dependencies: [dependency('qt6', modules: ['Core', 'DBus', 'Gui']), gio_dep],
  cpp_args: '-DQT_NO_CAST_FROM_ASCII')
test('filechooser', filechooser_test)

# Keeping and continuing downloads (src/downloadfiles.cpp), from a little web
# server in the test.
downloadfiles_test = executable('downloadfiles-test',
  'tests/downloadfiles-test.cpp', 'src/downloadfiles.cpp',
  qt6.compile_moc(headers: 'src/downloadfiles.h', dependencies: dependency('qt6', modules: ['Core', 'Network'])),
  dependencies: dependency('qt6', modules: ['Core', 'Network']),
  cpp_args: '-DQT_NO_CAST_FROM_ASCII')
test('downloadfiles', downloadfiles_test)

# What Hermod's processes use (src/usage.cpp), from a made-up /proc.
usage_test = executable('usage-test',
  'tests/usage-test.cpp', 'src/usage.cpp',
  qt6.compile_moc(headers: 'src/usage.h', dependencies: dependency('qt6', modules: ['Core'])),
  dependencies: dependency('qt6', modules: ['Core']),
  cpp_args: '-DQT_NO_CAST_FROM_ASCII')
test('usage', usage_test)

# Swiping to go back and forward (src/swipe.cpp): made-up touchpad movements.
swipe_test = executable('swipe-test',
  'tests/swipe-test.cpp', 'src/swipe.cpp',
  qt6.compile_moc(headers: 'src/swipe.h', dependencies: dependency('qt6', modules: ['Core', 'Gui'])),
  dependencies: dependency('qt6', modules: ['Core', 'Gui']),
  cpp_args: '-DQT_NO_CAST_FROM_ASCII')
test('swipe', swipe_test)

# Leaving the window icon out on Odin, which cuts off programs that set one.
odinicon_test = executable('odinicon-test', 'tests/odinicon-test.cpp', 'src/odinicon.cpp',
  dependencies: dependency('qt6', modules: ['Core']),
  cpp_args: '-DQT_NO_CAST_FROM_ASCII')
test('odinicon', odinicon_test)

# Moving bookmarks and saving the session (qml/Store.qml), in a throwaway database.
store_test = executable('store-test', 'tests/store-test.cpp',
  dependencies: dependency('qt6', modules: ['Core', 'Gui', 'Qml']),
  cpp_args: ['-DQT_NO_CAST_FROM_ASCII'],
  install: false)
test('store', store_test, args: [meson.current_source_dir() / 'tests/store-test.qml', meson.current_source_dir() / 'qml/Store.qml'],
  env: ['QT_QPA_PLATFORM=offscreen'])
