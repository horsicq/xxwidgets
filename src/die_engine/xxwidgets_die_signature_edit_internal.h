/* Copyright (c) 2026 hors<horsicq@gmail.com>. SPDX-License-Identifier: MIT */
#ifndef XXWIDGETS_DIE_SIGNATURE_EDIT_INTERNAL_H
#define XXWIDGETS_DIE_SIGNATURE_EDIT_INTERNAL_H
#include "xxwidgets/die_engine/xxwidgets_die_signature_edit.h"
#include "../codeview/xxwidgets_codeview_internal.h"
/* The editor is a code view: backends draw and feed it through the
 * xxwidgets_codeview_* calls of codeview/xxwidgets_codeview_internal.h.
 * This sets up its model (edit mode, JavaScript highlighter, editor colors). */
xxwidgets_status xxwidgets_die_edit_init(xxwidgets_widget *);
#endif
