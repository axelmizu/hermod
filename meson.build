project('hermod', 'cpp',
  version: '0.1.1',
  meson_version: '>= 1.0',
  default_options: ['cpp_std=c++17', 'buildtype=release', 'warning_level=2'])

qt6 = import('qt6')
qt_dep = dependency('qt6', modules: ['Core', 'Gui', 'Network', 'Qml', 'Quick',
                                     'WebEngineCore', 'WebEngineQuick'])
psl_dep = dependency('libpsl')

app_id = 'org.valkyrieos.Browser'

moc = qt6.compile_moc(headers: ['src/backend.h', 'src/adblock.h'], dependencies: qt_dep)
resources = qt6.compile_resources(sources: 'hermod.qrc')

executable('valkyrie-browser',
  'src/main.cpp', 'src/backend.cpp', 'src/adblock.cpp', 'src/wallpaper.cpp', moc, resources,
  dependencies: [qt_dep, psl_dep],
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
