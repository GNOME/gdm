/* -*- Mode: C; tab-width: 4; indent-tabs-mode: nil; c-basic-offset: 4 -*-
 *
 * SPDX-FileCopyrightText: 2026 Red Hat, Inc.
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "config.h"

#include "gdm-lss-service.h"
#include "gdm-lss-synchronizer.h"

#define BUS_NAME "org.gnome.DisplayManager.LoginScreenSettings"
#define IDLE_TIMEOUT 10

typedef struct {
    GMainLoop *loop;
    GdmLssService *service;
    GdmLssSynchronizer *synchronizer;
    guint owner_id;
    guint idle_id;
    gboolean stopping;
    int exit_status;
} State;

static void
on_idle_timeout (gpointer user_data)
{
    State *state = user_data;

    state->idle_id = 0;
    g_main_loop_quit (state->loop);
}

static void
update_idle (State *state)
{
    gboolean service_busy;
    gboolean synchronizer_busy;

    g_clear_handle_id (&state->idle_id, g_source_remove);

    g_object_get (state->service, "busy", &service_busy, NULL);
    g_object_get (state->synchronizer, "busy", &synchronizer_busy, NULL);
    if (service_busy || synchronizer_busy) {
        return;
    }

    if (state->stopping) {
        g_main_loop_quit (state->loop);
        return;
    }

    state->idle_id = g_timeout_add_seconds_once (IDLE_TIMEOUT, on_idle_timeout, state);
}

static void
on_busy_changed (GObject    *object,
                 GParamSpec *pspec,
                 State      *state)
{
    update_idle (state);
}

static void
on_sync_requested (GdmLssService *service,
                   guint          uid,
                   State         *state)
{
    if (!state->stopping) {
        gdm_lss_synchronizer_request (state->synchronizer, (uid_t) uid);
        update_idle (state);
    }
}

static void
stop (State *state)
{
    state->stopping = TRUE;
    gdm_lss_service_stop (state->service);
    gdm_lss_synchronizer_stop (state->synchronizer);
    update_idle (state);
}

static void
state_free (State *state)
{
    g_clear_handle_id (&state->owner_id, g_bus_unown_name);
    stop (state);
    g_clear_object (&state->service);
    g_clear_object (&state->synchronizer);
    g_clear_pointer (&state->loop, g_main_loop_unref);
    g_free (state);
}

G_DEFINE_AUTOPTR_CLEANUP_FUNC (State, state_free)

static void
on_bus_acquired (GDBusConnection *connection,
                 const char      *name,
                 gpointer         user_data)
{
    State *state = user_data;
    g_autoptr (GError) error = NULL;

    /* Let name-lost cancel and drain work instead of terminating immediately. */
    g_dbus_connection_set_exit_on_close (connection, FALSE);

    if (!gdm_lss_service_start (state->service, connection, &error)) {
        g_warning ("Cannot start login screen settings service: %s", error->message);
        state->exit_status = 1;
        stop (state);
    }
}

static void
on_name_lost (GDBusConnection *connection,
              const char      *name,
              gpointer         user_data)
{
    State *state = user_data;

    g_warning ("Lost D-Bus name %s", name);
    state->exit_status = 1;
    stop (state);
}

int
main (int    argc,
      char **argv)
{
    g_autoptr (State) state = NULL;

    state = g_new0 (State, 1);
    state->loop = g_main_loop_new (NULL, FALSE);
    state->service = gdm_lss_service_new ();
    state->synchronizer = gdm_lss_synchronizer_new ();

    g_signal_connect (state->service, "sync-requested",
                      G_CALLBACK (on_sync_requested), state);
    g_signal_connect (state->service, "notify::busy",
                      G_CALLBACK (on_busy_changed), state);
    g_signal_connect (state->synchronizer, "notify::busy",
                      G_CALLBACK (on_busy_changed), state);

    state->owner_id = g_bus_own_name (G_BUS_TYPE_SYSTEM,
                                      BUS_NAME,
                                      G_BUS_NAME_OWNER_FLAGS_NONE,
                                      on_bus_acquired,
                                      NULL,
                                      on_name_lost,
                                      state,
                                      NULL);
    update_idle (state);
    g_main_loop_run (state->loop);

    return state->exit_status;
}
