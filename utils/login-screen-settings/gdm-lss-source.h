/* -*- Mode: C; tab-width: 4; indent-tabs-mode: nil; c-basic-offset: 4 -*-
 *
 * SPDX-FileCopyrightText: 2026 Red Hat, Inc.
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#pragma once

#include <gio/gio.h>

G_BEGIN_DECLS

#define GDM_TYPE_LSS_SOURCE (gdm_lss_source_get_type ())
G_DECLARE_DERIVABLE_TYPE (GdmLssSource, gdm_lss_source, GDM, LSS_SOURCE, GObject)

struct _GdmLssSourceClass {
    GObjectClass parent_class;

    GVariant *(*fetch) (GdmLssSource  *self,
                        GCancellable  *cancellable,
                        GError       **error);
};

GVariant * gdm_lss_source_fetch (GdmLssSource  *self,
                                 GCancellable  *cancellable,
                                 GError       **error);

G_END_DECLS
