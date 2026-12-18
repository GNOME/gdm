/* -*- Mode: C; tab-width: 4; indent-tabs-mode: nil; c-basic-offset: 4 -*-
 *
 * SPDX-FileCopyrightText: 2026 Red Hat, Inc.
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#pragma once

#include <gio/gio.h>
#include <sys/types.h>

G_BEGIN_DECLS

#define GDM_TYPE_LSS_SYNCHRONIZER (gdm_lss_synchronizer_get_type ())
G_DECLARE_FINAL_TYPE (GdmLssSynchronizer, gdm_lss_synchronizer, GDM, LSS_SYNCHRONIZER, GObject)

GdmLssSynchronizer * gdm_lss_synchronizer_new (void);

void gdm_lss_synchronizer_request (GdmLssSynchronizer *self,
                                   uid_t               uid);

void gdm_lss_synchronizer_stop (GdmLssSynchronizer *self);

G_END_DECLS
