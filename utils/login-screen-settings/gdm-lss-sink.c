/* -*- Mode: C; tab-width: 4; indent-tabs-mode: nil; c-basic-offset: 4 -*-
 *
 * SPDX-FileCopyrightText: 2026 Red Hat, Inc.
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "config.h"

#include "gdm-lss-sink.h"

#include "gdm-lss-source.h"

/**
 * GdmLssSink:
 *
 * Abstract output for login screen settings. Fetches all sources before
 * calling the subclass's write() implementation, so a fetch failure leaves
 * the previous output untouched.
 */
typedef struct {
    GPtrArray *sources;
} GdmLssSinkPrivate;

G_DEFINE_ABSTRACT_TYPE_WITH_PRIVATE (GdmLssSink, gdm_lss_sink, G_TYPE_OBJECT)

enum {
    PROP_0,
    PROP_SOURCES,
    N_PROPS
};

static GParamSpec *properties[N_PROPS];

/**
 * gdm_lss_sink_write:
 * @self: the sink
 * @cancellable: (nullable): a #GCancellable, or %NULL
 * @error: return location for a #GError, or %NULL
 *
 * Fetches every source synchronously in array order. If any fetch fails,
 * returns without calling write(). Otherwise, write() receives the payloads
 * in the same order, including empty contributions.
 *
 * Subclasses must implement write(), honour cancellation and return %FALSE
 * with @error set on failure. The payload array and its variants are borrowed
 * for the duration of the call and must not be modified.
 *
 * Returns: %TRUE on success, %FALSE on error
 */
gboolean
gdm_lss_sink_write (GdmLssSink   *self,
                    GCancellable *cancellable,
                    GError      **error)
{
    GdmLssSinkPrivate *priv;
    GdmLssSinkClass *klass;
    g_autoptr (GPtrArray) payloads = NULL;
    guint i;

    g_return_val_if_fail (GDM_IS_LSS_SINK (self), FALSE);
    g_return_val_if_fail (cancellable == NULL || G_IS_CANCELLABLE (cancellable), FALSE);
    g_return_val_if_fail (error == NULL || *error == NULL, FALSE);

    priv = gdm_lss_sink_get_instance_private (self);
    klass = GDM_LSS_SINK_GET_CLASS (self);
    g_return_val_if_fail (priv->sources != NULL, FALSE);
    g_return_val_if_fail (klass->write != NULL, FALSE);

    if (g_cancellable_set_error_if_cancelled (cancellable, error)) {
        return FALSE;
    }

    payloads = g_ptr_array_new_with_free_func ((GDestroyNotify) g_variant_unref);
    for (i = 0; i < priv->sources->len; i++) {
        GdmLssSource *source;
        GVariant *payload;

        source = g_ptr_array_index (priv->sources, i);
        payload = gdm_lss_source_fetch (source, cancellable, error);
        if (payload == NULL) {
            return FALSE;
        }

        g_ptr_array_add (payloads, payload);
    }

    if (g_cancellable_set_error_if_cancelled (cancellable, error)) {
        return FALSE;
    }

    return klass->write (self, payloads, cancellable, error);
}

static void
gdm_lss_sink_get_property (GObject    *object,
                           guint       prop_id,
                           GValue     *value,
                           GParamSpec *pspec)
{
    GdmLssSinkPrivate *priv;

    priv = gdm_lss_sink_get_instance_private (GDM_LSS_SINK (object));

    switch (prop_id) {
    case PROP_SOURCES:
        g_value_set_boxed (value, priv->sources);
        break;
    default:
        G_OBJECT_WARN_INVALID_PROPERTY_ID (object, prop_id, pspec);
    }
}

static void
gdm_lss_sink_set_property (GObject      *object,
                           guint         prop_id,
                           const GValue *value,
                           GParamSpec   *pspec)
{
    GdmLssSinkPrivate *priv;

    priv = gdm_lss_sink_get_instance_private (GDM_LSS_SINK (object));

    switch (prop_id) {
    case PROP_SOURCES:
        g_clear_pointer (&priv->sources, g_ptr_array_unref);
        priv->sources = g_value_dup_boxed (value);
        break;
    default:
        G_OBJECT_WARN_INVALID_PROPERTY_ID (object, prop_id, pspec);
    }
}

static void
gdm_lss_sink_dispose (GObject *object)
{
    GdmLssSinkPrivate *priv;

    priv = gdm_lss_sink_get_instance_private (GDM_LSS_SINK (object));
    g_clear_pointer (&priv->sources, g_ptr_array_unref);

    G_OBJECT_CLASS (gdm_lss_sink_parent_class)->dispose (object);
}

static void
gdm_lss_sink_class_init (GdmLssSinkClass *klass)
{
    GObjectClass *object_class;

    object_class = G_OBJECT_CLASS (klass);
    object_class->get_property = gdm_lss_sink_get_property;
    object_class->set_property = gdm_lss_sink_set_property;
    object_class->dispose = gdm_lss_sink_dispose;

    /**
     * GdmLssSink:sources: (element-type GdmLssSource):
     *
     * Sources to fetch in order before writing. The array may be empty,
     * but must not be %NULL. It must own references to its sources and
     * remain unchanged while the sink uses it. The sink retains the array.
     */
    properties[PROP_SOURCES] =
        g_param_spec_boxed ("sources", NULL, NULL,
                            G_TYPE_PTR_ARRAY,
                            G_PARAM_READWRITE | G_PARAM_CONSTRUCT_ONLY |
                            G_PARAM_STATIC_STRINGS);

    g_object_class_install_properties (object_class, N_PROPS, properties);
}

static void
gdm_lss_sink_init (GdmLssSink *self)
{
}
