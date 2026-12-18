subdir('applications')
subdir('dconf')

# gdm.conf
configure_file(
  input: 'gdm.conf.in',
  output: '@BASENAME@',
  configuration: {
    'GDM_GROUPNAME': get_option('group'),
  },
  install_dir: dbus_sys_dir,
)
configure_file(
  input: 'gdm.conf-custom.in',
  output: gdm_custom_conf.split('/')[-1],
  copy: true,
  install_mode: 'rw-r--r--',
  install_dir: run_command(find_program('dirname'), gdm_custom_conf).stdout().strip(),
)

# GSettings schema
install_data('org.gnome.login-screen.gschema.xml',
  install_dir: get_option('datadir') / 'glib-2.0' / 'schemas',
)
compiled_gschema = gnome.compile_schemas()

install_data('gdm.schemas',
  install_dir: gdm_datadir,
)

install_data('locale.alias',
  install_dir: gdm_datadir,
)

install_data(
    'gnome-login.session',
    install_dir: get_option('datadir') / 'gnome-session' / 'sessions',
)

desktop_files = [
  'gnome-greeter.desktop.in',
  'gnome-initial-setup.desktop.in'
]

foreach desktop_file : desktop_files
  configure_file(
    input: desktop_file,
    output: '@BASENAME@',
    configuration: {
      'gdmdatadir': gdm_prefix / get_option('datadir') / 'gdm',
      'libexecdir': gdm_prefix / get_option('libexecdir'),
    },
    install_dir: get_option('datadir') / 'gdm' / 'greeter' / 'wayland-sessions',
  )
endforeach

# PAM
pam_data_files_map = {
  'redhat': [
    'gdm-autologin',
    'gdm-launch-environment',
    'gdm-fingerprint',
    'gdm-smartcard',
    'gdm-password',
    'gdm-switchable-auth',
  ],
  'openembedded': [
    'gdm-autologin',
    'gdm-launch-environment',
    'gdm-password',
  ],
  'exherbo': [
    'gdm-autologin',
    'gdm-launch-environment',
    'gdm-fingerprint',
    'gdm-smartcard',
    'gdm-password',
  ],
  'lfs': [
    'gdm-autologin',
    'gdm-launch-environment',
    'gdm-fingerprint',
    'gdm-smartcard',
    'gdm-password',
  ],
  'arch': [
    'gdm-autologin',
    'gdm-launch-environment',
    'gdm-fingerprint',
    'gdm-smartcard',
    'gdm-password',
  ],
}

pam_data_files = pam_data_files_map.get(default_pam_config, [])
foreach _pam_filename : pam_data_files
  install_data('pam-@0@/@1@.pam'.format(default_pam_config, _pam_filename),
    rename: _pam_filename,
    install_dir: pam_sys_services_dir,
  )
endforeach

if 'gdm-autologin' in pam_data_files
  install_data('pam-@0@/gdm-autologin.pam'.format(default_pam_config),
    rename: 'gdm-direct-login',
    install_dir: pam_sys_services_dir,
  )
endif

if default_pam_config == 'redhat'
  pam_substack_services = [
    'password-auth',
    'smartcard-auth',
    'fingerprint-auth',
    'switchable-auth',
  ]
  foreach service : pam_substack_services
    pam_conf = configuration_data()
    pam_conf.set('PAM_SERVICE', service)
    configure_file(
      input: 'pam-redhat/gdm-service-auth-substack.pam.in',
      output: 'gdm-@0@-substack'.format(service),
      configuration: pam_conf,
      install: true,
      install_dir: pam_sys_services_dir,
    )
  endforeach
endif

# DBus service files
configure_file(
  input: 'org.gnome.DisplayManager.LoginScreenSettings.service.in',
  output: '@BASENAME@',
  configuration: {
    'libexecdir': gdm_prefix / get_option('libexecdir'),
  },
  install_dir: get_option('datadir') / 'dbus-1' / 'system-services',
)
install_data(
  'org.gnome.DisplayManager.LoginScreenSettings.conf',
  install_dir: dbus_sys_dir,
)

service_config = configuration_data()
service_config.set('sbindir', gdm_prefix / get_option('sbindir'))
service_config.set('GDM_INITIAL_VT', get_option('initial-vt'))
service_config.set('LANG_CONFIG_FILE', lang_config_file)
if plymouth_dep.found()
  service_config.set('PLYMOUTH_QUIT_SERVICE', 'plymouth-quit.service')
else
  service_config.set('PLYMOUTH_QUIT_SERVICE', '')
endif

systemdsystemunitdir = get_option('systemdsystemunitdir')
if systemdsystemunitdir != 'no'
  if get_option('systemdsystemunitdir') != ''
    systemd_systemunitdir = get_option('systemdsystemunitdir')
  else
    assert(systemd_dep.found(), 'systemd required but not found, please provide a valid systemd system unit dir or disable it')
    systemd_systemunitdir = systemd_dep.get_variable(pkgconfig: 'systemdsystemunitdir')
  endif
endif

systemduserunitdir = get_option('systemduserunitdir')
if systemduserunitdir != 'no'
  if get_option('systemduserunitdir') != ''
    systemd_userunitdir = get_option('systemduserunitdir')
  else
    assert(systemd_dep.found(), 'systemd required but not found, please provide a valid systemd user unit dir or disable it')
    systemd_userunitdir = systemd_dep.get_variable(pkgconfig: 'systemduserunitdir',
                                                   pkgconfig_define: ['prefix', get_option('prefix')])
  endif
endif

if systemdsystemunitdir != 'no'
  configure_file(
    input: 'gdm-login-screen-settings.service.in',
    output: '@BASENAME@',
    configuration: {
      'libexecdir': gdm_prefix / get_option('libexecdir'),
      'gdmconfdir': gdmconfdir,
      'dconf_db_dir': dconf_sysconfig / 'dconf' / 'db',
      'sysconfdir': gdm_prefix / get_option('sysconfdir'),
    },
    install_dir: systemd_systemunitdir,
  )

  configure_file(
    input: 'gdm.service.in',
    output: '@BASENAME@',
    configuration: service_config,
    install_dir: systemd_systemunitdir,
    format: 'cmake'
  )

  configure_file(
    input: 'gnome-headless-session@.service.in',
    output: '@BASENAME@',
    configuration: {
      'GDM_GROUPNAME': get_option('group'),
      'libexecdir': gdm_prefix / get_option('libexecdir'),
    },
    install_dir: systemd_systemunitdir,
  )
endif

if systemduserunitdir != 'no'
  install_data(
    'gnome-login.session.conf',
    install_dir: systemd_userunitdir / 'gnome-session@gnome-login.target.d',
  )
endif

# XSession
if get_option('gdm-xsession') and have_x11_support
  configure_file(
    input: 'Xsession.in',
    output: '@BASENAME@',
    configuration: {
      'libexecdir': gdm_prefix / get_option('libexecdir'),
      'XSESSION_SHELL': get_option('solaris')? '/bin/ksh' : '/bin/sh',
    },
    install_dir: gdmconfdir,
  )
endif

# Polkit
configure_file(
  input: 'polkit-gdm.rules.in',
  output: '20-gdm.rules',
  configuration: {
    'GDM_GROUPNAME': get_option('group'),
  },
  install_dir: get_option('datadir') / 'polkit-1' / 'rules.d',
)
install_data(
  'org.gnome.displaymanager.policy',
  install_dir: get_option('datadir') / 'polkit-1' / 'actions',
)
