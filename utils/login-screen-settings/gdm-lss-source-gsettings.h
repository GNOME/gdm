/* -*- Mode: C; tab-width: 4; indent-tabs-mode: nil; c-basic-offset: 4 -*-
 *
 * SPDX-FileCopyrightText: 2026 Red Hat, Inc.
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#pragma once

#include <sys/types.h>

#include "gdm-lss-source.h"

G_BEGIN_DECLS

#define GDM_TYPE_LSS_SOURCE_GSETTINGS (gdm_lss_source_gsettings_get_type ())
G_DECLARE_DERIVABLE_TYPE (GdmLssSourceGSettings, gdm_lss_source_gsettings,
                          GDM, LSS_SOURCE_GSETTINGS, GdmLssSource)

struct _GdmLssSourceGSettingsClass {
    GdmLssSourceClass parent_class;
};

GVariant * gdm_lss_source_gsettings_validate (GdmLssSourceGSettings *self,
                                              uid_t                  uid,
                                              GVariant              *payload);

GHashTable * gdm_lss_source_gsettings_get_exposed_settings (GdmLssSourceGSettings *self);

G_END_DECLS
