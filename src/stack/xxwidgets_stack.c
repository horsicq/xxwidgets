/* Copyright (c) 2026 hors<horsicq@gmail.com>. SPDX-License-Identifier: MIT */
#include "../xxwidgets_internal.h"
#include "../xxwidgets_debugger_columns.h"
#include "xxwidgets/xxwidgets_stack.h"
#include <inttypes.h>
#include <stdio.h>
#include <string.h>

const debugger_descriptor xxwidgets_stack_columns = {sizeof(xxwidgets_debugger_stack_entry),
                                                     2,
                                                     {offsetof(xxwidgets_debugger_stack_entry, value), offsetof(xxwidgets_debugger_stack_entry, comment), 0},
                                                     offsetof(xxwidgets_debugger_stack_entry, flags),
                                                     4,
                                                     XXWIDGETS_DEBUGGER_CURRENT | XXWIDGETS_DEBUGGER_CHANGED,
                                                     {"", XXW_N_("Address"), XXW_N_("Value"), XXW_N_("Comment"), NULL},
                                                     {2, 18, 18, 24, 0},
                                                     {2, 18, 96, 96, 0}};

const char *xxwidgets_stack_cell(const xxwidgets_debugger_stack_entry *row, size_t column, char buffer[64])
{
    if (column == 1) {
        snprintf(buffer, 64, "0x%016" PRIX64, row->address);
        return buffer;
    }
    return column == 2 ? row->value : row->comment;
}

xxwidgets_status xxwidgets_stack_create(xxwidgets_widget *owner, xxwidgets_rect bounds, xxwidgets_widget **out)
{
    if (!out)
        return XXWIDGETS_INVALID_ARGUMENT;
    *out = NULL;
    if (!owner || owner->kind != XXWIDGETS_WINDOW)
        return XXWIDGETS_INVALID_ARGUMENT;
    return xxwidgets_widget_create(owner->app, owner, XXWIDGETS_DEBUGGER_STACK, XXW_TR(owner->app, XXW_N_("Stack")), bounds, out);
}

xxwidgets_status xxwidgets_stack_select(xxwidgets_widget *table, uint64_t address)
{
    if (!table || table->kind != XXWIDGETS_DEBUGGER_STACK)
        return XXWIDGETS_INVALID_ARGUMENT;
    size_t count = xxwidgets_debugger_stack_count(table);
    for (size_t i = 0; i < count; ++i) {
        xxwidgets_debugger_stack_entry row;
        xxwidgets_status status = xxwidgets_debugger_stack_get_row(table, i, &row);
        if (status != XXWIDGETS_OK)
            return status;
        if (row.address == address)
            return xxwidgets_widget_set_value(table, (int)i);
    }
    return XXWIDGETS_UNAVAILABLE;
}
