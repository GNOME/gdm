/* -*- Mode: C; tab-width: 4; indent-tabs-mode: nil; c-basic-offset: 4 -*-
 *
 * SPDX-FileCopyrightText: 2026 Red Hat, Inc.
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "config.h"

#include <gio/gio.h>

#include "gdm-lss-parser.h"

/**
 * GdmLssParser:
 *
 * Parses gdm:expose schema annotations into metadata grouped by schema and
 * filtered by exposure strategy.
 */
struct _GdmLssParser {
    GObject parent_instance;
};

G_DEFINE_TYPE (GdmLssParser, gdm_lss_parser, G_TYPE_OBJECT)

typedef struct {
    const char *target_strategy;
    GHashTable *settings;
    char *schema_id;
    char *key_name;
    char *found_strategy;
    char *max_text;
    uint32_t n_exposes;
} ParserData;

static void
exposed_key_free (GdmLssExposedKey *key)
{
    if (key == NULL) {
        return;
    }

    g_free (key->name);
    g_clear_pointer (&key->max, g_variant_unref);
    g_free (key);
}

static GHashTable *
exposed_settings_new (void)
{
    return g_hash_table_new_full (g_str_hash, g_str_equal,
                                  g_free, (GDestroyNotify) g_ptr_array_unref);
}

static GPtrArray *
ensure_exposed_keys (GHashTable *settings,
                     const char *schema_id)
{
    GPtrArray *keys;

    keys = g_hash_table_lookup (settings, schema_id);
    if (keys == NULL) {
        keys = g_ptr_array_new_with_free_func ((GDestroyNotify) exposed_key_free);
        g_hash_table_insert (settings, g_strdup (schema_id), keys);
    }

    return keys;
}

static gboolean
is_numeric_type (const GVariantType *type)
{
    switch (*g_variant_type_peek_string (type)) {
    case 'y':
    case 'n':
    case 'q':
    case 'i':
    case 'u':
    case 'x':
    case 't':
    case 'd':
        return TRUE;
    default:
        return FALSE;
    }
}

/* Mergeable types are boolean, numeric, or arrays of basic types. */
static gboolean
is_mergeable_type (const GVariantType *type)
{
    return g_variant_type_equal (type, G_VARIANT_TYPE_BOOLEAN) ||
           is_numeric_type (type) ||
           (g_variant_type_is_array (type) &&
            g_variant_type_is_basic (g_variant_type_element (type)));
}

static void
clear_key_data (ParserData *data)
{
    g_clear_pointer (&data->key_name, g_free);
    g_clear_pointer (&data->found_strategy, g_free);
    g_clear_pointer (&data->max_text, g_free);
    data->n_exposes = 0;
}

static void
clear_parser_data (ParserData *data)
{
    g_clear_pointer (&data->schema_id, g_free);
    clear_key_data (data);
}

static void
add_exposed_key (ParserData *data)
{
    GSettingsSchemaSource *source;
    g_autoptr (GSettingsSchema) schema = NULL;
    g_autoptr (GSettingsSchemaKey) schema_key = NULL;
    g_autoptr (GVariant) max = NULL;
    const GVariantType *type;
    GdmLssExposedKey *key;
    GPtrArray *keys;

    if (data->n_exposes == 0) {
        return;
    }

    /* Verify only one gdm:expose annotation is present. */
    if (data->n_exposes != 1) {
        g_warning ("Ignoring exposure for '%s::%s': expected a single gdm:expose annotation",
                   data->schema_id, data->key_name);
        return;
    }

    if (g_strcmp0 (data->found_strategy, "user") != 0 &&
        g_strcmp0 (data->found_strategy, "merge") != 0) {
        g_warning ("Ignoring exposure for '%s::%s': missing or unknown strategy",
                   data->schema_id, data->key_name);
        return;
    }

    if (!g_str_equal (data->found_strategy, data->target_strategy)) {
        return;
    }

    source = g_settings_schema_source_get_default ();
    if (source != NULL) {
        schema = g_settings_schema_source_lookup (source, data->schema_id, TRUE);
    }

    /* Verify schema_id is installed. */
    if (schema == NULL) {
        g_warning ("Ignoring exposure for '%s::%s': schema is not installed",
                   data->schema_id, data->key_name);
        return;
    }

    if (g_settings_schema_get_path (schema) == NULL) {
        g_warning ("Ignoring exposure for '%s::%s': relocatable schemas are not supported",
                   data->schema_id, data->key_name);
        return;
    }

    /* Verify key_name is installed. */
    if (!g_settings_schema_has_key (schema, data->key_name)) {
        g_warning ("Ignoring exposure for '%s::%s': key is not installed",
                   data->schema_id, data->key_name);
        return;
    }

    /* Verify the key type is mergeable if the strategy is "merge". */
    schema_key = g_settings_schema_get_key (schema, data->key_name);
    type = g_settings_schema_key_get_value_type (schema_key);
    if (g_str_equal (data->found_strategy, "merge") && !is_mergeable_type (type)) {
        g_warning ("Ignoring exposure for '%s::%s': type '%s' is not mergeable",
                   data->schema_id, data->key_name, g_variant_type_peek_string (type));
        return;
    }

    /* Verify max is a valid value for the key type if specified. */
    if (data->max_text != NULL) {
        g_autoptr (GError) error = NULL;

        if (!is_numeric_type (type)) {
            g_warning ("Ignoring exposure for '%s::%s': max requires a numeric type",
                       data->schema_id, data->key_name);
            return;
        }

        max = g_variant_parse (type, data->max_text, NULL, NULL, &error);
        if (max == NULL || !g_variant_is_of_type (max, type)) {
            g_warning ("Ignoring exposure for '%s::%s': invalid max for type '%s': %s",
                       data->schema_id, data->key_name,
                       g_variant_type_peek_string (type),
                       error != NULL ? error->message : "type does not match key");
            return;
        }
    }

    keys = ensure_exposed_keys (data->settings, data->schema_id);
    key = g_new0 (GdmLssExposedKey, 1);
    key->name = g_strdup (data->key_name);
    key->max = g_steal_pointer (&max);
    g_ptr_array_add (keys, key);
}

static const char *
get_attribute (const char **attribute_names,
               const char **attribute_values,
               const char  *name)
{
    for (size_t i = 0; attribute_names[i] != NULL; i++) {
        if (g_str_equal (attribute_names[i], name)) {
            return attribute_values[i];
        }
    }

    return NULL;
}

static void
start_element_cb (GMarkupParseContext  *context,
                  const char           *element_name,
                  const char          **attribute_names,
                  const char          **attribute_values,
                  gpointer              user_data,
                  GError              **error)
{
    ParserData *data;
    const GSList *stack;
    uint32_t depth;

    data = user_data;
    stack = g_markup_parse_context_get_element_stack (context);
    depth = g_slist_length ((GSList *) stack);

    if (depth == 2 &&
        g_str_equal (stack->next->data, "schemalist") &&
        g_str_equal (element_name, "schema")) {
        data->schema_id = g_strdup (get_attribute (attribute_names,
                                                   attribute_values,
                                                   "id"));
    } else if (depth == 3 &&
               data->schema_id != NULL &&
               g_str_equal (element_name, "key")) {
        data->key_name = g_strdup (get_attribute (attribute_names,
                                                  attribute_values,
                                                  "name"));
    } else if (depth == 4 &&
               data->key_name != NULL &&
               g_str_equal (element_name, "gdm:expose")) {
        data->n_exposes++;
        if (data->n_exposes != 1) {
            return;
        }

        data->found_strategy = g_strdup (get_attribute (attribute_names,
                                                        attribute_values,
                                                        "strategy"));
        data->max_text = g_strdup (get_attribute (attribute_names,
                                                  attribute_values,
                                                  "max"));
    }
}

static void
end_element_cb (GMarkupParseContext  *context,
                const char           *element_name,
                gpointer              user_data,
                GError              **error)
{
    ParserData *data;
    size_t depth;

    data = user_data;
    depth = g_slist_length ((GSList *) g_markup_parse_context_get_element_stack (context));

    if (depth == 2 && g_str_equal (element_name, "schema")) {
        /* Remember definitions even when no keys were exposed. */
        if (data->schema_id != NULL) {
            ensure_exposed_keys (data->settings, data->schema_id);
        }
        g_clear_pointer (&data->schema_id, g_free);
    } else if (depth == 3 && g_str_equal (element_name, "key")) {
        add_exposed_key (data);
        clear_key_data (data);
    }
}

static const GMarkupParser markup_parser = {
    .start_element = start_element_cb,
    .end_element = end_element_cb,
};

static void
parse_schema_file (const char *path,
                   const char *strategy,
                   GHashTable *settings)
{
    g_autoptr (GError) error = NULL;
    g_autofree char *contents = NULL;
    g_autoptr (GMarkupParseContext) context = NULL;
    g_autoptr (GHashTable) file_settings = NULL;
    GHashTableIter iter;
    gpointer schema_id;
    gpointer file_keys;
    ParserData data = { 0 };
    gsize length;
    gboolean success;

    if (!g_file_get_contents (path, &contents, &length, &error)) {
        g_warning ("Failed to read schema file '%s': %s", path, error->message);
        return;
    }

    file_settings = exposed_settings_new ();
    data.target_strategy = strategy;
    data.settings = file_settings;
    context = g_markup_parse_context_new (&markup_parser, 0, &data, NULL);
    success = g_markup_parse_context_parse (context, contents, length, &error) &&
              g_markup_parse_context_end_parse (context, &error);

    clear_parser_data (&data);

    if (!success) {
        g_warning ("Failed to parse schema file '%s': %s", path, error->message);
        return;
    }

    g_hash_table_iter_init (&iter, file_settings);
    while (g_hash_table_iter_next (&iter, &schema_id, &file_keys)) {
        if (((GPtrArray *) file_keys)->len == 0) {
            g_hash_table_remove (settings, schema_id);
        } else {
            g_hash_table_iter_steal (&iter);
            g_hash_table_replace (settings, schema_id, file_keys);
        }
    }
}

static void
scan_schema_dir (const char *path,
                 const char *strategy,
                 GHashTable *settings)
{
    g_autoptr (GDir) dir = NULL;
    g_autoptr (GPtrArray) filenames = NULL;
    const char *filename;

    dir = g_dir_open (path, 0, NULL);
    if (dir == NULL) {
        return;
    }

    filenames = g_ptr_array_new_with_free_func (g_free);
    while ((filename = g_dir_read_name (dir)) != NULL) {
        if (g_str_has_suffix (filename, ".gschema.xml")) {
            g_ptr_array_add (filenames, g_strdup (filename));
        }
    }

    g_ptr_array_sort_values (filenames, (GCompareFunc) g_strcmp0);
    /* Walk backwards so earlier filenames are parsed last and take precedence. */
    for (size_t i = filenames->len; i > 0; i--) {
        g_autofree char *schema_path = NULL;

        schema_path = g_build_filename (path, g_ptr_array_index (filenames, i - 1), NULL);
        parse_schema_file (schema_path, strategy, settings);
    }
}

static void
gdm_lss_parser_class_init (GdmLssParserClass *klass)
{
}

static void
gdm_lss_parser_init (GdmLssParser *self)
{
}

/**
 * gdm_lss_parser_new:
 *
 * Creates a stateless parser for login screen settings annotations.
 *
 * Returns: (transfer full): a new #GdmLssParser
 */
GdmLssParser *
gdm_lss_parser_new (void)
{
    return g_object_new (GDM_TYPE_LSS_PARSER, NULL);
}

/**
 * gdm_lss_parser_get_exposed_settings:
 * @self: the parser
 * @strategy: the exposure strategy ("user" or "merge")
 *
 * Scans schema XML in the system data directories on each call. User data
 * directories are never scanned. Lower-priority definitions are parsed first
 * and replaced by higher-priority definitions, including definitions without
 * exposed keys. Earlier filenames take precedence within each directory.
 * Unreadable or malformed files are skipped with a warning.
 *
 * Exposures must have a single annotation with a known strategy and refer to
 * an installed key in a non-relocatable schema. The merge strategy additionally
 * requires a boolean, numeric, or basic-array type. Invalid exposures are
 * skipped with a warning.
 *
 * Each schema ID maps to a #GPtrArray of #GdmLssExposedKey. Unref the returned
 * table to free the schema IDs, key arrays, key names and optional max values.
 *
 * Returns: (transfer full) (element-type utf8 GPtrArray): exposed keys grouped
 *   by schema
 */
GHashTable *
gdm_lss_parser_get_exposed_settings (GdmLssParser *self,
                                     const char   *strategy)
{
    GHashTable *settings;
    const char * const *data_dirs;

    g_return_val_if_fail (GDM_IS_LSS_PARSER (self), NULL);
    g_return_val_if_fail (strategy != NULL, NULL);

    settings = exposed_settings_new ();
    data_dirs = g_get_system_data_dirs ();

    /* XDG lists highest priority first; walk backwards so it is parsed last. */
    for (size_t i = g_strv_length ((GStrv) data_dirs); i > 0; i--) {
        g_autofree char *schema_dir = NULL;

        schema_dir = g_build_filename (data_dirs[i - 1], "glib-2.0", "schemas", NULL);
        scan_schema_dir (schema_dir, strategy, settings);
    }

    return settings;
}
