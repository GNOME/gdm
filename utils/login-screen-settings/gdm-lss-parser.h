/* -*- Mode: C; tab-width: 4; indent-tabs-mode: nil; c-basic-offset: 4 -*-
 *
 * SPDX-FileCopyrightText: 2026 Red Hat, Inc.
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#pragma once

#include <glib-object.h>

G_BEGIN_DECLS

typedef struct {
    char *name;
    GVariant *max;
} GdmLssExposedKey;

#define GDM_TYPE_LSS_PARSER (gdm_lss_parser_get_type ())
G_DECLARE_FINAL_TYPE (GdmLssParser, gdm_lss_parser, GDM, LSS_PARSER, GObject)

GdmLssParser * gdm_lss_parser_new (void);

GHashTable * gdm_lss_parser_get_exposed_settings (GdmLssParser *self,
                                                  const char   *strategy);

G_END_DECLS
