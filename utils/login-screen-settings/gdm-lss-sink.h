/* -*- Mode: C; tab-width: 4; indent-tabs-mode: nil; c-basic-offset: 4 -*-
 *
 * SPDX-FileCopyrightText: 2026 Red Hat, Inc.
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#pragma once

#include <gio/gio.h>

G_BEGIN_DECLS

#define GDM_TYPE_LSS_SINK (gdm_lss_sink_get_type ())
G_DECLARE_DERIVABLE_TYPE (GdmLssSink, gdm_lss_sink, GDM, LSS_SINK, GObject)

struct _GdmLssSinkClass {
    GObjectClass parent_class;

    gboolean (*write) (GdmLssSink   *self,
                       GPtrArray    *payloads,
                       GCancellable *cancellable,
                       GError      **error);
};

gboolean gdm_lss_sink_write (GdmLssSink   *self,
                             GCancellable *cancellable,
                             GError      **error);

G_END_DECLS
