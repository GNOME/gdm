/* -*- Mode: C; tab-width: 4; indent-tabs-mode: nil; c-basic-offset: 4 -*-
 *
 * SPDX-FileCopyrightText: 2026 Red Hat, Inc.
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "config.h"

#include "gdm-lss-synchronizer.h"

#include "gdm-lss-backend.h"
#include "gdm-lss-parser.h"
#include "gdm-lss-sink-dconf.h"
#include "gdm-lss-sink-file.h"
#include "gdm-lss-source-file.h"
#include "gdm-lss-source-merge.h"
#include "gdm-lss-source-user.h"

/**
 * GdmLssSynchronizer:
 *
 * Applies users' published settings to the login screen, resolving backends
 * and creating the sources and sinks for each synchronization. Runs one
 * synchronization at a time and keeps only the latest pending request.
 * The busy property stays set until all requested synchronization finishes.
 */
struct _GdmLssSynchronizer {
    GObject parent_instance;

    GCancellable *cancellable;
    gboolean busy;
    gboolean stopped;
    gboolean pending;
    uid_t pending_uid;
};

enum {
    PROP_0,
    PROP_BUSY,
    N_PROPS
};

static GParamSpec *props[N_PROPS];

G_DEFINE_TYPE (GdmLssSynchronizer, gdm_lss_synchronizer, G_TYPE_OBJECT)

static void start_sync (GdmLssSynchronizer *self,
                        uid_t               uid);

static void
sync_thread (GTask        *task,
             gpointer      source_object,
             gpointer      task_data,
             GCancellable *cancellable)
{
    g_autoptr (GdmLssBackend) user_backend = NULL;
    g_autoptr (GPtrArray) all_backends = NULL;
    g_autoptr (GdmLssParser) parser = NULL;
    g_autoptr (GHashTable) user_settings = NULL;
    g_autoptr (GHashTable) merge_settings = NULL;
    g_autoptr (GdmLssSourceUser) user = NULL;
    g_autoptr (GdmLssSourceMerge) merge = NULL;
    g_autoptr (GdmLssSourceMonitors) monitors = NULL;
    g_autoptr (GPtrArray) sinks = NULL;
    g_autoptr (GError) error = NULL;
    uid_t uid;

    uid = *(uid_t *) task_data;

    if (g_task_return_error_if_cancelled (task)) {
        return;
    }

    /* Create backends. */
    if (uid != GDM_LSS_UID_NOBODY) {
        user_backend = gdm_lss_backend_new_for_uid (uid, cancellable, &error);
        if (user_backend == NULL) {
            g_task_return_error (task, g_steal_pointer (&error));
            return;
        }
    }

    all_backends = gdm_lss_backend_new_for_all_users (cancellable, &error);
    if (all_backends == NULL) {
        g_task_return_error (task, g_steal_pointer (&error));
        return;
    }

    /* Create sources. */
    parser = gdm_lss_parser_new ();
    user_settings = gdm_lss_parser_get_exposed_settings (parser, "user");
    merge_settings = gdm_lss_parser_get_exposed_settings (parser, "merge");

    user = gdm_lss_source_user_new (user_backend, user_settings);
    merge = gdm_lss_source_merge_new (all_backends, merge_settings);

    /* Create sinks. */
    sinks = g_ptr_array_new_with_free_func (g_object_unref);
    g_ptr_array_add (sinks, gdm_lss_sink_dconf_new (GDM_LSS_SOURCE (user),
                                                    GDM_LSS_SOURCE (merge)));
    /* Leave the system monitor layout untouched when nobody is selected. */
    if (uid != GDM_LSS_UID_NOBODY) {
        monitors = gdm_lss_source_monitors_new (user_backend);
        g_ptr_array_add (sinks, gdm_lss_sink_file_new (GDM_LSS_SOURCE (monitors),
                                                       GDM_LSS_MONITORS_PATH));
    }

    for (size_t i = 0; i < sinks->len; i++) {
        g_autoptr (GError) local_error = NULL;
        GdmLssSink *sink;

        if (g_task_return_error_if_cancelled (task)) {
            return;
        }

        sink = g_ptr_array_index (sinks, i);
        if (!gdm_lss_sink_write (sink, cancellable, &local_error)) {
            if (g_task_return_error_if_cancelled (task)) {
                return;
            }

            g_warning ("Cannot write login screen settings with %s: %s",
                       G_OBJECT_TYPE_NAME (sink), local_error->message);
        }
    }

    g_task_return_boolean (task, TRUE);
}

static void
on_sync_finished (GObject      *source_object,
                  GAsyncResult *result,
                  gpointer      user_data)
{
    GdmLssSynchronizer *self = GDM_LSS_SYNCHRONIZER (source_object);
    g_autoptr (GError) error = NULL;

    if (!g_task_propagate_boolean (G_TASK (result), &error) &&
        !g_error_matches (error, G_IO_ERROR, G_IO_ERROR_CANCELLED)) {
        g_warning ("Cannot synchronize login screen settings: %s", error->message);
    }

    if (self->pending) {
        self->pending = FALSE;
        start_sync (self, self->pending_uid);
        return;
    }

    self->busy = FALSE;
    g_object_notify_by_pspec (G_OBJECT (self), props[PROP_BUSY]);
}

static void
start_sync (GdmLssSynchronizer *self,
            uid_t               uid)
{
    g_autoptr (GTask) task = NULL;
    uid_t *task_uid;

    task_uid = g_new (uid_t, 1);
    *task_uid = uid;

    task = g_task_new (self, self->cancellable, on_sync_finished, NULL);
    g_task_set_task_data (task, task_uid, g_free);
    g_task_run_in_thread (task, sync_thread);
}

static void
gdm_lss_synchronizer_get_property (GObject    *object,
                                   guint       prop_id,
                                   GValue     *value,
                                   GParamSpec *pspec)
{
    GdmLssSynchronizer *self = GDM_LSS_SYNCHRONIZER (object);

    switch (prop_id) {
    case PROP_BUSY:
        g_value_set_boolean (value, self->busy);
        break;
    default:
        G_OBJECT_WARN_INVALID_PROPERTY_ID (object, prop_id, pspec);
        break;
    }
}

static void
gdm_lss_synchronizer_dispose (GObject *object)
{
    GdmLssSynchronizer *self = GDM_LSS_SYNCHRONIZER (object);

    gdm_lss_synchronizer_stop (self);
    g_clear_object (&self->cancellable);

    G_OBJECT_CLASS (gdm_lss_synchronizer_parent_class)->dispose (object);
}

static void
gdm_lss_synchronizer_class_init (GdmLssSynchronizerClass *klass)
{
    GObjectClass *object_class = G_OBJECT_CLASS (klass);

    object_class->get_property = gdm_lss_synchronizer_get_property;
    object_class->dispose = gdm_lss_synchronizer_dispose;

    props[PROP_BUSY] = g_param_spec_boolean ("busy", NULL, NULL, FALSE,
                                             G_PARAM_READABLE | G_PARAM_STATIC_STRINGS);
    g_object_class_install_properties (object_class, N_PROPS, props);
}

static void
gdm_lss_synchronizer_init (GdmLssSynchronizer *self)
{
    self->cancellable = g_cancellable_new ();
}

/**
 * gdm_lss_synchronizer_new:
 *
 * Returns: (transfer full): a synchronizer with no work scheduled
 */
GdmLssSynchronizer *
gdm_lss_synchronizer_new (void)
{
    return g_object_new (GDM_TYPE_LSS_SYNCHRONIZER, NULL);
}

/**
 * gdm_lss_synchronizer_request:
 * @self: the synchronizer
 * @uid: the selected user, or %GDM_LSS_UID_NOBODY for no selected user
 *
 * Starts a sync, or replaces the pending request if one is already running.
 * Call this before gdm_lss_synchronizer_stop().
 * The busy property stays set until both running and pending work finish.
 */
void
gdm_lss_synchronizer_request (GdmLssSynchronizer *self,
                              uid_t               uid)
{
    g_return_if_fail (GDM_IS_LSS_SYNCHRONIZER (self));
    g_return_if_fail (!self->stopped);

    if (self->busy) {
        self->pending = TRUE;
        self->pending_uid = uid;
        return;
    }

    self->busy = TRUE;
    start_sync (self, uid);
    g_object_notify_by_pspec (G_OBJECT (self), props[PROP_BUSY]);
}

/**
 * gdm_lss_synchronizer_stop:
 * @self: the synchronizer
 *
 * Cancels running work and discards the pending request. Call this at shutdown;
 * busy remains set until the running synchronization finishes. Calling this more
 * than once is harmless, but no further requests may be made afterwards.
 */
void
gdm_lss_synchronizer_stop (GdmLssSynchronizer *self)
{
    g_return_if_fail (GDM_IS_LSS_SYNCHRONIZER (self));

    self->stopped = TRUE;
    self->pending = FALSE;
    if (self->cancellable != NULL) {
        g_cancellable_cancel (self->cancellable);
    }
}
