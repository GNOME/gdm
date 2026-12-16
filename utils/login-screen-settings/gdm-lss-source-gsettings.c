/* -*- Mode: C; tab-width: 4; indent-tabs-mode: nil; c-basic-offset: 4 -*-
 *
 * SPDX-FileCopyrightText: 2026 Red Hat, Inc.
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "config.h"

#include "gdm-lss-source-gsettings.h"

#include "gdm-lss-parser.h"

/**
 * GdmLssSourceGSettings:
 *
 * Base source for GSettings content with the a{sa{sv}} signature.
 * The outer dictionary maps schema IDs (s) to dictionaries mapping key names
 * (s) to setting values (v).
 *
 * User and merge sources share this content format, each with its own exposed
 * key set.
 */
typedef struct {
    GHashTable *exposed_settings;
} GdmLssSourceGSettingsPrivate;

G_DEFINE_ABSTRACT_TYPE_WITH_PRIVATE (GdmLssSourceGSettings,
                                     gdm_lss_source_gsettings,
                                     GDM_TYPE_LSS_SOURCE)

enum {
    PROP_0,
    PROP_EXPOSED_SETTINGS,
    N_PROPS
};

static GParamSpec *properties[N_PROPS];

static gboolean
is_exposed_key (GPtrArray  *keys,
                const char *name)
{
    if (keys == NULL || keys->len == 0) {
        return FALSE;
    }

    for (size_t i = 0; i < keys->len; i++) {
        const GdmLssExposedKey *key;

        key = g_ptr_array_index (keys, i);
        if (g_str_equal (key->name, name)) {
            return TRUE;
        }
    }

    return FALSE;
}

/**
 * gdm_lss_source_gsettings_validate:
 * @self: the source
 * @uid: user who published @payload, for diagnostics
 * @payload: (transfer none): untrusted stored settings
 *
 * Keeps entries whose schema ID and key name occur in the source's
 * strategy-filtered exposed settings and whose values match the installed
 * schema key's type and range. Accepted values are left unchanged.
 *
 * Invalid entries are dropped with a warning naming the uid, schema and key.
 * Schemas with no valid keys are omitted. A wrong payload type produces a
 * warning and an empty contribution, not an error.
 *
 * Returns: (transfer full): validated a{sa{sv}} settings
 */
GVariant *
gdm_lss_source_gsettings_validate (GdmLssSourceGSettings *self,
                                   uid_t                  uid,
                                   GVariant              *payload)
{
    GdmLssSourceGSettingsPrivate *priv;
    GVariantBuilder result_builder;
    GVariantIter schemas;
    const char *schema_id;
    GVariant *schema_payload;
    GSettingsSchemaSource *schema_source;

    g_return_val_if_fail (GDM_IS_LSS_SOURCE_GSETTINGS (self), NULL);
    g_return_val_if_fail (payload != NULL, NULL);

    priv = gdm_lss_source_gsettings_get_instance_private (self);
    g_return_val_if_fail (priv->exposed_settings != NULL, NULL);
    schema_source = g_settings_schema_source_get_default ();

    g_variant_builder_init (&result_builder, G_VARIANT_TYPE ("a{sa{sv}}"));
    /* Validate the stored payload's dictionary format. */
    if (!g_variant_is_of_type (payload, G_VARIANT_TYPE ("a{sa{sv}}"))) {
        g_warning ("Ignoring settings from uid %" G_GUINT64_FORMAT ": unexpected payload type '%s'",
                   (uint64_t) uid, g_variant_get_type_string (payload));
        return g_variant_builder_end (&result_builder);
    }

    g_variant_iter_init (&schemas, payload);
    while (g_variant_iter_loop (&schemas, "{&s@a{sv}}", &schema_id, &schema_payload)) {
        g_autoptr (GVariant) validated_settings = NULL;
        g_autoptr (GSettingsSchema) schema = NULL;
        GPtrArray *keys;
        GVariantBuilder schema_builder;
        GVariantIter entries;
        const char *key_name;
        GVariant *value;

        keys = g_hash_table_lookup (priv->exposed_settings, schema_id);
        if (keys != NULL) {
            schema = g_settings_schema_source_lookup (schema_source, schema_id, TRUE);
        }

        g_variant_builder_init (&schema_builder, G_VARIANT_TYPE ("a{sv}"));
        g_variant_iter_init (&entries, schema_payload);
        while (g_variant_iter_loop (&entries, "{&sv}", &key_name, &value)) {
            g_autoptr (GSettingsSchemaKey) schema_key = NULL;

            /* Validate that the schema and key are exposed for this source's strategy. */
            if (!is_exposed_key (keys, key_name)) {
                g_warning ("Ignoring unexposed settings from uid %" G_GUINT64_FORMAT " for '%s::%s'",
                           (uint64_t) uid, schema_id, key_name);
                continue;
            }

            schema_key = g_settings_schema_get_key (schema, key_name);
            /* Validate the value's exact type and schema-defined range. */
            if (!g_variant_is_of_type (value, g_settings_schema_key_get_value_type (schema_key)) ||
                !g_settings_schema_key_range_check (schema_key, value)) {
                g_warning ("Ignoring settings from uid %" G_GUINT64_FORMAT " for '%s::%s': invalid value type or range",
                           (uint64_t) uid, schema_id, key_name);
                continue;
            }

            g_variant_builder_add (&schema_builder, "{sv}", key_name, value);
        }

        validated_settings = g_variant_builder_end (&schema_builder);
        if (g_variant_n_children (validated_settings) == 0) {
            continue;
        }

        g_variant_builder_add (&result_builder, "{s@a{sv}}",
                               schema_id, g_steal_pointer (&validated_settings));
    }

    return g_variant_builder_end (&result_builder);
}

/**
 * gdm_lss_source_gsettings_get_exposed_settings:
 * @self: the source
 *
 * Returns the strategy-filtered schema metadata, including locally parsed max
 * values for merging. The table must not be modified.
 *
 * Returns: (transfer none): the source's exposed settings
 */
GHashTable *
gdm_lss_source_gsettings_get_exposed_settings (GdmLssSourceGSettings *self)
{
    GdmLssSourceGSettingsPrivate *priv;

    g_return_val_if_fail (GDM_IS_LSS_SOURCE_GSETTINGS (self), NULL);

    priv = gdm_lss_source_gsettings_get_instance_private (self);
    return priv->exposed_settings;
}

static void
gdm_lss_source_gsettings_get_property (GObject    *object,
                                       guint       prop_id,
                                       GValue     *value,
                                       GParamSpec *pspec)
{
    GdmLssSourceGSettingsPrivate *priv;

    priv = gdm_lss_source_gsettings_get_instance_private (GDM_LSS_SOURCE_GSETTINGS (object));

    switch (prop_id) {
    case PROP_EXPOSED_SETTINGS:
        g_value_set_boxed (value, priv->exposed_settings);
        break;
    default:
        G_OBJECT_WARN_INVALID_PROPERTY_ID (object, prop_id, pspec);
    }
}

static void
gdm_lss_source_gsettings_set_property (GObject      *object,
                                       guint         prop_id,
                                       const GValue *value,
                                       GParamSpec   *pspec)
{
    GdmLssSourceGSettingsPrivate *priv;

    priv = gdm_lss_source_gsettings_get_instance_private (GDM_LSS_SOURCE_GSETTINGS (object));

    switch (prop_id) {
    case PROP_EXPOSED_SETTINGS:
        g_clear_pointer (&priv->exposed_settings, g_hash_table_unref);
        priv->exposed_settings = g_value_dup_boxed (value);
        break;
    default:
        G_OBJECT_WARN_INVALID_PROPERTY_ID (object, prop_id, pspec);
    }
}

static void
gdm_lss_source_gsettings_dispose (GObject *object)
{
    GdmLssSourceGSettingsPrivate *priv;

    priv = gdm_lss_source_gsettings_get_instance_private (GDM_LSS_SOURCE_GSETTINGS (object));
    g_clear_pointer (&priv->exposed_settings, g_hash_table_unref);

    G_OBJECT_CLASS (gdm_lss_source_gsettings_parent_class)->dispose (object);
}

static void
gdm_lss_source_gsettings_class_init (GdmLssSourceGSettingsClass *klass)
{
    GObjectClass *object_class;

    object_class = G_OBJECT_CLASS (klass);
    object_class->get_property = gdm_lss_source_gsettings_get_property;
    object_class->set_property = gdm_lss_source_gsettings_set_property;
    object_class->dispose = gdm_lss_source_gsettings_dispose;

    properties[PROP_EXPOSED_SETTINGS] =
        g_param_spec_boxed ("exposed-settings", NULL, NULL,
                            G_TYPE_HASH_TABLE,
                            G_PARAM_READWRITE | G_PARAM_CONSTRUCT_ONLY |
                            G_PARAM_STATIC_STRINGS);

    g_object_class_install_properties (object_class, N_PROPS, properties);
}

static void
gdm_lss_source_gsettings_init (GdmLssSourceGSettings *self)
{
}
