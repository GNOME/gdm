/* -*- Mode: C; tab-width: 4; indent-tabs-mode: nil; c-basic-offset: 4 -*-
 *
 * SPDX-FileCopyrightText: 2026 Red Hat, Inc.
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#pragma once

#include "gdm-lss-sink.h"
#include "gdm-lss-source.h"

G_BEGIN_DECLS

#define GDM_TYPE_LSS_SINK_DCONF (gdm_lss_sink_dconf_get_type ())
G_DECLARE_FINAL_TYPE (GdmLssSinkDconf, gdm_lss_sink_dconf,
                      GDM, LSS_SINK_DCONF, GdmLssSink)

GdmLssSink * gdm_lss_sink_dconf_new (GdmLssSource *user,
                                     GdmLssSource *merge);

G_END_DECLS
