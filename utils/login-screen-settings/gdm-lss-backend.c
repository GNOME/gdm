/* -*- Mode: C; tab-width: 4; indent-tabs-mode: nil; c-basic-offset: 4 -*-
 *
 * SPDX-FileCopyrightText: 2026 Red Hat, Inc.
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "config.h"

#include "gdm-lss-backend.h"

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
