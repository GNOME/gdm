/* -*- Mode: C; tab-width: 4; indent-tabs-mode: nil; c-basic-offset: 4 -*-
 *
 * SPDX-FileCopyrightText: 2026 Red Hat, Inc.
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "config.h"

#include "gdm-lss-backend.h"

#include "gdm-lss-backend-accounts-service.h"
#ifdef HAVE_HOMED
#include "gdm-lss-backend-homed.h"
#endif

typedef struct {
    uid_t uid;
} GdmLssBackendPrivate;

enum {
    PROP_0,
    PROP_UID,
    N_PROPS
};

static GParamSpec *props[N_PROPS];

/**
 * GdmLssBackend:
 *
 * Abstract access to one user's published login screen settings. Subclasses
 * retrieve and decode stored payloads; sources validate their content.
 */
G_DEFINE_ABSTRACT_TYPE_WITH_PRIVATE (GdmLssBackend, gdm_lss_backend, G_TYPE_OBJECT)

static void
gdm_lss_backend_get_property (GObject    *object,
                              guint       prop_id,
                              GValue     *value,
                              GParamSpec *pspec)
{
    GdmLssBackendPrivate *priv = gdm_lss_backend_get_instance_private (GDM_LSS_BACKEND (object));

    switch (prop_id) {
    case PROP_UID:
        g_value_set_uint (value, priv->uid);
        break;
    default:
        G_OBJECT_WARN_INVALID_PROPERTY_ID (object, prop_id, pspec);
        break;
    }
}

static void
gdm_lss_backend_set_property (GObject      *object,
                              guint         prop_id,
                              const GValue *value,
                              GParamSpec   *pspec)
{
    GdmLssBackendPrivate *priv = gdm_lss_backend_get_instance_private (GDM_LSS_BACKEND (object));

    switch (prop_id) {
    case PROP_UID:
        priv->uid = g_value_get_uint (value);
        break;
    default:
        G_OBJECT_WARN_INVALID_PROPERTY_ID (object, prop_id, pspec);
        break;
    }
}

static void
gdm_lss_backend_class_init (GdmLssBackendClass *klass)
{
    GObjectClass *object_class = G_OBJECT_CLASS (klass);

    object_class->get_property = gdm_lss_backend_get_property;
    object_class->set_property = gdm_lss_backend_set_property;

    props[PROP_UID] = g_param_spec_uint ("uid",
                                         NULL, NULL,
                                         0, G_MAXUINT32, GDM_LSS_UID_NOBODY,
                                         G_PARAM_READWRITE | G_PARAM_CONSTRUCT_ONLY | G_PARAM_STATIC_STRINGS);

    g_object_class_install_properties (object_class, N_PROPS, props);
}

static void
gdm_lss_backend_init (GdmLssBackend *self)
{
}

/**
 * gdm_lss_backend_get_uid:
 * @self: the backend
 *
 * Returns: the UID of the user whose settings this backend accesses
 */
uid_t
gdm_lss_backend_get_uid (GdmLssBackend *self)
{
    GdmLssBackendPrivate *priv;

    g_return_val_if_fail (GDM_IS_LSS_BACKEND (self), (uid_t) -1);

    priv = gdm_lss_backend_get_instance_private (self);

    return priv->uid;
}

/**
 * gdm_lss_backend_fetch:
 * @self: the backend
 * @source: the source identifying the stored payload
 * @cancellable: (nullable): a #GCancellable, or %NULL
 * @error: return location for a #GError, or %NULL
 *
 * Fetches a stored payload synchronously, rejecting serialized payloads larger
 * than 1 MiB. Content validation is left to @source.
 *
 * Subclasses must implement fetch(), honour cancellation and return an owned
 * reference on success. On failure, they return %NULL and
 * set @error. When nothing is stored, they use %G_IO_ERROR_NOT_FOUND so sources
 * can handle missing data as an empty contribution.
 *
 * Returns: (transfer full) (nullable): the payload, or %NULL on error
 */
GVariant *
gdm_lss_backend_fetch (GdmLssBackend  *self,
                       GdmLssSource   *source,
                       GCancellable   *cancellable,
                       GError        **error)
{
    GdmLssBackendClass *klass;
    g_autoptr (GVariant) payload = NULL;

    g_return_val_if_fail (GDM_IS_LSS_BACKEND (self), NULL);
    g_return_val_if_fail (GDM_IS_LSS_SOURCE (source), NULL);
    g_return_val_if_fail (cancellable == NULL || G_IS_CANCELLABLE (cancellable), NULL);
    g_return_val_if_fail (error == NULL || *error == NULL, NULL);

    klass = GDM_LSS_BACKEND_GET_CLASS (self);
    g_return_val_if_fail (klass->fetch != NULL, NULL);

    if (g_cancellable_set_error_if_cancelled (cancellable, error)) {
        return NULL;
    }

    payload = klass->fetch (self, source, cancellable, error);
    if (payload == NULL) {
        return NULL;
    }

    if (g_variant_get_size (payload) > GDM_LSS_BACKEND_MAX_PAYLOAD_SIZE) {
        g_set_error_literal (error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
                             "Stored login screen settings payload exceeds 1 MiB");
        return NULL;
    }

    return g_steal_pointer (&payload);
}

/**
 * gdm_lss_backend_new_for_uid:
 * @uid: user whose published login screen settings are to be fetched
 * @cancellable: (nullable): a #GCancellable, or %NULL
 * @error: return location for a #GError, or %NULL
 *
 * Resolves the backend for @uid synchronously. When homed support is built in,
 * tries homed first and falls back to AccountsService only on
 * org.freedesktop.home1.NoSuchHome or
 * org.freedesktop.DBus.Error.ServiceUnknown. All other errors propagate.
 * Without homed support, uses AccountsService directly.
 *
 * Returns: (transfer full) (nullable): the backend, or %NULL on error
 */
GdmLssBackend *
gdm_lss_backend_new_for_uid (uid_t          uid,
                             GCancellable  *cancellable,
                             GError       **error)
{
#ifdef HAVE_HOMED
    g_autoptr (GError) local_error = NULL;
    g_autofree char *remote_error = NULL;
    GdmLssBackendHomed *backend;
#endif

    g_return_val_if_fail (cancellable == NULL || G_IS_CANCELLABLE (cancellable), NULL);
    g_return_val_if_fail (error == NULL || *error == NULL, NULL);

#ifdef HAVE_HOMED
    backend = gdm_lss_backend_homed_new_for_uid (uid, cancellable, &local_error);
    if (backend != NULL) {
        return GDM_LSS_BACKEND (backend);
    }

    remote_error = g_dbus_error_get_remote_error (local_error);
    if (!g_error_matches (local_error, G_DBUS_ERROR, G_DBUS_ERROR_SERVICE_UNKNOWN) &&
        g_strcmp0 (remote_error, "org.freedesktop.home1.NoSuchHome") != 0) {
        g_propagate_error (error, g_steal_pointer (&local_error));
        return NULL;
    }
#endif

    return GDM_LSS_BACKEND (gdm_lss_backend_accounts_service_new_for_uid (uid,
                                                                          cancellable,
                                                                          error));
}

static int
compare_uids (gconstpointer a,
              gconstpointer b)
{
    uid_t uid_a;
    uid_t uid_b;

    uid_a = *(const uid_t *) a;
    uid_b = *(const uid_t *) b;

    return (uid_a > uid_b) - (uid_a < uid_b);
}

static void
sort_and_deduplicate_uids (GArray *uids)
{
    uint32_t n_uids;

    g_array_sort (uids, compare_uids);
    n_uids = 0;
    for (size_t i = 0; i < uids->len; i++) {
        uid_t uid;

        uid = g_array_index (uids, uid_t, i);
        if (n_uids == 0 || uid != g_array_index (uids, uid_t, n_uids - 1)) {
            g_array_index (uids, uid_t, n_uids++) = uid;
        }
    }
    g_array_set_size (uids, n_uids);
}

/**
 * gdm_lss_backend_list_all_uids:
 * @cancellable: (nullable): a #GCancellable, or %NULL
 * @error: return location for a #GError, or %NULL
 *
 * Collects the union of available AccountsService and homed UIDs, sorted and
 * de-duplicated, without resolving their backends. Fails only if no user list
 * could be obtained, or the operation is cancelled.
 *
 * Returns: (transfer full) (element-type uid_t) (nullable): the UIDs,
 *   possibly empty, or %NULL on error
 */
GArray *
gdm_lss_backend_list_all_uids (GCancellable  *cancellable,
                               GError       **error)
{
    g_autoptr (GArray) accounts_uids = NULL;
    g_autoptr (GArray) homed_uids = NULL;
    g_autoptr (GArray) uids = NULL;
    g_autoptr (GError) accounts_error = NULL;
#ifdef HAVE_HOMED
    g_autoptr (GError) homed_error = NULL;
#endif

    g_return_val_if_fail (cancellable == NULL || G_IS_CANCELLABLE (cancellable), NULL);
    g_return_val_if_fail (error == NULL || *error == NULL, NULL);

    accounts_uids = gdm_lss_backend_accounts_service_list_uids (cancellable, &accounts_error);
    if (g_error_matches (accounts_error, G_IO_ERROR, G_IO_ERROR_CANCELLED)) {
        g_propagate_error (error, g_steal_pointer (&accounts_error));
        return NULL;
    }

#ifdef HAVE_HOMED
    homed_uids = gdm_lss_backend_homed_list_uids (cancellable, &homed_error);
    if (g_error_matches (homed_error, G_IO_ERROR, G_IO_ERROR_CANCELLED)) {
        g_propagate_error (error, g_steal_pointer (&homed_error));
        return NULL;
    }
#endif

    if (accounts_uids == NULL && homed_uids == NULL) {
        g_propagate_prefixed_error (error, g_steal_pointer (&accounts_error),
                                    "Cannot enumerate users: ");
        return NULL;
    }

    uids = g_array_new (FALSE, FALSE, sizeof (uid_t));
    if (accounts_uids != NULL) {
        g_array_append_vals (uids, accounts_uids->data, accounts_uids->len);
    } else {
        g_warning ("Cannot enumerate AccountsService users: %s", accounts_error->message);
    }

#ifdef HAVE_HOMED
    if (homed_uids != NULL) {
        g_array_append_vals (uids, homed_uids->data, homed_uids->len);
        /* ServiceUnknown means homed is absent at runtime, not a bug; use AccountsService. */
    } else if (!g_error_matches (homed_error, G_DBUS_ERROR, G_DBUS_ERROR_SERVICE_UNKNOWN)) {
        g_warning ("Cannot enumerate homed users: %s", homed_error->message);
    }
#endif

    sort_and_deduplicate_uids (uids);

    if (g_cancellable_set_error_if_cancelled (cancellable, error)) {
        return NULL;
    }

    return g_steal_pointer (&uids);
}

/**
 * gdm_lss_backend_new_for_all_users:
 * @cancellable: (nullable): a #GCancellable, or %NULL
 * @error: return location for a #GError, or %NULL
 *
 * Collects the union of AccountsService and homed UIDs and resolves each
 * distinct UID using gdm_lss_backend_new_for_uid(), in ascending order.
 * An unavailable user list or an unresolvable user does not prevent other
 * users from contributing. Fails only if no user list could be obtained,
 * or the operation is cancelled.
 *
 * Returns: (transfer full) (element-type GdmLssBackend) (nullable): the backends,
 *   possibly empty, or %NULL on error
 */
GPtrArray *
gdm_lss_backend_new_for_all_users (GCancellable  *cancellable,
                                   GError       **error)
{
    g_autoptr (GArray) uids = NULL;
    g_autoptr (GPtrArray) backends = NULL;

    uids = gdm_lss_backend_list_all_uids (cancellable, error);
    if (uids == NULL) {
        return NULL;
    }

    backends = g_ptr_array_new_with_free_func (g_object_unref);
    for (size_t i = 0; i < uids->len; i++) {
        g_autoptr (GError) local_error = NULL;
        GdmLssBackend *backend;
        uid_t uid;

        if (g_cancellable_set_error_if_cancelled (cancellable, error)) {
            return NULL;
        }

        uid = g_array_index (uids, uid_t, i);
        backend = gdm_lss_backend_new_for_uid (uid, cancellable, &local_error);
        if (backend == NULL) {
            if (g_error_matches (local_error, G_IO_ERROR, G_IO_ERROR_CANCELLED)) {
                g_propagate_error (error, g_steal_pointer (&local_error));
                return NULL;
            }

            g_warning ("Cannot resolve login screen settings backend for UID %u: %s",
                       (uint32_t) uid, local_error->message);
            continue;
        }

        g_ptr_array_add (backends, backend);
    }

    if (g_cancellable_set_error_if_cancelled (cancellable, error)) {
        return NULL;
    }

    return g_steal_pointer (&backends);
}
