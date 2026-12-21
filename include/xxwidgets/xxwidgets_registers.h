/* Copyright (c) 2026 hors<horsicq@gmail.com>. SPDX-License-Identifier: MIT */
#ifndef XXWIDGETS_REGISTERS_H
#define XXWIDGETS_REGISTERS_H
#include "xxwidgets/xxwidgets_debugger_tables.h"
#ifdef __cplusplus
extern "C" {
#endif

/* Independently owned table. Populate via xxwidgets_debugger_registers_set_rows
 * and release with xxwidgets_widget_destroy. Selection uses an exact match
 * and returns UNAVAILABLE without moving the cursor when no row matches. */
XXWIDGETS_API xxwidgets_status xxwidgets_registers_create(xxwidgets_widget *owner, xxwidgets_rect bounds, xxwidgets_widget **out);
XXWIDGETS_API xxwidgets_status xxwidgets_registers_select(xxwidgets_widget *table, const char *name);

#ifdef __cplusplus
}
#endif
#endif
