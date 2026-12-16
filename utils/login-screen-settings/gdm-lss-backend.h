/* -*- Mode: C; tab-width: 4; indent-tabs-mode: nil; c-basic-offset: 4 -*-
 *
 * SPDX-FileCopyrightText: 2026 Red Hat, Inc.
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#pragma once

#include "gdm-lss-source.h"

G_BEGIN_DECLS

#define GDM_LSS_BACKEND_MAX_PAYLOAD_SIZE (1024 * 1024)
#define GDM_LSS_UID_NOBODY ((uid_t) 65534)

#define GDM_TYPE_LSS_BACKEND (gdm_lss_backend_get_type ())
G_DECLARE_DERIVABLE_TYPE (GdmLssBackend, gdm_lss_backend, GDM, LSS_BACKEND, GObject)

struct _GdmLssBackendClass {
    GObjectClass parent_class;

    GVariant *(*fetch) (GdmLssBackend  *self,
                        GdmLssSource   *source,
                        GCancellable   *cancellable,
                        GError        **error);
};

uid_t gdm_lss_backend_get_uid (GdmLssBackend *self);

GVariant * gdm_lss_backend_fetch (GdmLssBackend  *self,
                                  GdmLssSource   *source,
                                  GCancellable   *cancellable,
                                  GError        **error);

GdmLssBackend * gdm_lss_backend_new_for_uid (uid_t          uid,
                                             GCancellable  *cancellable,
                                             GError       **error);

GArray * gdm_lss_backend_list_all_uids (GCancellable  *cancellable,
                                        GError       **error);

GPtrArray * gdm_lss_backend_new_for_all_users (GCancellable  *cancellable,
                                               GError       **error);

G_END_DECLS
