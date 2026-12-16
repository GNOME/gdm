/* -*- Mode: C; tab-width: 4; indent-tabs-mode: nil; c-basic-offset: 4 -*-
 *
 * SPDX-FileCopyrightText: 2026 Red Hat, Inc.
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "config.h"

#include "gdm-lss-merge.h"

#include "gdm-lss-parser.h"

static GVariant *
merge_arrays (GPtrArray *values)
{
    g_autoptr (GHashTable) seen = NULL;
    GVariantBuilder builder;
    guint i;

    seen = g_hash_table_new_full (g_variant_hash, g_variant_equal,
                                  (GDestroyNotify) g_variant_unref, NULL);
    g_variant_builder_init (&builder,
                            g_variant_get_type (g_ptr_array_index (values, 0)));
    for (i = 0; i < values->len; i++) {
        GVariantIter iter;
        GVariant *element;

        g_variant_iter_init (&iter, g_ptr_array_index (values, i));
        while ((element = g_variant_iter_next_value (&iter)) != NULL) {
            if (g_hash_table_add (seen, element)) {
                g_variant_builder_add_value (&builder, element);
            }
        }
    }

    return g_variant_builder_end (&builder);
}

static GVariant *
merge_booleans (GPtrArray *values)
{
    guint i;

    for (i = 0; i < values->len; i++) {
        if (g_variant_get_boolean (g_ptr_array_index (values, i))) {
            return g_variant_new_boolean (TRUE);
        }
    }

    return g_variant_new_boolean (FALSE);
}

static GVariant *
merge_numbers (GPtrArray *values,
               GVariant  *maximum)
{
    GVariant *result;
    guint i;

    result = g_ptr_array_index (values, 0);
    for (i = 0; i < values->len; i++) {
        GVariant *value;

        value = g_ptr_array_index (values, i);
        /* A declared sentinel wins even when it is numerically smaller. */
        if (maximum != NULL && g_variant_equal (value, maximum)) {
            return g_variant_ref (maximum);
        }

        if (g_variant_compare (value, result) > 0) {
            result = value;
        }
    }

    return g_variant_ref (result);
}

static const GVariantType *
get_value_type (GPtrArray *values)
{
    const GVariantType *type;
    guint i;

    type = g_variant_get_type (g_ptr_array_index (values, 0));
    for (i = 1; i < values->len; i++) {
        if (!g_variant_is_of_type (g_ptr_array_index (values, i), type)) {
            return NULL;
        }
    }

    return type;
}

static GVariant *
merge_key_values (GPtrArray  *values,
                  GVariant   *maximum,
                  const char *schema_id,
                  const char *key_name)
{
    const GVariantType *type;

    type = get_value_type (values);
    if (type == NULL) {
        g_warning ("Ignoring merged setting '%s::%s': inconsistent value types",
                   schema_id, key_name);
        return NULL;
    }

    switch (*g_variant_type_peek_string (type)) {
    case 'b':
        return merge_booleans (values);
    case 'y':
    case 'n':
    case 'q':
    case 'i':
    case 'u':
    case 'x':
    case 't':
    case 'd':
        return merge_numbers (values, maximum);
    case 'a':
        if (g_variant_type_is_basic (g_variant_type_element (type))) {
            return merge_arrays (values);
        }
        break;
    default:
        break;
    }

    g_warning ("Ignoring merged setting '%s::%s': unsupported value type '%s'",
               schema_id, key_name, g_variant_type_peek_string (type));
    return NULL;
}

static void
collect_payload (GHashTable *schemas,
                 GVariant   *payload)
{
    GVariantIter schema_iter;
    const char *schema_id;
    GVariant *schema_payload;

    g_variant_iter_init (&schema_iter, payload);
    while (g_variant_iter_loop (&schema_iter, "{&s@a{sv}}",
                                &schema_id, &schema_payload)) {
        GHashTable *keys;
        GVariantIter key_iter;
        const char *key_name;
        GVariant *value;

        keys = g_hash_table_lookup (schemas, schema_id);
        if (keys == NULL) {
            keys = g_hash_table_new_full (g_str_hash, g_str_equal, g_free,
                                          (GDestroyNotify) g_ptr_array_unref);
            g_hash_table_insert (schemas, g_strdup (schema_id), keys);
        }

        g_variant_iter_init (&key_iter, schema_payload);
        while (g_variant_iter_loop (&key_iter, "{&sv}", &key_name, &value)) {
            GPtrArray *values;

            values = g_hash_table_lookup (keys, key_name);
            if (values == NULL) {
                values = g_ptr_array_new_with_free_func ((GDestroyNotify) g_variant_unref);
                g_hash_table_insert (keys, g_strdup (key_name), values);
            }

            g_ptr_array_add (values, g_variant_ref (value));
        }
    }
}

static const GdmLssExposedKey *
get_exposed_key (GPtrArray  *exposed_keys,
                 const char *key_name)
{
    guint i;

    for (i = 0; i < exposed_keys->len; i++) {
        const GdmLssExposedKey *key;

        key = g_ptr_array_index (exposed_keys, i);
        if (g_str_equal (key->name, key_name)) {
            return key;
        }
    }

    return NULL;
}

static GVariant *
merge_schema (const char *schema_id,
              GHashTable *keys,
              GPtrArray  *exposed_keys)
{
    g_autoptr (GList) key_names = NULL;
    const GdmLssExposedKey *exposed_key;
    GVariantBuilder builder;
    GPtrArray *values;
    GList *l;

    g_variant_builder_init (&builder, G_VARIANT_TYPE ("a{sv}"));
    key_names = g_list_sort (g_hash_table_get_keys (keys), (GCompareFunc) g_strcmp0);
    for (l = key_names; l != NULL; l = l->next) {
        const char *key_name = l->data;
        g_autoptr (GVariant) value = NULL;

        exposed_key = get_exposed_key (exposed_keys, key_name);
        if (exposed_key == NULL) {
            continue;
        }

        values = g_hash_table_lookup (keys, key_name);
        /* Merge this key's contributions into one value, or NULL if invalid. */
        value = merge_key_values (values, exposed_key->max, schema_id, key_name);
        if (value != NULL) {
            g_variant_builder_add (&builder, "{sv}", key_name, g_steal_pointer (&value));
        }
    }

    return g_variant_builder_end (&builder);
}

/**
 * gdm_lss_merge:
 * @payloads: (element-type GVariant) (transfer none): validated a{sa{sv}}
 *   payloads in ascending uid order
 * @exposed_settings: (transfer none): schema IDs mapped to arrays of
 *   #GdmLssExposedKey for the merge strategy
 *
 * Merges boolean values by OR, numeric values by maximum (a contributed max
 * sentinel from @exposed_settings wins), and arrays of basic types by union in
 * first-seen order. Contributions for a key must agree on value type.
 * Unsupported or inconsistent types cause the key to be omitted with a warning.
 * Input payloads and exposed_settings are not modified.
 *
 * Only contributed keys are emitted, with schemas and keys sorted by name.
 * Empty schemas are omitted. No schema lookup or I/O is performed.
 *
 * Returns: (transfer full): merged a{sa{sv}} settings
 */
GVariant *
gdm_lss_merge (GPtrArray  *payloads,
               GHashTable *exposed_settings)
{
    g_autoptr (GHashTable) schemas = NULL;
    g_autoptr (GList) schema_ids = NULL;
    GVariantBuilder builder;
    GVariant *payload;
    GPtrArray *exposed_keys;
    GHashTable *keys;
    GList *l;
    guint i;

    g_return_val_if_fail (payloads != NULL, NULL);
    g_return_val_if_fail (exposed_settings != NULL, NULL);

    for (i = 0; i < payloads->len; i++) {
        payload = g_ptr_array_index (payloads, i);
        g_return_val_if_fail (payload != NULL, NULL);
        g_return_val_if_fail (g_variant_is_of_type (payload,
                                                    G_VARIANT_TYPE ("a{sa{sv}}")), NULL);
    }

    schemas = g_hash_table_new_full (g_str_hash, g_str_equal, g_free,
                                     (GDestroyNotify) g_hash_table_unref);
    for (i = 0; i < payloads->len; i++) {
        /* Append this payload's values to schema -> key -> array of values. */
        collect_payload (schemas, g_ptr_array_index (payloads, i));
    }

    g_variant_builder_init (&builder, G_VARIANT_TYPE ("a{sa{sv}}"));
    schema_ids = g_list_sort (g_hash_table_get_keys (schemas), (GCompareFunc) g_strcmp0);
    for (l = schema_ids; l != NULL; l = l->next) {
        const char *schema_id = l->data;
        g_autoptr (GVariant) schema_payload = NULL;

        exposed_keys = g_hash_table_lookup (exposed_settings, schema_id);
        if (exposed_keys == NULL) {
            continue;
        }

        keys = g_hash_table_lookup (schemas, schema_id);
        /* Merge this schema's exposed keys into an a{sv} dictionary sorted by key name. */
        schema_payload = merge_schema (schema_id, keys, exposed_keys);
        if (g_variant_n_children (schema_payload) != 0) {
            g_variant_builder_add (&builder, "{s@a{sv}}",
                                   schema_id,
                                   g_steal_pointer (&schema_payload));
        }
    }

    return g_variant_builder_end (&builder);
}
