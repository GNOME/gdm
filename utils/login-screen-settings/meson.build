gdm_lss_dbus_gen = gnome.gdbus_codegen('gdm-lss-dbus',
  sources: 'org.gnome.DisplayManager.LoginScreenSettings.xml',
  namespace: 'GdmLssDBus',
  interface_prefix: 'org.gnome.DisplayManager.',
  autocleanup: 'all',
)

gdm_lss_sources = files(
  'gdm-lss-backend.c',
  'gdm-lss-backend-accounts-service.c',
  'gdm-lss-merge.c',
  'gdm-lss-parser.c',
  'gdm-lss-service.c',
  'gdm-lss-sink.c',
  'gdm-lss-sink-dconf.c',
  'gdm-lss-sink-file.c',
  'gdm-lss-source.c',
  'gdm-lss-source-file.c',
  'gdm-lss-source-gsettings.c',
  'gdm-lss-source-merge.c',
  'gdm-lss-source-user.c',
  'gdm-lss-synchronizer.c',
)

gdm_lss_deps = [
  gio_dep,
  polkit_dep,
]

if have_homed
  gdm_lss_sources += files('gdm-lss-backend-homed.c')
  gdm_lss_deps += [gio_unix_dep, json_glib, libsystemd_dep]
endif

executable('gdm-login-screen-settings',
  'main.c',
  gdm_lss_sources,
  gdm_lss_dbus_gen,
  dependencies: gdm_lss_deps,
  include_directories: config_h_dir,
  install: true,
  install_dir: get_option('libexecdir'),
)

subdir('tests')
