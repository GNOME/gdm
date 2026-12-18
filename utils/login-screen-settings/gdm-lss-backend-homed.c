/* -*- Mode: C; tab-width: 4; indent-tabs-mode: nil; c-basic-offset: 4 -*-
 *
 * SPDX-FileCopyrightText: 2026 Red Hat, Inc.
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "config.h"

#include <errno.h>
#include <fcntl.h>
#include <gio/gunixinputstream.h>
#include <glib/gstdio.h>
#include <json-glib/json-glib.h>
#include <string.h>
#include <sys/stat.h>
#include <systemd/sd-id128.h>
#include <unistd.h>

#include "gdm-lss-backend-homed.h"

#include "gdm-lss-source-file.h"
#include "gdm-lss-source-merge.h"
#include "gdm-lss-source-user.h"

#define HOMED_BUS_NAME "org.freedesktop.home1"
#define HOMED_MANAGER_PATH "/org/freedesktop/home1"
#define HOMED_MANAGER_IFACE "org.freedesktop.home1.Manager"

#define UID_INVALID ((uid_t) -1)

struct _GdmLssBackendHomed {
    GdmLssBackend parent_instance;

    GDBusConnection *connection;
};

G_DEFINE_TYPE (GdmLssBackendHomed, gdm_lss_backend_homed, GDM_TYPE_LSS_BACKEND)

static const struct {
    GType (*type) (void);
    const char *filename;
    gboolean raw;
} names[] = {
    { gdm_lss_source_user_get_type, "gsd-lss-user-settings", FALSE },
    { gdm_lss_source_merge_get_type, "gsd-lss-merge-settings", FALSE },
    { gdm_lss_source_monitors_get_type, "gsd-lss-monitors.xml", TRUE },
    { NULL, NULL, FALSE },
};

static GVariant *
get_record (GDBusConnection  *connection,
            uid_t             uid,
            GCancellable     *cancellable,
            GError          **error)
{
    return g_dbus_connection_call_sync (connection,
                                        HOMED_BUS_NAME,
                                        HOMED_MANAGER_PATH,
                                        HOMED_MANAGER_IFACE,
                                        "GetUserRecordByUID",
                                        g_variant_new ("(u)", (uint32_t) uid),
                                        G_VARIANT_TYPE ("(sbo)"),
                                        G_DBUS_CALL_FLAGS_NONE,
                                        -1,
                                        cancellable,
                                        error);
}

static JsonObject *
get_object_member (JsonObject  *object,
                   const char  *name,
                   GError     **error)
{
    JsonNode *node;

    node = json_object_get_member (object, name);
    if (node == NULL || !JSON_NODE_HOLDS_OBJECT (node)) {
        g_set_error (error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
                     "Homed record member '%s' is not an object", name);
        return NULL;
    }

    return json_node_get_object (node);
}

static const char *
get_string_member (JsonObject  *object,
                   const char  *name,
                   GError     **error)
{
    JsonNode *node;

    node = json_object_get_member (object, name);
    if (node == NULL || json_node_get_value_type (node) != G_TYPE_STRING) {
        g_set_error (error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
                     "Homed record member '%s' is not a string", name);
        return NULL;
    }

    return json_node_get_string (node);
}

static char *
get_blob_directory (JsonNode  *root,
                    GError   **error)
{
    JsonObject *record;
    JsonObject *binding;
    const char *blob_directory;
    sd_id128_t machine_id;
    char machine_id_string[SD_ID128_STRING_MAX];
    int ret;

    ret = sd_id128_get_machine (&machine_id);
    if (ret < 0) {
        g_set_error (error, G_IO_ERROR, g_io_error_from_errno (-ret),
                     "Cannot get the machine ID: %s", g_strerror (-ret));
        return NULL;
    }

    sd_id128_to_string (machine_id, machine_id_string);

    record = json_node_get_object (root);
    binding = get_object_member (record, "binding", error);
    if (binding == NULL) {
        return NULL;
    }

    binding = get_object_member (binding, machine_id_string, error);
    if (binding == NULL) {
        return NULL;
    }

    blob_directory = get_string_member (binding, "blobDirectory", error);
    if (blob_directory == NULL) {
        return NULL;
    }

    if (!g_path_is_absolute (blob_directory)) {
        g_set_error_literal (error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
                             "The homed blob directory is not an absolute path");
        return NULL;
    }

    return g_strdup (blob_directory);
}

static JsonNode *
get_json_record (GdmLssBackendHomed  *self,
                 GCancellable        *cancellable,
                 GError             **error)
{
    g_autoptr (GVariant) reply = NULL;
    g_autoptr (JsonParser) parser = NULL;
    const char *json;
    const char *path;
    gboolean incomplete;
    JsonNode *root;
    uid_t uid;

    uid = gdm_lss_backend_get_uid (GDM_LSS_BACKEND (self));
    reply = get_record (self->connection, uid, cancellable, error);
    if (reply == NULL) {
        return NULL;
    }

    g_variant_get (reply, "(&sb&o)", &json, &incomplete, &path);
    if (incomplete) {
        g_set_error_literal (error, G_IO_ERROR, G_IO_ERROR_PERMISSION_DENIED,
                             "Homed returned an incomplete user record");
        return NULL;
    }

    parser = json_parser_new ();
    if (!json_parser_load_from_data (parser, json, -1, error)) {
        return NULL;
    }

    root = json_parser_get_root (parser);
    if (root == NULL || !JSON_NODE_HOLDS_OBJECT (root)) {
        g_set_error_literal (error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
                             "The homed user record is not a JSON object");
        return NULL;
    }

    return json_node_copy (root);
}

static GVariant *
read_blob (const char    *path,
           gboolean       raw,
           GCancellable  *cancellable,
           GError       **error)
{
    g_autoptr (GInputStream) stream = NULL;
    g_autofree char *contents = NULL;
    g_autofd int fd = -1;
    struct stat statbuf;
    gsize length;

    if (g_cancellable_set_error_if_cancelled (cancellable, error)) {
        return NULL;
    }

    /* Do not follow symlinks or block opening a non-regular file. */
    fd = open (path, O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK);
    if (fd < 0) {
        /* ENOENT maps to G_IO_ERROR_NOT_FOUND for a missing blob. */
        g_set_error (error, G_IO_ERROR, g_io_error_from_errno (errno),
                     "Cannot open homed blob '%s': %s", path, g_strerror (errno));
        return NULL;
    }

    if (fstat (fd, &statbuf) < 0) {
        g_set_error (error, G_IO_ERROR, g_io_error_from_errno (errno),
                     "Cannot stat homed blob '%s': %s", path, g_strerror (errno));
        return NULL;
    }

    if (!S_ISREG (statbuf.st_mode)) {
        g_set_error (error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
                     "Homed blob '%s' is not a regular file", path);
        return NULL;
    }

    if (statbuf.st_size > GDM_LSS_BACKEND_MAX_PAYLOAD_SIZE) {
        g_set_error_literal (error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
                             "Stored login screen settings blob exceeds 1 MiB");
        return NULL;
    }

    /* Leave room for the text terminator. */
    contents = g_malloc (GDM_LSS_BACKEND_MAX_PAYLOAD_SIZE + 1);
    stream = g_unix_input_stream_new (g_steal_fd (&fd), TRUE);
    if (!g_input_stream_read_all (stream, contents,
                                  GDM_LSS_BACKEND_MAX_PAYLOAD_SIZE,
                                  &length, cancellable, error)) {
        return NULL;
    }

    if (raw) {
        return g_variant_new_fixed_array (G_VARIANT_TYPE_BYTE, contents, length, 1);
    }

    contents[length] = '\0';
    /* g_variant_parse() stops at NUL even with a limit, hiding trailing data. */
    if (memchr (contents, '\0', length) != NULL) {
        g_set_error_literal (error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
                             "Stored login screen settings text contains a NUL byte");
        return NULL;
    }

    return g_variant_parse (G_VARIANT_TYPE ("a{sa{sv}}"),
                            contents, contents + length, NULL, error);
}

static GVariant *
gdm_lss_backend_homed_fetch (GdmLssBackend  *backend,
                             GdmLssSource   *source,
                             GCancellable   *cancellable,
                             GError        **error)
{
    GdmLssBackendHomed *self = GDM_LSS_BACKEND_HOMED (backend);
    const char *filename = NULL;
    gboolean raw = FALSE;
    g_autoptr (JsonNode) root = NULL;
    g_autofree char *directory = NULL;
    g_autofree char *path = NULL;
    size_t i;

    for (i = 0; names[i].type != NULL; i++) {
        if (g_type_is_a (G_OBJECT_TYPE (source), names[i].type ())) {
            filename = names[i].filename;
            raw = names[i].raw;
            break;
        }
    }

    if (filename == NULL) {
        g_set_error (error, G_IO_ERROR, G_IO_ERROR_NOT_SUPPORTED,
                     "Unsupported login screen settings source: %s",
                     G_OBJECT_TYPE_NAME (source));
        return NULL;
    }

    root = get_json_record (self, cancellable, error);
    if (root == NULL) {
        return NULL;
    }

    directory = get_blob_directory (root, error);
    if (directory == NULL) {
        return NULL;
    }

    path = g_build_filename (directory, filename, NULL);
    return read_blob (path, raw, cancellable, error);
}

static void
gdm_lss_backend_homed_dispose (GObject *object)
{
    GdmLssBackendHomed *self;

    self = GDM_LSS_BACKEND_HOMED (object);
    g_clear_object (&self->connection);

    G_OBJECT_CLASS (gdm_lss_backend_homed_parent_class)->dispose (object);
}

static void
gdm_lss_backend_homed_class_init (GdmLssBackendHomedClass *klass)
{
    GObjectClass *object_class;
    GdmLssBackendClass *backend_class;

    object_class = G_OBJECT_CLASS (klass);
    backend_class = GDM_LSS_BACKEND_CLASS (klass);

    object_class->dispose = gdm_lss_backend_homed_dispose;
    backend_class->fetch = gdm_lss_backend_homed_fetch;
}

static void
gdm_lss_backend_homed_init (GdmLssBackendHomed *self)
{
}

/**
 * gdm_lss_backend_homed_new_for_uid:
 * @uid: user whose published login screen settings are to be fetched
 * @cancellable: (nullable): a #GCancellable, or %NULL
 * @error: return location for a #GError, or %NULL
 *
 * Creates a backend if GetUserRecordByUID confirms that homed manages @uid.
 * Only the connection and UID are retained; fetch reads the record again to
 * obtain the current machine's blob directory. D-Bus errors propagate unchanged
 * so the resolver can distinguish an unmanaged user from other failures.
 *
 * Returns: (transfer full) (nullable): the backend, or %NULL on error
 */
GdmLssBackendHomed *
gdm_lss_backend_homed_new_for_uid (uid_t          uid,
                                   GCancellable  *cancellable,
                                   GError       **error)
{
    g_autoptr (GdmLssBackendHomed) self = NULL;
    g_autoptr (GDBusConnection) connection = NULL;
    g_autoptr (GVariant) reply = NULL;

    g_return_val_if_fail (cancellable == NULL || G_IS_CANCELLABLE (cancellable), NULL);
    g_return_val_if_fail (error == NULL || *error == NULL, NULL);

    if (g_cancellable_set_error_if_cancelled (cancellable, error)) {
        return NULL;
    }

    connection = g_bus_get_sync (G_BUS_TYPE_SYSTEM, cancellable, error);
    if (connection == NULL) {
        return NULL;
    }

    reply = get_record (connection, uid, cancellable, error);
    if (reply == NULL) {
        return NULL;
    }

    self = g_object_new (GDM_TYPE_LSS_BACKEND_HOMED,
                         "uid", (uint32_t) uid,
                         NULL);
    self->connection = g_steal_pointer (&connection);

    return g_steal_pointer (&self);
}

static GVariant *
list_homes (GDBusConnection  *connection,
            GCancellable     *cancellable,
            GError          **error)
{
    g_autoptr (GVariant) reply = NULL;

    reply = g_dbus_connection_call_sync (connection,
                                         HOMED_BUS_NAME,
                                         HOMED_MANAGER_PATH,
                                         HOMED_MANAGER_IFACE,
                                         "ListHomes",
                                         NULL,
                                         G_VARIANT_TYPE ("(a(susussso))"),
                                         G_DBUS_CALL_FLAGS_NONE,
                                         -1,
                                         cancellable,
                                         error);
    if (reply == NULL) {
        return NULL;
    }

    return g_variant_get_child_value (reply, 0);
}

static GArray *
homes_to_uids (GVariant *homes)
{
    g_autoptr (GArray) uids = NULL;
    GVariantIter iter;
    GVariant *entry;

    uids = g_array_new (FALSE, FALSE, sizeof (uid_t));
    /* a(susussso): user name, UID, state, GID, real name, home directory, shell, object path. */
    g_variant_iter_init (&iter, homes);
    while ((entry = g_variant_iter_next_value (&iter)) != NULL) {
        uint32_t value_uid;
        uid_t uid;

        g_variant_get_child (entry, 1, "u", &value_uid);
        g_variant_unref (entry);

        uid = (uid_t) value_uid;
        if (uid == UID_INVALID) {
            g_warning ("Homed UID is invalid: %u", value_uid);
            continue;
        }

        g_array_append_val (uids, uid);
    }

    return g_steal_pointer (&uids);
}

/**
 * gdm_lss_backend_homed_list_uids:
 * @cancellable: (nullable): a #GCancellable, or %NULL
 * @error: return location for a #GError, or %NULL
 *
 * Lists the UIDs managed by homed using ListHomes.
 *
 * Returns: (transfer full) (element-type uid_t) (nullable): an array of UIDs,
 *   possibly empty, or %NULL on error
 */
GArray *
gdm_lss_backend_homed_list_uids (GCancellable  *cancellable,
                                 GError       **error)
{
    g_autoptr (GDBusConnection) connection = NULL;
    g_autoptr (GVariant) homes = NULL;

    g_return_val_if_fail (cancellable == NULL || G_IS_CANCELLABLE (cancellable), NULL);
    g_return_val_if_fail (error == NULL || *error == NULL, NULL);

    if (g_cancellable_set_error_if_cancelled (cancellable, error)) {
        return NULL;
    }

    connection = g_bus_get_sync (G_BUS_TYPE_SYSTEM, cancellable, error);
    if (connection == NULL) {
        return NULL;
    }

    homes = list_homes (connection, cancellable, error);
    if (homes == NULL) {
        return NULL;
    }

    return homes_to_uids (homes);
}
