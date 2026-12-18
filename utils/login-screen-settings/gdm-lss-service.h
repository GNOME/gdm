/* -*- Mode: C; tab-width: 4; indent-tabs-mode: nil; c-basic-offset: 4 -*-
 *
 * SPDX-FileCopyrightText: 2026 Red Hat, Inc.
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#pragma once

#include <gio/gio.h>

G_BEGIN_DECLS

#define GDM_TYPE_LSS_SERVICE (gdm_lss_service_get_type ())
G_DECLARE_FINAL_TYPE (GdmLssService, gdm_lss_service, GDM, LSS_SERVICE, GObject)

GdmLssService * gdm_lss_service_new (void);

gboolean gdm_lss_service_start (GdmLssService    *self,
                                GDBusConnection  *connection,
                                GError          **error);

void gdm_lss_service_stop (GdmLssService *self);

G_END_DECLS
