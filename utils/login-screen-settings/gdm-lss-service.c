/* -*- Mode: C; tab-width: 4; indent-tabs-mode: nil; c-basic-offset: 4 -*-
 *
 * SPDX-FileCopyrightText: 2026 Red Hat, Inc.
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "config.h"

#include <inttypes.h>
#include <pwd.h>
#include <stdint.h>
#include <string.h>
#include <polkit/polkit.h>

#include "gdm-lss-service.h"

#include "gdm-lss-backend.h"
#include "gdm-lss-dbus.h"

#define USER_FILE_PATH GDMCONFDIR "/login-screen-settings-user"
#define OBJECT_PATH "/org/gnome/DisplayManager/LoginScreenSettings"
#define POLKIT_ACTION_ID "org.gnome.displaymanager.loginscreensettings.configure"

/**
 * GdmLssService:
 *
 * Exposes the selected user and requests synchronization without knowing how
 * settings are retrieved or applied. Selects an initial user at startup when
 * no valid selection is saved. Explicit changes require authorization.
 */
struct _GdmLssService {
    GObject parent_instance;

    GdmLssDBusLoginScreenSettings *skeleton;
    GCancellable *cancellable;
    uint32_t pending_set_user_calls;
};

typedef struct {
    GdmLssService *service;
    GDBusMethodInvocation *invocation;
    uint32_t uid;
} SetUserData;

enum {
    PROP_0,
    PROP_BUSY,
    N_PROPS
};

enum {
    SYNC_REQUESTED,
    N_SIGNALS
};

static GParamSpec *props[N_PROPS];
static guint signals[N_SIGNALS];

G_DEFINE_TYPE (GdmLssService, gdm_lss_service, G_TYPE_OBJECT)

static gboolean
save_uid (uid_t    uid,
          GError **error)
{
    g_autofree char *contents = NULL;

    contents = g_strdup_printf ("%" G_GUINT32_FORMAT "\n", (uint32_t) uid);

    return g_file_set_contents_full (USER_FILE_PATH, contents, -1,
                                     G_FILE_SET_CONTENTS_CONSISTENT, 0644, error);
}

static gboolean
resolve_uid (uid_t   *uid,
             GError **error)
{
    g_autoptr (GArray) uids = NULL;

    uids = gdm_lss_backend_list_all_uids (NULL, error);
    if (uids == NULL) {
        return FALSE;
    }

    if (uids->len == 0) {
        /* Leave the selection unsaved so the next activation tries again. */
        *uid = GDM_LSS_UID_NOBODY;
        return TRUE;
    }

    if (uids->len == 1) {
        *uid = g_array_index (uids, uid_t, 0);
    } else {
        *uid = GDM_LSS_UID_NOBODY;
    }

    return save_uid (*uid, error);
}

static gboolean
uid_is_valid (uid_t uid)
{
    return uid == GDM_LSS_UID_NOBODY || getpwuid (uid) != NULL;
}

static gboolean
load_uid (uid_t   *uid,
          GError **error)
{
    g_autofree char *contents = NULL;
    g_autoptr (GError) local_error = NULL;
    size_t length;
    uint64_t parsed_uid;

    if (!g_file_get_contents (USER_FILE_PATH, &contents, &length, &local_error)) {
        if (g_error_matches (local_error, G_FILE_ERROR, G_FILE_ERROR_NOENT)) {
            return resolve_uid (uid, error);
        }

        g_propagate_error (error, g_steal_pointer (&local_error));
        return FALSE;
    }

    if (strlen (contents) != length) {
        g_warning ("Invalid login screen settings user in %s", USER_FILE_PATH);
        return resolve_uid (uid, error);
    }

    g_strstrip (contents);
    if (!g_ascii_string_to_unsigned (contents, 10, 0, UINT32_MAX, &parsed_uid, NULL)) {
        g_warning ("Invalid login screen settings user in %s", USER_FILE_PATH);
        return resolve_uid (uid, error);
    }

    if (parsed_uid == GDM_LSS_UID_NOBODY || getpwuid (parsed_uid) != NULL) {
        *uid = (uid_t) parsed_uid;
        return TRUE;
    }

    g_warning ("Cannot look up login screen settings user %" G_GUINT64_FORMAT,
               parsed_uid);
    return resolve_uid (uid, error);
}

static void
set_user_data_free (SetUserData *data)
{
    GdmLssService *self = data->service;

    self->pending_set_user_calls--;
    if (self->pending_set_user_calls == 0) {
        g_object_notify_by_pspec (G_OBJECT (self), props[PROP_BUSY]);
    }

    g_clear_object (&data->invocation);
    g_clear_object (&data->service);
    g_free (data);
}

G_DEFINE_AUTOPTR_CLEANUP_FUNC (SetUserData, set_user_data_free)

static void
on_authorization_finished (GObject      *source_object,
                           GAsyncResult *result,
                           gpointer      user_data)
{
    g_autoptr (SetUserData) data = user_data;
    g_autoptr (PolkitAuthorizationResult) authorization = NULL;
    g_autoptr (GError) error = NULL;
    GdmLssService *self = data->service;

    authorization = polkit_authority_check_authorization_finish (POLKIT_AUTHORITY (source_object),
                                                                 result, &error);
    if (authorization == NULL) {
        g_dbus_method_invocation_return_gerror (data->invocation, error);
        return;
    }

    if (!polkit_authorization_result_get_is_authorized (authorization)) {
        g_dbus_method_invocation_return_error (data->invocation,
                                               G_DBUS_ERROR, G_DBUS_ERROR_ACCESS_DENIED,
                                               "Not authorized to configure login screen settings");
        return;
    }

    if (!save_uid (data->uid, &error)) {
        g_dbus_method_invocation_return_gerror (data->invocation, error);
        return;
    }

    gdm_lss_dbus_login_screen_settings_set_user (self->skeleton, data->uid);
    gdm_lss_dbus_login_screen_settings_complete_set_user (self->skeleton, data->invocation);
    g_signal_emit (self, signals[SYNC_REQUESTED], 0, data->uid);
}

static void
on_authority_ready (GObject      *source_object,
                    GAsyncResult *result,
                    gpointer      user_data)
{
    g_autoptr (SetUserData) data = user_data;
    g_autoptr (PolkitAuthority) authority = NULL;
    g_autoptr (PolkitSubject) subject = NULL;
    g_autoptr (GError) error = NULL;
    GDBusMethodInvocation *invocation = data->invocation;
    GdmLssService *self = data->service;
    GDBusMessage *message;
    PolkitCheckAuthorizationFlags flags;

    authority = polkit_authority_get_finish (result, &error);
    if (authority == NULL) {
        g_dbus_method_invocation_return_gerror (invocation, error);
        return;
    }

    subject = polkit_system_bus_name_new (g_dbus_method_invocation_get_sender (invocation));
    message = g_dbus_method_invocation_get_message (invocation);
    flags = POLKIT_CHECK_AUTHORIZATION_FLAGS_NONE;
    if (g_dbus_message_get_flags (message) & G_DBUS_MESSAGE_FLAGS_ALLOW_INTERACTIVE_AUTHORIZATION) {
        flags |= POLKIT_CHECK_AUTHORIZATION_FLAGS_ALLOW_USER_INTERACTION;
    }

    polkit_authority_check_authorization (authority, subject, POLKIT_ACTION_ID,
                                          NULL, flags, self->cancellable,
                                          on_authorization_finished,
                                          g_steal_pointer (&data));
}

static gboolean
handle_set_user (GdmLssDBusLoginScreenSettings *skeleton,
                 GDBusMethodInvocation         *invocation,
                 uint32_t                       uid,
                 GdmLssService                 *self)
{
    SetUserData *data;

    if (!uid_is_valid (uid)) {
        g_dbus_method_invocation_return_error (invocation,
                                               G_DBUS_ERROR, G_DBUS_ERROR_INVALID_ARGS,
                                               "UID %" G_GUINT32_FORMAT " does not "
                                               "identify an existing user", uid);
        return TRUE;
    }

    data = g_new0 (SetUserData, 1);
    data->service = g_object_ref (self);
    data->invocation = g_object_ref (invocation);
    data->uid = uid;

    self->pending_set_user_calls++;
    if (self->pending_set_user_calls == 1) {
        g_object_notify_by_pspec (G_OBJECT (self), props[PROP_BUSY]);
    }

    polkit_authority_get_async (self->cancellable, on_authority_ready, data);

    return TRUE;
}

static gboolean
handle_sync (GdmLssDBusLoginScreenSettings *skeleton,
             GDBusMethodInvocation         *invocation,
             GdmLssService                 *self)
{
    uint32_t uid;

    uid = gdm_lss_dbus_login_screen_settings_get_user (skeleton);
    gdm_lss_dbus_login_screen_settings_complete_sync (skeleton, invocation);
    g_signal_emit (self, signals[SYNC_REQUESTED], 0, uid);

    return TRUE;
}

static void
gdm_lss_service_get_property (GObject    *object,
                              guint       prop_id,
                              GValue     *value,
                              GParamSpec *pspec)
{
    GdmLssService *self = GDM_LSS_SERVICE (object);

    switch (prop_id) {
    case PROP_BUSY:
        g_value_set_boolean (value, self->pending_set_user_calls > 0);
        break;
    default:
        G_OBJECT_WARN_INVALID_PROPERTY_ID (object, prop_id, pspec);
        break;
    }
}

static void
gdm_lss_service_dispose (GObject *object)
{
    GdmLssService *self = GDM_LSS_SERVICE (object);

    gdm_lss_service_stop (self);

    g_clear_object (&self->skeleton);
    g_clear_object (&self->cancellable);

    G_OBJECT_CLASS (gdm_lss_service_parent_class)->dispose (object);
}

static void
gdm_lss_service_class_init (GdmLssServiceClass *klass)
{
    GObjectClass *object_class = G_OBJECT_CLASS (klass);

    object_class->get_property = gdm_lss_service_get_property;
    object_class->dispose = gdm_lss_service_dispose;

    props[PROP_BUSY] = g_param_spec_boolean ("busy", NULL, NULL, FALSE,
                                             G_PARAM_READABLE | G_PARAM_STATIC_STRINGS);
    g_object_class_install_properties (object_class, N_PROPS, props);

    signals[SYNC_REQUESTED] = g_signal_new ("sync-requested",
                                            G_TYPE_FROM_CLASS (klass),
                                            G_SIGNAL_RUN_LAST,
                                            0, NULL, NULL, NULL,
                                            G_TYPE_NONE, 1, G_TYPE_UINT);
}

static void
gdm_lss_service_init (GdmLssService *self)
{
}

/**
 * gdm_lss_service_new:
 *
 * Creates the D-Bus front end. Call gdm_lss_service_start() to serve requests.
 *
 * Returns: (transfer full): the service
 */
GdmLssService *
gdm_lss_service_new (void)
{
    return g_object_new (GDM_TYPE_LSS_SERVICE, NULL);
}

/**
 * gdm_lss_service_start:
 * @self: the service
 * @connection: the system bus connection
 * @error: return location for a #GError, or %NULL
 *
 * Loads the persisted user selection, resolving and saving an initial choice
 * if none is valid, and exports the interface at its well-known object path.
 * With no users listed, uses nobody without saving a selection.
 * The caller owns the bus name and must call
 * gdm_lss_service_stop() when it stops serving requests.
 *
 * Each instance can be started once. If starting fails, it can be retried.
 *
 * Returns: %TRUE on success, %FALSE on error
 */
gboolean
gdm_lss_service_start (GdmLssService    *self,
                       GDBusConnection  *connection,
                       GError          **error)
{
    uid_t uid = GDM_LSS_UID_NOBODY;

    g_return_val_if_fail (GDM_IS_LSS_SERVICE (self), FALSE);
    g_return_val_if_fail (G_IS_DBUS_CONNECTION (connection), FALSE);
    g_return_val_if_fail (error == NULL || *error == NULL, FALSE);
    g_return_val_if_fail (self->skeleton == NULL, FALSE);

    if (!load_uid (&uid, error)) {
        return FALSE;
    }

    self->cancellable = g_cancellable_new ();
    self->skeleton = gdm_lss_dbus_login_screen_settings_skeleton_new ();
    gdm_lss_dbus_login_screen_settings_set_user (self->skeleton, uid);

    g_signal_connect (self->skeleton, "handle-set-user",
                      G_CALLBACK (handle_set_user), self);
    g_signal_connect (self->skeleton, "handle-sync",
                      G_CALLBACK (handle_sync), self);

    if (!g_dbus_interface_skeleton_export (G_DBUS_INTERFACE_SKELETON (self->skeleton),
                                           connection, OBJECT_PATH, error)) {
        g_clear_object (&self->skeleton);
        g_clear_object (&self->cancellable);
        return FALSE;
    }

    return TRUE;
}

/**
 * gdm_lss_service_stop:
 * @self: the service
 *
 * Stops accepting requests and cancels pending authorization checks.
 * Each pending call keeps the service alive until its callback returns.
 * Calling this more than once, or before starting, is harmless.
 */
void
gdm_lss_service_stop (GdmLssService *self)
{
    g_return_if_fail (GDM_IS_LSS_SERVICE (self));

    if (self->cancellable != NULL) {
        g_cancellable_cancel (self->cancellable);
    }
    if (self->skeleton != NULL &&
        g_dbus_interface_skeleton_get_connection (G_DBUS_INTERFACE_SKELETON (self->skeleton)) != NULL) {
        g_dbus_interface_skeleton_unexport (G_DBUS_INTERFACE_SKELETON (self->skeleton));
    }
}
