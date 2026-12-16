/* -*- Mode: C; tab-width: 4; indent-tabs-mode: nil; c-basic-offset: 4 -*-
 *
 * SPDX-FileCopyrightText: 2026 Red Hat, Inc.
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "config.h"
#include "glib.h"

#include "gdm-lss-source.h"

/**
 * GdmLssSource:
 *
 * Abstract source of final login screen settings content. Subclasses fetch
 * and prepare payloads synchronously, independently of their output destination.
 */
G_DEFINE_ABSTRACT_TYPE (GdmLssSource, gdm_lss_source, G_TYPE_OBJECT)

static void
gdm_lss_source_class_init (GdmLssSourceClass *klass)
{
}

static void
gdm_lss_source_init (GdmLssSource *self)
{
}

/**
 * gdm_lss_source_fetch:
 * @self: the source
 * @cancellable: (nullable): a #GCancellable, or %NULL
 * @error: return location for a #GError, or %NULL
 *
 * Fetches the source's final payload synchronously. Subclasses must implement
 * fetch(), honour cancellation and return an owned reference.
 * When there is nothing to contribute, they must return an empty
 * container rather than %NULL. On failure, they return %NULL and set @error.
 *
 * Returns: (transfer full) (nullable): the payload, or %NULL on error
 */
GVariant *
gdm_lss_source_fetch (GdmLssSource  *self,
                      GCancellable  *cancellable,
                      GError       **error)
{
    GdmLssSourceClass *klass;
    g_autoptr (GVariant) payload = NULL;

    g_return_val_if_fail (GDM_IS_LSS_SOURCE (self), NULL);
    g_return_val_if_fail (cancellable == NULL || G_IS_CANCELLABLE (cancellable), NULL);
    g_return_val_if_fail (error == NULL || *error == NULL, NULL);

    klass = GDM_LSS_SOURCE_GET_CLASS (self);
    g_return_val_if_fail (klass->fetch != NULL, NULL);

    if (g_cancellable_set_error_if_cancelled (cancellable, error)) {
        return NULL;
    }

    payload = klass->fetch (self, cancellable, error);
    if (payload == NULL) {
        return NULL;
    }

    return g_steal_pointer (&payload);
}
