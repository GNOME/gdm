test_schemas = custom_target('gdm-lss-test-schemas',
  input: 'glib-2.0/schemas/org.gnome.gdm.lss.test.gschema.xml',
  output: 'gschemas.compiled',
  build_by_default: true,
  command: [
    find_program('glib-compile-schemas'),
    '--strict', '--targetdir', '@OUTDIR@',
    meson.current_source_dir() / 'glib-2.0/schemas',
  ],
)

lss_test = executable('gdm-lss-test-settings',
  'test-settings.c',
  gdm_lss_sources,
  gdm_lss_dbus_gen,
  dependencies: gdm_lss_deps,
  include_directories: [config_h_dir, include_directories('..')],
)

test('lss-settings', lss_test,
  env: [
    'GSETTINGS_SCHEMA_DIR=' + meson.current_build_dir(),
    'XDG_DATA_DIRS=' + meson.current_source_dir(),
    'GSETTINGS_BACKEND=memory',
    'GIO_USE_VFS=local',
  ],
  depends: test_schemas,
  suite: 'login-screen-settings',
)
