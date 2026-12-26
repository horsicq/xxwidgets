/* Copyright (c) 2026 hors<horsicq@gmail.com>. SPDX-License-Identifier: MIT */
#include "../xxwidgets_internal.h"
#include "../xxwidgets_debugger_columns.h"
#include "xxwidgets/xxwidgets_registers.h"
#include <inttypes.h>
#include <stdio.h>
#include <string.h>

const debugger_descriptor xxwidgets_registers_columns = {sizeof(xxwidgets_debugger_register),
                                                         2,
                                                         {offsetof(xxwidgets_debugger_register, name), offsetof(xxwidgets_debugger_register, value), 0},
                                                         offsetof(xxwidgets_debugger_register, flags),
                                                         4,
                                                         XXWIDGETS_DEBUGGER_CHANGED,
                                                         {"", XXW_N_("Register"), XXW_N_("Value"), XXW_N_("Details"), NULL},
                                                         {1, 8, 18, 22, 0},
                                                         {1, 24, 96, 96, 0}};

const char *xxwidgets_registers_cell(const xxwidgets_debugger_register *row, size_t column) { return column == 1 ? row->name : column == 2 ? row->value : ""; }

xxwidgets_status xxwidgets_registers_create(xxwidgets_widget *owner, xxwidgets_rect bounds, xxwidgets_widget **out)
{
    if (!out)
        return XXWIDGETS_INVALID_ARGUMENT;
    *out = NULL;
    if (!owner || owner->kind != XXWIDGETS_WINDOW)
        return XXWIDGETS_INVALID_ARGUMENT;
    return xxwidgets_widget_create(owner->app, owner, XXWIDGETS_DEBUGGER_REGISTERS, XXW_TR(owner->app, XXW_N_("Registers")), bounds, out);
}

xxwidgets_status xxwidgets_registers_select(xxwidgets_widget *table, const char *name)
{
    if (!table || table->kind != XXWIDGETS_DEBUGGER_REGISTERS || !name || !*name)
        return XXWIDGETS_INVALID_ARGUMENT;
    size_t count = xxwidgets_debugger_registers_count(table);
    for (size_t i = 0; i < count; ++i) {
        xxwidgets_debugger_register row;
        xxwidgets_status status = xxwidgets_debugger_registers_get_row(table, i, &row);
        if (status != XXWIDGETS_OK)
            return status;
        if (row.name && !strcmp(row.name, name))
            return xxwidgets_widget_set_value(table, (int)i);
    }
    return XXWIDGETS_UNAVAILABLE;
}
