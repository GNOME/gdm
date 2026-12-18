/* -*- Mode: C; tab-width: 4; indent-tabs-mode: nil; c-basic-offset: 4 -*-
 *
 * SPDX-FileCopyrightText: 2026 Red Hat, Inc.
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#pragma once

#include "gdm-lss-backend.h"
#include "gdm-lss-source.h"

G_BEGIN_DECLS

#define GDM_TYPE_LSS_SOURCE_FILE (gdm_lss_source_file_get_type ())
G_DECLARE_DERIVABLE_TYPE (GdmLssSourceFile, gdm_lss_source_file,
                          GDM, LSS_SOURCE_FILE, GdmLssSource)

struct _GdmLssSourceFileClass {
    GdmLssSourceClass parent_class;
};

#define GDM_TYPE_LSS_SOURCE_MONITORS (gdm_lss_source_monitors_get_type ())
G_DECLARE_FINAL_TYPE (GdmLssSourceMonitors, gdm_lss_source_monitors,
                      GDM, LSS_SOURCE_MONITORS, GdmLssSourceFile)

GdmLssSourceMonitors * gdm_lss_source_monitors_new (GdmLssBackend *backend);

G_END_DECLS
