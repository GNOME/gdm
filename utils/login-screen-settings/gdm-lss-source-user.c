/* -*- Mode: C; tab-width: 4; indent-tabs-mode: nil; c-basic-offset: 4 -*-
 *
 * SPDX-FileCopyrightText: 2026 Red Hat, Inc.
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "config.h"

#include "gdm-lss-source-user.h"

#include "gdm-lss-backend.h"

/**
 * GdmLssSourceUser:
 *
 * Source for the selected user's published GSettings. Fetches from the
 * selected user's backend and validates entries against the exposed settings,
 * producing an a{sa{sv}} payload.
 *
 * No selected user (no backend) or missing stored data contributes an empty
 * payload. Other backend errors propagate so sinks preserve previous output.
 */
struct _GdmLssSourceUser {
    GdmLssSourceGSettings parent_instance;

    GdmLssBackend *backend;
};

G_DEFINE_TYPE (GdmLssSourceUser, gdm_lss_source_user, GDM_TYPE_LSS_SOURCE_GSETTINGS)

static GVariant *
gdm_lss_source_user_fetch (GdmLssSource  *source,
                           GCancellable  *cancellable,
                           GError       **error)
{
    GdmLssSourceUser *self;
    g_autoptr (GError) local_error = NULL;
    g_autoptr (GVariant) payload = NULL;

    self = GDM_LSS_SOURCE_USER (source);
    if (self->backend == NULL) {
        return g_variant_new_array (G_VARIANT_TYPE ("{sa{sv}}"), NULL, 0);
    }

    payload = gdm_lss_backend_fetch (self->backend, source, cancellable, &local_error);
    if (payload == NULL) {
        if (g_error_matches (local_error, G_IO_ERROR, G_IO_ERROR_NOT_FOUND)) {
            return g_variant_new_array (G_VARIANT_TYPE ("{sa{sv}}"), NULL, 0);
        }

        g_propagate_error (error, g_steal_pointer (&local_error));
        return NULL;
    }

    return gdm_lss_source_gsettings_validate (GDM_LSS_SOURCE_GSETTINGS (self),
                                              gdm_lss_backend_get_uid (self->backend),
                                              payload);
}

static void
gdm_lss_source_user_dispose (GObject *object)
{
    GdmLssSourceUser *self;

    self = GDM_LSS_SOURCE_USER (object);
    g_clear_object (&self->backend);

    G_OBJECT_CLASS (gdm_lss_source_user_parent_class)->dispose (object);
}

static void
gdm_lss_source_user_class_init (GdmLssSourceUserClass *klass)
{
    GObjectClass *object_class;
    GdmLssSourceClass *source_class;

    object_class = G_OBJECT_CLASS (klass);
    source_class = GDM_LSS_SOURCE_CLASS (klass);
    object_class->dispose = gdm_lss_source_user_dispose;
    source_class->fetch = gdm_lss_source_user_fetch;
}

static void
gdm_lss_source_user_init (GdmLssSourceUser *self)
{
}

/**
 * gdm_lss_source_user_new:
 * @backend: (nullable) (transfer none): the selected user's backend, or %NULL
 *   when no user is selected
 * @exposed_settings: (transfer none): schema IDs mapped to arrays of
 *   #GdmLssExposedKey for the user strategy
 *
 * Creates a source for the selected user's published GSettings, filtered
 * against @exposed_settings and the installed schemas, producing an a{sa{sv}}
 * payload.
 *
 * No selected user or missing stored data contributes an empty payload.
 * Other backend errors propagate so sinks preserve previous output.
 *
 * Returns: (transfer full): the user settings source
 */
GdmLssSourceUser *
gdm_lss_source_user_new (GdmLssBackend *backend,
                         GHashTable    *exposed_settings)
{
    GdmLssSourceUser *self;

    g_return_val_if_fail (backend == NULL || GDM_IS_LSS_BACKEND (backend), NULL);
    g_return_val_if_fail (exposed_settings != NULL, NULL);

    self = g_object_new (GDM_TYPE_LSS_SOURCE_USER,
                         "exposed-settings", exposed_settings,
                         NULL);
    g_set_object (&self->backend, backend);

    return self;
}
