/* Copyright (c) 2026 hors<horsicq@gmail.com>. SPDX-License-Identifier: MIT */
#ifndef XXWIDGETS_FORMS_H
#define XXWIDGETS_FORMS_H

#include "xxwidgets/xxwidgets.h"
#include "xxwidgets/xxwidgets_data_struct_table.h"
#include "xxwidgets/xxwidgets_entropy.h"
#include "xxwidgets/xxwidgets_canvas.h"

#ifdef __cplusplus
extern "C" {
#endif

#define XXWIDGETS_FORM_MAX_FIELDS 12
#define XXWIDGETS_FORM_MAX_CAPACITY 1048576

/* Text fields borrow a UTF-8 buffer, whose capacity includes the terminator.
 * Checkbox fields ignore value/capacity and edit checked (zero or one).
 * Labels and buffers remain owned by the caller for the duration of the modal.
 * Text buffers must not overlap. */
typedef struct xxwidgets_form_field {
    const char *label;
    char *value;
    size_t capacity;
    int checkbox;
    int checked;
} xxwidgets_form_field;

/* Up to 12 fields, displayed in the supplied order. Text edits and checkboxes
 * commit together only after OK and successful cleanup; Cancel/Escape/close,
 * app quit, and errors preserve every caller field. Start modal helpers after
 * returning from callbacks/polling. Native and TUI backends share the form. */
XXWIDGETS_API xxwidgets_status xxwidgets_form_dialog(xxwidgets_widget *owner, const char *title, xxwidgets_form_field *fields, size_t count, int *accepted);

/* Borrowed UTF-8 item strings. Selection is a zero-based index; SIZE_MAX means
 * no selection. OK, Enter, or item activation accepts a selected item. Cancel,
 * Escape/close, quit, and errors preserve selection. An empty list is valid and
 * offers Close only. Contents are copied into the list for the modal's life. */
XXWIDGETS_API xxwidgets_status xxwidgets_choice_dialog(xxwidgets_widget *owner, const char *title, const char *const *items, size_t count, size_t *selection,
                                                       int *accepted);

/* Browse a read-only hierarchy of copied members. Archive is a display
 * label only. Enter opens a folder, Escape or Close returns to the owner. */
XXWIDGETS_API xxwidgets_status xxwidgets_archivebrowser_dialog(xxwidgets_widget *owner, const char *title, const char *archive,
                                                               const xxwidgets_archive_browser_entry *entries, size_t count);

/* Read-only navigation tree with an Inspector (Field/Value table) and
 * Strings (text view). The host fills both controls for the selected node,
 * initially the first root and then after polling, outside event dispatch. */
typedef xxwidgets_status (*xxwidgets_archive_details_fn)(void *user, size_t index, xxwidgets_widget *inspector, xxwidgets_widget *strings);
XXWIDGETS_API xxwidgets_status xxwidgets_archive_details_dialog(xxwidgets_widget *owner, const char *title, const xxwidgets_tree_node *nodes, size_t count,
                                                                xxwidgets_archive_details_fn fill, void *user);

/* A popup menu at x, y relative to widget (container pixels on native
 * backends, as CONTEXT_MENU events report them; cells in the terminal).
 * An item "-" is a separator; an item starting with '~' is shown disabled
 * (without the '~'). *selected receives the chosen index, or -1 when the
 * menu was dismissed. Backends without native popup menus show a choice
 * dialog of the enabled items instead. Modal: returns after the choice. */
XXWIDGETS_API xxwidgets_status xxwidgets_popup_menu(xxwidgets_widget *widget, int x, int y, const char *const *items, size_t count, int *selected);

/* Reusable searchable action chooser. Labels, details and shortcuts are
 * borrowed UTF-8 strings. Filtering matches whitespace-separated terms against
 * label/detail/shortcut, without case sensitivity for ASCII. The selected
 * action commits only on Run/Enter; Cancel preserves it. */
typedef struct xxwidgets_command_item {
    const char *label, *detail, *shortcut;
    int action;
} xxwidgets_command_item;
XXWIDGETS_API int xxwidgets_command_matches(const xxwidgets_command_item *, const char *filter);
XXWIDGETS_API xxwidgets_status xxwidgets_command_palette(xxwidgets_widget *owner, const char *title, const xxwidgets_command_item *, size_t count, int *action,
                                                         int *accepted);

/* Same filter and selection semantics, with OK instead of Run. */
XXWIDGETS_API xxwidgets_status xxwidgets_searchable_list(xxwidgets_widget *owner, const char *title, const xxwidgets_command_item *, size_t count, int *action,
                                                        int *accepted);

/* Zero-initialize before the first call. On OK, remember the filter and
 * original item index for reopening the same list. Cancel preserves both. */
typedef struct xxwidgets_search_state {
    char filter[1024];
    size_t index;
} xxwidgets_search_state;
XXWIDGETS_API xxwidgets_status xxwidgets_searchable_list_ex(xxwidgets_widget *owner, const char *title, const xxwidgets_command_item *, size_t count,
                                                           int *action, int *accepted, xxwidgets_search_state *state);

/* Called synchronously for each item on each filter change. Return nonzero
 * to include the item. NULL selects the default word matcher. */
typedef int (*xxwidgets_list_match_fn)(const xxwidgets_command_item *item, const char *filter, void *user);
XXWIDGETS_API xxwidgets_status xxwidgets_searchable_list_filtered(xxwidgets_widget *owner, const char *title, const xxwidgets_command_item *items,
                                                     size_t count, int *action, int *accepted, xxwidgets_search_state *state,
                                                     xxwidgets_list_match_fn match, void *user);

/* Graph/image preview with a selectable pixel or a region list. Regions and
 * labels are copied for the modal lifetime. A selection with no regions is a
 * pixel index; with regions it is a region index. Cancel preserves selection. */
XXWIDGETS_API xxwidgets_status xxwidgets_canvas_dialog(xxwidgets_widget *owner, const char *title, const uint32_t *rgba, unsigned int width, unsigned int height,
                                                       const xxwidgets_canvas_label *labels, size_t label_count, const xxwidgets_canvas_region *regions,
                                                       size_t region_count, size_t *selection, int *accepted);

/* Compact 74x22 read-only analysis dialogs. Inputs are copied. Selection commits
 * only after acceptance and successful cleanup, with the same transaction and
 * focus conventions as choice_dialog. Both support empty data (Close only). */
XXWIDGETS_API xxwidgets_status xxwidgets_structure_dialog(xxwidgets_widget *owner, const char *title, const xxwidgets_data_struct_field *fields, size_t count,
                                                          size_t *selection, int *accepted);
XXWIDGETS_API xxwidgets_status xxwidgets_entropy_samples_dialog(xxwidgets_widget *owner, const char *title, const xxwidgets_entropy_sample *samples, size_t count,
                                                                uint64_t base, uint64_t size, size_t *selection, int *accepted);

#ifdef __cplusplus
}
#endif
#endif
