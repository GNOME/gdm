/* -*- Mode: C; tab-width: 4; indent-tabs-mode: nil; c-basic-offset: 4 -*-
 *
 * SPDX-FileCopyrightText: 2026 Red Hat, Inc.
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "config.h"

#include "gdm-lss-backend-accounts-service.h"

#include "gdm-lss-source-user.h"

#define ACCOUNTS_BUS_NAME "org.freedesktop.Accounts"
#define ACCOUNTS_MANAGER_PATH "/org/freedesktop/Accounts"
#define ACCOUNTS_MANAGER_IFACE "org.freedesktop.Accounts"
#define DBUS_PROPERTIES_IFACE "org.freedesktop.DBus.Properties"
#define LOGIN_SCREEN_SETTINGS_IFACE "org.gnome.SettingsDaemon.LoginScreenSettings"

struct _GdmLssBackendAccountsService {
    GdmLssBackend parent_instance;

    GDBusConnection *connection;
    char *path;
};

G_DEFINE_TYPE (GdmLssBackendAccountsService, gdm_lss_backend_accounts_service, GDM_TYPE_LSS_BACKEND)

static const struct {
    GType (*type) (void);
    const char *property;
} names[] = {
    { gdm_lss_source_user_get_type, "UserSettings" },
    { NULL, NULL },
};

static GVariant *
gdm_lss_backend_accounts_service_fetch (GdmLssBackend  *backend,
                                        GdmLssSource   *source,
                                        GCancellable   *cancellable,
                                        GError        **error)
{
    GdmLssBackendAccountsService *self = GDM_LSS_BACKEND_ACCOUNTS_SERVICE (backend);
    g_autoptr (GError) local_error = NULL;
    g_autoptr (GVariant) reply = NULL;
    const char *property = NULL;
    GVariant *payload;
    guint i;

    for (i = 0; names[i].type != NULL; i++) {
        if (g_type_is_a (G_OBJECT_TYPE (source), names[i].type ())) {
            property = names[i].property;
            break;
        }
    }

    if (property == NULL) {
        g_set_error (error, G_IO_ERROR, G_IO_ERROR_NOT_SUPPORTED,
                     "Unsupported login screen settings source: %s",
                     G_OBJECT_TYPE_NAME (source));
        return NULL;
    }

    reply = g_dbus_connection_call_sync (self->connection,
                                         ACCOUNTS_BUS_NAME,
                                         self->path,
                                         DBUS_PROPERTIES_IFACE,
                                         "Get",
                                         g_variant_new ("(ss)",
                                                        LOGIN_SCREEN_SETTINGS_IFACE,
                                                        property),
                                         G_VARIANT_TYPE ("(v)"),
                                         G_DBUS_CALL_FLAGS_NONE,
                                         -1,
                                         cancellable,
                                         &local_error);
    if (reply == NULL) {
        if (g_error_matches (local_error, G_DBUS_ERROR, G_DBUS_ERROR_INVALID_ARGS)) {
            g_set_error (error, G_IO_ERROR, G_IO_ERROR_NOT_FOUND,
                         "No stored login screen settings for property %s: %s",
                         property, local_error->message);
        } else {
            g_propagate_error (error, g_steal_pointer (&local_error));
        }
        return NULL;
    }

    g_variant_get (reply, "(v)", &payload);

    return payload;
}

static void
gdm_lss_backend_accounts_service_dispose (GObject *object)
{
    GdmLssBackendAccountsService *self;

    self = GDM_LSS_BACKEND_ACCOUNTS_SERVICE (object);
    g_clear_object (&self->connection);
    g_clear_pointer (&self->path, g_free);

    G_OBJECT_CLASS (gdm_lss_backend_accounts_service_parent_class)->dispose (object);
}

static void
gdm_lss_backend_accounts_service_class_init (GdmLssBackendAccountsServiceClass *klass)
{
    GObjectClass *object_class;
    GdmLssBackendClass *backend_class;

    object_class = G_OBJECT_CLASS (klass);
    backend_class = GDM_LSS_BACKEND_CLASS (klass);

    object_class->dispose = gdm_lss_backend_accounts_service_dispose;
    backend_class->fetch = gdm_lss_backend_accounts_service_fetch;
}

static void
gdm_lss_backend_accounts_service_init (GdmLssBackendAccountsService *self)
{
}

/**
 * gdm_lss_backend_accounts_service_new_for_uid:
 * @uid: user whose published login screen settings are to be fetched
 * @cancellable: (nullable): a #GCancellable, or %NULL
 * @error: return location for a #GError, or %NULL
 *
 * Creates a backend using the user's AccountsService object on the system bus.
 * FindUserById loads the user even if AccountsService has not cached them yet.
 *
 * Returns: (transfer full) (nullable): the backend, or %NULL on error
 */
GdmLssBackendAccountsService *
gdm_lss_backend_accounts_service_new_for_uid (uid_t          uid,
                                              GCancellable  *cancellable,
                                              GError       **error)
{
    g_autoptr (GdmLssBackendAccountsService) self = NULL;
    g_autoptr (GDBusConnection) connection = NULL;
    g_autoptr (GVariant) reply = NULL;

    g_return_val_if_fail (cancellable == NULL || G_IS_CANCELLABLE (cancellable), NULL);
    g_return_val_if_fail (error == NULL || *error == NULL, NULL);

    if (g_cancellable_set_error_if_cancelled (cancellable, error)) {
        return NULL;
    }

    connection = g_bus_get_sync (G_BUS_TYPE_SYSTEM, cancellable, error);
    if (connection == NULL) {
        return NULL;
    }

    reply = g_dbus_connection_call_sync (connection,
                                         ACCOUNTS_BUS_NAME,
                                         ACCOUNTS_MANAGER_PATH,
                                         ACCOUNTS_MANAGER_IFACE,
                                         "FindUserById",
                                         g_variant_new ("(x)", (int64_t) uid),
                                         G_VARIANT_TYPE ("(o)"),
                                         G_DBUS_CALL_FLAGS_NONE,
                                         -1,
                                         cancellable,
                                         error);
    if (reply == NULL) {
        return NULL;
    }

    self = g_object_new (GDM_TYPE_LSS_BACKEND_ACCOUNTS_SERVICE,
                         "uid", (uint32_t) uid,
                         NULL);
    self->connection = g_steal_pointer (&connection);
    g_variant_get (reply, "(o)", &self->path);

    return g_steal_pointer (&self);
}
