/* -*- Mode: C; tab-width: 4; indent-tabs-mode: nil; c-basic-offset: 4 -*-
 *
 * SPDX-FileCopyrightText: 2026 Red Hat, Inc.
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "config.h"

#include <errno.h>
#include <glib/gstdio.h>
#include <string.h>

#include "gdm-lss-sink-file.h"

/**
 * GdmLssSinkFile:
 *
 * Writes a single file source's bytes to a fixed path. Empty content removes
 * the file, and unchanged content leaves it untouched. The sink does not
 * interpret the bytes; the caller pairs each file source with its path.
 */
struct _GdmLssSinkFile {
    GdmLssSink parent_instance;

    char *path;
};

G_DEFINE_TYPE (GdmLssSinkFile, gdm_lss_sink_file, GDM_TYPE_LSS_SINK)

static gboolean
gdm_lss_sink_file_write (GdmLssSink    *sink,
                         GPtrArray     *payloads,
                         GCancellable  *cancellable,
                         GError       **error)
{
    GdmLssSinkFile *self = GDM_LSS_SINK_FILE (sink);
    g_autoptr (GError) local_error = NULL;
    g_autofree char *previous = NULL;
    GVariant *payload;
    const char *contents;
    size_t length;
    size_t previous_length;
    gboolean exists;

    g_assert (payloads->len == 1);

    payload = g_ptr_array_index (payloads, 0);
    if (!g_variant_is_of_type (payload, G_VARIANT_TYPE_BYTESTRING)) {
        g_set_error_literal (error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
                             "Expected file content for file output");
        return FALSE;
    }

    contents = g_variant_get_fixed_array (payload, &length, 1);

    if (length == 0) {
        if (g_unlink (self->path) < 0 && errno != ENOENT) {
            int saved_errno = errno;

            g_set_error (error, G_IO_ERROR, g_io_error_from_errno (saved_errno),
                         "Failed to remove %s: %s",
                         self->path, g_strerror (saved_errno));
            return FALSE;
        }

        return TRUE;
    }

    exists = g_file_get_contents (self->path, &previous, &previous_length, &local_error);
    if (!exists && !g_error_matches (local_error, G_FILE_ERROR, G_FILE_ERROR_NOENT)) {
        g_propagate_error (error, g_steal_pointer (&local_error));
        return FALSE;
    }

    if (g_cancellable_set_error_if_cancelled (cancellable, error)) {
        return FALSE;
    }

    if (exists && length == previous_length &&
        memcmp (contents, previous, length) == 0) {
        return TRUE;
    }

    return g_file_set_contents_full (self->path, contents, length,
                                     G_FILE_SET_CONTENTS_CONSISTENT, 0644, error);
}

static void
gdm_lss_sink_file_finalize (GObject *object)
{
    GdmLssSinkFile *self = GDM_LSS_SINK_FILE (object);

    g_free (self->path);

    G_OBJECT_CLASS (gdm_lss_sink_file_parent_class)->finalize (object);
}

static void
gdm_lss_sink_file_class_init (GdmLssSinkFileClass *klass)
{
    GObjectClass *object_class = G_OBJECT_CLASS (klass);
    GdmLssSinkClass *sink_class = GDM_LSS_SINK_CLASS (klass);

    object_class->finalize = gdm_lss_sink_file_finalize;
    sink_class->write = gdm_lss_sink_file_write;
}

static void
gdm_lss_sink_file_init (GdmLssSinkFile *self)
{
}

/**
 * gdm_lss_sink_file_new:
 * @source: (transfer none): the file source to write
 * @path: the absolute output path
 *
 * Creates a sink that writes @source's bytes to @path, or removes @path when
 * the source contributes no bytes. The sink retains a reference to @source.
 *
 * Returns: (transfer full): the file sink
 */
GdmLssSink *
gdm_lss_sink_file_new (GdmLssSource *source,
                       const char   *path)
{
    g_autoptr (GPtrArray) sources = NULL;
    GdmLssSinkFile *self;

    g_return_val_if_fail (GDM_IS_LSS_SOURCE (source), NULL);
    g_return_val_if_fail (path != NULL && g_path_is_absolute (path), NULL);

    sources = g_ptr_array_new_with_free_func (g_object_unref);
    g_ptr_array_add (sources, g_object_ref (source));

    self = g_object_new (GDM_TYPE_LSS_SINK_FILE,
                         "sources", sources,
                         NULL);
    self->path = g_strdup (path);

    return GDM_LSS_SINK (self);
}
