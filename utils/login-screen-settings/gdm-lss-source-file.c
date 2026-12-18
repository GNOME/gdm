/* -*- Mode: C; tab-width: 4; indent-tabs-mode: nil; c-basic-offset: 4 -*-
 *
 * SPDX-FileCopyrightText: 2026 Red Hat, Inc.
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "config.h"

#include "gdm-lss-source-file.h"

/**
 * GdmLssSourceFile:
 *
 * Abstract source for a single user's published file bytes. Construct with
 * the selected user's backend; subclasses identify the stored file.
 *
 * No selected user (no backend) or missing stored data contributes an empty
 * byte array. Other errors propagate so sinks preserve previous output.
 * File content is not interpreted, but must have type ay.
 */
typedef struct {
    GdmLssBackend *backend;
} GdmLssSourceFilePrivate;

G_DEFINE_ABSTRACT_TYPE_WITH_PRIVATE (GdmLssSourceFile, gdm_lss_source_file, GDM_TYPE_LSS_SOURCE)

static GVariant *
gdm_lss_source_file_fetch (GdmLssSource  *source,
                           GCancellable  *cancellable,
                           GError       **error)
{
    GdmLssSourceFilePrivate *priv;
    g_autoptr (GError) local_error = NULL;
    g_autoptr (GVariant) payload = NULL;

    priv = gdm_lss_source_file_get_instance_private (GDM_LSS_SOURCE_FILE (source));
    if (priv->backend == NULL) {
        return g_variant_new_fixed_array (G_VARIANT_TYPE_BYTE, NULL, 0, 1);
    }

    payload = gdm_lss_backend_fetch (priv->backend, source, cancellable, &local_error);
    if (payload == NULL) {
        if (g_error_matches (local_error, G_IO_ERROR, G_IO_ERROR_NOT_FOUND)) {
            return g_variant_new_fixed_array (G_VARIANT_TYPE_BYTE, NULL, 0, 1);
        }

        g_propagate_error (error, g_steal_pointer (&local_error));
        return NULL;
    }

    if (!g_variant_is_of_type (payload, G_VARIANT_TYPE ("ay"))) {
        g_set_error (error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
                     "Invalid file payload type '%s' for uid %u: expected ay",
                     g_variant_get_type_string (payload),
                     (guint) gdm_lss_backend_get_uid (priv->backend));
        return NULL;
    }

    return g_steal_pointer (&payload);
}

static void
gdm_lss_source_file_dispose (GObject *object)
{
    GdmLssSourceFilePrivate *priv;

    priv = gdm_lss_source_file_get_instance_private (GDM_LSS_SOURCE_FILE (object));
    g_clear_object (&priv->backend);

    G_OBJECT_CLASS (gdm_lss_source_file_parent_class)->dispose (object);
}

static void
gdm_lss_source_file_class_init (GdmLssSourceFileClass *klass)
{
    GObjectClass *object_class;
    GdmLssSourceClass *source_class;

    object_class = G_OBJECT_CLASS (klass);
    source_class = GDM_LSS_SOURCE_CLASS (klass);
    object_class->dispose = gdm_lss_source_file_dispose;
    source_class->fetch = gdm_lss_source_file_fetch;
}

static void
gdm_lss_source_file_init (GdmLssSourceFile *self)
{
}

/**
 * GdmLssSourceMonitors:
 *
 * The selected user's published monitors.xml. Fetching is inherited.
 */
struct _GdmLssSourceMonitors {
    GdmLssSourceFile parent_instance;
};

G_DEFINE_TYPE (GdmLssSourceMonitors, gdm_lss_source_monitors, GDM_TYPE_LSS_SOURCE_FILE)

static void
gdm_lss_source_monitors_class_init (GdmLssSourceMonitorsClass *klass)
{
}

static void
gdm_lss_source_monitors_init (GdmLssSourceMonitors *self)
{
}

/**
 * gdm_lss_source_monitors_new:
 * @backend: (nullable) (transfer none): the selected user's backend, or %NULL
 *   when no user is selected
 *
 * Creates a source for the selected user's published monitors.xml bytes.
 * No selected user or missing stored data contributes an empty byte array.
 * Other backend errors propagate so sinks preserve previous output.
 *
 * Returns: (transfer full): the monitors source
 */
GdmLssSourceMonitors *
gdm_lss_source_monitors_new (GdmLssBackend *backend)
{
    GdmLssSourceMonitors *self;
    GdmLssSourceFilePrivate *priv;

    g_return_val_if_fail (backend == NULL || GDM_IS_LSS_BACKEND (backend), NULL);

    self = g_object_new (GDM_TYPE_LSS_SOURCE_MONITORS, NULL);
    priv = gdm_lss_source_file_get_instance_private (GDM_LSS_SOURCE_FILE (self));

    g_set_object (&priv->backend, backend);

    return self;
}
