/* -*- Mode: C; tab-width: 4; indent-tabs-mode: nil; c-basic-offset: 4 -*-
 *
 * SPDX-FileCopyrightText: 2026 Red Hat, Inc.
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#pragma once

#include "gdm-lss-backend.h"
#include "gdm-lss-source-gsettings.h"

G_BEGIN_DECLS

#define GDM_TYPE_LSS_SOURCE_USER (gdm_lss_source_user_get_type ())
G_DECLARE_FINAL_TYPE (GdmLssSourceUser, gdm_lss_source_user,
                      GDM, LSS_SOURCE_USER, GdmLssSourceGSettings)

GdmLssSourceUser * gdm_lss_source_user_new (GdmLssBackend *backend,
                                            GHashTable    *exposed_settings);

G_END_DECLS
