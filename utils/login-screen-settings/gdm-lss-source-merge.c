/* -*- Mode: C; tab-width: 4; indent-tabs-mode: nil; c-basic-offset: 4 -*-
 *
 * SPDX-FileCopyrightText: 2026 Red Hat, Inc.
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "config.h"

#include "gdm-lss-source-merge.h"

#include "gdm-lss-backend.h"
#include "gdm-lss-merge.h"

/**
 * GdmLssSourceMerge:
 *
 * Source for all users' published merge settings. Fetches from each given
 * backend, filters each contribution against the exposed settings, then merges
 * in backend order (ascending UID) to produce an a{sa{sv}} payload.
 */
struct _GdmLssSourceMerge {
    GdmLssSourceGSettings parent_instance;

    GPtrArray *backends;
};

G_DEFINE_TYPE (GdmLssSourceMerge, gdm_lss_source_merge, GDM_TYPE_LSS_SOURCE_GSETTINGS)

static GVariant *
gdm_lss_source_merge_fetch (GdmLssSource  *source,
                            GCancellable  *cancellable,
                            GError       **error)
{
    GdmLssSourceMerge *self;
    g_autoptr (GPtrArray) payloads = NULL;
    GHashTable *exposed_settings;
    guint i;

    self = GDM_LSS_SOURCE_MERGE (source);
    payloads = g_ptr_array_new_with_free_func ((GDestroyNotify) g_variant_unref);

    for (i = 0; i < self->backends->len; i++) {
        g_autoptr (GError) local_error = NULL;
        g_autoptr (GVariant) payload = NULL;
        GdmLssBackend *backend;
        GVariant *validated;
        uid_t uid;

        if (g_cancellable_set_error_if_cancelled (cancellable, error)) {
            return NULL;
        }

        backend = g_ptr_array_index (self->backends, i);
        uid = gdm_lss_backend_get_uid (backend);
        payload = gdm_lss_backend_fetch (backend, source, cancellable, &local_error);
        if (payload == NULL) {
            if (g_error_matches (local_error, G_IO_ERROR, G_IO_ERROR_CANCELLED)) {
                g_propagate_error (error, g_steal_pointer (&local_error));
                return NULL;
            }

            if (!g_error_matches (local_error, G_IO_ERROR, G_IO_ERROR_NOT_FOUND)) {
                g_warning ("Cannot fetch merge settings for UID %u: %s",
                           (guint) uid, local_error->message);
            }
            continue;
        }

        validated = gdm_lss_source_gsettings_validate (GDM_LSS_SOURCE_GSETTINGS (source),
                                                       uid, payload);
        g_ptr_array_add (payloads, validated);
    }

    if (g_cancellable_set_error_if_cancelled (cancellable, error)) {
        return NULL;
    }

    exposed_settings = gdm_lss_source_gsettings_get_exposed_settings (GDM_LSS_SOURCE_GSETTINGS (self));
    return gdm_lss_merge (payloads, exposed_settings);
}

static void
gdm_lss_source_merge_dispose (GObject *object)
{
    GdmLssSourceMerge *self;

    self = GDM_LSS_SOURCE_MERGE (object);
    g_clear_pointer (&self->backends, g_ptr_array_unref);

    G_OBJECT_CLASS (gdm_lss_source_merge_parent_class)->dispose (object);
}

static void
gdm_lss_source_merge_class_init (GdmLssSourceMergeClass *klass)
{
    GObjectClass *object_class;
    GdmLssSourceClass *source_class;

    object_class = G_OBJECT_CLASS (klass);
    source_class = GDM_LSS_SOURCE_CLASS (klass);
    object_class->dispose = gdm_lss_source_merge_dispose;
    source_class->fetch = gdm_lss_source_merge_fetch;
}

static void
gdm_lss_source_merge_init (GdmLssSourceMerge *self)
{
}

/**
 * gdm_lss_source_merge_new:
 * @backends: (transfer none) (element-type GdmLssBackend): the backends of
 *   all users, in ascending UID order, as returned by
 *   gdm_lss_backend_new_for_all_users(); may be empty
 * @exposed_settings: (transfer none): schema IDs mapped to arrays of
 *   #GdmLssExposedKey for the merge strategy
 *
 * Creates a source that fetches and filters the published merge settings of
 * every backend in @backends, then applies the merge rules to produce an
 * a{sa{sv}} payload. Missing data contributes nothing. Individual fetch
 * failures are skipped with a warning; cancellation propagates.
 *
 * Returns: (transfer full): the merge settings source
 */
GdmLssSourceMerge *
gdm_lss_source_merge_new (GPtrArray  *backends,
                          GHashTable *exposed_settings)
{
    GdmLssSourceMerge *self;

    g_return_val_if_fail (backends != NULL, NULL);
    g_return_val_if_fail (exposed_settings != NULL, NULL);

    self = g_object_new (GDM_TYPE_LSS_SOURCE_MERGE,
                         "exposed-settings", exposed_settings,
                         NULL);
    self->backends = g_ptr_array_ref (backends);

    return self;
}
