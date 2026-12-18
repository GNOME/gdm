/* -*- Mode: C; tab-width: 4; indent-tabs-mode: nil; c-basic-offset: 4 -*-
 *
 * SPDX-FileCopyrightText: 2026 Red Hat, Inc.
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "config.h"

#include <glib/gstdio.h>

#include "gdm-lss-merge.h"
#include "gdm-lss-parser.h"
#include "gdm-lss-sink-file.h"
#include "gdm-lss-source-file.h"

#define SCHEMA_ID "org.gnome.gdm.lss.test"
#define FILE_CONTENTS "<monitors version=\"2\"/>\n"

typedef struct {
    GdmLssBackend parent_instance;
} TestBackend;

typedef struct {
    GdmLssBackendClass parent_class;
} TestBackendClass;

G_DEFINE_TYPE (TestBackend, test_backend, GDM_TYPE_LSS_BACKEND)

static GVariant *
test_backend_fetch (GdmLssBackend  *backend,
                    GdmLssSource   *source,
                    GCancellable   *cancellable,
                    GError        **error)
{
    g_assert_true (GDM_IS_LSS_SOURCE_MONITORS (source));

    return g_variant_new_fixed_array (G_VARIANT_TYPE_BYTE,
                                      FILE_CONTENTS, sizeof (FILE_CONTENTS) - 1, 1);
}

static void
test_backend_class_init (TestBackendClass *klass)
{
    GDM_LSS_BACKEND_CLASS (klass)->fetch = test_backend_fetch;
}

static void
test_backend_init (TestBackend *self)
{
}

static GVariant *
parse_payload (const char *text)
{
    g_autoptr (GError) error = NULL;
    GVariant *payload;

    payload = g_variant_parse (G_VARIANT_TYPE ("a{sa{sv}}"), text,
                               NULL, NULL, &error);
    g_assert_no_error (error);
    g_assert_nonnull (payload);
    return payload;
}

static void
test_parser (void)
{
    g_autoptr (GdmLssParser) parser = NULL;
    g_autoptr (GHashTable) user = NULL;
    g_autoptr (GHashTable) merge = NULL;
    GPtrArray *keys;
    const GdmLssExposedKey *key;

    parser = gdm_lss_parser_new ();
    user = gdm_lss_parser_get_exposed_settings (parser, "user");
    keys = g_hash_table_lookup (user, SCHEMA_ID);
    g_assert_nonnull (keys);
    g_assert_cmpuint (keys->len, ==, 2);
    key = g_ptr_array_index (keys, 0);
    g_assert_cmpstr (key->name, ==, "text");
    key = g_ptr_array_index (keys, 1);
    g_assert_cmpstr (key->name, ==, "level");

    merge = gdm_lss_parser_get_exposed_settings (parser, "merge");
    keys = g_hash_table_lookup (merge, SCHEMA_ID);
    g_assert_nonnull (keys);
    g_assert_cmpuint (keys->len, ==, 2);
    key = g_ptr_array_index (keys, 0);
    g_assert_cmpstr (key->name, ==, "enabled");
    key = g_ptr_array_index (keys, 1);
    g_assert_cmpstr (key->name, ==, "names");
}

static void
test_merge (void)
{
    g_autoptr (GdmLssParser) parser = NULL;
    g_autoptr (GHashTable) settings = NULL;
    g_autoptr (GPtrArray) payloads = NULL;
    g_autoptr (GVariant) merged = NULL;
    g_autoptr (GVariant) expected = NULL;

    parser = gdm_lss_parser_new ();
    settings = gdm_lss_parser_get_exposed_settings (parser, "merge");
    payloads = g_ptr_array_new_with_free_func ((GDestroyNotify) g_variant_unref);
    g_ptr_array_add (payloads, parse_payload ("{'" SCHEMA_ID "': {'enabled': <false>}}"));
    g_ptr_array_add (payloads, parse_payload ("{'" SCHEMA_ID "': {'enabled': <true>}}"));
    merged = gdm_lss_merge (payloads, settings);
    expected = parse_payload ("{'" SCHEMA_ID "': {'enabled': <true>}}");
    g_assert_nonnull (merged);
    g_assert_true (g_variant_equal (merged, expected));
}

static void
test_source (void)
{
    g_autoptr (GdmLssBackend) backend = NULL;
    g_autoptr (GdmLssSourceMonitors) source = NULL;
    g_autoptr (GVariant) payload = NULL;
    g_autoptr (GError) error = NULL;
    gconstpointer bytes;
    gsize size;

    backend = g_object_new (test_backend_get_type (), NULL);
    source = gdm_lss_source_monitors_new (backend);
    payload = gdm_lss_source_fetch (GDM_LSS_SOURCE (source), NULL, &error);
    g_assert_no_error (error);
    g_assert_nonnull (payload);
    g_assert_true (g_variant_is_of_type (payload, G_VARIANT_TYPE ("ay")));
    bytes = g_variant_get_fixed_array (payload, &size, 1);
    g_assert_cmpmem (bytes, size, FILE_CONTENTS, sizeof (FILE_CONTENTS) - 1);
}

static void
test_sink (void)
{
    g_autoptr (GdmLssBackend) backend = NULL;
    g_autoptr (GdmLssSourceMonitors) source = NULL;
    g_autoptr (GdmLssSink) sink = NULL;
    g_autoptr (GError) error = NULL;
    g_autofree char *directory = NULL;
    g_autofree char *path = NULL;
    g_autofree char *contents = NULL;

    directory = g_dir_make_tmp ("gdm-lss-test-XXXXXX", &error);
    g_assert_no_error (error);
    path = g_build_filename (directory, "monitors.xml", NULL);
    backend = g_object_new (test_backend_get_type (), NULL);
    source = gdm_lss_source_monitors_new (backend);
    sink = gdm_lss_sink_file_new (GDM_LSS_SOURCE (source), path);

    g_assert_true (gdm_lss_sink_write (sink, NULL, &error));
    g_assert_no_error (error);
    g_assert_true (g_file_get_contents (path, &contents, NULL, &error));
    g_assert_no_error (error);
    g_assert_cmpstr (contents, ==, FILE_CONTENTS);

    g_assert_cmpint (g_unlink (path), ==, 0);
    g_assert_cmpint (g_rmdir (directory), ==, 0);
}

int
main (int    argc,
      char **argv)
{
    g_test_init (&argc, &argv, NULL);
    g_test_add_func ("/lss/parser", test_parser);
    g_test_add_func ("/lss/merge", test_merge);
    g_test_add_func ("/lss/source", test_source);
    g_test_add_func ("/lss/sink", test_sink);
    return g_test_run ();
}
