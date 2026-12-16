/* -*- Mode: C; tab-width: 4; indent-tabs-mode: nil; c-basic-offset: 4 -*-
 *
 * SPDX-FileCopyrightText: 2026 Red Hat, Inc.
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#pragma once

#include <sys/types.h>

#include "gdm-lss-backend.h"

G_BEGIN_DECLS

#define GDM_TYPE_LSS_BACKEND_ACCOUNTS_SERVICE (gdm_lss_backend_accounts_service_get_type ())
G_DECLARE_FINAL_TYPE (GdmLssBackendAccountsService, gdm_lss_backend_accounts_service,
                      GDM, LSS_BACKEND_ACCOUNTS_SERVICE, GdmLssBackend)

GdmLssBackendAccountsService * gdm_lss_backend_accounts_service_new_for_uid (uid_t          uid,
                                                                             GCancellable  *cancellable,
                                                                             GError       **error);

GArray * gdm_lss_backend_accounts_service_list_uids (GCancellable  *cancellable,
                                                     GError       **error);

G_END_DECLS
