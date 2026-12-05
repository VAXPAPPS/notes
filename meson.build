project('notes', ['cpp'],
  version: '0.1.0',
  meson_version: '>= 0.62.0',
  default_options: [
    'warning_level=2',
    'werror=false',
    'cpp_std=c++20',
  ],
)

cpp = meson.get_compiler('cpp')

enki_dep    = dependency('enki', required: true)
threads_dep = dependency('threads', required: true)
dbus_dep    = dependency('dbus-1', required: false)
m_dep       = cpp.find_library('m', required: false)

vnotes_deps = [
  enki_dep,
  threads_dep,
]
vnotes_args = ['-Wno-missing-field-initializers']

if dbus_dep.found()
  vnotes_deps += dbus_dep
  vnotes_args += ['-DVNOTES_HAS_DBUS=1']
endif

if m_dep.found()
  vnotes_deps += m_dep
endif

vnotes_src = files(
  'src/main.cpp',
  'src/core/notes_vault.cpp',
  'src/core/global_menu_exporter.cpp',
  'src/ui/notes_app.cpp',
)

vnotes_inc = [
  include_directories('src', 'src/core', 'src/ui'),
]

executable('notes',
  vnotes_src,
  include_directories: vnotes_inc,
  dependencies: vnotes_deps,
  cpp_args: vnotes_args,
  install: true,
)

install_data('notes.desktop',
  install_dir: get_option('datadir') / 'applications'
)

install_data('logo/vtaskmanager.svg',
  install_dir: get_option('datadir') / 'icons/hicolor/scalable/apps',
  rename: 'notes.svg',
)

install_data('logo/vtaskmanager.svg',
  install_dir: get_option('datadir') / 'icons/hicolor/scalable/apps',
  rename: 'org.vaxp.notes.svg',
)

install_data('logo/vtaskmanager.svg',
  install_dir: get_option('datadir') / 'pixmaps',
  rename: 'notes.svg',
)

