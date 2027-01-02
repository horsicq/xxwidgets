/* Copyright (c) 2026 hors<horsicq@gmail.com>
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * of this software and associated documentation files (the "Software"), to deal
 * in the Software without restriction, including without limitation the rights
 * to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in all
 * copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
 * SOFTWARE.
 */

/* Native Windows controls. Public text remains UTF-8; all WinAPI calls use UTF-16. */
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef COBJMACROS
#define COBJMACROS /* C calls into the folder picker's IFileOpenDialog. */
#endif
#include <windows.h>
#include <commctrl.h>
#include <commdlg.h>
#include <shellapi.h>
#include <shlobj.h>
#include <initguid.h>
#include <oleacc.h>

#include <limits.h>
#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#include "../xxwidgets_internal.h"
#include "../die_engine/xxwidgets_die_signature_edit_internal.h"
#include "../codeview/xxwidgets_codeview_internal.h"

#ifndef WM_DPICHANGED
#define WM_DPICHANGED 0x02E0
#endif

typedef struct win32_scale {
    HFONT role_fonts[XXWIDGETS_FONT_ROLE_COUNT];
    int cell_width, cell_height, dpi;
} win32_scale;

typedef struct xxwidgets_win32_app {
    HINSTANCE instance;
    xxwidgets_color_scheme color_scheme; /* Zero-initialized to SYSTEM, including before the first window. */
    IAccPropServices *code_properties;
    int code_properties_tried, code_com_initialized;
    HFONT font;
    HFONT monospace_font;
    int owns_font;
    int owns_monospace_font;
    win32_scale base;
    int owns_role_font[XXWIDGETS_FONT_ROLE_COUNT];
    /* The message font's cell and its width of the cell sample: a Controls
     * font's cell is measured against them (win32_cell_size). */
    int base_cell_width, base_cell_height, base_sample_width;
    ATOM window_class;
    wchar_t class_name[80];
    ATOM browser_class;
    wchar_t browser_class_name[80];
} xxwidgets_win32_app;

typedef struct win32_font_layout {
    struct {
        HWND handle;
        RECT rect;
        int extra_height;
    } children[64]; /* font options: 8 per role, 6 roles, error line and 3 buttons */
    HWND last_focus;
    size_t count;
    int width, height, x, y, client_width, client_height, step_x, step_y;
    int updating;
} win32_font_layout;

typedef struct xxwidgets_win32_widget {
    win32_scale *scale; /* WINDOW only. NULL uses the application's system-DPI fonts. */
    xxwidgets_rect applied_rect;
    size_t list_count;
    uint64_t hex_revision;
    int list_initialized;
    HWND browser_up;
    HWND browser_address;
    HWND browser_list;
    HIMAGELIST browser_images;
    uint64_t browser_revision;
    int browser_column_syncing;
    int browser_name_manual;
    int browser_viewport_width;
    int browser_context_key;
    HBITMAP about_bitmap;
    HWND about_edit;
    HFONT about_bold_font, about_link_font;
    HFONT preview_font;
    HFONT hex_font;
    HFONT hex_regular_font, hex_bold_font;
    HWND hex_container, hex_overview, hex_scrollbar;
    int hex_overview_dragging, hex_layouting, hex_wheel_delta;
    LOGFONTW hex_font_description;
    int hex_font_initialized;
    win32_font_layout *font_layout;
    HWND combo_popup, combo_list;
    uint64_t combo_revision;
    int combo_initialized;
    int combo_skip_mouse_open;
    uint64_t scan_revision;
    HTREEITEM *tree_items;
    size_t tree_count;
    uint64_t tree_content_revision;
    int tree_initialized;
    int tree_mark_scroll; /* Horizontal scroll position the marks were painted at. */
    HMENU menu;
    int die_cell_width, die_cell_height, die_gutter, die_layouting, die_dragging, die_wheel_delta;
    HFONT die_font;
    LOGFONTW die_font_description;
    int die_font_initialized;
    uint32_t die_surrogate;
    size_t die_rows, die_columns;
    size_t accessible_line;
    uint64_t accessible_revision;
    int owner_hidden; /* WINDOW: Windows hid it with its minimized owner; it shows it on restore. */
    /* WINDOW: a resizable text dialog, and the grid its buttons were last laid out for. */
    int about_resizable, about_columns, about_rows;
    HWND tooltip;    /* WINDOW: the tooltip control its widgets share, made by the first set_tooltip. */
    int has_tooltip; /* A tool of its window's tooltip control, removed when it goes. */
    int display_raw_mouse, display_clipped;
    unsigned display_drag_buttons;
    WCHAR display_surrogate;
    RECT display_previous_clip, display_current_clip;
    /* WINDOW: win32_cells_relayout held it to (or moved it into) the work area. The size in cells
     * and the place it had before, and the rect and frame it was given: while
     * nobody moved or resized it, the next relayout asks for that size there
     * again, so a font that grew the cells and went back gives back every
     * window as it was. */
    int held;
    int held_width, held_height;
    POINT held_origin;
    xxwidgets_rect held_rect;
    RECT held_frame;
    /* BUTTON: the image list of its icon (BCM_SETIMAGELIST), owned. */
    HIMAGELIST icon_images;
    /* LABEL / VALUE: the bold copy of text_bold_base, owned. */
    HFONT text_bold_font, text_bold_base;
    /* WINDOW: WM_SETREDRAW FALSE is in effect (begin_update on a shown window). */
    int redraw_frozen;
    /* TREEVIEW: the XXWIDGETS_TREE_* style last applied, plus one (0: none yet). */
    unsigned int tree_style_applied;
    /* LABEL: its alignment was set (xxwidgets_widget_set_alignment). */
    int label_aligned;
    int app_dark; /* WINDOW: use the Windows app palette instead of classic system colors. */
    /* WINDOW: borderless-fullscreen state and the style/placement to restore. */
    int fullscreen;
    LONG_PTR saved_style;
    WINDOWPLACEMENT saved_placement;
} xxwidgets_win32_widget;

static int win32_dpi(void);

static const win32_scale *win32_widget_scale(const xxwidgets_widget *widget)
{
    const xxwidgets_win32_widget *native;
    while (widget->parent) widget = widget->parent;
    native = widget->platform;
    return native && native->scale ? native->scale : &((xxwidgets_win32_app *)widget->app->platform)->base;
}

/* Keep the backend loadable on versions preceding the Windows 10 DPI APIs. */
static BOOL win32_adjust_frame(const xxwidgets_widget *widget, RECT *frame, DWORD style, BOOL menu, DWORD extended)
{
    BOOL (WINAPI *adjust)(RECT *, DWORD, BOOL, DWORD, UINT);
    FARPROC proc = GetProcAddress(GetModuleHandleW(L"user32.dll"), "AdjustWindowRectExForDpi");
    if (!proc) return AdjustWindowRectEx(frame, style, menu, extended);
    memcpy(&adjust, &proc, sizeof(adjust));
    return adjust(frame, style, menu, extended, win32_widget_scale(widget)->dpi);
}

static xxwidgets_status win32_sync(xxwidgets_widget *widget);
static xxwidgets_status win32_read_text(xxwidgets_widget *widget);
static xxwidgets_status win32_read_value(xxwidgets_widget *widget);
static xxwidgets_status win32_checkcombo_open(xxwidgets_widget *widget);
static LRESULT CALLBACK win32_checkcombo_control_proc(HWND handle, UINT message, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR data);
static xxwidgets_status win32_sync_combo(xxwidgets_widget *widget);
static xxwidgets_status win32_scanresults_columns(xxwidgets_widget *widget);
static LRESULT CALLBACK win32_tree_proc(HWND handle, UINT message, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR data);
static LRESULT CALLBACK win32_table_filter_proc(HWND handle, UINT message, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR data);
static LRESULT CALLBACK win32_hexview_proc(HWND handle, UINT message, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR data);
static void win32_hexview_overview_sync(xxwidgets_widget *widget);
static LRESULT CALLBACK win32_systemprocessesviewer_proc(HWND handle, UINT message, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR data);
static void win32_tree_expansion_input(xxwidgets_widget *widget, size_t index, HTREEITEM item, int expanded);
static xxwidgets_status win32_apply_fonts(xxwidgets_app *app, const xxwidgets_font_options *options);
static int win32_cell_sample_width(HDC dc, HFONT font, TEXTMETRICW *metrics);
static void win32_cell_size(const xxwidgets_win32_app *state, HFONT font, int *width, int *height);
static void win32_cells_relayout(xxwidgets_app *app, const xxwidgets_widget *only);
static COLORREF win32_rgb(uint32_t color);
static xxwidgets_status win32_choose_font(xxwidgets_widget *owner, xxwidgets_font_role role, xxwidgets_font *font, int *accepted);
static xxwidgets_status win32_preview_font(xxwidgets_widget *widget, xxwidgets_font_role role, const xxwidgets_font *font);
static LRESULT CALLBACK win32_browser_proc(HWND handle, UINT message, WPARAM wp, LPARAM lp);
static HFONT win32_text_font(xxwidgets_widget *widget, HFONT font);
static xxwidgets_status win32_place(xxwidgets_widget *widget);
static void win32_tree_style(xxwidgets_widget *widget);
static xxwidgets_status win32_tree_apply_delta(xxwidgets_widget *widget);
static xxwidgets_status win32_sync_tree(xxwidgets_widget *widget);

#define XXWIDGETS_BROWSER_UP_ID 1
#define XXWIDGETS_BROWSER_ADDRESS_ID 2
#define XXWIDGETS_BROWSER_LIST_ID 3
/* Posted to a dialog win32_modal_owner resized while events were held back,
 * and to every window win32_cells_relayout re-laid out. */
#define XXWIDGETS_WIN32_RESIZED (WM_APP + 0x581)
/* Posted to a lazy tree whose "more" item was expanded: wp is the node,
 * lp the content revision it belongs to (or wp (WPARAM)-1: rebuild it). */
#define XXWIDGETS_WIN32_TREE_MORE (WM_APP + 0x582)
#define XXWIDGETS_WIN32_TEXT_MIN_COLUMNS 40
#define XXWIDGETS_WIN32_TEXT_MIN_ROWS 10
/* The cells grow with the Controls font only as far as a dialog this many
 * cells large still fits the work area: an Options dialog with a 29-row page,
 * the largest whose buttons have a fixed row (win32_cell_size). */
#define XXWIDGETS_WIN32_FIT_COLUMNS 120
#define XXWIDGETS_WIN32_FIT_ROWS 35

static void win32_browser_context(xxwidgets_widget *widget, LPARAM position)
{
    xxwidgets_win32_widget *native = (xxwidgets_win32_widget *)widget->platform;
    HWND list;
    POINT point = {(LONG)(short)LOWORD(position), (LONG)(short)HIWORD(position)};
    POINT screen_point = point;
    RECT client;
    LVITEMW item;
    int row = -1;
    int keyboard = point.x == -1 && point.y == -1;
    if (!native || !native->browser_list || !widget->enabled || !widget->visible || (widget->parent && (!widget->parent->enabled || !widget->parent->visible)) ||
        widget->app->syncing || widget->app->quit)
        return;
    list = native->browser_list;
    if (!GetClientRect(list, &client)) return;
    if (keyboard) {
        row = (int)SendMessageW(list, LVM_GETNEXTITEM, (WPARAM)-1, LVNI_FOCUSED);
        if (row < 0) row = (int)SendMessageW(list, LVM_GETNEXTITEM, (WPARAM)-1, LVNI_SELECTED);
    } else {
        LVHITTESTINFO hit;
        if (!ScreenToClient(list, &point)) return;
        memset(&hit, 0, sizeof(hit));
        hit.pt = point;
        if (PtInRect(&client, point)) row = (int)SendMessageW(list, LVM_SUBITEMHITTEST, 0, (LPARAM)&hit);
    }
    if (row >= 0 && (size_t)row >= xxwidgets_archivebrowser_visible_count(widget)) row = -1;
    /* Right-click within a selection preserves the group. Clicking a different
     * row replaces it; empty space clears it. Publish the final selection once. */
    ++widget->app->syncing;
    memset(&item, 0, sizeof(item));
    item.stateMask = LVIS_FOCUSED;
    SendMessageW(list, LVM_SETITEMSTATE, (WPARAM)-1, (LPARAM)&item);
    if (row < 0 || !xxwidgets_archivebrowser_row_selected(widget, (size_t)row)) {
        item.stateMask = LVIS_SELECTED;
        SendMessageW(list, LVM_SETITEMSTATE, (WPARAM)-1, (LPARAM)&item);
        xxwidgets_archivebrowser_selection_clear(widget);
    }
    if (row >= 0) {
        item.stateMask = LVIS_SELECTED | LVIS_FOCUSED;
        item.state = LVIS_SELECTED | LVIS_FOCUSED;
        SendMessageW(list, LVM_SETITEMSTATE, (WPARAM)row, (LPARAM)&item);
        xxwidgets_archivebrowser_selection_input(widget, (size_t)row, 1);
    }
    widget->value = row;
    --widget->app->syncing;
    xxwidgets_emit(widget, XXWIDGETS_EVENT_SELECT, row);
    /* SELECT callbacks may replace the contents; use the resulting selection. */
    row = (int)SendMessageW(list, LVM_GETNEXTITEM, (WPARAM)-1, LVNI_FOCUSED);
    if (row < 0) row = (int)SendMessageW(list, LVM_GETNEXTITEM, (WPARAM)-1, LVNI_SELECTED);
    widget->value = row;
    if (keyboard) {
        RECT bounds;
        point.x = 8;
        point.y = 8;
        if (row >= 0) {
            SendMessageW(list, LVM_ENSUREVISIBLE, (WPARAM)row, FALSE);
            memset(&bounds, 0, sizeof(bounds));
            bounds.left = LVIR_BOUNDS;
            if (SendMessageW(list, LVM_GETITEMRECT, (WPARAM)row, (LPARAM)&bounds)) {
                point.x = bounds.left + 24;
                point.y = bounds.bottom;
            }
        } else {
            HWND header = (HWND)SendMessageW(list, LVM_GETHEADER, 0, 0);
            if (header && GetWindowRect(header, &bounds)) {
                POINT bottom = {bounds.left, bounds.bottom};
                if (ScreenToClient(list, &bottom)) point.y = bottom.y + 8;
            }
        }
        if (point.x >= client.right) point.x = client.right > 0 ? client.right - 1 : 0;
        if (point.y >= client.bottom) point.y = client.bottom > 0 ? client.bottom - 1 : 0;
        if (point.x < 0) point.x = 0;
        if (point.y < 0) point.y = 0;
    }
    if (!widget->enabled || !widget->visible || (widget->parent && (!widget->parent->enabled || !widget->parent->visible))) return;
    if (keyboard) {
        if (!ClientToScreen(list, &point)) return;
    } else point = screen_point;
    if (!ScreenToClient((HWND)widget->native, &point)) return;
    xxwidgets_emit_context(widget, row, (int)point.x, (int)point.y);
}

static void win32_browser_fit_columns(xxwidgets_widget *widget, int viewport_changed)
{
    xxwidgets_win32_widget *native = (xxwidgets_win32_widget *)widget->platform;
    const win32_scale *state = win32_widget_scale(widget);
    RECT client;
    int other_width = 0, name_width, column;
    if (!native || !native->browser_list || native->browser_column_syncing) return;
    if (!GetClientRect(native->browser_list, &client)) return;
    if (viewport_changed && client.right - client.left != native->browser_viewport_width) native->browser_name_manual = 0;
    native->browser_viewport_width = client.right - client.left;
    if (native->browser_name_manual) return;
    for (column = 1; column < (int)xxwidgets_archivebrowser_column_count(widget); ++column)
        other_width += (int)SendMessageW(native->browser_list, LVM_GETCOLUMNWIDTH, (WPARAM)column, 0);
    name_width = client.right - client.left - other_width;
    if (name_width < 24 * state->cell_width) name_width = 24 * state->cell_width;
    if ((int)SendMessageW(native->browser_list, LVM_GETCOLUMNWIDTH, 0, 0) != name_width) {
        native->browser_column_syncing = 1;
        SendMessageW(native->browser_list, LVM_SETCOLUMNWIDTH, 0, (LPARAM)name_width);
        native->browser_column_syncing = 0;
    }
}

static void win32_browser_layout(xxwidgets_widget *widget)
{
    xxwidgets_win32_widget *native = (xxwidgets_win32_widget *)widget->platform;
    const win32_scale *state = win32_widget_scale(widget);
    RECT client;
    int bar_height = state->cell_height + 4;
    int up_width = bar_height + 6;
    int width, height;
    if (!native || !GetClientRect((HWND)widget->native, &client)) return;
    width = client.right - client.left;
    height = client.bottom - client.top;
    if (bar_height < 24) bar_height = 24;
    if (bar_height > height) bar_height = height;
    if (up_width > width) up_width = width;
    if (native->browser_up) MoveWindow(native->browser_up, 0, 0, up_width, bar_height, TRUE);
    if (native->browser_address) MoveWindow(native->browser_address, up_width + 2, 0, width > up_width + 2 ? width - up_width - 2 : 0, bar_height, TRUE);
    if (native->browser_list) MoveWindow(native->browser_list, 0, bar_height + 3, width, height > bar_height + 3 ? height - bar_height - 3 : 0, TRUE);
}

static LRESULT CALLBACK win32_browser_list_proc(HWND handle, UINT message, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR data)
{
    xxwidgets_widget *widget = (xxwidgets_widget *)data;
    xxwidgets_win32_widget *native = (xxwidgets_win32_widget *)widget->platform;
    (void)id;
    /* Preserve normal Tab navigation while keeping Enter/Backspace in the browser. */
    if (message == WM_GETDLGCODE && lp) {
        const MSG *key = (const MSG *)lp;
        if ((key->message == WM_KEYDOWN && (key->wParam == VK_RETURN || key->wParam == VK_BACK)) ||
            ((key->message == WM_KEYDOWN || key->message == WM_SYSKEYDOWN) && (key->wParam == VK_APPS || (key->wParam == VK_F10 && GetKeyState(VK_SHIFT) < 0))))
            return DefSubclassProc(handle, message, wp, lp) | DLGC_WANTMESSAGE;
    }
    if (message == WM_CONTEXTMENU) {
        win32_browser_context(widget, lp);
        return 0;
    }
    if ((message == WM_KEYUP || message == WM_SYSKEYUP) && native && native->browser_context_key == (int)wp) {
        native->browser_context_key = 0;
        return 0;
    }
    if ((message == WM_KEYDOWN || message == WM_SYSKEYDOWN) && !widget->app->syncing && widget->enabled) {
        if (message == WM_KEYDOWN && wp == 'A' && GetKeyState(VK_CONTROL) < 0) {
            if (xxwidgets_archivebrowser_select_all(widget) == XXWIDGETS_OK) xxwidgets_emit(widget, XXWIDGETS_EVENT_SELECT, widget->value);
            return 0;
        }
        if (wp == VK_APPS || (wp == VK_F10 && GetKeyState(VK_SHIFT) < 0)) {
            if (native) native->browser_context_key = (int)wp;
            if (!(lp & ((LPARAM)1 << 30))) win32_browser_context(widget, (LPARAM)-1);
            return 0;
        }
        if (native && native->browser_context_key == (int)wp) native->browser_context_key = 0;
        if (message == WM_KEYDOWN && wp == VK_RETURN) {
            int row = (int)SendMessageW(handle, LVM_GETNEXTITEM, (WPARAM)-1, LVNI_FOCUSED);
            if (row < 0) row = (int)SendMessageW(handle, LVM_GETNEXTITEM, (WPARAM)-1, LVNI_SELECTED);
            if (row >= 0) xxwidgets_archivebrowser_user_activate(widget, (size_t)row);
            return 0;
        }
        if (message == WM_KEYDOWN && wp == VK_BACK) {
            xxwidgets_archivebrowser_user_up(widget);
            return 0;
        }
    }
    if (message == WM_SIZE) {
        LRESULT result = DefSubclassProc(handle, message, wp, lp);
        win32_browser_fit_columns(widget, 1);
        return result;
    }
    if (message == WM_NOTIFY && native && lp && !native->browser_column_syncing) {
        NMHDR *notification = (NMHDR *)lp;
        if (notification->code == HDN_BEGINTRACKW || notification->code == HDN_BEGINTRACKA) {
            const NMHEADERW *heading = (const NMHEADERW *)lp;
            if (heading->iItem == 0) native->browser_name_manual = 1;
        }
        if (notification->code == HDN_ENDTRACKW || notification->code == HDN_ENDTRACKA) {
            const NMHEADERW *heading = (const NMHEADERW *)lp;
            LRESULT result = DefSubclassProc(handle, message, wp, lp);
            if (heading->iItem == 0) native->browser_name_manual = 1;
            else win32_browser_fit_columns(widget, 0);
            return result;
        }
    }
    if (message == WM_NCDESTROY) RemoveWindowSubclass(handle, win32_browser_list_proc, 1);
    return DefSubclassProc(handle, message, wp, lp);
}

static LRESULT CALLBACK win32_browser_proc(HWND handle, UINT message, WPARAM wp, LPARAM lp)
{
    xxwidgets_widget *widget = (xxwidgets_widget *)GetWindowLongPtrW(handle, GWLP_USERDATA);
    xxwidgets_win32_widget *native;
    if (message == WM_NCCREATE) {
        const CREATESTRUCTW *creation = (const CREATESTRUCTW *)lp;
        widget = (xxwidgets_widget *)creation->lpCreateParams;
        SetWindowLongPtrW(handle, GWLP_USERDATA, (LONG_PTR)widget);
        widget->native = handle;
    }
    if (!widget) return DefWindowProcW(handle, message, wp, lp);
    native = (xxwidgets_win32_widget *)widget->platform;
    switch (message) {
        case WM_SIZE: win32_browser_layout(widget); return 0;
        case WM_SETFOCUS:
            if (native && native->browser_list) SetFocus(native->browser_list);
            return 0;
        case WM_CONTEXTMENU:
            if (!native || (HWND)wp == handle || (HWND)wp == native->browser_list) {
                win32_browser_context(widget, lp);
                return 0;
            }
            break;
        case WM_COMMAND:
            if (native && (HWND)lp == native->browser_up && HIWORD(wp) == BN_CLICKED && !widget->app->syncing && widget->enabled) {
                xxwidgets_archivebrowser_user_up(widget);
                if (native->browser_list) SetFocus(native->browser_list);
                return 0;
            }
            break;
        case WM_NOTIFY:
            if (native && lp && ((NMHDR *)lp)->hwndFrom == native->browser_list && !widget->app->syncing && widget->enabled) {
                NMHDR *notification = (NMHDR *)lp;
                if (notification->code == LVN_ITEMCHANGED) {
                    const NMLISTVIEW *change = (const NMLISTVIEW *)lp;
                    if ((change->uChanged & LVIF_STATE) && change->iItem >= 0) {
                        int selected, changed = !!((change->uOldState ^ change->uNewState) & LVIS_SELECTED);
                        /* Focus-only notifications need not carry the unchanged
                         * selected bit. Keep the group when focus moves within it. */
                        if (changed) xxwidgets_archivebrowser_selection_input(widget, (size_t)change->iItem, !!(change->uNewState & LVIS_SELECTED));
                        selected = (int)SendMessageW(native->browser_list, LVM_GETNEXTITEM, (WPARAM)-1, LVNI_FOCUSED);
                        if (selected < 0 || !xxwidgets_archivebrowser_row_selected(widget, (size_t)selected))
                            selected = (int)SendMessageW(native->browser_list, LVM_GETNEXTITEM, (WPARAM)-1, LVNI_SELECTED);
                        if (widget->value != selected || changed) {
                            widget->value = selected;
                            xxwidgets_emit(widget, XXWIDGETS_EVENT_SELECT, selected);
                        }
                    }
                    return 0;
                }
                if (notification->code == NM_DBLCLK) {
                    const NMITEMACTIVATE *activation = (const NMITEMACTIVATE *)lp;
                    if (activation->iItem >= 0) xxwidgets_archivebrowser_user_activate(widget, (size_t)activation->iItem);
                    return 0;
                }
                if (notification->code == LVN_COLUMNCLICK) {
                    const NMLISTVIEW *column = (const NMLISTVIEW *)lp;
                    if (column->iSubItem >= 0 && (size_t)column->iSubItem < xxwidgets_archivebrowser_column_count(widget))
                        xxwidgets_archivebrowser_user_sort(widget, (xxwidgets_archive_column)column->iSubItem);
                    return 0;
                }
            }
            break;
        case WM_NCDESTROY:
            widget->native = NULL;
            SetWindowLongPtrW(handle, GWLP_USERDATA, 0);
            break;
        default: break;
    }
    return DefWindowProcW(handle, message, wp, lp);
}

static xxwidgets_widget *win32_find_widget(xxwidgets_app *app, HWND handle)
{
    xxwidgets_widget *widget;
    for (widget = app->widgets; widget; widget = widget->next)
        if (widget->native == handle) return widget;
    return NULL;
}

static xxwidgets_status win32_wide(const char *text, wchar_t **result)
{
    int length;
    wchar_t *wide;
    *result = NULL;
    if (strlen(text) >= INT_MAX) return XXWIDGETS_INVALID_ARGUMENT;
    length = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text, -1, NULL, 0);
    if (!length) return XXWIDGETS_INVALID_ARGUMENT;
    wide = (wchar_t *)malloc((size_t)length * sizeof(*wide));
    if (!wide) return XXWIDGETS_OUT_OF_MEMORY;
    if (!MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text, -1, wide, length)) {
        free(wide);
        return XXWIDGETS_PLATFORM_ERROR;
    }
    *result = wide;
    return XXWIDGETS_OK;
}

static HFONT win32_default_role_font(xxwidgets_win32_app *app, xxwidgets_font_role role)
{
    return role == XXWIDGETS_FONT_TABLE_VIEWS || role == XXWIDGETS_FONT_HEX_VIEWS || role == XXWIDGETS_FONT_DISASM_VIEWS ? app->monospace_font : app->font;
}

static xxwidgets_status win32_font_logfont(xxwidgets_win32_app *app, xxwidgets_font_role role, const xxwidgets_font *font, LOGFONTW *logfont)
{
    int generic = font->family[0] && xxwidgets_font_is_monospace(font);
    if (!GetObjectW(win32_default_role_font(app, generic ? XXWIDGETS_FONT_TABLE_VIEWS : role), sizeof(*logfont), logfont)) return XXWIDGETS_PLATFORM_ERROR;
    if (font->family[0] && !generic) {
        wchar_t *family;
        xxwidgets_status status = win32_wide(font->family, &family);
        if (status != XXWIDGETS_OK) return status;
        if (wcslen(family) >= LF_FACESIZE) {
            free(family);
            return XXWIDGETS_INVALID_ARGUMENT;
        }
        memset(logfont->lfFaceName, 0, sizeof(logfont->lfFaceName));
        memcpy(logfont->lfFaceName, family, (wcslen(family) + 1) * sizeof(*family));
        free(family);
    }
    if (font->point_size) logfont->lfHeight = -MulDiv((int)font->point_size, app->base.dpi, 72);
    logfont->lfWeight = font->bold ? FW_BOLD : FW_NORMAL;
    logfont->lfItalic = (BYTE)font->italic;
    logfont->lfCharSet = DEFAULT_CHARSET;
    return XXWIDGETS_OK;
}

static xxwidgets_status win32_make_font(xxwidgets_win32_app *app, xxwidgets_font_role role, const xxwidgets_font *font, HFONT *handle, int *owned)
{
    LOGFONTW logfont;
    xxwidgets_status status;
    *owned = 0;
    if (!font->family[0] && !font->point_size && !font->bold && !font->italic) {
        *handle = win32_default_role_font(app, role);
        return XXWIDGETS_OK;
    }
    status = win32_font_logfont(app, role, font, &logfont);
    if (status != XXWIDGETS_OK) return status;
    *handle = CreateFontIndirectW(&logfont);
    if (!*handle) return XXWIDGETS_PLATFORM_ERROR;
    *owned = 1;
    return XXWIDGETS_OK;
}

static int win32_hex_cell_width(const xxwidgets_widget *widget)
{
    HDC dc = GetDC((HWND)widget->native);
    HFONT font = (HFONT)SendMessageW((HWND)widget->native, WM_GETFONT, 0, 0);
    SIZE extent = {0};
    if (dc) {
        HGDIOBJ previous = font ? SelectObject(dc, font) : NULL;
        GetTextExtentPoint32W(dc, L"0", 1, &extent);
        if (previous) SelectObject(dc, previous);
        ReleaseDC((HWND)widget->native, dc);
    }
    return extent.cx > 0 ? extent.cx : win32_widget_scale(widget)->cell_width;
}

static void win32_apply_widget_font(xxwidgets_widget *widget)
{
    const win32_scale *app = win32_widget_scale(widget);
    xxwidgets_win32_widget *native = (xxwidgets_win32_widget *)widget->platform;
    HFONT font = native && native->preview_font                                    ? native->preview_font
                 : widget->kind == XXWIDGETS_HEXVIEW && native && native->hex_font ? native->hex_font
                                                                                   : app->role_fonts[xxwidgets_widget_font_role(widget)];
    if (native && !native->preview_font) font = win32_text_font(widget, font);
    if (widget->native) SendMessageW((HWND)widget->native, WM_SETFONT, (WPARAM)font, TRUE);
    if (!native) return;
    /* A combo box resets its field height with the font: a placed one gets
     * its frame back. */
    if (widget->has_frame && widget->kind != XXWIDGETS_WINDOW && widget->native) {
        ++widget->app->syncing;
        (void)win32_place(widget);
        --widget->app->syncing;
    }
    if (native->browser_up) SendMessageW(native->browser_up, WM_SETFONT, (WPARAM)app->role_fonts[XXWIDGETS_FONT_CONTROLS], TRUE);
    if (native->browser_address) SendMessageW(native->browser_address, WM_SETFONT, (WPARAM)app->role_fonts[XXWIDGETS_FONT_CONTROLS], TRUE);
    if (native->browser_list) SendMessageW(native->browser_list, WM_SETFONT, (WPARAM)app->role_fonts[XXWIDGETS_FONT_TABLE_VIEWS], TRUE);
    if (native->combo_list) SendMessageW(native->combo_list, WM_SETFONT, (WPARAM)app->role_fonts[XXWIDGETS_FONT_CONTROLS], TRUE);
    if (native->about_edit) SendMessageW(native->about_edit, WM_SETFONT, (WPARAM)app->role_fonts[XXWIDGETS_FONT_TEXT_EDITS], TRUE);
    if (xxwidgets_tabular_kind(widget) || native->browser_list) {
        HWND list = native->browser_list ? native->browser_list : (HWND)widget->native;
        HWND header = (HWND)SendMessageW(list, LVM_GETHEADER, 0, 0);
        if (header)
            SendMessageW(header, WM_SETFONT,
                         (WPARAM)(widget->kind == XXWIDGETS_HEXVIEW || widget->kind == XXWIDGETS_DEBUGGER_DISASM ? font : app->role_fonts[XXWIDGETS_FONT_TABLE_VIEWS]),
                         TRUE);
    }
    if (widget->kind == XXWIDGETS_HEXVIEW) {
        int width = win32_hex_cell_width(widget);
        for (size_t i = 0; i < 3; ++i) ListView_SetColumnWidth((HWND)widget->native, (int)i, (int)xxwidgets_hexview_column_width(widget, i) * width);
    }
}

static void win32_free_scale(win32_scale *scale)
{
    if (!scale) return;
    for (size_t role = 0; role < XXWIDGETS_FONT_ROLE_COUNT; ++role)
        if (scale->role_fonts[role]) DeleteObject(scale->role_fonts[role]);
    free(scale);
}

/* Always derive from the base, never the last rounded monitor size. */
static win32_scale *win32_make_scale(const win32_scale *base, int dpi, const xxwidgets_font_options *options)
{
    win32_scale *next = calloc(1, sizeof(*next));
    if (!next) return NULL;
    next->dpi = dpi;
    next->cell_width = MulDiv(base->cell_width, dpi, base->dpi);
    next->cell_height = MulDiv(base->cell_height, dpi, base->dpi);
    if (next->cell_width < 1 || next->cell_height < 1) goto failed;
    for (size_t role = 0; role < XXWIDGETS_FONT_ROLE_COUNT; ++role) {
        LOGFONTW font;
        int points = (int)options->fonts[role].point_size;
        if (!GetObjectW(base->role_fonts[role], sizeof(font), &font)) goto failed;
        font.lfHeight = points ? -MulDiv(points, dpi, 72) : MulDiv(font.lfHeight, dpi, base->dpi);
        font.lfWidth = MulDiv(font.lfWidth, dpi, base->dpi);
        next->role_fonts[role] = CreateFontIndirectW(&font);
        if (!next->role_fonts[role]) goto failed;
    }
    return next;
failed:
    win32_free_scale(next);
    return NULL;
}

/* Switch all controls before releasing their old fonts, including on a
 * return to system DPI. Allocation failure leaves the previous set intact. */
static int win32_window_scale(xxwidgets_widget *window, int dpi, const xxwidgets_font_options *options)
{
    xxwidgets_win32_widget *native = window->platform;
    const win32_scale *base = &((xxwidgets_win32_app *)window->app->platform)->base;
    win32_scale *previous = native->scale, *next = NULL;
    if (dpi <= 0) return 0;
    if (dpi != base->dpi) {
        next = win32_make_scale(base, dpi, options);
        if (!next) return 0;
    }
    native->scale = next;
    for (xxwidgets_widget *child = window->app->widgets; child; child = child->next) {
        xxwidgets_widget *top = child;
        while (top->parent) top = top->parent;
        if (top == window) win32_apply_widget_font(child);
    }
    win32_free_scale(previous);
    return 1;
}

static xxwidgets_status win32_apply_fonts(xxwidgets_app *app, const xxwidgets_font_options *options)
{
    struct pending_scale {
        xxwidgets_win32_widget *window;
        win32_scale *scale;
        struct pending_scale *next;
    } *pending = NULL, *item;
    xxwidgets_win32_app *native = (xxwidgets_win32_app *)app->platform;
    win32_scale next = native->base, previous = native->base;
    int owned[XXWIDGETS_FONT_ROLE_COUNT] = {0}, previous_owned[XXWIDGETS_FONT_ROLE_COUNT];
    xxwidgets_widget *widget;
    size_t role;
    xxwidgets_status status;
    for (role = 0; role < XXWIDGETS_FONT_ROLE_COUNT; ++role) {
        status = win32_make_font(native, (xxwidgets_font_role)role, &options->fonts[role], &next.role_fonts[role], &owned[role]);
        if (status != XXWIDGETS_OK) goto cleanup;
    }
    win32_cell_size(native, next.role_fonts[XXWIDGETS_FONT_CONTROLS], &next.cell_width, &next.cell_height);
    /* Font options apply to the entire app. Prepare every monitor's fonts
     * before changing any window, so a failed allocation is all-or-nothing. */
    for (widget = app->widgets; widget; widget = widget->next) {
        xxwidgets_win32_widget *window = widget->platform;
        if (widget->kind != XXWIDGETS_WINDOW || !window || !window->scale) continue;
        item = malloc(sizeof(*item));
        if (!item) {
            status = XXWIDGETS_OUT_OF_MEMORY;
            goto cleanup;
        }
        item->next = pending;
        pending = item;
        item->window = window;
        item->scale = win32_make_scale(&next, window->scale->dpi, options);
        if (!item->scale) {
            status = XXWIDGETS_PLATFORM_ERROR;
            goto cleanup;
        }
    }
    memcpy(previous_owned, native->owns_role_font, sizeof(previous_owned));
    native->base = next;
    memcpy(native->owns_role_font, owned, sizeof(owned));
    for (item = pending; item; item = item->next) {
        win32_scale *old = item->window->scale;
        item->window->scale = item->scale;
        item->scale = old;
    }
    for (widget = app->widgets; widget; widget = widget->next) win32_apply_widget_font(widget);
    if (next.cell_width != previous.cell_width || next.cell_height != previous.cell_height) win32_cells_relayout(app, NULL);
    status = XXWIDGETS_OK;
cleanup:
    while (pending) {
        item = pending;
        pending = pending->next;
        win32_free_scale(item->scale);
        free(item);
    }
    for (role = 0; role < XXWIDGETS_FONT_ROLE_COUNT; ++role) {
        if (status == XXWIDGETS_OK) {
            if (previous_owned[role]) DeleteObject(previous.role_fonts[role]);
        } else if (owned[role]) DeleteObject(next.role_fonts[role]);
    }
    return status;
}

static xxwidgets_status win32_preview_font(xxwidgets_widget *widget, xxwidgets_font_role role, const xxwidgets_font *font)
{
    xxwidgets_win32_app *app = (xxwidgets_win32_app *)widget->app->platform;
    xxwidgets_win32_widget *native = (xxwidgets_win32_widget *)widget->platform;
    HFONT handle, previous;
    int owned;
    xxwidgets_status status = win32_make_font(app, role, font, &handle, &owned);
    if (status != XXWIDGETS_OK) return status;
    /* Even defaults need a local copy: application font replacement must not
     * invalidate a preview while its options dialog is open. */
    if (!owned) {
        LOGFONTW logfont;
        if (!GetObjectW(handle, sizeof(logfont), &logfont)) return XXWIDGETS_PLATFORM_ERROR;
        handle = CreateFontIndirectW(&logfont);
        if (!handle) return XXWIDGETS_PLATFORM_ERROR;
    }
    previous = native->preview_font;
    native->preview_font = handle;
    SendMessageW((HWND)widget->native, WM_SETFONT, (WPARAM)handle, TRUE);
    if (previous) DeleteObject(previous);
    return XXWIDGETS_OK;
}

static xxwidgets_status win32_hexview_font(xxwidgets_widget *widget, const xxwidgets_font *font)
{
    if (widget->kind != XXWIDGETS_HEXVIEW) return XXWIDGETS_UNAVAILABLE;
    xxwidgets_win32_app *app = (xxwidgets_win32_app *)widget->app->platform;
    xxwidgets_win32_widget *native = (xxwidgets_win32_widget *)widget->platform;
    LOGFONTW logfont;
    HFONT handle, previous;
    xxwidgets_status status = win32_font_logfont(app, XXWIDGETS_FONT_TABLE_VIEWS, font, &logfont);
    if (status != XXWIDGETS_OK) return status;
    handle = CreateFontIndirectW(&logfont);
    if (!handle) return XXWIDGETS_PLATFORM_ERROR;
    previous = native->hex_font;
    native->hex_font = handle;
    win32_apply_widget_font(widget);
    if (previous) DeleteObject(previous);
    return XXWIDGETS_OK;
}

static xxwidgets_status win32_choose_font(xxwidgets_widget *owner, xxwidgets_font_role role, xxwidgets_font *font, int *accepted)
{
    xxwidgets_win32_app *app = (xxwidgets_win32_app *)owner->app->platform;
    LOGFONTW logfont;
    CHOOSEFONTW dialog;
    xxwidgets_font copied = {0};
    xxwidgets_status status = win32_font_logfont(app, role, font, &logfont);
    if (status != XXWIDGETS_OK) return status;
    memset(&dialog, 0, sizeof(dialog));
    dialog.lStructSize = sizeof(dialog);
    dialog.hwndOwner = (HWND)owner->native;
    dialog.lpLogFont = &logfont;
    dialog.Flags = CF_SCREENFONTS | CF_INITTOLOGFONTSTRUCT | CF_LIMITSIZE | CF_NOVERTFONTS;
    dialog.nSizeMin = 4;
    dialog.nSizeMax = 96;
    if (!ChooseFontW(&dialog)) return CommDlgExtendedError() ? XXWIDGETS_PLATFORM_ERROR : XXWIDGETS_OK;
    if (!WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, logfont.lfFaceName, -1, copied.family, sizeof(copied.family), NULL, NULL)) return XXWIDGETS_PLATFORM_ERROR;
    copied.point_size = (unsigned int)((dialog.iPointSize + 5) / 10);
    copied.bold = logfont.lfWeight >= FW_BOLD;
    copied.italic = !!logfont.lfItalic;
    *font = copied;
    *accepted = 1;
    return XXWIDGETS_OK;
}

static int win32_font_metrics(HWND window, HFONT font, TEXTMETRICW *metrics)
{
    HDC dc = GetDC(window);
    HGDIOBJ previous;
    int result;
    if (!dc) return 0;
    previous = SelectObject(dc, font);
    result = previous && previous != HGDI_ERROR && GetTextMetricsW(dc, metrics);
    if (previous && previous != HGDI_ERROR) SelectObject(dc, previous);
    ReleaseDC(window, dc);
    return result;
}

static xxwidgets_status win32_font_layout_viewport(xxwidgets_widget *widget, int force)
{
    xxwidgets_win32_widget *native = (xxwidgets_win32_widget *)widget->platform;
    win32_font_layout *layout = native->font_layout;
    HWND window = (HWND)widget->native;
    RECT client;
    int pass, old_x = layout->x, old_y = layout->y, changed;
    size_t i;
    xxwidgets_status status = XXWIDGETS_OK;
    if (layout->updating) return XXWIDGETS_OK;
    if (!GetClientRect(window, &client)) return XXWIDGETS_PLATFORM_ERROR;
    changed = force || client.right != layout->client_width || client.bottom != layout->client_height;
    if (!changed) return XXWIDGETS_OK;
    layout->updating = 1;
    ++widget->app->syncing;
    /* One scrollbar can reduce the other dimension. Recheck the viewport after
     * each change before clamping offsets and positioning the cached children. */
    for (pass = 0; pass < 3; ++pass) {
        SCROLLINFO info = {sizeof(info), 0, 0, 0, 0, 0, 0};
        RECT next;
        int max_x = layout->width > client.right ? layout->width - client.right : 0;
        int max_y = layout->height > client.bottom ? layout->height - client.bottom : 0;
        if (layout->x < 0) layout->x = 0;
        if (layout->x > max_x) layout->x = max_x;
        if (layout->y < 0) layout->y = 0;
        if (layout->y > max_y) layout->y = max_y;
        info.fMask = SIF_RANGE | SIF_PAGE | SIF_POS;
        info.nMax = layout->width - 1;
        info.nPage = (UINT)client.right;
        info.nPos = layout->x;
        SetScrollInfo(window, SB_HORZ, &info, TRUE);
        info.nMax = layout->height - 1;
        info.nPage = (UINT)client.bottom;
        info.nPos = layout->y;
        SetScrollInfo(window, SB_VERT, &info, TRUE);
        if (!GetClientRect(window, &next)) {
            status = XXWIDGETS_PLATFORM_ERROR;
            break;
        }
        if (next.right == client.right && next.bottom == client.bottom) break;
        client = next;
    }
    changed |= old_x != layout->x || old_y != layout->y;
    if (status == XXWIDGETS_OK && changed) {
        for (i = 0; i < layout->count; ++i) {
            RECT *rect = &layout->children[i].rect;
            if (!SetWindowPos(layout->children[i].handle, NULL, rect->left - layout->x, rect->top - layout->y, rect->right - rect->left,
                              rect->bottom - rect->top + layout->children[i].extra_height, SWP_NOZORDER | SWP_NOACTIVATE)) {
                status = XXWIDGETS_PLATFORM_ERROR;
                break;
            }
        }
        InvalidateRect(window, NULL, TRUE);
    }
    layout->client_width = client.right;
    layout->client_height = client.bottom;
    --widget->app->syncing;
    layout->updating = 0;
    return status;
}

static LRESULT CALLBACK win32_font_options_proc(HWND window, UINT message, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR data)
{
    xxwidgets_widget *widget = (xxwidgets_widget *)data;
    xxwidgets_win32_widget *native = (xxwidgets_win32_widget *)widget->platform;
    win32_font_layout *layout = native ? native->font_layout : NULL;
    if (layout && !layout->updating) {
        if (message == WM_HSCROLL || message == WM_VSCROLL) {
            int horizontal = message == WM_HSCROLL, action = LOWORD(wp);
            int *offset = horizontal ? &layout->x : &layout->y;
            int page = horizontal ? layout->client_width : layout->client_height;
            int step = horizontal ? layout->step_x : layout->step_y;
            SCROLLINFO info = {sizeof(info), 0, 0, 0, 0, 0, 0};
            info.fMask = SIF_TRACKPOS;
            switch (action) {
                case SB_LINEUP: *offset -= step; break;
                case SB_LINEDOWN: *offset += step; break;
                case SB_PAGEUP: *offset -= page; break;
                case SB_PAGEDOWN: *offset += page; break;
                case SB_TOP: *offset = 0; break;
                case SB_BOTTOM: *offset = horizontal ? layout->width : layout->height; break;
                case SB_THUMBTRACK:
                case SB_THUMBPOSITION:
                    if (GetScrollInfo(window, horizontal ? SB_HORZ : SB_VERT, &info)) *offset = info.nTrackPos;
                    break;
                default: return 0;
            }
            win32_font_layout_viewport(widget, 1);
            return 0;
        }
        if (message == WM_MOUSEWHEEL) {
            layout->y -= ((int)(short)HIWORD(wp) / WHEEL_DELTA) * 3 * layout->step_y;
            win32_font_layout_viewport(widget, 1);
            return 0;
        }
        if (message == WM_SIZE && wp != SIZE_MINIMIZED) win32_font_layout_viewport(widget, 0);
    }
    if (message == WM_NCDESTROY) RemoveWindowSubclass(window, win32_font_options_proc, id);
    return DefSubclassProc(window, message, wp, lp);
}

static xxwidgets_status win32_font_layout_start(xxwidgets_widget *dialog)
{
    xxwidgets_win32_widget *native = (xxwidgets_win32_widget *)dialog->platform;
    if (native->font_layout) return XXWIDGETS_OK;
    native->font_layout = (win32_font_layout *)calloc(1, sizeof(*native->font_layout));
    if (!native->font_layout) return XXWIDGETS_OUT_OF_MEMORY;
    return SetWindowSubclass((HWND)dialog->native, win32_font_options_proc, 1, (DWORD_PTR)dialog) ? XXWIDGETS_OK : XXWIDGETS_PLATFORM_ERROR;
}

static xxwidgets_status win32_font_layout_fit(xxwidgets_widget *dialog)
{
    xxwidgets_win32_widget *native = (xxwidgets_win32_widget *)dialog->platform;
    win32_font_layout *layout = native->font_layout;
    HWND window = (HWND)dialog->native;
    MONITORINFO monitor = {sizeof(monitor), {0, 0, 0, 0}, {0, 0, 0, 0}, 0};
    RECT frame = {0, 0, layout->width, layout->height}, position;
    LONG_PTR style = GetWindowLongPtrW(window, GWL_STYLE) | WS_HSCROLL | WS_VSCROLL;
    int width, height, x, y;
    xxwidgets_status status;
    if (!GetWindowRect(window, &position) || !GetMonitorInfoW(MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST), &monitor) ||
        !AdjustWindowRectEx(&frame, (DWORD)style, FALSE, (DWORD)GetWindowLongPtrW(window, GWL_EXSTYLE)))
        return XXWIDGETS_PLATFORM_ERROR;
    width = frame.right - frame.left;
    height = frame.bottom - frame.top;
    if (width > monitor.rcWork.right - monitor.rcWork.left) width = monitor.rcWork.right - monitor.rcWork.left;
    if (height > monitor.rcWork.bottom - monitor.rcWork.top) height = monitor.rcWork.bottom - monitor.rcWork.top;
    x = position.left;
    y = position.top;
    if (x + width > monitor.rcWork.right) x = monitor.rcWork.right - width;
    if (x < monitor.rcWork.left) x = monitor.rcWork.left;
    if (y + height > monitor.rcWork.bottom) y = monitor.rcWork.bottom - height;
    if (y < monitor.rcWork.top) y = monitor.rcWork.top;
    layout->updating = 1;
    ++dialog->app->syncing;
    SetWindowLongPtrW(window, GWL_STYLE, style);
    status = SetWindowPos(window, NULL, x, y, width, height, SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED) ? XXWIDGETS_OK : XXWIDGETS_PLATFORM_ERROR;
    --dialog->app->syncing;
    layout->updating = 0;
    return status;
}

static xxwidgets_status win32_font_layout_update(xxwidgets_widget *dialog, int refresh)
{
    xxwidgets_win32_widget *native = (xxwidgets_win32_widget *)dialog->platform;
    win32_font_layout *layout = native->font_layout;
    HWND focus;
    size_t i;
    xxwidgets_status status = win32_font_layout_viewport(dialog, refresh);
    if (status != XXWIDGETS_OK) return status;
    focus = GetFocus();
    /* Preserve manual scrolling until focus or the measured layout changes. */
    if (!refresh && focus == layout->last_focus) return XXWIDGETS_OK;
    layout->last_focus = focus;
    for (i = 0; i < layout->count; ++i)
        if (layout->children[i].handle == focus) {
            RECT *rect = &layout->children[i].rect;
            int x = layout->x, y = layout->y;
            if (rect->left < x || rect->right - rect->left > layout->client_width) x = rect->left;
            else if (rect->right > x + layout->client_width) x = rect->right - layout->client_width;
            if (rect->top < y || rect->bottom - rect->top > layout->client_height) y = rect->top;
            else if (rect->bottom > y + layout->client_height) y = rect->bottom - layout->client_height;
            if (x != layout->x || y != layout->y) {
                layout->x = x;
                layout->y = y;
                return win32_font_layout_viewport(dialog, 1);
            }
            break;
        }
    return XXWIDGETS_OK;
}

static xxwidgets_status win32_font_options_layout(xxwidgets_widget *dialog, int refresh)
{
    const win32_scale *app = win32_widget_scale(dialog);
    xxwidgets_win32_widget *native = (xxwidgets_win32_widget *)dialog->platform;
    win32_font_layout *layout = native->font_layout;
    HWND window = (HWND)dialog->native;
    xxwidgets_widget *child;
    int first = !layout;
    xxwidgets_status status = win32_font_layout_start(dialog);
    if (status != XXWIDGETS_OK) return status;
    layout = native->font_layout;
    if (first || refresh) {
        /* xxwidgets_font_options_dialog: role r has its row at y 1 + 4r and its
         * preview (and Default) at 3 + 4r; then the error line and the buttons. */
        enum {
            ROLES = XXWIDGETS_FONT_ROLE_COUNT,
            LAST_ROW = 1 + 4 * (ROLES - 1),
            LAST_PREVIEW = 3 + 4 * (ROLES - 1),
            ERROR_ROW = 2 + 4 * ROLES
        };
        TEXTMETRICW controls, edits;
        int row_y[ROLES], preview_y[ROLES], preview_height[ROLES], role, y;
        int cw = app->cell_width, height = app->cell_height, gap = app->cell_height / 2;
        int preview_width = 0, right_column, footer_y;
        HDC dc;
        if (!win32_font_metrics(window, app->role_fonts[XXWIDGETS_FONT_CONTROLS], &controls) ||
            !win32_font_metrics(window, app->role_fonts[XXWIDGETS_FONT_TEXT_EDITS], &edits))
            return XXWIDGETS_PLATFORM_ERROR;
        if (cw < controls.tmAveCharWidth) cw = controls.tmAveCharWidth;
        if (cw < edits.tmAveCharWidth) cw = edits.tmAveCharWidth;
        if (height < controls.tmHeight + controls.tmExternalLeading + 8) height = controls.tmHeight + controls.tmExternalLeading + 8;
        if (height < edits.tmHeight + edits.tmExternalLeading + 8) height = edits.tmHeight + edits.tmExternalLeading + 8;
        if (gap < 4) gap = 4;
        for (role = 0; role < ROLES; ++role) preview_height[role] = height;
        dc = GetDC(window);
        if (!dc) return XXWIDGETS_PLATFORM_ERROR;
        for (child = dialog->app->widgets; child; child = child->next) {
            if (child->parent == dialog && child->kind == XXWIDGETS_LABEL && child->rect.y >= 3 && child->rect.y <= LAST_PREVIEW && (child->rect.y - 3) % 4 == 0) {
                wchar_t text[192];
                TEXTMETRICW metrics;
                SIZE size;
                HFONT font = (HFONT)SendMessageW((HWND)child->native, WM_GETFONT, 0, 0);
                HGDIOBJ previous = SelectObject(dc, font);
                if (!previous || previous == HGDI_ERROR) {
                    ReleaseDC(window, dc);
                    return XXWIDGETS_PLATFORM_ERROR;
                }
                role = (child->rect.y - 3) / 4;
                GetWindowTextW((HWND)child->native, text, sizeof(text) / sizeof(text[0]));
                if (GetTextMetricsW(dc, &metrics) && preview_height[role] < metrics.tmHeight + metrics.tmExternalLeading + 4)
                    preview_height[role] = metrics.tmHeight + metrics.tmExternalLeading + 4;
                if (GetTextExtentPoint32W(dc, text, (int)wcslen(text), &size) && preview_width < size.cx) preview_width = size.cx;
                SelectObject(dc, previous);
            }
        }
        ReleaseDC(window, dc);
        right_column = 88 * cw;
        if (right_column < 22 * cw + preview_width + gap) right_column = 22 * cw + preview_width + gap;
        y = gap;
        for (role = 0; role < ROLES; ++role) {
            row_y[role] = y;
            preview_y[role] = y + height + gap;
            y = preview_y[role] + preview_height[role] + 2 * gap;
        }
        footer_y = y + height + gap;
        layout->count = 0;
        layout->width = right_column + 12 * cw;
        layout->height = footer_y + height + gap;
        layout->step_x = cw;
        layout->step_y = height;
        for (child = dialog->app->widgets; child; child = child->next) {
            RECT rect;
            if (child->parent != dialog) continue;
            if (layout->count == sizeof(layout->children) / sizeof(layout->children[0])) return XXWIDGETS_PLATFORM_ERROR;
            rect.left = child->rect.x * cw;
            rect.right = rect.left + child->rect.width * cw;
            if (child->rect.y >= 1 && child->rect.y <= LAST_ROW && (child->rect.y - 1) % 4 == 0) {
                role = (child->rect.y - 1) / 4;
                rect.top = row_y[role];
                rect.bottom = rect.top + height;
                if (child->rect.x == 88) {
                    rect.left = right_column;
                    rect.right = rect.left + 10 * cw;
                }
            } else if (child->rect.y >= 3 && child->rect.y <= LAST_PREVIEW && (child->rect.y - 3) % 4 == 0) {
                role = (child->rect.y - 3) / 4;
                rect.top = preview_y[role];
                rect.bottom = rect.top + preview_height[role];
                if (child->rect.x == 88) {
                    rect.left = right_column;
                    rect.right = rect.left + 10 * cw;
                } else rect.right = right_column - gap;
            } else if (child->rect.y == ERROR_ROW) {
                rect.top = y;
                rect.bottom = y + height;
                rect.right = layout->width - 2 * cw;
            } else {
                rect.top = footer_y;
                rect.bottom = footer_y + height;
                if (child->rect.x == 84) {
                    rect.right = layout->width - 2 * cw;
                    rect.left = rect.right - 14 * cw;
                } else if (child->rect.x == 72) {
                    rect.right = layout->width - 18 * cw;
                    rect.left = rect.right - 10 * cw;
                }
            }
            layout->children[layout->count].handle = (HWND)child->native;
            layout->children[layout->count].extra_height = 0;
            layout->children[layout->count++].rect = rect;
        }
        if (first) {
            status = win32_font_layout_fit(dialog);
            if (status != XXWIDGETS_OK) return status;
        }
    }
    return win32_font_layout_update(dialog, first || refresh);
}

static xxwidgets_status win32_optimization_options_layout(xxwidgets_widget *dialog, int refresh)
{
    const win32_scale *app = win32_widget_scale(dialog);
    xxwidgets_win32_widget *native = (xxwidgets_win32_widget *)dialog->platform;
    win32_font_layout *layout;
    HWND window = (HWND)dialog->native;
    xxwidgets_widget *child;
    int first = !native->font_layout;
    xxwidgets_status status = win32_font_layout_start(dialog);
    if (status != XXWIDGETS_OK) return status;
    layout = native->font_layout;
    if (first || refresh) {
        TEXTMETRICW metrics;
        int columns[2] = {29 * app->cell_width, 29 * app->cell_width};
        int buttons[3] = {14 * app->cell_width, 10 * app->cell_width, 12 * app->cell_width};
        int cw = app->cell_width, row = 2 * app->cell_height, label, gap, margin, combo_y, cpu_y, check_y, button_y;
        int min_check_y = INT_MAX, max_check_y = INT_MIN, check_rows;
        int cpu_width = 0, second_x;
        HDC dc;
        HGDIOBJ previous;
        if (!win32_font_metrics(window, app->role_fonts[XXWIDGETS_FONT_CONTROLS], &metrics)) return XXWIDGETS_PLATFORM_ERROR;
        if (cw < metrics.tmAveCharWidth) cw = metrics.tmAveCharWidth;
        if (row < metrics.tmHeight + metrics.tmExternalLeading + 10) row = metrics.tmHeight + metrics.tmExternalLeading + 10;
        label = metrics.tmHeight + metrics.tmExternalLeading + 4;
        if (label < app->cell_height) label = app->cell_height;
        gap = cw / 2;
        if (gap < 8) gap = 8;
        margin = 2 * gap;
        dc = GetDC(window);
        if (!dc) return XXWIDGETS_PLATFORM_ERROR;
        previous = SelectObject(dc, app->role_fonts[XXWIDGETS_FONT_CONTROLS]);
        if (!previous || previous == HGDI_ERROR) {
            ReleaseDC(window, dc);
            return XXWIDGETS_PLATFORM_ERROR;
        }
        for (child = dialog->app->widgets; child && status == XXWIDGETS_OK; child = child->next) {
            SIZE size;
            wchar_t text[128];
            int column = child->rect.x > 2, width;
            if (child->parent != dialog || !child->visible) continue;
            if (child->kind == XXWIDGETS_COMBOBOX) {
                size_t i;
                for (i = 0; i < child->item_count; ++i) {
                    wchar_t *item;
                    status = win32_wide(child->items[i], &item);
                    if (status != XXWIDGETS_OK) break;
                    if (!GetTextExtentPoint32W(dc, item, (int)wcslen(item), &size)) status = XXWIDGETS_PLATFORM_ERROR;
                    else {
                        width = size.cx + GetSystemMetrics(SM_CXVSCROLL) + 2 * gap + 12;
                        if (columns[column] < width) columns[column] = width;
                    }
                    free(item);
                }
                continue;
            }
            GetWindowTextW((HWND)child->native, text, sizeof(text) / sizeof(text[0]));
            if (!GetTextExtentPoint32W(dc, text, (int)wcslen(text), &size)) {
                status = XXWIDGETS_PLATFORM_ERROR;
                break;
            }
            width = size.cx + 2 * gap;
            if (child->kind == XXWIDGETS_CHECKBOX) {
                width += GetSystemMetrics(SM_CXMENUCHECK) + gap;
                if (columns[column] < width) columns[column] = width;
                if (min_check_y > child->rect.y) min_check_y = child->rect.y;
                if (max_check_y < child->rect.y) max_check_y = child->rect.y;
            } else if (child->kind == XXWIDGETS_BUTTON) {
                int role = child->rect.x <= 2 ? 0 : child->rect.x >= 50 ? 2 : 1;
                if (buttons[role] < width) buttons[role] = width;
            } else if (child->rect.y == 5) cpu_width = width;
            else if (columns[column] < width) columns[column] = width;
        }
        SelectObject(dc, previous);
        ReleaseDC(window, dc);
        if (status != XXWIDGETS_OK) return status;
        check_rows = min_check_y <= max_check_y ? max_check_y - min_check_y + 1 : 0;
        combo_y = margin + label + gap;
        cpu_y = combo_y + row + 2 * gap;
        check_y = cpu_y + label + gap;
        button_y = check_y + check_rows * row + (check_rows + 1) * gap;
        second_x = margin + columns[0] + gap;
        layout->width = second_x + columns[1] + margin;
        if (layout->width < buttons[0] + buttons[1] + buttons[2] + 2 * gap + 2 * margin) layout->width = buttons[0] + buttons[1] + buttons[2] + 2 * gap + 2 * margin;
        if (layout->width < cpu_width + 2 * margin) layout->width = cpu_width + 2 * margin;
        layout->height = button_y + row + margin;
        layout->step_x = cw;
        layout->step_y = row;
        layout->count = 0;
        ++dialog->app->syncing;
        for (child = dialog->app->widgets; child; child = child->next) {
            RECT rect;
            int column = child->rect.x > 2, extra = 0;
            if (child->parent != dialog || !child->visible) continue;
            if (layout->count == sizeof(layout->children) / sizeof(layout->children[0])) {
                --dialog->app->syncing;
                return XXWIDGETS_PLATFORM_ERROR;
            }
            rect.left = column ? second_x : margin;
            rect.right = rect.left + columns[column];
            if (child->kind == XXWIDGETS_COMBOBOX) {
                rect.top = combo_y;
                rect.bottom = rect.top + row;
                /* Cache only the closed selection for focus scrolling; native
                 * ComboBox geometry also reserves space for its dropdown. */
                extra = 10 * row;
                SendMessageW((HWND)child->native, CB_SETITEMHEIGHT, (WPARAM)-1, row - 6);
                SendMessageW((HWND)child->native, CB_SETITEMHEIGHT, 0, row - 6);
            } else if (child->kind == XXWIDGETS_CHECKBOX) {
                rect.top = check_y + (child->rect.y - min_check_y) * (row + gap);
                rect.bottom = rect.top + row;
            } else if (child->kind == XXWIDGETS_BUTTON) {
                int role = child->rect.x <= 2 ? 0 : child->rect.x >= 50 ? 2 : 1;
                if (!role) {
                    rect.left = margin;
                    rect.right = rect.left + buttons[0];
                } else {
                    rect.right = layout->width - margin - (role == 2 ? 0 : buttons[2] + gap);
                    rect.left = rect.right - buttons[role];
                }
                rect.top = button_y;
                rect.bottom = rect.top + row;
            } else {
                rect.top = child->rect.y == 5 ? cpu_y : margin;
                rect.bottom = rect.top + label;
                if (child->rect.y == 5) {
                    rect.left = margin;
                    rect.right = layout->width - margin;
                }
            }
            layout->children[layout->count].handle = (HWND)child->native;
            layout->children[layout->count].extra_height = extra;
            layout->children[layout->count++].rect = rect;
        }
        --dialog->app->syncing;
        if (first) {
            status = win32_font_layout_fit(dialog);
            if (status != XXWIDGETS_OK) return status;
        }
    }
    return win32_font_layout_update(dialog, first || refresh);
}

static xxwidgets_status win32_window_text(HWND handle, wchar_t **result)
{
    int length;
    wchar_t *wide;
    *result = NULL;
    SetLastError(ERROR_SUCCESS);
    length = GetWindowTextLengthW(handle);
    if (!length && GetLastError() != ERROR_SUCCESS) return XXWIDGETS_PLATFORM_ERROR;
    if (length == INT_MAX) return XXWIDGETS_INVALID_ARGUMENT;
    wide = (wchar_t *)malloc(((size_t)length + 1) * sizeof(*wide));
    if (!wide) return XXWIDGETS_OUT_OF_MEMORY;
    SetLastError(ERROR_SUCCESS);
    if (!GetWindowTextW(handle, wide, length + 1) && GetLastError() != ERROR_SUCCESS) {
        free(wide);
        return XXWIDGETS_PLATFORM_ERROR;
    }
    *result = wide;
    return XXWIDGETS_OK;
}

/* Offset from workspace coordinates (WINDOWPLACEMENT) to screen ones: the
 * taskbar edge of the window's monitor (for a minimized window, the one it
 * is restored to); none for a tool window. */
static void win32_workspace_offset(HWND handle, int *dx, int *dy)
{
    MONITORINFO monitor = {sizeof(monitor), {0, 0, 0, 0}, {0, 0, 0, 0}, 0};
    *dx = *dy = 0;
    if (!(GetWindowLongPtrW(handle, GWL_EXSTYLE) & WS_EX_TOOLWINDOW) && GetMonitorInfoW(MonitorFromWindow(handle, MONITOR_DEFAULTTONEAREST), &monitor)) {
        *dx = monitor.rcWork.left - monitor.rcMonitor.left;
        *dy = monitor.rcWork.top - monitor.rcMonitor.top;
    }
}

/* A window's frame in screen coordinates; for a minimized one the place it
 * is restored to, not where Windows parks it (-32000 px): its monitor's work
 * area if it comes back maximized. */
static BOOL win32_frame_rect(HWND handle, RECT *rect)
{
    WINDOWPLACEMENT placement;
    MONITORINFO monitor = {sizeof(monitor), {0, 0, 0, 0}, {0, 0, 0, 0}, 0};
    int dx, dy;
    if (!IsIconic(handle)) return GetWindowRect(handle, rect);
    placement.length = sizeof(placement);
    if (!GetWindowPlacement(handle, &placement)) return FALSE;
    if ((placement.flags & WPF_RESTORETOMAXIMIZED) && GetMonitorInfoW(MonitorFromWindow(handle, MONITOR_DEFAULTTONEAREST), &monitor)) {
        *rect = monitor.rcWork;
        return TRUE;
    }
    *rect = placement.rcNormalPosition;
    win32_workspace_offset(handle, &dx, &dy);
    OffsetRect(rect, dx, dy);
    return TRUE;
}

static xxwidgets_status win32_geometry(xxwidgets_widget *widget, DWORD style, DWORD extended, int *x, int *y, int *width, int *height)
{
    const win32_scale *state = win32_widget_scale(widget);
    int64_t px = (int64_t)widget->rect.x * state->cell_width;
    int64_t py = (int64_t)widget->rect.y * state->cell_height;
    int64_t pw = (int64_t)widget->rect.width * state->cell_width;
    int64_t ph = (int64_t)widget->rect.height * state->cell_height;
    RECT frame;
    /* Reserve space for non-client decoration before calling the integer WinAPI. */
    if (px < INT_MIN || px > INT_MAX || py < INT_MIN || py > INT_MAX || pw < 1 || pw > INT_MAX - 32768 || ph < 1 || ph > INT_MAX - 32768)
        return XXWIDGETS_INVALID_ARGUMENT;
    *x = (int)px;
    *y = (int)py;
    *width = (int)pw;
    *height = (int)ph;
    if (widget->kind == XXWIDGETS_WINDOW) {
        frame.left = frame.top = 0;
        frame.right = *width;
        frame.bottom = *height;
        if (!win32_adjust_frame(widget, &frame, style, widget->menu_count != 0, extended)) return XXWIDGETS_PLATFORM_ERROR;
        *width = frame.right - frame.left;
        *height = frame.bottom - frame.top;
    }
    return XXWIDGETS_OK;
}

static void win32_drop_files(xxwidgets_widget *window, HDROP drop)
{
    UINT count = DragQueryFileW(drop, 0xffffffffU, NULL, 0), i;
    char **paths = NULL;
    if (!xxwidgets_can_drop_files(window) || !count) goto done;
    paths = calloc(count, sizeof(*paths));
    if (!paths) goto done;
    for (i = 0; i < count; ++i) {
        UINT length = DragQueryFileW(drop, i, NULL, 0);
        wchar_t *wide;
        int bytes;
        if (!length || length >= INT_MAX || (size_t)length + 1 > SIZE_MAX / sizeof(*wide)) goto done;
        wide = malloc(((size_t)length + 1) * sizeof(*wide));
        if (!wide) goto done;
        if (DragQueryFileW(drop, i, wide, length + 1) != length) {
            free(wide);
            goto done;
        }
        bytes = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, wide, -1, NULL, 0, NULL, NULL);
        if (bytes) paths[i] = malloc((size_t)bytes);
        if (!paths[i] || !WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, wide, -1, paths[i], bytes, NULL, NULL)) {
            free(wide);
            goto done;
        }
        free(wide);
    }
    xxwidgets_emit_drop_files(window, (const char *const *)paths, count);
done:
    if (paths) {
        for (i = 0; i < count; ++i) free(paths[i]);
        free(paths);
    }
    DragFinish(drop);
}

/* The GUIDs are spelled out so that nothing needs uuid.lib. */
static const CLSID win32_clsid_file_open_dialog = {0xdc1c5a9c, 0xe88a, 0x4dde, {0xa5, 0xa1, 0x60, 0xf8, 0x2a, 0x20, 0xae, 0xf7}};
static const IID win32_iid_file_open_dialog = {0xd57c7288, 0xd4ad, 0x4768, {0xbe, 0x02, 0x9d, 0x96, 0x95, 0x32, 0xd9, 0x60}};
static const IID win32_iid_shell_item = {0x43826d1e, 0xe718, 0x42ee, {0xbc, 0x55, 0xa1, 0xe2, 0x61, 0xc3, 0x7b, 0xfe}};
typedef HRESULT(WINAPI *win32_item_from_path_fn)(PCWSTR, IBindCtx *, REFIID, void **);

static xxwidgets_status win32_utf8_path(const wchar_t *wide, char **path)
{
    int bytes = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, wide, -1, NULL, 0, NULL, NULL);
    if (!bytes) return XXWIDGETS_PLATFORM_ERROR;
    *path = malloc((size_t)bytes);
    if (!*path) return XXWIDGETS_OUT_OF_MEMORY;
    if (WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, wide, -1, *path, bytes, NULL, NULL)) return XXWIDGETS_OK;
    free(*path);
    *path = NULL;
    return XXWIDGETS_PLATFORM_ERROR;
}

/* FOLDER mode: the Vista folder picker (IFileOpenDialog, FOS_PICKFOLDERS),
 * starting in initial or its nearest existing parent; SHBrowseForFolderW on an
 * MTA thread or where COM cannot create that dialog. initial is backslashed, or NULL. */
static xxwidgets_status win32_choose_folder(HWND owner, const wchar_t *caption, wchar_t *initial, char **path, int *accepted)
{
    HRESULT initialized = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    IFileOpenDialog *dialog = NULL;
    xxwidgets_status status = XXWIDGETS_OK;
    if (initial) {
        DWORD attributes;
        while (initial[0] && ((attributes = GetFileAttributesW(initial)) == INVALID_FILE_ATTRIBUTES || !(attributes & FILE_ATTRIBUTE_DIRECTORY))) {
            wchar_t *cut = wcsrchr(initial, L'\\');
            if (!cut) initial[0] = 0;
            else if (cut == initial + 2 && initial[1] == L':') {
                cut[1] = 0;
                if (GetFileAttributesW(initial) == INVALID_FILE_ATTRIBUTES) initial[0] = 0;
            } else *cut = 0;
        }
    }
    /* Only on an STA thread: on an MTA thread (RPC_E_CHANGED_MODE) the dialog
     * is created but Show never returns, while SHBrowseForFolderW still works. */
    if (SUCCEEDED(initialized) && SUCCEEDED(CoCreateInstance(&win32_clsid_file_open_dialog, NULL, CLSCTX_INPROC_SERVER, &win32_iid_file_open_dialog, (void **)&dialog))) {
        FILEOPENDIALOGOPTIONS options = 0;
        IShellItem *item = NULL;
        HRESULT shown;
        HMODULE shell = GetModuleHandleW(L"shell32.dll");
        win32_item_from_path_fn item_from_path = shell ? (win32_item_from_path_fn)(void *)GetProcAddress(shell, "SHCreateItemFromParsingName") : NULL;
        if (SUCCEEDED(IFileOpenDialog_GetOptions(dialog, &options)))
            IFileOpenDialog_SetOptions(dialog, options | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST | FOS_NOCHANGEDIR);
        if (caption) IFileOpenDialog_SetTitle(dialog, caption);
        if (initial && initial[0] && item_from_path && SUCCEEDED(item_from_path(initial, NULL, &win32_iid_shell_item, (void **)&item))) {
            IFileOpenDialog_SetFolder(dialog, item);
            IShellItem_Release(item);
            item = NULL;
        }
        shown = IFileOpenDialog_Show(dialog, owner);
        if (SUCCEEDED(shown) && SUCCEEDED(IFileOpenDialog_GetResult(dialog, &item))) {
            PWSTR chosen = NULL;
            if (SUCCEEDED(IShellItem_GetDisplayName(item, SIGDN_FILESYSPATH, &chosen))) {
                status = win32_utf8_path(chosen, path);
                CoTaskMemFree(chosen);
            } else status = XXWIDGETS_PLATFORM_ERROR;
            IShellItem_Release(item);
        } else if (FAILED(shown) && shown != HRESULT_FROM_WIN32(ERROR_CANCELLED)) status = XXWIDGETS_PLATFORM_ERROR;
        IFileOpenDialog_Release(dialog);
    } else {
        BROWSEINFOW browse;
        PIDLIST_ABSOLUTE item;
        wchar_t selected[MAX_PATH];
        ZeroMemory(&browse, sizeof(browse));
        browse.hwndOwner = owner;
        browse.lpszTitle = caption;
        browse.ulFlags = BIF_RETURNONLYFSDIRS | (SUCCEEDED(initialized) ? BIF_NEWDIALOGSTYLE : 0);
        item = SHBrowseForFolderW(&browse);
        if (item) {
            status = SHGetPathFromIDListW(item, selected) ? win32_utf8_path(selected, path) : XXWIDGETS_PLATFORM_ERROR;
            CoTaskMemFree(item);
        }
    }
    if (status == XXWIDGETS_OK && *path) *accepted = 1;
    if (SUCCEEDED(initialized)) CoUninitialize();
    return status;
}

static xxwidgets_status win32_choose_file(xxwidgets_widget *owner, xxwidgets_file_dialog_mode mode, const char *title, const char *initial, char **path, int *accepted)
{
    OPENFILENAMEW dialog = {0};
    wchar_t *caption = NULL, *name = NULL, *buffer = calloc(32768, sizeof(wchar_t));
    xxwidgets_status status = XXWIDGETS_OK;
    BOOL chosen;
    if (!buffer) return XXWIDGETS_OUT_OF_MEMORY;
    if (title) {
        status = win32_wide(title, &caption);
        if (status != XXWIDGETS_OK) goto done;
    }
    if (initial && *initial) {
        wchar_t *slash;
        status = win32_wide(initial, &name);
        if (status != XXWIDGETS_OK) goto done;
        if (wcslen(name) >= 32768) {
            status = XXWIDGETS_INVALID_ARGUMENT;
            goto done;
        }
        /* The dialog refuses a start name with '/' (FNERR_INVALIDFILENAME) and shows nothing. */
        for (slash = name; *slash; ++slash)
            if (*slash == L'/') *slash = L'\\';
        DWORD attributes = GetFileAttributesW(name);
        if (attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY)) dialog.lpstrInitialDir = name;
        else wcscpy(buffer, name);
    }
    if (mode == XXWIDGETS_FILE_DIALOG_FOLDER) {
        status = win32_choose_folder((HWND)owner->native, caption, name, path, accepted);
        goto done;
    }
    dialog.lStructSize = sizeof(dialog);
    dialog.hwndOwner = (HWND)owner->native;
    dialog.lpstrTitle = caption;
    dialog.lpstrFile = buffer;
    dialog.nMaxFile = 32768;
    dialog.Flags = OFN_EXPLORER | OFN_NOCHANGEDIR | OFN_PATHMUSTEXIST | (mode == XXWIDGETS_FILE_DIALOG_OPEN ? OFN_FILEMUSTEXIST : OFN_OVERWRITEPROMPT);
    chosen = mode == XXWIDGETS_FILE_DIALOG_OPEN ? GetOpenFileNameW(&dialog) : GetSaveFileNameW(&dialog);
    if (!chosen && buffer[0] && CommDlgExtendedError()) {
        /* A start name the dialog still refuses (a reserved device name, say): open it without one. */
        buffer[0] = 0;
        chosen = mode == XXWIDGETS_FILE_DIALOG_OPEN ? GetOpenFileNameW(&dialog) : GetSaveFileNameW(&dialog);
    }
    if (chosen) {
        int bytes = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, buffer, -1, NULL, 0, NULL, NULL);
        if (!bytes) {
            status = XXWIDGETS_PLATFORM_ERROR;
            goto done;
        }
        *path = malloc((size_t)bytes);
        if (!*path) {
            status = XXWIDGETS_OUT_OF_MEMORY;
            goto done;
        }
        if (!WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, buffer, -1, *path, bytes, NULL, NULL)) {
            status = XXWIDGETS_PLATFORM_ERROR;
            goto done;
        }
        *accepted = 1;
    } else if (CommDlgExtendedError()) status = XXWIDGETS_PLATFORM_ERROR;
done:
    free(caption);
    free(name);
    free(buffer);
    return status;
}

static xxwidgets_status win32_accept_file_drops(xxwidgets_widget *window, int accept)
{
    DragAcceptFiles((HWND)window->native, accept != 0);
    return XXWIDGETS_OK;
}

static RECT win32_hex_rect(HWND handle, int row, int column)
{
    RECT rect = {0};
    ListView_GetSubItemRect(handle, row, column, LVIR_BOUNDS, &rect);
    if (!column) rect.right = rect.left + ListView_GetColumnWidth(handle, 0);
    return rect;
}
static void win32_hex_draw_symbol(HDC dc, const wchar_t *text, int length, int x, int y, int width)
{
    SIZE glyph = {0};
    GetTextExtentPoint32W(dc, text, length, &glyph);
    if (glyph.cx > width) {
        int saved = SaveDC(dc);
        int drawn = 0;
        XFORM transform = {(FLOAT)width / glyph.cx, 0, 0, 1, (FLOAT)x, (FLOAT)y};
        if (SetGraphicsMode(dc, GM_ADVANCED) && SetWorldTransform(dc, &transform)) drawn = TextOutW(dc, 0, 0, text, length);
        RestoreDC(dc, saved);
        if (!drawn) {
            int original_height = glyph.cy;
            LOGFONTW description;
            HFONT fitted = NULL, previous = (HFONT)GetCurrentObject(dc, OBJ_FONT);
            if (GetObjectW(previous, sizeof(description), &description)) {
                TEXTMETRICW metrics;
                GetTextMetricsW(dc, &metrics);
                description.lfHeight = -MulDiv(metrics.tmHeight, width, glyph.cx);
                if (!description.lfHeight) description.lfHeight = -1;
                description.lfWidth = 0;
                fitted = CreateFontIndirectW(&description);
            }
            if (fitted) SelectObject(dc, fitted);
            GetTextExtentPoint32W(dc, text, length, &glyph);
            TextOutW(dc, x + (width - glyph.cx) / 2, y + (original_height - glyph.cy) / 2, text, length);
            if (fitted) {
                SelectObject(dc, previous);
                DeleteObject(fitted);
            }
        }
    } else {
        TextOutW(dc, x + (width - glyph.cx) / 2, y, text, length);
    }
}
static void win32_hex_weight_fonts(xxwidgets_widget *widget, HFONT base, HFONT *regular, HFONT *bold)
{
    xxwidgets_win32_widget *native = (xxwidgets_win32_widget *)widget->platform;
    LOGFONTW description;
    *regular = *bold = base;
    if (!native || !GetObjectW(base, sizeof(description), &description)) return;
    if (!native->hex_font_initialized || memcmp(&description, &native->hex_font_description, sizeof(description))) {
        LOGFONTW weighted = description;
        weighted.lfWeight = FW_NORMAL;
        HFONT plain = CreateFontIndirectW(&weighted);
        weighted.lfWeight = FW_BOLD;
        HFONT emphasized = CreateFontIndirectW(&weighted);
        if (!plain || !emphasized) {
            if (plain) DeleteObject(plain);
            if (emphasized) DeleteObject(emphasized);
            return;
        }
        if (native->hex_regular_font) DeleteObject(native->hex_regular_font);
        if (native->hex_bold_font) DeleteObject(native->hex_bold_font);
        native->hex_regular_font = plain;
        native->hex_bold_font = emphasized;
        native->hex_font_description = description;
        native->hex_font_initialized = 1;
    }
    *regular = native->hex_regular_font;
    *bold = native->hex_bold_font;
}

/* Paint using the original font's positions, regardless of a weight variant's
 * glyph advances. Hit testing and user-resized column widths keep their grid. */
static void win32_hex_text_part(HDC dc, HFONT base, HFONT paint, const wchar_t *text, int first, int length, int x, int y, const RECT *row_rect, COLORREF foreground,
                                COLORREF background)
{
    SIZE prefix = {0}, extent = {0};
    int *advances = length ? (int *)malloc((size_t)length * sizeof(*advances)) : NULL;
    HFONT previous = (HFONT)SelectObject(dc, base);
    GetTextExtentPoint32W(dc, text, first, &prefix);
    if (length && advances && GetTextExtentExPointW(dc, text + first, length, INT_MAX, NULL, advances, &extent)) {
        for (int i = length - 1; i > 0; --i) advances[i] -= advances[i - 1];
    } else {
        free(advances);
        advances = NULL;
        GetTextExtentPoint32W(dc, text + first, length, &extent);
    }
    RECT area = {x + prefix.cx, row_rect->top, x + prefix.cx + extent.cx, row_rect->bottom};
    SetTextColor(dc, foreground);
    SetBkColor(dc, background);
    SelectObject(dc, paint);
    ExtTextOutW(dc, area.left, y, ETO_OPAQUE | ETO_CLIPPED, &area, text + first, (UINT)length, advances);
    SelectObject(dc, previous);
    free(advances);
}
static LRESULT win32_disasm_draw(xxwidgets_widget *w, NMLVCUSTOMDRAW *draw)
{
    if (draw->nmcd.dwDrawStage == CDDS_PREPAINT) return CDRF_NOTIFYITEMDRAW;
    if (draw->nmcd.dwDrawStage == CDDS_ITEMPREPAINT) return CDRF_NOTIFYSUBITEMDRAW;
    if (draw->nmcd.dwDrawStage != (CDDS_ITEMPREPAINT | CDDS_SUBITEM)) return CDRF_DODEFAULT;
    HWND handle = (HWND)w->native;
    size_t row = (size_t)draw->nmcd.dwItemSpec, column = (size_t)draw->iSubItem;
    if (row >= xxwidgets_tabular_rows(w) || column > 4) return CDRF_DODEFAULT;
    const char *text = xxwidgets_tabular_cell(w, row, column);
    wchar_t *wide = NULL;
    if (win32_wide(text, &wide) != XXWIDGETS_OK) return CDRF_DODEFAULT;
    HDC dc = draw->nmcd.hdc;
    int saved = SaveDC(dc);
    HFONT font = (HFONT)SendMessageW(handle, WM_GETFONT, 0, 0);
    SelectObject(dc, font);
    RECT rect = win32_hex_rect(handle, (int)row, (int)column);
    IntersectClipRect(dc, rect.left, rect.top, rect.right, rect.bottom);
    TEXTMETRICW metrics;
    GetTextMetricsW(dc, &metrics);
    int x = rect.left + 2, y = rect.top + (rect.bottom - rect.top - metrics.tmHeight) / 2;
    int selected = !!(ListView_GetItemState(handle, (int)row, LVIS_SELECTED) & LVIS_SELECTED);
    COLORREF foreground = GetSysColor(selected ? COLOR_HIGHLIGHTTEXT : COLOR_WINDOWTEXT);
    COLORREF background = GetSysColor(selected ? COLOR_HIGHLIGHT : COLOR_WINDOW);
    SetTextColor(dc, foreground);
    SetBkColor(dc, background);
    ExtTextOutW(dc, x, y, ETO_OPAQUE | ETO_CLIPPED, &rect, wide, (UINT)wcslen(wide), NULL);
    xxwidgets_disasm_span spans[128];
    size_t count = xxwidgets_disasm_spans(w, row, column, selected, spans, 128);
    for (size_t i = 0; i < count; ++i) {
        int first = spans[i].start ? MultiByteToWideChar(CP_UTF8, 0, text, (int)spans[i].start, NULL, 0) : 0;
        int length = spans[i].length ? MultiByteToWideChar(CP_UTF8, 0, text + spans[i].start, (int)spans[i].length, NULL, 0) : 0;
        COLORREF fg = spans[i].foreground == UINT32_MAX ? foreground : win32_rgb(spans[i].foreground);
        COLORREF bg = spans[i].background == UINT32_MAX ? background : win32_rgb(spans[i].background);
        if (length > 0) win32_hex_text_part(dc, font, font, wide, first, length, x, y, &rect, fg, bg);
    }
    RestoreDC(dc, saved);
    free(wide);
    return CDRF_SKIPDEFAULT;
}

static LRESULT win32_hex_draw(xxwidgets_widget *w, NMLVCUSTOMDRAW *draw)
{
    if (draw->nmcd.dwDrawStage == CDDS_PREPAINT) return CDRF_NOTIFYITEMDRAW;
    if (draw->nmcd.dwDrawStage == CDDS_ITEMPREPAINT) return CDRF_NOTIFYSUBITEMDRAW;
    if (draw->nmcd.dwDrawStage != (CDDS_ITEMPREPAINT | CDDS_SUBITEM)) return CDRF_DODEFAULT;
    HWND handle = (HWND)w->native;
    size_t row = (size_t)draw->nmcd.dwItemSpec, column = (size_t)draw->iSubItem;
    if (row >= w->item_count || column > 2) return CDRF_DODEFAULT;
    const char *text = xxwidgets_hexview_cell(w, row, column);
    wchar_t *wide = NULL;
    if (win32_wide(text, &wide) != XXWIDGETS_OK) return CDRF_DODEFAULT;
    HDC dc = draw->nmcd.hdc;
    int saved = SaveDC(dc);
    HFONT base_font = (HFONT)SendMessageW(handle, WM_GETFONT, 0, 0);
    SelectObject(dc, base_font);
    RECT rect = win32_hex_rect(handle, (int)row, (int)column);
    IntersectClipRect(dc, rect.left, rect.top, rect.right, rect.bottom);
    TEXTMETRICW metrics;
    GetTextMetricsW(dc, &metrics);
    int x = rect.left + 2, y = rect.top + (rect.bottom - rect.top - metrics.tmHeight) / 2;
    if (column == 2) {
        SIZE cell = {0};
        GetTextExtentPoint32W(dc, L"0", 1, &cell);
        if (cell.cx < 1) cell.cx = 1;
        FillRect(dc, &rect, GetSysColorBrush(COLOR_WINDOW));
        SetBkMode(dc, TRANSPARENT);
        xxwidgets_hex_span symbols[64];
        size_t count = xxwidgets_hexview_spans(w, row, column, symbols);
        for (size_t i = 0; i < count; ++i) {
            size_t cell_offset, cells;
            xxwidgets_hexview_symbol_layout(w, row, &symbols[i], &cell_offset, &cells);
            RECT slot = {x + (int)cell_offset * cell.cx, rect.top, 0, rect.bottom};
            slot.right = slot.left + (int)cells * cell.cx;
            int highlighted = xxwidgets_hexview_contains(w, symbols[i].offset, symbols[i].bytes);
            uint32_t tint;
            if (!highlighted && xxwidgets_hexview_highlight_span(w, symbols[i].offset, symbols[i].bytes, &tint)) {
                HBRUSH brush = CreateSolidBrush(RGB((tint >> 16) & 255, (tint >> 8) & 255, tint & 255));
                FillRect(dc, &slot, brush);
                DeleteObject(brush);
            }
            if (highlighted) FillRect(dc, &slot, GetSysColorBrush(COLOR_HIGHLIGHT));
            if (symbols[i].length) {
                int start = symbols[i].start ? MultiByteToWideChar(CP_UTF8, 0, text, (int)symbols[i].start, NULL, 0) : 0;
                int length = MultiByteToWideChar(CP_UTF8, 0, text + symbols[i].start, (int)symbols[i].length, NULL, 0);
                SetTextColor(dc, GetSysColor(highlighted ? COLOR_HIGHLIGHTTEXT : COLOR_WINDOWTEXT));
                win32_hex_draw_symbol(dc, wide + start, length, slot.left, y, cell.cx);
            }
            SetTextColor(dc, GetSysColor(COLOR_GRAYTEXT));
            for (size_t byte = symbols[i].length ? 1 : 0; byte < cells; ++byte) win32_hex_draw_symbol(dc, L"\x00b7", 1, slot.left + (int)byte * cell.cx, y, cell.cx);
        }
        RestoreDC(dc, saved);
        free(wide);
        return CDRF_SKIPDEFAULT;
    }
    SetTextColor(dc, GetSysColor(COLOR_WINDOWTEXT));
    SetBkColor(dc, GetSysColor(COLOR_WINDOW));
    int bold_nonzero = 0;
    (void)xxwidgets_hexview_get_bold_nonzero(w, &bold_nonzero);
    HFONT regular_font = base_font, bold_font = base_font;
    if (column == 1 && bold_nonzero) win32_hex_weight_fonts(w, base_font, &regular_font, &bold_font);
    FillRect(dc, &rect, GetSysColorBrush(COLOR_WINDOW));
    win32_hex_text_part(dc, base_font, regular_font, wide, 0, (int)wcslen(wide), x, y, &rect, GetSysColor(COLOR_WINDOWTEXT), GetSysColor(COLOR_WINDOW));
    xxwidgets_hex_span spans[64];
    size_t all_count = xxwidgets_hexview_spans(w, row, column, spans);
    for (size_t i = 0; i < all_count; ++i) {
        uint32_t tint;
        if (!xxwidgets_hexview_highlight_span(w, spans[i].offset, spans[i].bytes, &tint)) continue;
        int start = spans[i].start ? MultiByteToWideChar(CP_UTF8, 0, text, (int)spans[i].start, NULL, 0) : 0;
        int amount = MultiByteToWideChar(CP_UTF8, 0, text + spans[i].start, (int)spans[i].length, NULL, 0);
        win32_hex_text_part(dc, base_font, regular_font, wide, start, amount, x, y, &rect, GetSysColor(COLOR_WINDOWTEXT),
                            RGB((tint >> 16) & 255, (tint >> 8) & 255, tint & 255));
    }
    size_t count = xxwidgets_hexview_selection_spans(w, row, column, spans);
    for (size_t i = 0; i < count; ++i) {
        int start = spans[i].start ? MultiByteToWideChar(CP_UTF8, 0, text, (int)spans[i].start, NULL, 0) : 0;
        int length = MultiByteToWideChar(CP_UTF8, 0, text + spans[i].start, (int)spans[i].length, NULL, 0);
        win32_hex_text_part(dc, base_font, regular_font, wide, start, length, x, y, &rect, GetSysColor(COLOR_HIGHLIGHTTEXT), GetSysColor(COLOR_HIGHLIGHT));
    }
    size_t bold_count = xxwidgets_hexview_bold_spans(w, row, column, spans);
    xxwidgets_hex_span units[64];
    size_t unit_count = bold_count ? xxwidgets_hexview_spans(w, row, column, units) : 0;
    for (size_t i = 0; i < bold_count; ++i) {
        for (size_t j = 0; j < unit_count; ++j) {
            size_t first = spans[i].start > units[j].start ? spans[i].start : units[j].start;
            size_t end = spans[i].start + spans[i].length;
            if (end > units[j].start + units[j].length) end = units[j].start + units[j].length;
            if (first >= end) continue;
            uint32_t tint;
            int selected = xxwidgets_hexview_contains(w, units[j].offset, units[j].bytes);
            COLORREF background = GetSysColor(COLOR_WINDOW);
            if (selected) background = GetSysColor(COLOR_HIGHLIGHT);
            else if (xxwidgets_hexview_highlight_span(w, units[j].offset, units[j].bytes, &tint)) background = RGB((tint >> 16) & 255, (tint >> 8) & 255, tint & 255);
            win32_hex_text_part(dc, base_font, bold_font, wide, (int)first, (int)(end - first), x, y, &rect,
                                GetSysColor(selected ? COLOR_HIGHLIGHTTEXT : COLOR_WINDOWTEXT), background);
        }
    }
    RestoreDC(dc, saved);
    free(wide);
    return CDRF_SKIPDEFAULT;
}
/* activate 0: a hover probe, which leaves the active column alone; column
 * receives the hit column (1 elements, 2 symbols) when not NULL. */
static size_t win32_hex_hit_at(xxwidgets_widget *w, POINT point, size_t *bytes, unsigned int *column, int activate)
{
    *bytes = 1;
    if (column) *column = 0;
    HWND handle = (HWND)w->native;
    LVHITTESTINFO hit;
    memset(&hit, 0, sizeof(hit));
    hit.pt = point;
    int row = ListView_SubItemHitTest(handle, &hit);
    if (row < 0 || hit.iSubItem < 0 || hit.iSubItem > 2) return SIZE_MAX;
    if (column) *column = (unsigned int)hit.iSubItem;
    RECT rect = win32_hex_rect(handle, row, hit.iSubItem);
    const char *text = xxwidgets_hexview_cell(w, (size_t)row, (size_t)hit.iSubItem);
    wchar_t *wide = NULL;
    if (win32_wide(text, &wide) != XXWIDGETS_OK) return SIZE_MAX;
    HDC dc = GetDC(handle);
    HFONT previous = (HFONT)SelectObject(dc, (HFONT)SendMessageW(handle, WM_GETFONT, 0, 0));
    if (hit.iSubItem == 2) {
        SIZE cell = {0};
        GetTextExtentPoint32W(dc, L"0", 1, &cell);
        if (cell.cx < 1) cell.cx = 1;
        size_t byte = point.x > rect.left + 2 ? (size_t)((point.x - rect.left - 2) / cell.cx) : 0;
        xxwidgets_hex_span span;
        size_t offset = SIZE_MAX;
        if (xxwidgets_hexview_hit_span(w, (size_t)row, 2, byte, &span)) {
            offset = span.offset;
            *bytes = span.bytes;
        }
        SelectObject(dc, previous);
        ReleaseDC(handle, dc);
        free(wide);
        if (offset != SIZE_MAX && activate) xxwidgets_hexview_activate_column(w, 2);
        return offset;
    }
    int at = 0, length = (int)wcslen(wide);
    while (at < length) {
        int next = at + 1;
        if (wide[at] >= 0xd800 && wide[at] <= 0xdbff && next < length) ++next;
        SIZE extent;
        GetTextExtentPoint32W(dc, wide, next, &extent);
        if (point.x - rect.left - 2 < extent.cx) break;
        at = next;
    }
    size_t index = at ? (size_t)WideCharToMultiByte(CP_UTF8, 0, wide, at, NULL, 0, NULL, NULL) : 0;
    SelectObject(dc, previous);
    ReleaseDC(handle, dc);
    free(wide);
    size_t offset = xxwidgets_hexview_hit(w, (size_t)row, (size_t)hit.iSubItem, index);
    if (offset != SIZE_MAX && activate) xxwidgets_hexview_activate_column(w, (unsigned)hit.iSubItem);
    return offset;
}
static size_t win32_hex_hit(xxwidgets_widget *w, POINT point, size_t *bytes)
{
    return win32_hex_hit_at(w, point, bytes, NULL, 1);
}
/* Width of one mark column: every column is as wide as the widest label. */
static int win32_tree_mark_width(xxwidgets_widget *control, HDC dc, int row_height)
{
    int width = row_height + row_height / 2;
    size_t mark, count = xxwidgets_treeview_mark_count(control);
    for (mark = 0; mark < count; ++mark) {
        wchar_t *label;
        SIZE size;
        if (win32_wide(xxwidgets_treeview_mark_label(control, mark), &label) != XXWIDGETS_OK) continue;
        if (GetTextExtentPoint32W(dc, label, (int)wcslen(label), &size) && size.cx + row_height > width) width = size.cx + row_height;
        free(label);
    }
    return width;
}

/* Mark columns sit at the right edge of the client area, so they stay put
 * while the tree scrolls sideways. Returns the mark under x, or SIZE_MAX. */
static size_t win32_tree_mark_at(xxwidgets_widget *control, HWND handle, int x, int row_height)
{
    RECT client;
    HDC dc;
    HFONT font, previous = NULL;
    int width;
    size_t count = xxwidgets_treeview_mark_count(control);
    if (!count || !GetClientRect(handle, &client) || !(dc = GetDC(handle))) return SIZE_MAX;
    font = (HFONT)SendMessageW(handle, WM_GETFONT, 0, 0);
    if (font) previous = (HFONT)SelectObject(dc, font);
    width = win32_tree_mark_width(control, dc, row_height);
    if (previous) SelectObject(dc, previous);
    ReleaseDC(handle, dc);
    if (x >= client.right || x < client.right - width * (int)count) return SIZE_MAX;
    return count - 1 - (size_t)((client.right - 1 - x) / width);
}

#define WIN32_DARK_FACE RGB(45, 45, 45)
#define WIN32_DARK_WINDOW RGB(30, 30, 30)
#define WIN32_DARK_TEXT RGB(230, 230, 230)

static int win32_dark(const xxwidgets_widget *widget)
{
    const xxwidgets_win32_widget *window = widget->parent ? widget->parent->platform : widget->platform;
    return window && window->app_dark;
}

/* Paired colors also follow a dark high-contrast palette. */
static int win32_dark_background(COLORREF window, COLORREF text)
{
    return GetRValue(window) + GetGValue(window) + GetBValue(window) < GetRValue(text) + GetGValue(text) + GetBValue(text);
}

static HBRUSH win32_dc_brush(HDC dc, COLORREF color)
{
    SetDCBrushColor(dc, color);
    return (HBRUSH)GetStockObject(DC_BRUSH);
}

/* Light or dark pair of a node's colors for the current window palette. */
static void win32_tree_colors(xxwidgets_widget *control, size_t index, uint32_t *foreground, uint32_t *background)
{
    xxwidgets_tree_color colors = xxwidgets_treeview_node_color(control, index);
    int dark = win32_dark(control) || win32_dark_background(GetSysColor(COLOR_WINDOW), GetSysColor(COLOR_WINDOWTEXT));
    *foreground = dark ? colors.dark_foreground : colors.foreground;
    *background = dark ? colors.dark_background : colors.background;
}

static COLORREF win32_rgb(uint32_t color)
{
    return RGB((color >> 16) & 255, (color >> 8) & 255, color & 255);
}

/* As DIE draws its S and ? columns: the labels in the row's own colors. */
static void win32_tree_draw_marks(xxwidgets_widget *control, NMTVCUSTOMDRAW *draw)
{
    HWND handle = draw->nmcd.hdr.hwndFrom;
    HDC dc = draw->nmcd.hdc;
    RECT client, row = draw->nmcd.rc;
    size_t mark, count = xxwidgets_treeview_mark_count(control), index = (size_t)draw->nmcd.lItemlParam;
    unsigned int marks = xxwidgets_treeview_node_marks(control, index);
    uint32_t foreground, background;
    int width, height = row.bottom - row.top, left, mode;
    COLORREF text;
    COLORREF background_color;
    int dark = win32_dark(control);
    int selected, themed;
    if (!count || !GetClientRect(handle, &client) || height <= 0) return;
    win32_tree_colors(control, index, &foreground, &background);
    /* A selected row's marks take the selection colors, as its text does. */
    selected = control->enabled && (draw->nmcd.uItemState & CDIS_SELECTED) != 0;
    /* The Explorer look (XXWIDGETS_TREE_ARROWS) selects in a light tint of
     * the highlight with the row's own text color. */
    themed = selected && (control->tree_style & XXWIDGETS_TREE_ARROWS) != 0;
    text = SetTextColor(dc, !control->enabled          ? GetSysColor(COLOR_GRAYTEXT)
                            : selected && !themed      ? GetSysColor(GetFocus() == handle ? COLOR_HIGHLIGHTTEXT : COLOR_BTNTEXT)
                            : foreground != UINT32_MAX ? win32_rgb(foreground)
                            : dark                     ? WIN32_DARK_TEXT
                                                       : GetSysColor(COLOR_WINDOWTEXT));
    mode = SetBkMode(dc, TRANSPARENT);
    width = win32_tree_mark_width(control, dc, height);
    left = client.right - width * (int)count;
    row.left = left;
    row.right = client.right;
    background_color = dark ? WIN32_DARK_WINDOW : GetSysColor(COLOR_WINDOW);
    if (themed) {
        COLORREF tint = GetSysColor(COLOR_HIGHLIGHT), window = background_color;
        background_color = RGB((GetRValue(tint) + 3 * GetRValue(window)) / 4, (GetGValue(tint) + 3 * GetGValue(window)) / 4,
                               (GetBValue(tint) + 3 * GetBValue(window)) / 4);
    } else if (selected) background_color = GetSysColor(GetFocus() == handle ? COLOR_HIGHLIGHT : COLOR_BTNFACE);
    else if (background != UINT32_MAX && control->enabled) background_color = win32_rgb(background);
    FillRect(dc, &row, win32_dc_brush(dc, background_color));
    for (mark = 0; mark < count; ++mark) {
        RECT cell = {left + width * (int)mark, row.top, left + width * (int)(mark + 1), row.bottom};
        wchar_t *label;
        if (!(marks >> mark & 1u) || win32_wide(xxwidgets_treeview_mark_label(control, mark), &label) != XXWIDGETS_OK) continue;
        DrawTextW(dc, label, -1, &cell, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        free(label);
    }
    SetBkMode(dc, mode);
    SetTextColor(dc, text);
}

/* Per-node scan colors and marks. Pure painting, so it also runs while nodes
 * are being synchronized: rebuilding the tree paints it then, and no later
 * pass does. */
static LRESULT win32_tree_draw(xxwidgets_widget *control, NMTVCUSTOMDRAW *draw)
{
    if (draw->nmcd.dwDrawStage == CDDS_PREPAINT) return CDRF_NOTIFYITEMDRAW;
    if (draw->nmcd.dwDrawStage == CDDS_ITEMPOSTPAINT) {
        win32_tree_draw_marks(control, draw);
        return CDRF_DODEFAULT;
    }
    if (draw->nmcd.dwDrawStage == CDDS_ITEMPREPAINT) {
        uint32_t color, background;
        win32_tree_colors(control, (size_t)draw->nmcd.lItemlParam, &color, &background);
        if (color != UINT32_MAX && !(draw->nmcd.uItemState & (CDIS_SELECTED | CDIS_DISABLED))) draw->clrText = RGB((color >> 16) & 255, (color >> 8) & 255, color & 255);
        if (background != UINT32_MAX && !(draw->nmcd.uItemState & (CDIS_SELECTED | CDIS_DISABLED)))
            draw->clrTextBk = RGB((background >> 16) & 255, (background >> 8) & 255, background & 255);
        if (xxwidgets_treeview_mark_count(control)) return CDRF_NOTIFYPOSTPAINT;
    }
    return CDRF_DODEFAULT;
}

/* Lowers a window's minimum in cells to the client cells the work area of
 * its monitor holds: a layout minimum larger than the screen (a large font,
 * scaling, a small screen) must not keep the window and its bottom buttons
 * off the screen. GTK and Cocoa cap theirs the same way. */
static void win32_work_area_cells(const xxwidgets_widget *widget, HWND handle, int *columns, int *rows)
{
    const win32_scale *state = win32_widget_scale(widget);
    MONITORINFO monitor;
    RECT frame = {0, 0, 0, 0};
    int most;
    ZeroMemory(&monitor, sizeof(monitor));
    monitor.cbSize = sizeof(monitor);
    if (!state || state->cell_width <= 0 || state->cell_height <= 0 || !GetMonitorInfoW(MonitorFromWindow(handle, MONITOR_DEFAULTTONEAREST), &monitor) ||
        !win32_adjust_frame(widget, &frame, (DWORD)GetWindowLongPtrW(handle, GWL_STYLE), widget->menu_count != 0, (DWORD)GetWindowLongPtrW(handle, GWL_EXSTYLE)))
        return;
    most = (monitor.rcWork.right - monitor.rcWork.left - (frame.right - frame.left)) / state->cell_width;
    if (most > 0 && *columns > most) *columns = most;
    most = (monitor.rcWork.bottom - monitor.rcWork.top - (frame.bottom - frame.top)) / state->cell_height;
    if (most > 0 && *rows > most) *rows = most;
}

/* The smallest frame a window may be given: the layout minimum of
 * xxwidgets_window_set_minimum_size (or a resizable text dialog's own), held
 * to the work area, plus what its style adds. 0 when it has none. */
static int win32_minimum_frame(const xxwidgets_widget *widget, HWND handle, int *width, int *height)
{
    const win32_scale *state = win32_widget_scale(widget);
    const xxwidgets_win32_widget *native = (const xxwidgets_win32_widget *)widget->platform;
    int columns = widget->has_minimum ? widget->min_columns : 0, rows = widget->has_minimum ? widget->min_rows : 0;
    int client_width, client_height;
    RECT frame;
    if (native && native->about_resizable) {
        if (columns < XXWIDGETS_WIN32_TEXT_MIN_COLUMNS) columns = XXWIDGETS_WIN32_TEXT_MIN_COLUMNS;
        if (rows < XXWIDGETS_WIN32_TEXT_MIN_ROWS) rows = XXWIDGETS_WIN32_TEXT_MIN_ROWS;
    }
    if (!state || widget->kind != XXWIDGETS_WINDOW || (columns <= 0 && rows <= 0 && widget->min_frame_width <= 0 && widget->min_frame_height <= 0)) return 0;
    win32_work_area_cells(widget, handle, &columns, &rows);
    client_width = columns > 0 ? columns * state->cell_width : 0;
    client_height = rows > 0 ? rows * state->cell_height : 0;
    /* A measured minimum (xxwidgets_window_set_minimum_frame) in pixels, held
     * to the work area the same way. */
    if (widget->min_frame_width > 0 || widget->min_frame_height > 0) {
        MONITORINFO monitor;
        RECT decoration = {0, 0, 0, 0};
        int frame_width = widget->min_frame_width, frame_height = widget->min_frame_height;
        ZeroMemory(&monitor, sizeof(monitor));
        monitor.cbSize = sizeof(monitor);
        if (GetMonitorInfoW(MonitorFromWindow(handle, MONITOR_DEFAULTTONEAREST), &monitor) &&
            win32_adjust_frame(widget, &decoration, (DWORD)GetWindowLongPtrW(handle, GWL_STYLE), widget->menu_count != 0, (DWORD)GetWindowLongPtrW(handle, GWL_EXSTYLE))) {
            int most_width = monitor.rcWork.right - monitor.rcWork.left - (decoration.right - decoration.left);
            int most_height = monitor.rcWork.bottom - monitor.rcWork.top - (decoration.bottom - decoration.top);
            if (most_width > 0 && frame_width > most_width) frame_width = most_width;
            if (most_height > 0 && frame_height > most_height) frame_height = most_height;
        }
        if (client_width < frame_width) client_width = frame_width;
        if (client_height < frame_height) client_height = frame_height;
    }
    frame.left = frame.top = 0;
    frame.right = client_width;
    frame.bottom = client_height;
    if (!win32_adjust_frame(widget, &frame, (DWORD)GetWindowLongPtrW(handle, GWL_STYLE), widget->menu_count != 0, (DWORD)GetWindowLongPtrW(handle, GWL_EXSTYLE))) return 0;
    *width = frame.right - frame.left;
    *height = frame.bottom - frame.top;
    return 1;
}

/* The rect follows the client area, in whole cells. */
static void win32_window_resized(xxwidgets_widget *widget, HWND handle, int notify)
{
    const win32_scale *state = win32_widget_scale(widget);
    xxwidgets_win32_widget *native = (xxwidgets_win32_widget *)widget->platform;
    RECT client;
    if (!native || !GetClientRect(handle, &client)) return;
    widget->rect.width = (client.right - client.left) / state->cell_width;
    widget->rect.height = (client.bottom - client.top) / state->cell_height;
    if (widget->rect.width < 1) widget->rect.width = 1;
    if (widget->rect.height < 1) widget->rect.height = 1;
    native->applied_rect = widget->rect;
    /* A placed window's frame is its client area, also after the user sized it. */
    if (widget->has_frame && client.right > client.left && client.bottom > client.top) {
        widget->frame.x = widget->frame.y = 0;
        widget->frame.width = client.right - client.left > 32767 ? 32767 : client.right - client.left;
        widget->frame.height = client.bottom - client.top > 32767 ? 32767 : client.bottom - client.top;
    }
    if (notify) xxwidgets_emit(widget, XXWIDGETS_EVENT_RESIZE, 0);
}

/* A resizable text dialog: the text fills the window above the button row,
 * and the buttons keep that bottom row and their side (Copy all on the left,
 * Close on the right). For every size, also one set while syncing. */
static void win32_about_layout(xxwidgets_widget *window, HWND handle)
{
    const win32_scale *state = win32_widget_scale(window);
    xxwidgets_win32_widget *native = (xxwidgets_win32_widget *)window->platform;
    xxwidgets_widget *child;
    RECT client;
    int columns, rows, width, height, padding;
    if (!native || !native->about_resizable || !native->about_edit || !GetClientRect(handle, &client)) return;
    padding = 2 * state->cell_width;
    columns = client.right / state->cell_width;
    rows = client.bottom / state->cell_height;
    width = client.right - 2 * padding;
    height = (rows - 5) * state->cell_height;
    MoveWindow(native->about_edit, padding, state->cell_height, width > state->cell_width ? width : state->cell_width,
               height > state->cell_height ? height : state->cell_height, TRUE);
    if (columns == native->about_columns && rows == native->about_rows) return;
    ++window->app->syncing;
    for (child = window->app->widgets; child; child = child->next)
        if (child->parent == window && child->kind == XXWIDGETS_BUTTON && child->native) {
            if (2 * child->rect.x + child->rect.width > native->about_columns) child->rect.x += columns - native->about_columns;
            child->rect.y += rows - native->about_rows;
            if (child->rect.x < 0) child->rect.x = 0;
            if (child->rect.y < 0) child->rect.y = 0;
            (void)win32_sync(child);
        }
    --window->app->syncing;
    native->about_columns = columns;
    native->about_rows = rows;
}

/* The cell sample: how much wider than the message font's a font's text runs
 * is measured on these letters (Windows' dialog base units use them too). */
static const wchar_t win32_cell_sample[] = L"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz";

/* The width of the cell sample in font, 0 if it cannot be measured, and the
 * font's metrics. */
static int win32_cell_sample_width(HDC dc, HFONT font, TEXTMETRICW *metrics)
{
    HGDIOBJ previous = SelectObject(dc, font);
    SIZE extent = {0, 0};
    int measured;
    if (!previous || previous == HGDI_ERROR) return 0;
    measured = GetTextMetricsW(dc, metrics) && GetTextExtentPoint32W(dc, win32_cell_sample, (int)(sizeof(win32_cell_sample) / sizeof(win32_cell_sample[0])) - 1, &extent);
    SelectObject(dc, previous);
    return measured && extent.cx > 0 ? extent.cx : 0;
}

/* The cells follow the Controls font. The message font gives the base cell
 * (its average character by its line height plus 4 pixels), and exactly that
 * cell as the Controls font, also when named. Another font's cell is its line
 * height plus 4 pixels high and the base cell widened as much as its text runs
 * wider, rounded up from a quarter of a pixel (a font a percent wider, or an
 * italic one, keeps the base width). Only when the base text could not be
 * measured is it as wide as the font's average character. It is never
 * smaller than the base cell: a check box's square and a button's frame do
 * not shrink with the text, and a layout made for the base cell counts on the
 * room they take there. Nor does it grow past the cell in which a
 * XXWIDGETS_WIN32_FIT_COLUMNS x XXWIDGETS_WIN32_FIT_ROWS dialog fits the
 * primary work area: a larger font is clipped there, as every font was before
 * the cells followed it, and the dialog's buttons stay on the screen. */
static void win32_cell_size(const xxwidgets_win32_app *state, HFONT font, int *width, int *height)
{
    TEXTMETRICW metrics;
    RECT work, frame = {0, 0, 0, 0};
    HDC dc;
    int sample;
    *width = state->base_cell_width;
    *height = state->base_cell_height;
    if (!font || font == state->font || (dc = GetDC(NULL)) == NULL) return;
    sample = win32_cell_sample_width(dc, font, &metrics);
    ReleaseDC(NULL, dc);
    if (!sample) return;
    if (state->base_sample_width <= 0) {
        if (*width < metrics.tmAveCharWidth) *width = metrics.tmAveCharWidth;
    } else if (sample > state->base_sample_width) {
        int64_t widened = ((int64_t)state->base_cell_width * sample + (int64_t)state->base_sample_width * 3 / 4) / state->base_sample_width;
        if (*width < widened) *width = widened > 4096 ? 4096 : (int)widened;
    }
    if (*height < metrics.tmHeight + metrics.tmExternalLeading + 4) *height = metrics.tmHeight + metrics.tmExternalLeading + 4;
    if (SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0) && AdjustWindowRectEx(&frame, WS_OVERLAPPEDWINDOW, FALSE, 0)) {
        int most_width = (work.right - work.left - (frame.right - frame.left)) / XXWIDGETS_WIN32_FIT_COLUMNS;
        int most_height = (work.bottom - work.top - (frame.bottom - frame.top)) / XXWIDGETS_WIN32_FIT_ROWS;
        if (*width > most_width) *width = most_width > state->base_cell_width ? most_width : state->base_cell_width;
        if (*height > most_height) *height = most_height > state->base_cell_height ? most_height : state->base_cell_height;
    }
}

/* After the cells changed (as GTK's grid_fit widens its grid): every control
 * takes its rect in the new cells, and every window its rect's new size where
 * it is, held to the work area of its monitor. The window's rect then follows
 * its frame, and it reports RESIZE once events run, so a program that places
 * controls in pixels places them again. A window held smaller or moved gets
 * its own size and place back at the next relayout, unless it was moved or
 * resized since (the held_* fields). A maximized window keeps its frame; a
 * minimized one is restored to the new size. The font and optimization
 * dialogs place their controls themselves and are left to it. */
static void win32_cells_relayout(xxwidgets_app *app, const xxwidgets_widget *only)
{
    xxwidgets_widget *widget;
    ++app->syncing;
    for (widget = app->widgets; widget; widget = widget->next) {
        xxwidgets_win32_widget *native = (xxwidgets_win32_widget *)widget->platform;
        const win32_scale *state = win32_widget_scale(widget);
        const xxwidgets_widget *top = widget;
        HWND handle = (HWND)widget->native;
        MONITORINFO monitor = {sizeof(monitor), {0, 0, 0, 0}, {0, 0, 0, 0}, 0};
        RECT frame;
        POINT origin;
        int x, y, width, height, on_monitor, requested_width, requested_height, held = 0, give_back = 0;
        while (top->parent) top = top->parent;
        if (only && (widget == only || top != only)) continue;
        if (widget->has_frame) {
            /* Placed in pixels (xxwidgets_widget_set_frame): its program
             * places it again on the RESIZE its window gets (posted below,
             * or here for a placed window). */
            if (widget->kind == XXWIDGETS_WINDOW && handle) PostMessageW(handle, XXWIDGETS_WIN32_RESIZED, 0, 0);
            continue;
        }
        if (native && handle && widget->kind == XXWIDGETS_WINDOW && native->held) {
            /* Held by an earlier relayout and neither moved nor resized since:
             * it asks for its own size again, where it was. */
            if (GetWindowRect(handle, &frame) && EqualRect(&frame, &native->held_frame) && widget->rect.width == native->held_rect.width &&
                widget->rect.height == native->held_rect.height) {
                widget->rect.width = native->held_width;
                widget->rect.height = native->held_height;
                give_back = 1;
            }
            native->held = 0;
        }
        requested_width = widget->rect.width;
        requested_height = widget->rect.height;
        if (!native || !handle || !top->platform || ((const xxwidgets_win32_widget *)top->platform)->font_layout ||
            win32_geometry(widget, (DWORD)GetWindowLongPtrW(handle, GWL_STYLE), (DWORD)GetWindowLongPtrW(handle, GWL_EXSTYLE), &x, &y, &width, &height) != XXWIDGETS_OK)
            continue;
        if (widget->kind != XXWIDGETS_WINDOW) {
            if (widget->kind == XXWIDGETS_COMBOBOX) height += 10 * state->cell_height;
            SetWindowPos(native->hex_container ? native->hex_container : handle, NULL, x, y, width, height, SWP_NOACTIVATE | SWP_NOZORDER);
            native->applied_rect = widget->rect;
            continue;
        }
        on_monitor = GetMonitorInfoW(MonitorFromWindow(handle, MONITOR_DEFAULTTONEAREST), &monitor);
        if (on_monitor) {
            if (width > monitor.rcWork.right - monitor.rcWork.left) {
                width = monitor.rcWork.right - monitor.rcWork.left;
                held = 1;
            }
            if (height > monitor.rcWork.bottom - monitor.rcWork.top) {
                height = monitor.rcWork.bottom - monitor.rcWork.top;
                held = 1;
            }
        }
        if (IsIconic(handle)) {
            /* Its rect stays the size it is restored to (see win32_sync). */
            WINDOWPLACEMENT placement;
            placement.length = sizeof(placement);
            if (GetWindowPlacement(handle, &placement)) {
                placement.rcNormalPosition.right = placement.rcNormalPosition.left + width;
                placement.rcNormalPosition.bottom = placement.rcNormalPosition.top + height;
                placement.showCmd = (GetWindowLongPtrW(handle, GWL_STYLE) & WS_VISIBLE) ? SW_SHOWMINNOACTIVE : SW_HIDE;
                SetWindowPlacement(handle, &placement);
            }
            continue;
        }
        if (!GetWindowRect(handle, &frame)) continue;
        origin.x = give_back ? native->held_origin.x : frame.left;
        origin.y = give_back ? native->held_origin.y : frame.top;
        if (!IsZoomed(handle)) {
            x = origin.x;
            y = origin.y;
            if (on_monitor) {
                if (x + width > monitor.rcWork.right) x = monitor.rcWork.right - width;
                if (x < monitor.rcWork.left) x = monitor.rcWork.left;
                if (y + height > monitor.rcWork.bottom) y = monitor.rcWork.bottom - height;
                if (y < monitor.rcWork.top) y = monitor.rcWork.top;
            }
            if (x != origin.x || y != origin.y) held = 1;
            if (SetWindowPos(handle, NULL, x, y, width, height, SWP_NOACTIVATE | SWP_NOZORDER)) SetRect(&frame, x, y, x + width, y + height);
        }
        /* Moving a window can send WM_DPICHANGED synchronously. */
        state = win32_widget_scale(widget);
        widget->rect.x = frame.left / state->cell_width;
        widget->rect.y = frame.top / state->cell_height;
        win32_window_resized(widget, handle, 0);
        if (held && !IsZoomed(handle) && GetWindowRect(handle, &native->held_frame)) {
            native->held = 1;
            native->held_width = requested_width;
            native->held_height = requested_height;
            native->held_origin = origin;
            native->held_rect = widget->rect;
        }
        win32_about_layout(widget, handle);
        PostMessageW(handle, XXWIDGETS_WIN32_RESIZED, 0, 0);
    }
    --app->syncing;
}

static void win32_dpi_changed(xxwidgets_widget *window, int dpi, const RECT *suggested)
{
    xxwidgets_win32_widget *native = window->platform;
    HWND handle = (HWND)window->native;
    if (!native || !suggested || !dpi) return;
    ++window->app->syncing;
    if (win32_window_scale(window, dpi, &window->app->font_options)) {
        RECT position;
        native->held = 0;
        SetWindowPos(handle, NULL, suggested->left, suggested->top, suggested->right - suggested->left, suggested->bottom - suggested->top,
                     SWP_NOACTIVATE | SWP_NOZORDER);
        if (GetWindowRect(handle, &position)) {
            window->rect.x = position.left / win32_widget_scale(window)->cell_width;
            window->rect.y = position.top / win32_widget_scale(window)->cell_height;
        }
        win32_window_resized(window, handle, 0);
        win32_cells_relayout(window->app, window);
        PostMessageW(handle, XXWIDGETS_WIN32_RESIZED, 0, 0);
    }
    --window->app->syncing;
}

/* An owner-data table borrows one filtered cell only for this notification.
 * Fill the control's buffer, never a pointer into the replaceable model. */
static void win32_table_text(const xxwidgets_widget *widget, int row, int column, void *buffer, int capacity, int unicode)
{
    const char *cell;
    wchar_t *wide = NULL;
    if (!buffer || buffer == LPSTR_TEXTCALLBACKW || capacity <= 0) return;
    if (unicode) ((wchar_t *)buffer)[0] = 0;
    else ((char *)buffer)[0] = 0;
    if (capacity == 1 || row < 0 || column < 0 || (size_t)row >= xxwidgets_tabular_rows(widget) || (size_t)column >= xxwidgets_tabular_column_count(widget))
        return;
    cell = xxwidgets_tabular_cell(widget, (size_t)row, (size_t)column);
    if (!cell) return;
    if (unicode && MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, cell, -1, buffer, capacity)) return;
    /* Short buffers must still contain complete characters, including pairs
     * of UTF-16 surrogates. ANSI notifications use the active code page. */
    if (unicode) ((wchar_t *)buffer)[0] = 0;
    if (win32_wide(cell, &wide) != XXWIDGETS_OK) return;
    if (unicode) {
        size_t length = wcslen(wide);
        if (length >= (size_t)capacity) length = (size_t)capacity - 1;
        if (length && IS_HIGH_SURROGATE(wide[length - 1])) --length;
        memcpy(buffer, wide, length * sizeof(*wide));
        ((wchar_t *)buffer)[length] = 0;
    } else {
        int used = 0;
        for (const wchar_t *ch = wide; *ch && used < capacity - 1;) {
            int units = IS_HIGH_SURROGATE(*ch) ? 2 : 1;
            int bytes = WideCharToMultiByte(CP_ACP, 0, ch, units, (char *)buffer + used, capacity - 1 - used, NULL, NULL);
            if (!bytes) break;
            used += bytes;
            ch += units;
        }
        ((char *)buffer)[used] = 0;
    }
    free(wide);
}

/* Contrast themes take precedence without losing the user's choice. In
 * System mode COLOR_WINDOW and COLOR_WINDOWTEXT alone do not reflect the
 * app preference. Use the classic colors if that preference is missing. */
static int win32_app_dark(const xxwidgets_app *app)
{
    const xxwidgets_win32_app *state = app->platform;
    HIGHCONTRASTW contrast = {0};
    DWORD light, size = sizeof(light);
    contrast.cbSize = sizeof(contrast);
    if (!SystemParametersInfoW(SPI_GETHIGHCONTRAST, contrast.cbSize, &contrast, 0) || (contrast.dwFlags & HCF_HIGHCONTRASTON)) return 0;
    if (state->color_scheme != XXWIDGETS_COLORS_SYSTEM) return state->color_scheme == XXWIDGETS_COLORS_DARK;
    return RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize", L"AppsUseLightTheme", RRF_RT_REG_DWORD,
                        NULL, &light, &size) == ERROR_SUCCESS && size == sizeof(light) && light == 0;
}

/* Load theme support on demand so the backend still links on older systems. */
static void win32_set_theme(HWND handle, LPCWSTR name)
{
    typedef HRESULT(WINAPI * set_theme_fn)(HWND, LPCWSTR, LPCWSTR);
    HMODULE theme = GetModuleHandleW(L"uxtheme.dll");
    set_theme_fn set_theme;
    if (!theme) theme = LoadLibraryExW(L"uxtheme.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
    set_theme = theme ? (set_theme_fn)(void (*)(void))GetProcAddress(theme, "SetWindowTheme") : NULL;
    if (set_theme) set_theme(handle, name, NULL);
}

static void win32_theme_list(HWND handle, int dark)
{
    HWND header;
    LPCWSTR name = dark ? L"DarkMode_Explorer" : NULL;
    win32_set_theme(handle, name);
    header = ListView_GetHeader(handle);
    if (header) win32_set_theme(header, name);
    ListView_SetBkColor(handle, dark ? WIN32_DARK_WINDOW : GetSysColor(COLOR_WINDOW));
    ListView_SetTextBkColor(handle, dark ? WIN32_DARK_WINDOW : GetSysColor(COLOR_WINDOW));
    ListView_SetTextColor(handle, dark ? WIN32_DARK_TEXT : GetSysColor(COLOR_WINDOWTEXT));
}

static void win32_theme_control(xxwidgets_widget *widget, int dark)
{
    xxwidgets_win32_widget *native = widget->platform;
    HWND handle = (HWND)widget->native;
    LPCWSTR name = dark ? L"DarkMode_Explorer" : NULL;
    switch (widget->kind) {
        case XXWIDGETS_TABLE:
        case XXWIDGETS_SCANRESULTS: win32_theme_list(handle, dark); break;
        case XXWIDGETS_TREEVIEW:
            if (!dark && (widget->tree_style & XXWIDGETS_TREE_ARROWS)) name = L"Explorer";
            win32_set_theme(handle, name);
            TreeView_SetBkColor(handle, dark ? WIN32_DARK_WINDOW : GetSysColor(COLOR_WINDOW));
            TreeView_SetTextColor(handle, dark ? WIN32_DARK_TEXT : GetSysColor(COLOR_WINDOWTEXT));
            break;
        case XXWIDGETS_GROUP:
        case XXWIDGETS_CHECKBOX:
            /* Let WM_CTLCOLORBTN provide the caption color. */
            win32_set_theme(handle, dark ? L"" : NULL);
            break;
        case XXWIDGETS_CHECKCOMBOBOX:
            if (native->combo_list) win32_theme_list(native->combo_list, dark);
            win32_set_theme(handle, dark ? L"DarkMode_CFD" : NULL);
            break;
        case XXWIDGETS_COMBOBOX:
        case XXWIDGETS_EDIT:
        case XXWIDGETS_VALUE: win32_set_theme(handle, dark ? L"DarkMode_CFD" : NULL); break;
        case XXWIDGETS_LISTBOX:
        case XXWIDGETS_BUTTON:
        case XXWIDGETS_CODEVIEW:
        case XXWIDGETS_DIE_SIGNATURE_EDIT: win32_set_theme(handle, name); break;
        default: break;
    }
}

static void win32_refresh_palette(xxwidgets_widget *window, int system_colors_changed)
{
    xxwidgets_win32_widget *native = window->platform;
    int dark = win32_app_dark(window->app);
    if (!native || (!system_colors_changed && native->app_dark == dark)) return;
    if (native->app_dark != dark) {
        typedef HRESULT(WINAPI * attribute_fn)(HWND, DWORD, LPCVOID, DWORD);
        HMODULE dwm = LoadLibraryExW(L"dwmapi.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
        native->app_dark = dark;
        if (dwm) {
            attribute_fn set = (attribute_fn)(void (*)(void))GetProcAddress(dwm, "DwmSetWindowAttribute");
            BOOL enabled = dark;
            /* DWMWA_USE_IMMERSIVE_DARK_MODE was 19 on early Windows 10. */
            if (set && FAILED(set(window->native, 20, &enabled, sizeof(enabled)))) set(window->native, 19, &enabled, sizeof(enabled));
            FreeLibrary(dwm);
        }
    }
    if (native->about_edit) win32_set_theme(native->about_edit, dark ? L"DarkMode_CFD" : NULL);
    for (xxwidgets_widget *child = window->app->widgets; child; child = child->next)
        if (child->parent == window && child->native) win32_theme_control(child, dark);
    RedrawWindow(window->native, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_FRAME | RDW_ALLCHILDREN);
}

static xxwidgets_status win32_set_color_scheme(xxwidgets_app *app, xxwidgets_color_scheme scheme)
{
    xxwidgets_win32_app *state = app->platform;
    state->color_scheme = scheme;
    /* A modal dialog is another top-level window. Include hidden windows
     * too. Future windows read the same preference in win32_create. */
    ++app->syncing;
    for (xxwidgets_widget *window = app->widgets; window; window = window->next)
        if (window->kind == XXWIDGETS_WINDOW && window->native) win32_refresh_palette(window, 0);
    --app->syncing;
    return XXWIDGETS_OK;
}

static LRESULT CALLBACK win32_window_proc(HWND handle, UINT message, WPARAM wp, LPARAM lp)
{
    xxwidgets_widget *widget = (xxwidgets_widget *)GetWindowLongPtrW(handle, GWLP_USERDATA);
    if (message == WM_NCCREATE) {
        CREATESTRUCTW *creation = (CREATESTRUCTW *)lp;
        widget = (xxwidgets_widget *)creation->lpCreateParams;
        SetWindowLongPtrW(handle, GWLP_USERDATA, (LONG_PTR)widget);
        widget->native = handle;
    }
    if (!widget) return DefWindowProcW(handle, message, wp, lp);
    switch (message) {
        case WM_SETTINGCHANGE:
        case WM_THEMECHANGED:
        case WM_SYSCOLORCHANGE:
            win32_refresh_palette(widget, message == WM_SYSCOLORCHANGE);
            break;
        case WM_ERASEBKGND:
            if (win32_dark(widget)) {
                RECT client;
                GetClientRect(handle, &client);
                FillRect((HDC)wp, &client, win32_dc_brush((HDC)wp, WIN32_DARK_FACE));
                return 1;
            }
            break;
        case WM_CLOSE: xxwidgets_emit(widget, XXWIDGETS_EVENT_CLOSE, 0); return 0;
        case WM_DROPFILES: win32_drop_files(widget, (HDROP)wp); return 0;
        case WM_COMMAND:
            if (!lp && !HIWORD(wp) && LOWORD(wp) >= 0x1000 && LOWORD(wp) < 0x2000) {
                xxwidgets_menu_activate(widget, (size_t)LOWORD(wp) - 0x1000);
                return 0;
            }
            if (lp && !widget->app->syncing) {
                HWND control_handle = (HWND)lp;
                xxwidgets_widget *control = win32_find_widget(widget->app, control_handle);
                if (!control || control->parent != widget) break;
                switch (control->kind) {
                    case XXWIDGETS_COMBOBOX:
                        if (HIWORD(wp) == CBN_SELCHANGE && win32_read_value(control) == XXWIDGETS_OK) xxwidgets_emit(control, XXWIDGETS_EVENT_SELECT, control->value);
                        break;
                    case XXWIDGETS_CHECKCOMBOBOX: break;
                    case XXWIDGETS_BUTTON:
                        /* "Copied" goes back to "Copy all" in the shared text dialog loop. */
                        /* BM_CLICK clicks a disabled button too (UI Automation, a host's
                         * own BM_CLICK): no click a user could not make. */
                        if (HIWORD(wp) == BN_CLICKED && IsWindowEnabled(control_handle)) xxwidgets_emit(control, XXWIDGETS_EVENT_CLICK, 0);
                        break;
                    case XXWIDGETS_CHECKBOX:
                        if (HIWORD(wp) == BN_CLICKED) {
                            if (control->checkbox_radio) SendMessageW(control_handle, BM_SETCHECK, BST_CHECKED, 0);
                            if (win32_read_value(control) == XXWIDGETS_OK) xxwidgets_emit(control, XXWIDGETS_EVENT_CHANGE, control->value);
                        }
                        break;
                    case XXWIDGETS_EDIT:
                        if (HIWORD(wp) == EN_CHANGE && win32_read_text(control) == XXWIDGETS_OK) xxwidgets_emit(control, XXWIDGETS_EVENT_CHANGE, 0);
                        break;
                    case XXWIDGETS_LISTBOX:
                    case XXWIDGETS_ARCHIVEVIEW:
                        if (HIWORD(wp) == LBN_SELCHANGE && win32_read_value(control) == XXWIDGETS_OK) xxwidgets_emit(control, XXWIDGETS_EVENT_SELECT, control->value);
                        break;
                    case XXWIDGETS_HEXVIEW:
                        if (HIWORD(wp) == LBN_SELCHANGE) {
                            int value = (int)SendMessageW(control_handle, LB_GETCURSEL, 0, 0);
                            if (xxwidgets_hexview_selection_input(control, value) == XXWIDGETS_OK) xxwidgets_emit(control, XXWIDGETS_EVENT_SELECT, control->value);
                        }
                        break;
                    default: break;
                }
            }
            break;
        case WM_CTLCOLOREDIT:
        case WM_CTLCOLORLISTBOX:
        case WM_CTLCOLORBTN:
        case WM_CTLCOLORSTATIC:
            if (lp && win32_dark(widget)) {
                xxwidgets_widget *control = win32_find_widget(widget->app, (HWND)lp);
                int field = message == WM_CTLCOLOREDIT || message == WM_CTLCOLORLISTBOX || ((xxwidgets_win32_widget *)widget->platform)->about_edit == (HWND)lp ||
                            (control && (control->kind == XXWIDGETS_EDIT || control->kind == XXWIDGETS_VALUE || control->kind == XXWIDGETS_COMBOBOX ||
                                         control->kind == XXWIDGETS_CHECKCOMBOBOX));
                COLORREF background = field ? WIN32_DARK_WINDOW : WIN32_DARK_FACE;
                SetTextColor((HDC)wp, IsWindowEnabled((HWND)lp) ? WIN32_DARK_TEXT : RGB(160, 160, 160));
                SetBkColor((HDC)wp, background);
                return (LRESULT)win32_dc_brush((HDC)wp, background);
            }
            /* A value field is a read-only edit, which Windows paints on the
             * dialog face: it keeps the field background, as Qt's line edits. */
            if (message == WM_CTLCOLORSTATIC && lp) {
                xxwidgets_widget *control = win32_find_widget(widget->app, (HWND)lp);
                if (control && control->kind == XXWIDGETS_VALUE && control->parent == widget && IsWindowEnabled((HWND)lp)) {
                    SetTextColor((HDC)wp, GetSysColor(COLOR_WINDOWTEXT));
                    SetBkColor((HDC)wp, GetSysColor(COLOR_WINDOW));
                    return (LRESULT)GetSysColorBrush(COLOR_WINDOW);
                }
            }
            break;
        case WM_NOTIFY:
            /* List views can request text synchronously while the model is
             * being applied. This is a read, not a user selection event. */
            if (lp && (((NMHDR *)lp)->code == LVN_GETDISPINFOW || ((NMHDR *)lp)->code == LVN_GETDISPINFOA)) {
                NMHDR *notification = (NMHDR *)lp;
                xxwidgets_widget *control = win32_find_widget(widget->app, notification->hwndFrom);
                if (control && control->parent == widget && control->table_virtual) {
                    if (notification->code == LVN_GETDISPINFOW) {
                        LVITEMW *item = &((NMLVDISPINFOW *)lp)->item;
                        if (item->mask & LVIF_TEXT) win32_table_text(control, item->iItem, item->iSubItem, item->pszText, item->cchTextMax, 1);
                    } else {
                        LVITEMA *item = &((NMLVDISPINFOA *)lp)->item;
                        if (item->mask & LVIF_TEXT) win32_table_text(control, item->iItem, item->iSubItem, item->pszText, item->cchTextMax, 0);
                    }
                    return 0;
                }
            }
            if (lp && ((NMHDR *)lp)->code == NM_CUSTOMDRAW) {
                xxwidgets_widget *control = win32_find_widget(widget->app, ((NMHDR *)lp)->hwndFrom);
                if (control && control->kind == XXWIDGETS_TREEVIEW) return win32_tree_draw(control, (NMTVCUSTOMDRAW *)lp);
            }
            if (lp && !widget->app->syncing) {
                NMHDR *notification = (NMHDR *)lp;
                xxwidgets_widget *control = win32_find_widget(widget->app, notification->hwndFrom);
                if (control && control->kind == XXWIDGETS_HEXVIEW && notification->code == NM_CUSTOMDRAW) return win32_hex_draw(control, (NMLVCUSTOMDRAW *)lp);
                if (control && control->kind == XXWIDGETS_DEBUGGER_DISASM && notification->code == NM_CUSTOMDRAW) return win32_disasm_draw(control, (NMLVCUSTOMDRAW *)lp);
                if (control && control->parent == widget && control->table_virtual && control->enabled && notification->code == LVN_ODSTATECHANGED) {
                    const NMLVODSTATECHANGE *change = (const NMLVODSTATECHANGE *)lp;
                    int previous = control->value;
                    if (((change->uOldState ^ change->uNewState) & LVIS_SELECTED) && win32_read_value(control) == XXWIDGETS_OK && previous != control->value)
                        xxwidgets_emit(control, XXWIDGETS_EVENT_SELECT, control->value);
                }
                if (control && control->parent == widget && (xxwidgets_tabular_kind(control)) && control->enabled && notification->code == LVN_ITEMCHANGED) {
                    const NMLISTVIEW *change = (const NMLISTVIEW *)lp;
                    if ((change->uChanged & LVIF_STATE) && ((change->uOldState ^ change->uNewState) & LVIS_SELECTED)) {
                        int previous = control->value;
                        if (win32_read_value(control) == XXWIDGETS_OK) {
                            int selected = control->value;
                            if (control->kind == XXWIDGETS_HEXVIEW) {
                                control->value = previous;
                                if (xxwidgets_hexview_selection_input(control, selected) != XXWIDGETS_OK) break;
                            }
                            xxwidgets_emit(control, XXWIDGETS_EVENT_SELECT, control->value);
                        }
                    }
                }
                if (control && control->parent == widget &&
                    (control->kind == XXWIDGET_SYSTEMPROCESSESVIEWER || xxwidgets_binaryviewer_kind(control) || xxwidgets_debugger_table_kind(control)) &&
                    xxwidgets_focusable(control) && notification->code == NM_DBLCLK && win32_read_value(control) == XXWIDGETS_OK && control->value >= 0)
                    xxwidgets_emit(control, XXWIDGETS_EVENT_ACTIVATE, control->value);
                if (control && control->parent == widget && control->kind == XXWIDGETS_TREEVIEW && control->enabled && control->platform &&
                    ((xxwidgets_win32_widget *)control->platform)->tree_initialized &&
                    ((xxwidgets_win32_widget *)control->platform)->tree_content_revision == control->tree_content_revision) {
                    if (notification->code == TVN_SELCHANGEDW || notification->code == TVN_SELCHANGEDA) {
                        if (win32_read_value(control) == XXWIDGETS_OK) xxwidgets_emit(control, XXWIDGETS_EVENT_SELECT, control->value);
                    } else if (notification->code == TVN_ITEMEXPANDEDW || notification->code == TVN_ITEMEXPANDEDA) {
                        const NMTREEVIEWW *change = (const NMTREEVIEWW *)lp;
                        size_t index = (size_t)change->itemNew.lParam;
                        TVITEMW item;
                        int expanded;
                        memset(&item, 0, sizeof(item));
                        item.hItem = change->itemNew.hItem;
                        item.mask = TVIF_STATE;
                        item.stateMask = TVIS_EXPANDED;
                        if (!SendMessageW((HWND)control->native, TVM_GETITEMW, 0, (LPARAM)&item)) break;
                        expanded = !!(item.state & TVIS_EXPANDED);
                        win32_tree_expansion_input(control, index, change->itemNew.hItem, expanded);
                    } else if (notification->code == NM_DBLCLK) {
                        if (win32_read_value(control) == XXWIDGETS_OK && control->value >= 0 && !xxwidgets_treeview_has_children(control, (size_t)control->value))
                            xxwidgets_emit(control, XXWIDGETS_EVENT_ACTIVATE, control->value);
                    } else if ((notification->code == TVN_ITEMEXPANDINGW || notification->code == TVN_ITEMEXPANDINGA) &&
                               (((const NMTREEVIEWW *)lp)->action & (TVE_EXPAND | TVE_COLLAPSE)) == TVE_EXPAND) {
                        /* Lazy source: a node's first page is fetched and inserted
                         * before it opens; a "more" item opens nothing and loads
                         * its next page once this notification has returned. */
                        size_t index = (size_t)((const NMTREEVIEWW *)lp)->itemNew.lParam;
                        if (xxwidgets_treeview_is_more(control, index)) {
                            PostMessageW((HWND)control->native, XXWIDGETS_WIN32_TREE_MORE, (WPARAM)index, (LPARAM)(uintptr_t)control->tree_content_revision);
                            return TRUE;
                        }
                        if (xxwidgets_treeview_pending(control, index)) {
                            xxwidgets_status loaded = xxwidgets_treeview_source_fetch(control, index);
                            if (loaded == XXWIDGETS_OK) {
                                ++widget->app->syncing;
                                loaded = win32_tree_apply_delta(control);
                                --widget->app->syncing;
                                /* Not patched: rebuilt once this notification returned. */
                                if (loaded != XXWIDGETS_OK) PostMessageW((HWND)control->native, XXWIDGETS_WIN32_TREE_MORE, (WPARAM)-1, 0);
                            }
                            /* It opens only with children to show. */
                            if (loaded != XXWIDGETS_OK || !xxwidgets_treeview_children_loaded(control, index)) return TRUE;
                        }
                    }
                }
            }
            break;
        case WM_SHOWWINDOW:
            if (widget->platform && (lp == SW_PARENTCLOSING || lp == SW_PARENTOPENING)) {
                ((xxwidgets_win32_widget *)widget->platform)->owner_hidden = lp == SW_PARENTCLOSING;
                /* Hidden by the program meanwhile: DefWindowProc would show it. */
                if (lp == SW_PARENTOPENING && !widget->visible) return 0;
            }
            break;
        case WM_MOVE:
            /* A minimized frame is parked far off screen (-32000 px): the rect
             * keeps the place it had, which dialogs are centred on. */
            if (!widget->app->syncing && widget->platform && !IsIconic(handle)) {
                const win32_scale *state = win32_widget_scale(widget);
                xxwidgets_win32_widget *native = (xxwidgets_win32_widget *)widget->platform;
                RECT position;
                if (GetWindowRect(handle, &position)) {
                    widget->rect.x = position.left / state->cell_width;
                    widget->rect.y = position.top / state->cell_height;
                    native->applied_rect = widget->rect;
                }
            }
            break;
        case WM_DPICHANGED:
            win32_dpi_changed(widget, HIWORD(wp), (const RECT *)lp);
            return 0;
        case WM_SIZE:
            if (wp != SIZE_MINIMIZED) win32_about_layout(widget, handle);
            if (wp != SIZE_MINIMIZED && !widget->app->syncing && widget->platform) win32_window_resized(widget, handle, 1);
            break;
        case XXWIDGETS_WIN32_RESIZED:
            /* The size win32_modal_owner gave a dialog, reported once events run. */
            if (!widget->app->syncing && widget->platform && !IsIconic(handle)) win32_window_resized(widget, handle, 1);
            return 0;
        case WM_GETMINMAXINFO:
            /* Neither the user nor the program sizes a window below its layout
             * minimum, which its RESIZE relayout could not fit. */
            if (lp && widget->platform) {
                MINMAXINFO *limits = (MINMAXINFO *)lp;
                int width, height;
                if (win32_minimum_frame(widget, handle, &width, &height)) {
                    if (limits->ptMinTrackSize.x < width) limits->ptMinTrackSize.x = width;
                    if (limits->ptMinTrackSize.y < height) limits->ptMinTrackSize.y = height;
                    return 0;
                }
            }
            break;
        case WM_NCDESTROY:
            widget->native = NULL;
            SetWindowLongPtrW(handle, GWLP_USERDATA, 0);
            break;
        default: break;
    }
    return DefWindowProcW(handle, message, wp, lp);
}

typedef struct win32_icon_search {
    int width, height;
    HICON icon;
} win32_icon_search;

/* The name can be a string that lives only during the call. */
static BOOL CALLBACK win32_first_icon(HMODULE module, LPCWSTR type, LPWSTR name, LONG_PTR user)
{
    win32_icon_search *search = (win32_icon_search *)user;
    (void)type;
    search->icon = (HICON)LoadImageW(module, name, IMAGE_ICON, search->width, search->height, LR_SHARED);
    return search->icon == NULL;
}

/* The application's icon: resource 1 of the executable, else its first one,
 * which Explorer shows for the program. NULL when it has none. */
static HICON win32_application_icon(HINSTANCE instance, int width, int height)
{
    win32_icon_search search = {width, height, NULL};
    search.icon = (HICON)LoadImageW(instance, MAKEINTRESOURCEW(1), IMAGE_ICON, width, height, LR_SHARED);
    if (!search.icon) (void)EnumResourceNamesW(instance, MAKEINTRESOURCEW(14) /* RT_GROUP_ICON */, win32_first_icon, (LONG_PTR)&search);
    return search.icon;
}

static xxwidgets_status win32_init(xxwidgets_app *app)
{
    xxwidgets_win32_app *state;
    INITCOMMONCONTROLSEX controls;
    NONCLIENTMETRICSW metrics;
    WNDCLASSEXW window_class;
    HDC dc;
    TEXTMETRICW font_metrics;
    state = (xxwidgets_win32_app *)calloc(1, sizeof(*state));
    if (!state) return XXWIDGETS_OUT_OF_MEMORY;
    state->instance = GetModuleHandleW(NULL);
    state->base.dpi = win32_dpi();
    state->base.cell_width = 8;
    state->base.cell_height = 20;
    controls.dwSize = sizeof(controls);
    controls.dwICC = ICC_PROGRESS_CLASS | ICC_LISTVIEW_CLASSES | ICC_TREEVIEW_CLASSES;
    if (!InitCommonControlsEx(&controls)) {
        free(state);
        return XXWIDGETS_PLATFORM_ERROR;
    }
    memset(&metrics, 0, sizeof(metrics));
    metrics.cbSize = sizeof(metrics);
    if (SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(metrics), &metrics, 0)) {
        state->font = CreateFontIndirectW(&metrics.lfMessageFont);
        state->owns_font = state->font != NULL;
    }
    if (!state->font) state->font = (HFONT)GetStockObject(DEFAULT_GUI_FONT);
    {
        LOGFONTW fixed_font;
        memset(&fixed_font, 0, sizeof(fixed_font));
        if (!GetObjectW(state->font, sizeof(fixed_font), &fixed_font)) fixed_font.lfHeight = -14;
        fixed_font.lfPitchAndFamily = FIXED_PITCH | FF_MODERN;
        memcpy(fixed_font.lfFaceName, L"Consolas", sizeof(L"Consolas"));
        state->monospace_font = CreateFontIndirectW(&fixed_font);
        state->owns_monospace_font = state->monospace_font != NULL;
        if (!state->monospace_font) state->monospace_font = (HFONT)GetStockObject(ANSI_FIXED_FONT);
    }
    dc = GetDC(NULL);
    if (dc) {
        HGDIOBJ previous = SelectObject(dc, state->font);
        SIZE sample = {0, 0};
        if (GetTextMetricsW(dc, &font_metrics)) {
            if (font_metrics.tmAveCharWidth > 0) state->base.cell_width = font_metrics.tmAveCharWidth;
            if (font_metrics.tmHeight > 0) state->base.cell_height = font_metrics.tmHeight + font_metrics.tmExternalLeading + 4;
        }
        if (GetTextExtentPoint32W(dc, win32_cell_sample, (int)(sizeof(win32_cell_sample) / sizeof(win32_cell_sample[0])) - 1, &sample) && sample.cx > 0)
            state->base_sample_width = sample.cx;
        if (previous && previous != HGDI_ERROR) SelectObject(dc, previous);
        ReleaseDC(NULL, dc);
    }
    /* The message font's cell; win32_apply_fonts follows the Controls font from it. */
    state->base_cell_width = state->base.cell_width;
    state->base_cell_height = state->base.cell_height;
    swprintf(state->class_name, sizeof(state->class_name) / sizeof(state->class_name[0]), L"xxwidgets_window_%p", (void *)app);
    memset(&window_class, 0, sizeof(window_class));
    window_class.cbSize = sizeof(window_class);
    window_class.lpfnWndProc = win32_window_proc;
    window_class.hInstance = state->instance;
    window_class.hCursor = LoadCursorW(NULL, MAKEINTRESOURCEW(32512));
    window_class.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
    window_class.lpszClassName = state->class_name;
    /* Without an icon in the executable the system default stays. */
    window_class.hIcon = win32_application_icon(state->instance, GetSystemMetrics(SM_CXICON), GetSystemMetrics(SM_CYICON));
    window_class.hIconSm = win32_application_icon(state->instance, GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON));
    state->window_class = RegisterClassExW(&window_class);
    if (!state->window_class) {
        if (state->owns_font) DeleteObject(state->font);
        if (state->owns_monospace_font) DeleteObject(state->monospace_font);
        free(state);
        return XXWIDGETS_PLATFORM_ERROR;
    }
    swprintf(state->browser_class_name, sizeof(state->browser_class_name) / sizeof(state->browser_class_name[0]), L"xxwidgets_archive_browser_%p", (void *)app);
    window_class.lpfnWndProc = win32_browser_proc;
    window_class.lpszClassName = state->browser_class_name;
    state->browser_class = RegisterClassExW(&window_class);
    if (!state->browser_class) {
        UnregisterClassW(state->class_name, state->instance);
        if (state->owns_font) DeleteObject(state->font);
        if (state->owns_monospace_font) DeleteObject(state->monospace_font);
        free(state);
        return XXWIDGETS_PLATFORM_ERROR;
    }
    {
        size_t role;
        for (role = 0; role < XXWIDGETS_FONT_ROLE_COUNT; ++role) state->base.role_fonts[role] = win32_default_role_font(state, (xxwidgets_font_role)role);
    }
    app->platform = state;
    return XXWIDGETS_OK;
}

static void win32_shutdown(xxwidgets_app *app)
{
    xxwidgets_win32_app *state = (xxwidgets_win32_app *)app->platform;
    size_t role;
    if (!state) return;
    if (state->code_properties) IAccPropServices_Release(state->code_properties);
    if (state->code_com_initialized) CoUninitialize();
    UnregisterClassW(state->browser_class_name, state->instance);
    UnregisterClassW(state->class_name, state->instance);
    for (role = 0; role < XXWIDGETS_FONT_ROLE_COUNT; ++role)
        if (state->owns_role_font[role]) DeleteObject(state->base.role_fonts[role]);
    if (state->owns_font) DeleteObject(state->font);
    if (state->owns_monospace_font) DeleteObject(state->monospace_font);
    free(state);
    app->platform = NULL;
}

static void win32_browser_icon_rect(unsigned char *pixels, int left, int top, int right, int bottom, COLORREF color)
{
    int x, y;
    for (y = top; y < bottom; ++y)
        for (x = left; x < right; ++x) {
            unsigned char *pixel = pixels + ((size_t)y * 16 + (size_t)x) * 3;
            pixel[0] = GetBValue(color);
            pixel[1] = GetGValue(color);
            pixel[2] = GetRValue(color);
        }
}

static HIMAGELIST win32_browser_images(void)
{
    const COLORREF transparent = RGB(255, 0, 255);
    /* A 24-bit color image plus a color-key mask has no implicit alpha bytes.
     * GDI-created 32-bit DDBs otherwise render black in modern ListViews. */
    HIMAGELIST images = ImageList_Create(16, 16, ILC_COLOR24 | ILC_MASK, 2, 0);
    BITMAPINFO info;
    HBITMAP bitmap;
    unsigned char *pixels = NULL;
    int success = 0;
    memset(&info, 0, sizeof(info));
    info.bmiHeader.biSize = sizeof(info.bmiHeader);
    info.bmiHeader.biWidth = 16;
    info.bmiHeader.biHeight = -16;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 24;
    info.bmiHeader.biCompression = BI_RGB;
    bitmap = CreateDIBSection(NULL, &info, DIB_RGB_COLORS, (void **)&pixels, NULL, 0);
    if (!images || !bitmap || !pixels) goto finish;
    win32_browser_icon_rect(pixels, 0, 0, 16, 16, transparent);
    win32_browser_icon_rect(pixels, 1, 3, 8, 7, RGB(132, 109, 53));
    win32_browser_icon_rect(pixels, 2, 4, 7, 7, RGB(255, 225, 118));
    win32_browser_icon_rect(pixels, 1, 5, 15, 14, RGB(132, 109, 53));
    win32_browser_icon_rect(pixels, 2, 6, 14, 13, RGB(255, 207, 82));
    win32_browser_icon_rect(pixels, 2, 6, 14, 7, RGB(255, 233, 148));
    if (ImageList_AddMasked(images, bitmap, transparent) < 0) goto finish;
    GdiFlush();
    win32_browser_icon_rect(pixels, 0, 0, 16, 16, transparent);
    win32_browser_icon_rect(pixels, 3, 1, 13, 15, RGB(97, 115, 131));
    win32_browser_icon_rect(pixels, 4, 2, 12, 14, RGB(255, 255, 255));
    win32_browser_icon_rect(pixels, 5, 5, 11, 6, RGB(140, 160, 176));
    win32_browser_icon_rect(pixels, 5, 8, 11, 9, RGB(140, 160, 176));
    win32_browser_icon_rect(pixels, 5, 11, 10, 12, RGB(140, 160, 176));
    if (ImageList_AddMasked(images, bitmap, transparent) < 0) goto finish;
    GdiFlush();
    success = 1;
finish:
    if (bitmap) DeleteObject(bitmap);
    if (!success && images) {
        ImageList_Destroy(images);
        images = NULL;
    }
    return images;
}

static xxwidgets_status win32_browser_create_children(xxwidgets_widget *widget)
{
    const win32_scale *scale = win32_widget_scale(widget);
    xxwidgets_win32_app *state = (xxwidgets_win32_app *)widget->app->platform;
    xxwidgets_win32_widget *native = (xxwidgets_win32_widget *)widget->platform;
    HWND parent = (HWND)widget->native;
    static const char *const headings[] = {XXW_N_("Name"), XXW_N_("Size"), XXW_N_("Packed Size"), XXW_N_("Modified"), XXW_N_("Attributes")};
    static const int widths[] = {38, 15, 16, 24, 12};
    int i;
    native->browser_up = CreateWindowExW(0, L"BUTTON", L"\x2191", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON, 0, 0, 0, 0, parent,
                                         (HMENU)(INT_PTR)XXWIDGETS_BROWSER_UP_ID, state->instance, NULL);
    native->browser_address = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"", WS_CHILD | WS_VISIBLE | ES_READONLY | ES_AUTOHSCROLL, 0, 0, 0, 0, parent,
                                              (HMENU)(INT_PTR)XXWIDGETS_BROWSER_ADDRESS_ID, state->instance, NULL);
    native->browser_list = CreateWindowExW(WS_EX_CLIENTEDGE, WC_LISTVIEWW, L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP | LVS_REPORT | LVS_SHOWSELALWAYS, 0, 0, 0, 0, parent,
                                           (HMENU)(INT_PTR)XXWIDGETS_BROWSER_LIST_ID, state->instance, NULL);
    if (!native->browser_up || !native->browser_address || !native->browser_list) return XXWIDGETS_PLATFORM_ERROR;
    SendMessageW(native->browser_up, WM_SETFONT, (WPARAM)scale->role_fonts[XXWIDGETS_FONT_CONTROLS], FALSE);
    SendMessageW(native->browser_address, WM_SETFONT, (WPARAM)scale->role_fonts[XXWIDGETS_FONT_CONTROLS], FALSE);
    SendMessageW(native->browser_address, EM_SETLIMITTEXT, (WPARAM)INT_MAX - 1, 0);
    SendMessageW(native->browser_list, WM_SETFONT, (WPARAM)scale->role_fonts[XXWIDGETS_FONT_TABLE_VIEWS], FALSE);
    SendMessageW(native->browser_list, LVM_SETEXTENDEDLISTVIEWSTYLE, 0, LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER | LVS_EX_LABELTIP);
    native->browser_images = win32_browser_images();
    if (!native->browser_images) return XXWIDGETS_PLATFORM_ERROR;
    SendMessageW(native->browser_list, LVM_SETIMAGELIST, LVSIL_SMALL, (LPARAM)native->browser_images);
    for (i = 0; i < 5; ++i) {
        LVCOLUMNW column;
        LRESULT inserted;
        wchar_t *heading = NULL;
        xxwidgets_status status = win32_wide(XXW_TR(widget->app, headings[i]), &heading);
        if (status != XXWIDGETS_OK) return status;
        memset(&column, 0, sizeof(column));
        column.mask = LVCF_TEXT | LVCF_WIDTH | LVCF_FMT | LVCF_SUBITEM;
        column.pszText = heading;
        column.cx = widths[i] * scale->cell_width;
        column.fmt = i == 1 || i == 2 ? LVCFMT_RIGHT : LVCFMT_LEFT;
        column.iSubItem = i;
        inserted = SendMessageW(native->browser_list, LVM_INSERTCOLUMNW, (WPARAM)i, (LPARAM)&column);
        free(heading);
        if (inserted == -1) return XXWIDGETS_PLATFORM_ERROR;
    }
    if (!SetWindowSubclass(native->browser_list, win32_browser_list_proc, 1, (DWORD_PTR)widget)) return XXWIDGETS_PLATFORM_ERROR;
    win32_browser_layout(widget);
    return XXWIDGETS_OK;
}

static void win32_plot_draw(void *user, int kind, double x, double y, double x2, double y2, uint32_t rgb, const char *text)
{
    HDC dc = (HDC)user;
    COLORREF color = RGB((rgb >> 16) & 255, (rgb >> 8) & 255, rgb & 255);
    if (kind == 0) {
        HPEN pen = CreatePen(PS_SOLID, 1, color);
        HGDIOBJ old = SelectObject(dc, pen);
        MoveToEx(dc, (int)x, (int)y, NULL);
        LineTo(dc, (int)x2, (int)y2);
        SelectObject(dc, old);
        DeleteObject(pen);
    } else if (kind == 1) {
        RECT rect = {(LONG)x, (LONG)y, (LONG)x2, (LONG)y2};
        HBRUSH brush = CreateSolidBrush(color);
        FillRect(dc, &rect, brush);
        DeleteObject(brush);
    } else {
        SetTextColor(dc, color);
        SetBkMode(dc, TRANSPARENT);
        TextOutA(dc, (int)x, (int)y, text, (int)strlen(text));
    }
}
static unsigned win32_display_usage(WPARAM virtual_key, LPARAM flags)
{
    if (virtual_key == VK_PAUSE || virtual_key == VK_CANCEL) return 0x48;
    if (virtual_key == VK_SNAPSHOT) return 0x46;
    if (virtual_key >= VK_F13 && virtual_key <= VK_F24) return 0x68 + (unsigned)(virtual_key - VK_F13);
    unsigned scan = (unsigned)(((uintptr_t)flags >> 16) & 0x7f);
    int extended = !!((uintptr_t)flags & (1u << 24)) && virtual_key != VK_NUMLOCK;
    return xxwidgets_display_pc_usage(scan, extended);
}

static int win32_display_key(xxwidgets_widget *widget, UINT message, WPARAM wp, LPARAM lp)
{
    if (xxwidgets_display_input_mode(widget) == XXWIDGETS_DISPLAY_DISABLED) return 0;
    unsigned locks = (GetKeyState(VK_CAPITAL) & 1 ? XXWIDGETS_DISPLAY_MOD_CAPS_LOCK : 0) |
                     (GetKeyState(VK_NUMLOCK) & 1 ? XXWIDGETS_DISPLAY_MOD_NUM_LOCK : 0) |
                     (GetKeyState(VK_SCROLL) & 1 ? XXWIDGETS_DISPLAY_MOD_SCROLL_LOCK : 0);
    xxwidgets_display_locks(widget, locks);
    int pressed = message == WM_KEYDOWN || message == WM_SYSKEYDOWN;
    return xxwidgets_display_key(widget, win32_display_usage(wp, lp), pressed, !!((uintptr_t)lp & (1u << 30)));
}

static int win32_find_raw_mouse(HWND *target)
{
    UINT count = 0;
    if (GetRegisteredRawInputDevices(NULL, &count, sizeof(RAWINPUTDEVICE)) == (UINT)-1) return -1;
    if (!count) return 0;
    RAWINPUTDEVICE local[16];
    RAWINPUTDEVICE *devices = count <= sizeof(local) / sizeof(*local) ? local : calloc(count, sizeof(*devices));
    if (!devices) return -1;
    UINT received = GetRegisteredRawInputDevices(devices, &count, sizeof(*devices));
    int result = received == (UINT)-1 ? -1 : 0;
    for (UINT i = 0; result == 0 && i < received; ++i) {
        if (devices[i].usUsagePage == 1 && devices[i].usUsage == 2) {
            *target = devices[i].hwndTarget;
            result = 1;
        }
    }
    if (devices != local) free(devices);
    return result;
}

static int win32_display_clip(HWND handle, xxwidgets_win32_widget *native)
{
    RECT rect;
    if (!GetClientRect(handle, &rect) || IsRectEmpty(&rect)) return 0;
    MapWindowPoints(handle, NULL, (POINT *)&rect, 2);
    if (!ClipCursor(&rect)) return 0;
    native->display_current_clip = rect;
    return 1;
}

static xxwidgets_status win32_display_capture(xxwidgets_widget *widget, int captured)
{
    HWND handle = (HWND)widget->native;
    xxwidgets_win32_widget *native = widget->platform;
    xxwidgets_display_mode mode = xxwidgets_display_input_mode(widget);
    if (!handle || !native) return XXWIDGETS_UNAVAILABLE;
    if (!captured) {
        if (native->display_raw_mouse) {
            HWND target;
            if (win32_find_raw_mouse(&target) == 1 && target == handle) {
                RAWINPUTDEVICE registration = {1, 2, RIDEV_REMOVE, NULL};
                RegisterRawInputDevices(&registration, 1, sizeof(registration));
            }
            native->display_raw_mouse = 0;
        }
        if (native->display_clipped) {
            RECT clip;
            if (GetClipCursor(&clip) && EqualRect(&clip, &native->display_current_clip)) ClipCursor(&native->display_previous_clip);
            native->display_clipped = 0;
            SetCursor(LoadCursor(NULL, IDC_ARROW));
        }
        native->display_surrogate = 0;
        native->display_drag_buttons = 0;
        if (mode != XXWIDGETS_DISPLAY_KEYBOARD && GetCapture() == handle) ReleaseCapture();
        return XXWIDGETS_OK;
    }
    if (GetForegroundWindow() != GetAncestor(handle, GA_ROOT)) return XXWIDGETS_UNAVAILABLE;
    if (mode == XXWIDGETS_DISPLAY_KEYBOARD) return XXWIDGETS_OK;
    HWND previous_capture = GetCapture();
    if (previous_capture && previous_capture != handle) return XXWIDGETS_UNAVAILABLE;
    if (mode == XXWIDGETS_DISPLAY_RELATIVE) {
        HWND existing;
        if (win32_find_raw_mouse(&existing) != 0) return XXWIDGETS_UNAVAILABLE;
        RAWINPUTDEVICE registration = {1, 2, 0, handle};
        if (!RegisterRawInputDevices(&registration, 1, sizeof(registration))) return XXWIDGETS_UNAVAILABLE;
        native->display_raw_mouse = 1;
        if (!GetClipCursor(&native->display_previous_clip) || !win32_display_clip(handle, native)) {
            win32_display_capture(widget, 0);
            return XXWIDGETS_UNAVAILABLE;
        }
        native->display_clipped = 1;
        SetCursor(NULL);
    }
    SetCapture(handle);
    if (GetCapture() != handle) {
        win32_display_capture(widget, 0);
        return XXWIDGETS_UNAVAILABLE;
    }
    return XXWIDGETS_OK;
}

static void win32_display_raw_mouse(xxwidgets_widget *widget, HRAWINPUT handle)
{
    static const USHORT down[] = {RI_MOUSE_LEFT_BUTTON_DOWN, RI_MOUSE_RIGHT_BUTTON_DOWN, RI_MOUSE_MIDDLE_BUTTON_DOWN,
                                  RI_MOUSE_BUTTON_4_DOWN, RI_MOUSE_BUTTON_5_DOWN};
    static const USHORT up[] = {RI_MOUSE_LEFT_BUTTON_UP, RI_MOUSE_RIGHT_BUTTON_UP, RI_MOUSE_MIDDLE_BUTTON_UP,
                                RI_MOUSE_BUTTON_4_UP, RI_MOUSE_BUTTON_5_UP};
    RAWINPUT packet;
    UINT size = sizeof(packet);
    if (GetRawInputData(handle, RID_INPUT, &packet, &size, sizeof(packet.header)) != sizeof(packet) ||
        packet.header.dwType != RIM_TYPEMOUSE) return;
    const RAWMOUSE *mouse = &packet.data.mouse;
    if (!(mouse->usFlags & MOUSE_MOVE_ABSOLUTE) && (mouse->lLastX || mouse->lLastY))
        xxwidgets_display_motion(widget, 1, mouse->lLastX, mouse->lLastY);
    for (unsigned i = 0; i < sizeof(down) / sizeof(*down); ++i) {
        if (mouse->usButtonFlags & down[i]) xxwidgets_display_button(widget, i + 1, 1, 1);
        if (mouse->usButtonFlags & up[i]) xxwidgets_display_button(widget, i + 1, 0, 1);
    }
    int wheel = (short)mouse->usButtonData;
    if (mouse->usButtonFlags & RI_MOUSE_WHEEL) xxwidgets_display_wheel(widget, 0, wheel);
    if (mouse->usButtonFlags & RI_MOUSE_HWHEEL) xxwidgets_display_wheel(widget, wheel, 0);
}

static void win32_display_character(xxwidgets_widget *widget, unsigned codepoint)
{
    xxwidgets_win32_widget *native = widget->platform;
    WCHAR utf16[2];
    int length = 1;
    if (codepoint >= 0xd800 && codepoint <= 0xdbff) {
        native->display_surrogate = (WCHAR)codepoint;
        return;
    }
    if (codepoint >= 0xdc00 && codepoint <= 0xdfff) {
        if (!native->display_surrogate) return;
        utf16[0] = native->display_surrogate;
        utf16[1] = (WCHAR)codepoint;
        length = 2;
    } else if (codepoint >= 0x10000 && codepoint <= 0x10ffff) {
        unsigned value = codepoint - 0x10000;
        utf16[0] = (WCHAR)(0xd800 + (value >> 10));
        utf16[1] = (WCHAR)(0xdc00 + (value & 0x3ff));
        length = 2;
    } else if (codepoint <= 0xffff) utf16[0] = (WCHAR)codepoint;
    else return;
    native->display_surrogate = 0;
    char utf8[5];
    int written = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, utf16, length, utf8, sizeof(utf8) - 1, NULL, NULL);
    if (written > 0) {
        utf8[written] = '\0';
        xxwidgets_display_text(widget, utf8);
    }
}

static int win32_display_pointer(xxwidgets_widget *widget, UINT message, WPARAM wp, LPARAM lp)
{
    unsigned button = 0;
    switch (message) {
        case WM_LBUTTONDOWN: case WM_LBUTTONUP: case WM_LBUTTONDBLCLK: button = 1; break;
        case WM_RBUTTONDOWN: case WM_RBUTTONUP: case WM_RBUTTONDBLCLK: button = 2; break;
        case WM_MBUTTONDOWN: case WM_MBUTTONUP: case WM_MBUTTONDBLCLK: button = 3; break;
        case WM_XBUTTONDOWN: case WM_XBUTTONUP: case WM_XBUTTONDBLCLK: button = GET_XBUTTON_WPARAM(wp) == XBUTTON1 ? 4 : 5; break;
        case WM_MOUSEMOVE: case WM_MOUSEWHEEL: case WM_MOUSEHWHEEL: break;
        default: return 0;
    }
    HWND handle = (HWND)widget->native;
    xxwidgets_win32_widget *native = widget->platform;
    xxwidgets_display_mode mode = xxwidgets_display_input_mode(widget);
    if (mode == XXWIDGETS_DISPLAY_RELATIVE && xxwidgets_display_is_captured(widget)) return 1;
    POINT point = {(short)LOWORD(lp), (short)HIWORD(lp)};
    int is_wheel = message == WM_MOUSEWHEEL || message == WM_MOUSEHWHEEL;
    if (is_wheel) ScreenToClient(handle, &point);
    RECT rect;
    GetClientRect(handle, &rect);
    int inside = xxwidgets_display_position(widget, point.x, point.y, rect.right, rect.bottom);
    if (button) {
        int pressed = message != WM_LBUTTONUP && message != WM_RBUTTONUP && message != WM_MBUTTONUP && message != WM_XBUTTONUP;
        if (inside && pressed) SetFocus(handle);
        if (pressed && inside && mode == XXWIDGETS_DISPLAY_ABSOLUTE && !xxwidgets_display_is_captured(widget) &&
            xxwidgets_display_keyboard_ready(widget)) {
            SetCapture(handle);
            if (GetCapture() == handle) native->display_drag_buttons |= 1u << (button - 1);
        }
        xxwidgets_display_button(widget, button, pressed, inside);
        if (!pressed && (native->display_drag_buttons & (1u << (button - 1)))) {
            native->display_drag_buttons &= ~(1u << (button - 1));
            if (!native->display_drag_buttons && GetCapture() == handle && !xxwidgets_display_is_captured(widget)) ReleaseCapture();
        }
    } else if (inside && is_wheel) {
        int delta = GET_WHEEL_DELTA_WPARAM(wp);
        xxwidgets_display_wheel(widget, message == WM_MOUSEHWHEEL ? delta : 0, message == WM_MOUSEWHEEL ? delta : 0);
    } else if (inside) xxwidgets_display_motion(widget, 0, 0, 0);
    return 1;
}

static LRESULT CALLBACK win32_canvas_proc(HWND handle, UINT message, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR data)
{
    xxwidgets_widget *w = (xxwidgets_widget *)data;
    xxwidgets_display_mode display_mode = xxwidgets_display_input_mode(w);
    if (display_mode != XXWIDGETS_DISPLAY_DISABLED) {
        xxwidgets_win32_widget *native = w->platform;
        switch (message) {
            case WM_KEYDOWN: case WM_SYSKEYDOWN: case WM_KEYUP: case WM_SYSKEYUP:
                if (win32_display_key(w, message, wp, lp)) return 0;
                break;
            case WM_CHAR: case WM_SYSCHAR: case WM_UNICHAR:
                if (xxwidgets_display_keyboard_ready(w)) {
                    if (message == WM_UNICHAR && wp == UNICODE_NOCHAR) return TRUE;
                    win32_display_character(w, (unsigned)wp);
                    return 0;
                }
                break;
            case WM_INPUT:
                if (native->display_raw_mouse && xxwidgets_display_is_captured(w)) win32_display_raw_mouse(w, (HRAWINPUT)lp);
                return DefSubclassProc(handle, message, wp, lp);
            case WM_SETCURSOR:
                if (native->display_clipped && xxwidgets_display_is_captured(w)) {
                    SetCursor(NULL);
                    return TRUE;
                }
                break;
            case WM_CAPTURECHANGED:
                if (xxwidgets_display_is_captured(w) || native->display_drag_buttons) {
                    native->display_drag_buttons = 0;
                    xxwidgets_display_reset(w);
                }
                break;
            case WM_KILLFOCUS: case WM_CANCELMODE: case WM_NCDESTROY:
                xxwidgets_display_reset(w);
                break;
            case WM_WINDOWPOSCHANGED:
                if (native->display_clipped && xxwidgets_display_is_captured(w) && !win32_display_clip(handle, native))
                    xxwidgets_display_reset(w);
                break;
        }
        if (win32_display_pointer(w, message, wp, lp)) return 1;
        if (message == WM_KEYDOWN || message == WM_GETDLGCODE) return DefSubclassProc(handle, message, wp, lp);
    }
    if (message == WM_PAINT) {
        PAINTSTRUCT paint;
        RECT rect;
        HDC dc = BeginPaint(handle, &paint);
        int background_drawn = 0;
        GetClientRect(handle, &rect);
        if (w->kind == XXWIDGETS_SPLITTER && win32_dark(w)) {
            SetDCBrushColor(dc, WIN32_DARK_FACE);
            FillRect(dc, &rect, (HBRUSH)GetStockObject(DC_BRUSH));
            background_drawn = 1;
        }
        if (w->kind == XXWIDGETS_CANVAS) xxwidgets_imageview_prepare(w, rect.right, rect.bottom);
        if (w->kind == XXWIDGETS_CANVAS && w->canvas_pixels && w->canvas_width && w->canvas_height) {
            size_t n = (size_t)w->canvas_width * w->canvas_height;
            uint32_t *pixels = malloc(n * 4);
            if (pixels) {
                for (size_t i = 0; i < n; ++i) pixels[i] = w->canvas_pixels[i] >> 8;
                BITMAPINFO info = {0};
                info.bmiHeader.biSize = sizeof(info.bmiHeader);
                info.bmiHeader.biWidth = w->canvas_width;
                info.bmiHeader.biHeight = -(LONG)w->canvas_height;
                info.bmiHeader.biPlanes = 1;
                info.bmiHeader.biBitCount = 32;
                info.bmiHeader.biCompression = BI_RGB;
                double x, y, rw, rh;
                xxwidgets_canvas_fit(w, rect.right, rect.bottom, &x, &y, &rw, &rh);
                SetStretchBltMode(dc, COLORONCOLOR);
                int copied = StretchDIBits(dc, (int)x, (int)y, (int)rw, (int)rh, 0, 0, w->canvas_width, w->canvas_height, pixels, &info, DIB_RGB_COLORS, SRCCOPY);
                free(pixels);
                /* Only the space around the picture is filled: a fill under it would flicker on every frame. */
                int saved = SaveDC(dc);
                if (copied > 0 && rw >= 1 && rh >= 1) ExcludeClipRect(dc, (int)x, (int)y, (int)x + (int)rw, (int)y + (int)rh);
                FillRect(dc, &rect, GetSysColorBrush(COLOR_3DFACE));
                RestoreDC(dc, saved);
                background_drawn = 1;
                SetBkMode(dc, TRANSPARENT);
                for (size_t i = 0; i < w->canvas_label_count; ++i) {
                    xxwidgets_canvas_label *l = w->canvas_labels + i;
                    uint32_t c = l->color;
                    SetTextColor(dc, RGB(c >> 24, (c >> 16) & 255, (c >> 8) & 255));
                    int len = MultiByteToWideChar(CP_UTF8, 0, l->text, -1, NULL, 0);
                    wchar_t *text = len ? malloc((size_t)len * sizeof(*text)) : NULL;
                    if (text) {
                        MultiByteToWideChar(CP_UTF8, 0, l->text, -1, text, len);
                        TextOutW(dc, (int)(x + l->x * rw / w->canvas_width), (int)(y + l->y * rh / w->canvas_height), text, len - 1);
                        free(text);
                    }
                }
                if (w->value >= 0) {
                    HPEN pen = CreatePen(PS_SOLID, 2, RGB(255, 0, 0));
                    HGDIOBJ oldpen = SelectObject(dc, pen), oldbrush = SelectObject(dc, GetStockObject(HOLLOW_BRUSH));
                    int px = (int)(x + (w->value % w->canvas_width) * rw / w->canvas_width), py = (int)(y + (w->value / w->canvas_width) * rh / w->canvas_height);
                    Rectangle(dc, px, py, px + (int)fmax(2, rw / w->canvas_width), py + (int)fmax(2, rh / w->canvas_height));
                    SelectObject(dc, oldbrush);
                    SelectObject(dc, oldpen);
                    DeleteObject(pen);
                }
            }
        }
        if (!background_drawn) FillRect(dc, &rect, GetSysColorBrush(COLOR_3DFACE));
        EndPaint(handle, &paint);
        return 0;
    }
    if (message == WM_MOUSEMOVE && w->kind == XXWIDGETS_CANVAS && w->imageview) {
        /* Hover: the pixel under the pointer; WM_MOUSELEAVE ends it. */
        TRACKMOUSEEVENT track;
        RECT r;
        memset(&track, 0, sizeof(track));
        track.cbSize = sizeof(track);
        track.dwFlags = TME_LEAVE;
        track.hwndTrack = handle;
        TrackMouseEvent(&track);
        GetClientRect(handle, &r);
        xxwidgets_imageview_motion(w, (short)LOWORD(lp), (short)HIWORD(lp), r.right, r.bottom);
        if (!(wp & MK_LBUTTON)) return 0;
    }
    if (message == WM_MOUSELEAVE && w->kind == XXWIDGETS_CANVAS && w->imageview) {
        xxwidgets_imageview_leave(w);
        return 0;
    }
    if (message == WM_LBUTTONDOWN || ((message == WM_MOUSEMOVE) && (wp & MK_LBUTTON))) {
        RECT r;
        GetClientRect(handle, &r);
        SetFocus(handle);
        if (message == WM_LBUTTONDOWN) SetCapture(handle);
        if (w->kind == XXWIDGETS_SPLITTER) xxwidgets_splitter_input(w, (short)LOWORD(lp), (short)HIWORD(lp), r.right, r.bottom);
        else xxwidgets_canvas_input(w, (short)LOWORD(lp), (short)HIWORD(lp), r.right, r.bottom);
        return 0;
    }
    if (message == WM_LBUTTONUP) {
        ReleaseCapture();
        return 0;
    }
    if (message == WM_MOUSEWHEEL && w->kind == XXWIDGETS_CANVAS && w->imageview && xxwidgets_focusable(w)) {
        RECT r;
        POINT pt = {(short)LOWORD(lp), (short)HIWORD(lp)};
        int steps = GET_WHEEL_DELTA_WPARAM(wp) / WHEEL_DELTA;
        ScreenToClient(handle, &pt);
        GetClientRect(handle, &r);
        if (!steps) steps = GET_WHEEL_DELTA_WPARAM(wp) > 0 ? 1 : -1;
        xxwidgets_imageview_wheel(w, steps, pt.x, pt.y, r.right, r.bottom);
        return 0;
    }
    if (message == WM_KEYDOWN) {
        int key = 0;
        switch (wp) {
            case VK_LEFT: key = XXWIDGETS_KEY_LEFT; break;
            case VK_RIGHT: key = XXWIDGETS_KEY_RIGHT; break;
            case VK_UP: key = XXWIDGETS_KEY_UP; break;
            case VK_DOWN: key = XXWIDGETS_KEY_DOWN; break;
            case VK_HOME: key = XXWIDGETS_KEY_HOME; break;
            case VK_END: key = XXWIDGETS_KEY_END; break;
            case VK_PRIOR: key = XXWIDGETS_KEY_PAGEUP; break;
            case VK_NEXT: key = XXWIDGETS_KEY_PAGEDOWN; break;
            case VK_RETURN: key = 13; break;
            default: break;
        }
        if (w->kind == XXWIDGETS_SPLITTER ? xxwidgets_splitter_key(w, key) : xxwidgets_canvas_key(w, key)) return 0;
    }
    if (message == WM_GETDLGCODE) return DLGC_WANTARROWS;
    if (message == WM_NCDESTROY) RemoveWindowSubclass(handle, win32_canvas_proc, id);
    return DefSubclassProc(handle, message, wp, lp);
}

static LRESULT CALLBACK win32_plot_proc(HWND handle, UINT message, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR data)
{
    xxwidgets_widget *widget = (xxwidgets_widget *)data;
    if (message == WM_PAINT) {
        PAINTSTRUCT paint;
        RECT rect;
        HDC dc = BeginPaint(handle, &paint);
        GetClientRect(handle, &rect);
        HGDIOBJ old = SelectObject(dc, GetStockObject(ANSI_FIXED_FONT));
        xxwidgets_entropy_draw(widget, rect.right, rect.bottom, 7, 14, win32_plot_draw, dc);
        SelectObject(dc, old);
        EndPaint(handle, &paint);
        return 0;
    }
    if (message == WM_LBUTTONDOWN) {
        RECT rect;
        GetClientRect(handle, &rect);
        xxwidgets_entropy_plot_input(widget, (short)LOWORD(lp), rect.right, 7);
        return 0;
    }
    if (message == WM_NCDESTROY) RemoveWindowSubclass(handle, win32_plot_proc, id);
    return DefSubclassProc(handle, message, wp, lp);
}

static void win32_systemprocessesviewer_context(xxwidgets_widget *widget, LPARAM position)
{
    HWND handle = (HWND)widget->native;
    POINT point = {(LONG)(short)LOWORD(position), (LONG)(short)HIWORD(position)};
    int keyboard = point.x == -1 && point.y == -1;
    int row;
    if (!xxwidgets_focusable(widget) || widget->app->syncing) return;
    if (keyboard) {
        row = (int)SendMessageW(handle, LVM_GETNEXTITEM, (WPARAM)-1, LVNI_SELECTED);
    } else {
        LVHITTESTINFO hit;
        if (!ScreenToClient(handle, &point)) return;
        memset(&hit, 0, sizeof(hit));
        hit.pt = point;
        row = (int)SendMessageW(handle, LVM_SUBITEMHITTEST, 0, (LPARAM)&hit);
        if (row >= 0 && (size_t)row >= xxwidgets_tabular_rows(widget)) row = -1;
        ++widget->app->syncing;
        {
            LVITEMW item;
            memset(&item, 0, sizeof(item));
            item.stateMask = LVIS_SELECTED | LVIS_FOCUSED;
            SendMessageW(handle, LVM_SETITEMSTATE, (WPARAM)-1, (LPARAM)&item);
            if (row >= 0) {
                item.state = LVIS_SELECTED | LVIS_FOCUSED;
                SendMessageW(handle, LVM_SETITEMSTATE, (WPARAM)row, (LPARAM)&item);
            }
        }
        widget->value = xxwidgets_tabular_value(widget, row);
        --widget->app->syncing;
        SetFocus(handle);
        xxwidgets_emit(widget, XXWIDGETS_EVENT_SELECT, widget->value);
        if (win32_read_value(widget) != XXWIDGETS_OK) return;
        row = xxwidgets_tabular_row(widget, widget->value);
    }
    widget->value = xxwidgets_tabular_value(widget, row);
    if (keyboard) {
        RECT bounds, client;
        point.x = 8;
        point.y = 8;
        if (row >= 0) {
            SendMessageW(handle, LVM_ENSUREVISIBLE, (WPARAM)row, FALSE);
            memset(&bounds, 0, sizeof(bounds));
            bounds.left = LVIR_BOUNDS;
            if (SendMessageW(handle, LVM_GETITEMRECT, (WPARAM)row, (LPARAM)&bounds)) {
                point.x = bounds.left + 16;
                point.y = bounds.bottom;
            }
        }
        if (GetClientRect(handle, &client)) {
            if (point.x >= client.right) point.x = client.right > 0 ? client.right - 1 : 0;
            if (point.y >= client.bottom) point.y = client.bottom > 0 ? client.bottom - 1 : 0;
        }
    }
    xxwidgets_emit_context(widget, widget->value, (int)point.x, (int)point.y);
}

static LRESULT CALLBACK win32_systemprocessesviewer_proc(HWND handle, UINT message, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR data)
{
    xxwidgets_widget *widget = (xxwidgets_widget *)data;
    xxwidgets_win32_widget *native = widget->platform;
    if (message == WM_GETDLGCODE && lp) {
        const MSG *key = (const MSG *)lp;
        if ((key->message == WM_KEYDOWN && key->wParam == VK_RETURN) ||
            ((key->message == WM_KEYDOWN || key->message == WM_SYSKEYDOWN) && (key->wParam == VK_APPS || (key->wParam == VK_F10 && GetKeyState(VK_SHIFT) < 0))))
            return DefSubclassProc(handle, message, wp, lp) | DLGC_WANTMESSAGE;
    }
    if (message == WM_CONTEXTMENU) {
        win32_systemprocessesviewer_context(widget, lp);
        return 0;
    }
    if ((message == WM_KEYUP || message == WM_SYSKEYUP) && native && native->browser_context_key == (int)wp) {
        native->browser_context_key = 0;
        return 0;
    }
    if ((message == WM_KEYDOWN || message == WM_SYSKEYDOWN) && !widget->app->syncing && xxwidgets_focusable(widget)) {
        if (wp == VK_APPS || (wp == VK_F10 && GetKeyState(VK_SHIFT) < 0)) {
            if (native) native->browser_context_key = (int)wp;
            if (!(lp & ((LPARAM)1 << 30))) win32_systemprocessesviewer_context(widget, (LPARAM)-1);
            return 0;
        }
        if (message == WM_KEYDOWN && wp == VK_RETURN) {
            if (win32_read_value(widget) == XXWIDGETS_OK && widget->value >= 0) xxwidgets_emit(widget, XXWIDGETS_EVENT_ACTIVATE, widget->value);
            return 0;
        }
    }
    if (message == WM_NCDESTROY) RemoveWindowSubclass(handle, win32_systemprocessesviewer_proc, id);
    return DefSubclassProc(handle, message, wp, lp);
}

static LRESULT CALLBACK win32_binaryviewer_proc(HWND handle, UINT message, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR data)
{
    xxwidgets_widget *widget = (xxwidgets_widget *)data;
    if (message == WM_GETDLGCODE && lp) {
        const MSG *key = (const MSG *)lp;
        if (key->message == WM_KEYDOWN && key->wParam == VK_RETURN) return DefSubclassProc(handle, message, wp, lp) | DLGC_WANTMESSAGE;
    }
    if (message == WM_KEYDOWN && wp == VK_RETURN && !widget->app->syncing && xxwidgets_focusable(widget)) {
        if (win32_read_value(widget) == XXWIDGETS_OK && widget->value >= 0) xxwidgets_emit(widget, XXWIDGETS_EVENT_ACTIVATE, widget->value);
        return 0;
    }
    if (message == WM_NCDESTROY) RemoveWindowSubclass(handle, win32_binaryviewer_proc, id);
    return DefSubclassProc(handle, message, wp, lp);
}

/* The overview is fixed next to an external native scrollbar. Keep the
 * listview as widget->native so fonts, hit testing and notification identity
 * continue to refer to the actual table. */
static int win32_hexview_row_height(HWND handle)
{
    RECT row;
    if (ListView_GetItemRect(handle, 0, &row, LVIR_BOUNDS) && row.bottom > row.top) return row.bottom - row.top;
    return 16;
}

static void win32_hexview_overview_sync(xxwidgets_widget *widget)
{
    xxwidgets_win32_widget *native = widget->platform;
    HWND handle = (HWND)widget->native;
    SCROLLINFO scroll;
    int count, page;
    if (!native || !native->hex_scrollbar || !handle) return;
    count = ListView_GetItemCount(handle);
    page = ListView_GetCountPerPage(handle);
    memset(&scroll, 0, sizeof(scroll));
    scroll.cbSize = sizeof(scroll);
    scroll.fMask = SIF_RANGE | SIF_PAGE | SIF_POS | SIF_DISABLENOSCROLL;
    scroll.nMax = count > 0 ? count - 1 : 0;
    scroll.nPage = page > 0 ? (UINT)page : 1;
    scroll.nPos = count > 0 ? ListView_GetTopIndex(handle) : 0;
    SetScrollInfo(native->hex_scrollbar, SB_CTL, &scroll, TRUE);
    if (native->hex_overview) InvalidateRect(native->hex_overview, NULL, FALSE);
}

static void win32_hexview_scroll_to(xxwidgets_widget *widget, int target)
{
    HWND handle = (HWND)widget->native;
    int count = ListView_GetItemCount(handle), page = ListView_GetCountPerPage(handle);
    int last = count - (page > 0 ? page : 1);
    int top, height = win32_hexview_row_height(handle);
    int64_t distance;
    if (last < 0) last = 0;
    if (target < 0) target = 0;
    if (target > last) target = last;
    top = ListView_GetTopIndex(handle);
    distance = ((int64_t)target - top) * height;
    if (distance > INT_MAX || distance < INT_MIN) {
        /* EnsureVisible makes a distant jump without overflowing pixel deltas. */
        ListView_EnsureVisible(handle, target, FALSE);
        top = ListView_GetTopIndex(handle);
        distance = ((int64_t)target - top) * height;
    }
    if (distance <= INT_MAX && distance >= INT_MIN) ListView_Scroll(handle, 0, (int)distance);
    win32_hexview_overview_sync(widget);
}

static void win32_hexview_overview_layout(xxwidgets_widget *widget)
{
    xxwidgets_win32_widget *native = widget->platform;
    RECT rect;
    int width, height, map_width = 12, bar_width = GetSystemMetrics(SM_CXVSCROLL), table_width;
    if (!native || !native->hex_container || native->hex_layouting) return;
    native->hex_layouting = 1;
    GetClientRect(native->hex_container, &rect);
    width = rect.right - rect.left;
    height = rect.bottom - rect.top;
    if (bar_width > width) bar_width = width;
    if (map_width > width - bar_width) map_width = width - bar_width;
    table_width = width - map_width - bar_width;
    MoveWindow((HWND)widget->native, 0, 0, table_width, height, TRUE);
    MoveWindow(native->hex_overview, table_width, 0, map_width, height, TRUE);
    MoveWindow(native->hex_scrollbar, table_width + map_width, 0, bar_width, height, TRUE);
    ShowScrollBar((HWND)widget->native, SB_VERT, FALSE);
    native->hex_layouting = 0;
    win32_hexview_overview_sync(widget);
}

static void win32_hexview_overview_activate(xxwidgets_widget *widget, int y)
{
    xxwidgets_win32_widget *native = widget->platform;
    RECT rect;
    int height;
    if (!native || !native->hex_overview || widget->app->syncing || !xxwidgets_focusable(widget)) return;
    GetClientRect(native->hex_overview, &rect);
    height = rect.bottom - rect.top;
    if (height <= 0) return;
    if (y < 0) y = 0;
    if (y >= height) y = height - 1;
    (void)xxwidgets_hexview_overview_activate(widget, (size_t)y, (size_t)height);
    SetFocus((HWND)widget->native);
}

static LRESULT CALLBACK win32_hexview_overview_proc(HWND handle, UINT message, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR data)
{
    xxwidgets_widget *widget = (xxwidgets_widget *)data;
    xxwidgets_win32_widget *native = widget->platform;
    if (message == WM_PAINT) {
        PAINTSTRUCT paint;
        RECT rect;
        HDC dc = BeginPaint(handle, &paint);
        GetClientRect(handle, &rect);
        FillRect(dc, &rect, GetSysColorBrush(COLOR_3DFACE));
        for (int row = rect.top; row < rect.bottom; ++row) {
            uint32_t rgb;
            if (xxwidgets_hexview_overview_color(widget, (size_t)row, (size_t)rect.bottom, &rgb)) {
                RECT band = {rect.left + 1, row, rect.right - 1, row + 1};
                if (band.right <= band.left) {
                    band.left = rect.left;
                    band.right = rect.right;
                }
                SetDCBrushColor(dc, RGB((rgb >> 16) & 255, (rgb >> 8) & 255, rgb & 255));
                FillRect(dc, &band, (HBRUSH)GetStockObject(DC_BRUSH));
            }
        }
        if (rect.right > 1) {
            RECT edge = {rect.left, rect.top, rect.left + 1, rect.bottom};
            FillRect(dc, &edge, GetSysColorBrush(COLOR_3DSHADOW));
            edge.left = rect.right - 1;
            edge.right = rect.right;
            FillRect(dc, &edge, GetSysColorBrush(COLOR_3DSHADOW));
        }
        EndPaint(handle, &paint);
        return 0;
    }
    if ((message == WM_LBUTTONDOWN || message == WM_LBUTTONDBLCLK) && native && !widget->app->syncing && xxwidgets_focusable(widget)) {
        native->hex_overview_dragging = 1;
        SetCapture(handle);
        win32_hexview_overview_activate(widget, (short)HIWORD(lp));
        return 0;
    }
    if (message == WM_MOUSEMOVE && native && native->hex_overview_dragging) {
        win32_hexview_overview_activate(widget, (short)HIWORD(lp));
        return 0;
    }
    if ((message == WM_LBUTTONUP || message == WM_CAPTURECHANGED || message == WM_CANCELMODE) && native) {
        native->hex_overview_dragging = 0;
        if (GetCapture() == handle) ReleaseCapture();
        return 0;
    }
    if (message == WM_NCDESTROY) RemoveWindowSubclass(handle, win32_hexview_overview_proc, id);
    return DefSubclassProc(handle, message, wp, lp);
}

static LRESULT CALLBACK win32_hexview_container_proc(HWND handle, UINT message, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR data)
{
    xxwidgets_widget *widget = (xxwidgets_widget *)data;
    xxwidgets_win32_widget *native = widget->platform;
    if (message == WM_SIZE) {
        win32_hexview_overview_layout(widget);
        return 0;
    }
    if (message == WM_SETFOCUS) {
        SetFocus((HWND)widget->native);
        return 0;
    }
    if (message == WM_NOTIFY || message == WM_COMMAND) return SendMessageW(GetParent(handle), message, wp, lp);
    if (message == WM_VSCROLL && native && (HWND)lp == native->hex_scrollbar) {
        SCROLLINFO scroll;
        int target;
        memset(&scroll, 0, sizeof(scroll));
        scroll.cbSize = sizeof(scroll);
        scroll.fMask = SIF_ALL;
        GetScrollInfo(native->hex_scrollbar, SB_CTL, &scroll);
        target = scroll.nPos;
        switch (LOWORD(wp)) {
            case SB_LINEUP: --target; break;
            case SB_LINEDOWN:
                if (target < INT_MAX) ++target;
                break;
            case SB_PAGEUP: target = target > (int)scroll.nPage ? target - (int)scroll.nPage : 0; break;
            case SB_PAGEDOWN: target = target < INT_MAX - (int)scroll.nPage ? target + (int)scroll.nPage : INT_MAX; break;
            case SB_TOP: target = 0; break;
            case SB_BOTTOM: target = scroll.nMax; break;
            case SB_THUMBPOSITION:
            case SB_THUMBTRACK: target = scroll.nTrackPos; break;
            default: return 0;
        }
        win32_hexview_scroll_to(widget, target);
        SetFocus((HWND)widget->native);
        return 0;
    }
    if (message == WM_NCDESTROY) RemoveWindowSubclass(handle, win32_hexview_container_proc, id);
    return DefSubclassProc(handle, message, wp, lp);
}

static xxwidgets_status win32_hexview_create_overview(xxwidgets_widget *widget, int x, int y, int width, int height)
{
    xxwidgets_win32_app *app = widget->app->platform;
    xxwidgets_win32_widget *native = widget->platform;
    HWND table = (HWND)widget->native;
    native->hex_container = CreateWindowExW(WS_EX_CONTROLPARENT, L"STATIC", L"", WS_CHILD | WS_CLIPCHILDREN | WS_CLIPSIBLINGS, x, y, width, height, GetParent(table),
                                            NULL, app->instance, NULL);
    if (!native->hex_container || !SetWindowSubclass(native->hex_container, win32_hexview_container_proc, 1, (DWORD_PTR)widget)) return XXWIDGETS_PLATFORM_ERROR;
    if (!SetParent(table, native->hex_container)) return XXWIDGETS_PLATFORM_ERROR;
    {
        /* Its text is only its accessible name. */
        wchar_t *name = NULL;
        (void)win32_wide(XXW_TR(widget->app, "File overview"), &name);
        native->hex_overview = CreateWindowExW(0, L"STATIC", name ? name : L"File overview", WS_CHILD | WS_VISIBLE | SS_NOTIFY, 0, 0, 0, 0, native->hex_container, NULL,
                                               app->instance, NULL);
        free(name);
    }
    native->hex_scrollbar = CreateWindowExW(0, L"SCROLLBAR", L"", WS_CHILD | WS_VISIBLE | SBS_VERT, 0, 0, 0, 0, native->hex_container, NULL, app->instance, NULL);
    if (!native->hex_overview || !native->hex_scrollbar || !SetWindowSubclass(native->hex_overview, win32_hexview_overview_proc, 1, (DWORD_PTR)widget))
        return XXWIDGETS_PLATFORM_ERROR;
    ShowWindow(table, SW_SHOWNA);
    win32_hexview_overview_layout(widget);
    return XXWIDGETS_OK;
}

/* A fixed-cell native code view (and DiE signature editor) backed entirely by
 * the portable code view model. */
static HFONT win32_die_font(xxwidgets_widget *widget)
{
    const win32_scale *scale = win32_widget_scale(widget);
    xxwidgets_win32_widget *native = widget->platform;
    xxwidgets_win32_app *app = widget->app->platform;
    xxwidgets_font_role role = xxwidgets_widget_font_role(widget);
    LOGFONTW configured, mono;
    HFONT next;
    if (native->preview_font) return native->preview_font;
    if (widget->app->font_options.fonts[role].family[0]) return scale->role_fonts[role];
    /* Preserve size/weight/style from the text-editor role while using the
     * standard monospace family when the user has not chosen a family. */
    memset(&configured, 0, sizeof(configured));
    memset(&mono, 0, sizeof(mono));
    if (!GetObjectW(scale->role_fonts[role], sizeof(configured), &configured) || !GetObjectW(app->monospace_font, sizeof(mono), &mono)) return app->monospace_font;
    memcpy(configured.lfFaceName, mono.lfFaceName, sizeof(configured.lfFaceName));
    configured.lfPitchAndFamily = mono.lfPitchAndFamily;
    if (native->die_font_initialized && !memcmp(&configured, &native->die_font_description, sizeof(configured))) return native->die_font;
    next = CreateFontIndirectW(&configured);
    if (!next) return app->monospace_font;
    if (native->die_font) DeleteObject(native->die_font);
    native->die_font = next;
    native->die_font_description = configured;
    native->die_font_initialized = 1;
    return next;
}

static void win32_die_metrics(xxwidgets_widget *widget, HDC dc)
{
    xxwidgets_win32_widget *native = widget->platform;
    HGDIOBJ previous = SelectObject(dc, win32_die_font(widget));
    TEXTMETRICW metrics;
    SIZE extent;
    if (GetTextMetricsW(dc, &metrics)) native->die_cell_height = metrics.tmHeight + metrics.tmExternalLeading;
    if (GetTextExtentPoint32W(dc, L"0", 1, &extent)) native->die_cell_width = extent.cx;
    if (native->die_cell_width < 1) native->die_cell_width = 1;
    if (native->die_cell_height < 1) native->die_cell_height = 1;
    if (previous) SelectObject(dc, previous);
}

/* Annotate the STATIC control's standard MSAA object. Use the model's
 * caret line, independent of wrapping, scrolling and the painted gutter. */
static void win32_code_value(xxwidgets_widget *widget, uint64_t revision)
{
    xxwidgets_win32_app *app = widget->app->platform;
    xxwidgets_win32_widget *native = widget->platform;
    const size_t line = xxwidgets_codeview_current_line(widget);
    size_t offset, length;
    wchar_t *wide;
    int units;
    HRESULT result;
    if (!line || (native->accessible_line == line && native->accessible_revision == revision)) return;
    if (!app->code_properties_tried) {
        app->code_properties_tried = 1;
        result = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
        app->code_com_initialized = SUCCEEDED(result);
        /* A host that already chose a different apartment owns that initialization. */
        if (app->code_com_initialized || result == RPC_E_CHANGED_MODE)
            (void)CoCreateInstance(&CLSID_AccPropServices, NULL, CLSCTX_INPROC_SERVER, &IID_IAccPropServices, (void **)&app->code_properties);
    }
    if (!app->code_properties || xxwidgets_codeview_line_range(widget, line, &offset, &length) != XXWIDGETS_OK) return;
    /* UTF-8 bytes bound the UTF-16 units. The model limits text to 8 MiB. */
    wide = malloc((length + 1) * sizeof(*wide));
    if (!wide) return;
    units = length ? MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, widget->text + offset, (int)length, wide, (int)length) : 0;
    if (length && !units) {
        free(wide);
        return;
    }
    wide[units] = 0;
    result = IAccPropServices_SetHwndPropStr(app->code_properties, widget->native, OBJID_CLIENT, CHILDID_SELF, PROPID_ACC_VALUE, wide);
    free(wide);
    if (SUCCEEDED(result)) {
        native->accessible_line = line;
        native->accessible_revision = revision;
        NotifyWinEvent(EVENT_OBJECT_VALUECHANGE, widget->native, OBJID_CLIENT, CHILDID_SELF);
    }
}

static void win32_die_sync(xxwidgets_widget *widget)
{
    xxwidgets_win32_widget *native = widget->platform;
    HWND handle = widget->native;
    xxwidgets_codeview_view view;
    RECT rect;
    SCROLLINFO info = {sizeof(info), SIF_RANGE | SIF_PAGE | SIF_POS};
    HDC dc;
    size_t rows, columns;
    if (!handle || !native || native->die_layouting || !GetClientRect(handle, &rect)) return;
    native->die_layouting = 1;
    dc = GetDC(handle);
    if (dc) {
        win32_die_metrics(widget, dc);
        ReleaseDC(handle, dc);
    }
    if (native->die_cell_width < 1) native->die_cell_width = 8;
    if (native->die_cell_height < 1) native->die_cell_height = 16;
    xxwidgets_codeview_view_get(widget, &view);
    native->die_gutter = view.gutter_columns ? (int)(view.gutter_columns + 2) * native->die_cell_width : native->die_cell_width / 2;
    rows = rect.bottom > 0 ? (size_t)(rect.bottom / native->die_cell_height) : 1;
    columns = rect.right > native->die_gutter ? (size_t)((rect.right - native->die_gutter) / native->die_cell_width) : 1;
    if (!rows) rows = 1;
    if (!columns) columns = 1;
    if (rows != native->die_rows || columns != native->die_columns) {
        native->die_rows = rows;
        native->die_columns = columns;
        xxwidgets_codeview_page(widget, rows, columns);
        xxwidgets_codeview_view_get(widget, &view);
    }
    info.nMin = 0;
    info.nMax = view.line_count ? (int)view.line_count - 1 : 0;
    info.nPage = (UINT)rows;
    info.nPos = (int)view.first_line;
    SetScrollInfo(handle, SB_VERT, &info, TRUE);
    info.nMax = (int)view.max_columns;
    info.nPage = (UINT)columns;
    info.nPos = (int)view.first_column;
    SetScrollInfo(handle, SB_HORZ, &info, TRUE);
    native->die_layouting = 0;
    InvalidateRect(handle, NULL, FALSE);
    if (widget->kind == XXWIDGETS_CODEVIEW) win32_code_value(widget, view.revision);
}

static COLORREF win32_die_rgb(uint32_t rgb)
{
    return RGB((rgb >> 16) & 255, (rgb >> 8) & 255, rgb & 255);
}

static void win32_die_fill(HDC dc, const RECT *rect, COLORREF color)
{
    SetDCBrushColor(dc, color);
    FillRect(dc, rect, (HBRUSH)GetStockObject(DC_BRUSH));
}

static void win32_die_markers(HDC dc, const xxwidgets_win32_widget *native, int y, int breakpoint, int execution)
{
    HGDIOBJ old_pen = SelectObject(dc, GetStockObject(NULL_PEN));
    int width = native->die_cell_width, height = native->die_cell_height;
    if (breakpoint) {
        int radius = (width < height ? width : height) / 3;
        HBRUSH brush = CreateSolidBrush(RGB(210, 30, 30));
        if (radius < 2) radius = 2;
        if (brush) {
            HGDIOBJ old_brush = SelectObject(dc, brush);
            Ellipse(dc, width / 2 - radius, y + height / 2 - radius, width / 2 + radius, y + height / 2 + radius);
            if (old_brush) SelectObject(dc, old_brush);
            DeleteObject(brush);
        }
    }
    if (execution) {
        int left = width + 1, right = width * 2 - 1, middle = y + height / 2;
        int head = right - width / 3;
        POINT arrow[7] = {{left, middle - height / 5}, {head, middle - height / 5}, {head, middle - height / 3}, {right, middle},
                          {head, middle + height / 3}, {head, middle + height / 5}, {left, middle + height / 5}};
        HBRUSH brush = CreateSolidBrush(RGB(210, 110, 5));
        if (brush) {
            HGDIOBJ old_brush = SelectObject(dc, brush);
            Polygon(dc, arrow, 7);
            if (old_brush) SelectObject(dc, old_brush);
            DeleteObject(brush);
        }
    }
    if (old_pen) SelectObject(dc, old_pen);
}

/* Bold/italic variants of the view font for theme styles, made per paint. */
static HFONT win32_die_style_font(HFONT base, HFONT variants[4], int bold, int italic)
{
    int index = (bold ? 1 : 0) | (italic ? 2 : 0);
    LOGFONTW description;
    if (!index) return base;
    if (!variants[index] && GetObjectW(base, sizeof(description), &description)) {
        if (bold) description.lfWeight = FW_BOLD;
        if (italic) description.lfItalic = TRUE;
        variants[index] = CreateFontIndirectW(&description);
    }
    return variants[index] ? variants[index] : base;
}

/* Paints XXWIDGETS_CODEVIEW and XXWIDGETS_DIE_SIGNATURE_EDIT. */
static void win32_die_draw(xxwidgets_widget *widget, HDC dc)
{
    HWND handle = widget->native;
    xxwidgets_win32_widget *native = widget->platform;
    xxwidgets_codeview_view view;
    RECT rect;
    HGDIOBJ previous;
    HFONT font, variants[4] = {NULL, NULL, NULL, NULL};
    xxwidgets_codeview_cell *cells;
    size_t count, current;
    int app_dark = win32_dark(widget);
    COLORREF window = app_dark ? WIN32_DARK_WINDOW : GetSysColor(COLOR_WINDOW);
    COLORREF text_color = app_dark ? WIN32_DARK_TEXT : GetSysColor(COLOR_WINDOWTEXT);
    /* Select marker and syntax colors against the actual background, including high contrast. */
    int dark = win32_dark_background(window, text_color);
    GetClientRect(handle, &rect);
    win32_die_metrics(widget, dc);
    font = win32_die_font(widget);
    previous = SelectObject(dc, font);
    SetBkMode(dc, TRANSPARENT);
    win32_die_fill(dc, &rect, window);
    xxwidgets_codeview_view_get(widget, &view);
    current = xxwidgets_codeview_caret_line(widget);
    count = rect.right > native->die_gutter ? (size_t)((rect.right - native->die_gutter) / native->die_cell_width + 1) : 1;
    cells = calloc(count, sizeof(*cells));
    if (cells)
        for (size_t row = 0; row <= (size_t)(rect.bottom / native->die_cell_height); ++row) {
            size_t line = view.first_line + row;
            int y = (int)row * native->die_cell_height;
            wchar_t number[32];
            int breakpoint, execution;
            uint32_t marker;
            RECT box = {native->die_gutter, y, rect.right, y + native->die_cell_height};
            if (line >= view.line_count) break;
            xxwidgets_codeview_line_marker(widget, line, dark, &breakpoint, &execution, &marker);
            if (execution) win32_die_fill(dc, &box, dark ? RGB(0x4a, 0x3e, 0x17) : RGB(255, 232, 163));
            else if (marker != XXWIDGETS_CODE_COLOR_DEFAULT) win32_die_fill(dc, &box, win32_die_rgb(marker));
            else if (!view.read_only && line == current) win32_die_fill(dc, &box, dark ? RGB(0x29, 0x32, 0x3c) : RGB(255, 255, 224));
            if (view.gutter_columns) {
                box.left = 0;
                box.right = native->die_gutter - native->die_cell_width / 2;
                win32_die_fill(dc, &box, dark ? RGB(0x2d, 0x2d, 0x2d) : RGB(238, 238, 238));
                win32_die_markers(dc, native, y, breakpoint, execution);
                _snwprintf(number, sizeof(number) / sizeof(*number), L"%llu", (unsigned long long)line + 1);
                box.right = native->die_gutter - native->die_cell_width;
                SetTextColor(dc, dark ? RGB(0x99, 0x99, 0x99) : RGB(102, 102, 102));
                DrawTextW(dc, number, -1, &box, DT_RIGHT | DT_TOP | DT_SINGLELINE | DT_NOPREFIX);
            }
            xxwidgets_codeview_render_line(widget, line, view.first_column, cells, count);
            for (size_t column = 0; column < count; ++column) {
                int x = native->die_gutter + (int)column * native->die_cell_width;
                wchar_t scalar[2];
                int units = 1, bold, italic;
                uint32_t foreground, background;
                xxwidgets_codeview_style_colors(widget, cells[column].style, dark, &foreground, &background, &bold, &italic);
                box.left = x;
                box.right = x + native->die_cell_width;
                if (cells[column].selected) win32_die_fill(dc, &box, GetSysColor(COLOR_HIGHLIGHT));
                else if (background != XXWIDGETS_CODE_COLOR_DEFAULT) win32_die_fill(dc, &box, win32_die_rgb(background));
                if (cells[column].scalar >= 32) {
                    uint32_t cp = cells[column].scalar;
                    HGDIOBJ chosen = SelectObject(dc, win32_die_style_font(font, variants, bold, italic));
                    if (cp > 0xffff) {
                        cp -= 0x10000;
                        scalar[0] = (wchar_t)(0xd800 + (cp >> 10));
                        scalar[1] = (wchar_t)(0xdc00 + (cp & 1023));
                        units = 2;
                    } else scalar[0] = (wchar_t)cp;
                    SetTextColor(dc, cells[column].selected                           ? GetSysColor(COLOR_HIGHLIGHTTEXT)
                                     : foreground == XXWIDGETS_CODE_COLOR_DEFAULT ? text_color
                                                                                   : win32_die_rgb(foreground));
                    ExtTextOutW(dc, x, y, ETO_CLIPPED, &box, scalar, units, NULL);
                    if (chosen) SelectObject(dc, chosen);
                }
                if (cells[column].caret && GetFocus() == handle) {
                    RECT caret = {x, y, x + 1, y + native->die_cell_height};
                    win32_die_fill(dc, &caret, text_color);
                    SetCaretPos(x, y);
                }
            }
        }
    free(cells);
    if (previous) SelectObject(dc, previous);
    for (size_t i = 1; i < 4; ++i)
        if (variants[i]) DeleteObject(variants[i]);
}

/* Drag selection can invalidate the viewport on every mouse move. Present
 * the background, highlighted cells and caret together so that the initial
 * clear never becomes a visible frame. Keep drawing directly if GDI cannot
 * allocate a buffer or copy it to the window. */
static void win32_die_paint(xxwidgets_widget *widget)
{
    HWND handle = widget->native;
    PAINTSTRUCT paint;
    HDC target = BeginPaint(handle, &paint);
    if (!target) return;
    if (!IsRectEmpty(&paint.rcPaint)) {
        int x = paint.rcPaint.left, y = paint.rcPaint.top;
        int width = paint.rcPaint.right - x, height = paint.rcPaint.bottom - y;
        HDC buffer = CreateCompatibleDC(target);
        HBITMAP bitmap = buffer ? CreateCompatibleBitmap(target, width, height) : NULL;
        HGDIOBJ original = bitmap ? SelectObject(buffer, bitmap) : NULL;
        BOOL copied = FALSE;
        if (original) {
            if (SetViewportOrgEx(buffer, -x, -y, NULL)) {
                win32_die_draw(widget, buffer);
                copied = BitBlt(target, x, y, width, height, buffer, x, y, SRCCOPY);
            }
            SelectObject(buffer, original);
        }
        if (bitmap) DeleteObject(bitmap);
        if (buffer) DeleteDC(buffer);
        if (!copied) win32_die_draw(widget, target);
    }
    EndPaint(handle, &paint);
}

static unsigned int win32_die_modifiers(void)
{
    unsigned int modifiers = 0;
    if (GetKeyState(VK_CONTROL) < 0) modifiers |= XXWIDGETS_MOD_CTRL;
    if (GetKeyState(VK_MENU) < 0) modifiers |= XXWIDGETS_MOD_ALT;
    if (GetKeyState(VK_SHIFT) < 0) modifiers |= XXWIDGETS_MOD_SHIFT;
    if (GetKeyState(VK_LWIN) < 0 || GetKeyState(VK_RWIN) < 0) modifiers |= XXWIDGETS_MOD_META;
    return modifiers;
}

static int win32_die_key(xxwidgets_widget *widget, WPARAM vk)
{
    unsigned int modifiers = win32_die_modifiers();
    int key;
    if (!xxwidgets_focusable(widget) || widget->app->syncing) return 0;
    switch (vk) {
        case VK_ESCAPE: return 0;
        case VK_RETURN: key = XXWIDGETS_KEY_ENTER; break;
        case VK_TAB:
            if (modifiers & (XXWIDGETS_MOD_CTRL | XXWIDGETS_MOD_META)) {
                HWND next = widget->parent ? GetNextDlgTabItem((HWND)widget->parent->native, (HWND)widget->native, !!(modifiers & XXWIDGETS_MOD_SHIFT)) : NULL;
                if (next) SetFocus(next);
                return 1;
            }
            key = XXWIDGETS_KEY_TAB;
            break;
        case VK_BACK: key = XXWIDGETS_KEY_BACKSPACE; break;
        case VK_DELETE: key = XXWIDGETS_KEY_DELETE; break;
        case VK_INSERT: key = XXWIDGETS_KEY_INSERT; break;
        case VK_HOME: key = XXWIDGETS_KEY_HOME; break;
        case VK_END: key = XXWIDGETS_KEY_END; break;
        case VK_PRIOR: key = XXWIDGETS_KEY_PAGEUP; break;
        case VK_NEXT: key = XXWIDGETS_KEY_PAGEDOWN; break;
        case VK_UP: key = XXWIDGETS_KEY_UP; break;
        case VK_DOWN: key = XXWIDGETS_KEY_DOWN; break;
        case VK_LEFT: key = XXWIDGETS_KEY_LEFT; break;
        case VK_RIGHT: key = XXWIDGETS_KEY_RIGHT; break;
        default:
            if (vk == 'D' && (!modifiers || modifiers == XXWIDGETS_MOD_SHIFT))
                return xxwidgets_codeview_byte_key(widget, 'D', modifiers);
            /* Printable text is delivered through WM_CHAR after layout/IME
             * translation; AltGr must not become a clipboard shortcut. */
            if (!(modifiers & (XXWIDGETS_MOD_CTRL | XXWIDGETS_MOD_META)) || (modifiers & XXWIDGETS_MOD_ALT) || vk < 'A' || vk > 'Z') return 0;
            key = (int)vk;
            break;
    }
    return xxwidgets_codeview_key(widget, key, modifiers);
}

static void win32_die_hit(xxwidgets_widget *widget, int x, int y, int extend, int activate, int context)
{
    xxwidgets_win32_widget *native = widget->platform;
    xxwidgets_codeview_view view;
    int row, column;
    if (native->die_cell_width < 1 || native->die_cell_height < 1) return;
    xxwidgets_codeview_view_get(widget, &view);
    row = y < 0 ? -1 : y / native->die_cell_height;
    column = (x - native->die_gutter + native->die_cell_width / 2) / native->die_cell_width;
    if (row < 0) {
        xxwidgets_codeview_scroll(widget, -1, 0);
        row = 0;
        xxwidgets_codeview_view_get(widget, &view);
    } else if ((size_t)row >= native->die_rows) {
        xxwidgets_codeview_scroll(widget, 1, 0);
        row = (int)native->die_rows - 1;
        xxwidgets_codeview_view_get(widget, &view);
    }
    if (column < 0) column = 0;
    if (context) xxwidgets_codeview_context_point(widget, view.first_line + (size_t)row, view.first_column + (size_t)column);
    else xxwidgets_codeview_point(widget, view.first_line + (size_t)row, view.first_column + (size_t)column, extend, activate);
}

/* Right click (or Shift+F10, the menu key): the editing commands the Cocoa
 * editor offers, each run as its Ctrl key. position is in screen
 * coordinates, or -1 from the keyboard. */
static void win32_die_context_menu(xxwidgets_widget *widget, HWND handle, LPARAM position)
{
    static const char *const titles[] = {XXW_N_("Undo"), XXW_N_("Redo"), XXW_N_("Cut"), XXW_N_("Copy"), XXW_N_("Paste"), XXW_N_("Select All")};
    static const int keys[] = {'Z', 'Y', 'X', 'C', 'V', 'A'};
    HMENU menu = CreatePopupMenu();
    POINT point;
    size_t offset = 0, length = 0, i;
    int read_only = !xxwidgets_codeview_editable(widget), command;
    if (!menu) return;
    SetFocus(handle);
    (void)xxwidgets_codeview_get_selection(widget, &offset, &length);
    for (i = 0; i < sizeof(titles) / sizeof(titles[0]); ++i) {
        wchar_t *title = NULL;
        int disabled = i == 3 ? !length : i == 2 ? (read_only || !length) : i == 5 ? 0 : read_only;
        if (i == 2) AppendMenuW(menu, MF_SEPARATOR, 0, NULL);
        if (win32_wide(XXW_TR(widget->app, titles[i]), &title) == XXWIDGETS_OK) AppendMenuW(menu, MF_STRING | (disabled ? MF_GRAYED : 0), (UINT_PTR)(i + 1), title);
        free(title);
    }
    if (position == (LPARAM)-1) {
        RECT bounds;
        GetWindowRect(handle, &bounds);
        point.x = bounds.left;
        point.y = bounds.top;
    } else {
        point.x = (short)LOWORD(position);
        point.y = (short)HIWORD(position);
    }
    command = (int)TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON | TPM_NONOTIFY, point.x, point.y, 0, handle, NULL);
    DestroyMenu(menu);
    if (command >= 1 && (size_t)command <= sizeof(keys) / sizeof(keys[0]) && xxwidgets_focusable(widget) && !widget->app->syncing)
        (void)xxwidgets_codeview_key(widget, keys[command - 1], XXWIDGETS_MOD_CTRL);
}

static LRESULT CALLBACK win32_die_proc(HWND handle, UINT message, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR data)
{
    xxwidgets_widget *widget = (xxwidgets_widget *)data;
    xxwidgets_win32_widget *native = widget->platform;
    (void)id;
    if (message == WM_GETDLGCODE) {
        const MSG *key = (const MSG *)lp;
        LRESULT flags = DLGC_WANTARROWS | DLGC_WANTCHARS | DLGC_WANTTAB;
        if (key && key->wParam != VK_ESCAPE) flags |= DLGC_WANTMESSAGE;
        return flags;
    }
    if (message == WM_ERASEBKGND) return 1;
    if (message == WM_PAINT) {
        win32_die_paint(widget);
        return 0;
    }
    if (message == WM_SIZE || message == WM_SETFONT) {
        LRESULT result = DefSubclassProc(handle, message, wp, lp);
        win32_die_sync(widget);
        return result;
    }
    if (message == WM_GETFONT) return (LRESULT)win32_die_font(widget);
    if (message == WM_SETFOCUS) {
        CreateCaret(handle, NULL, 1, native->die_cell_height > 0 ? native->die_cell_height : 16);
        /* Keep the system caret available for IME positioning; the viewport
         * draws its caret to avoid flicker during model-driven repaints. */
        InvalidateRect(handle, NULL, FALSE);
        return 0;
    }
    if (message == WM_KILLFOCUS) {
        native->die_surrogate = 0;
        DestroyCaret();
        InvalidateRect(handle, NULL, FALSE);
        return 0;
    }
    if ((message == WM_KEYDOWN || message == WM_SYSKEYDOWN) && win32_die_key(widget, wp)) return 0;
    if ((message == WM_CHAR || message == WM_UNICHAR) && xxwidgets_focusable(widget) && !widget->app->syncing) {
        uint32_t cp = (uint32_t)wp;
        char utf8[5];
        if (message == WM_UNICHAR && cp == UNICODE_NOCHAR) return TRUE;
        if (message == WM_CHAR) {
            if (cp >= 0xd800 && cp <= 0xdbff) {
                native->die_surrogate = cp;
                return 0;
            }
            if (cp >= 0xdc00 && cp <= 0xdfff) {
                if (!native->die_surrogate) return 0;
                cp = 0x10000 + ((native->die_surrogate - 0xd800) << 10) + cp - 0xdc00;
            }
        }
        native->die_surrogate = 0;
        /* Use the translated character: ';' requires Shift on some layouts. */
        if (cp == ';' && xxwidgets_codeview_byte_key(widget, ';', win32_die_modifiers())) return 0;
        if (cp >= 32 && cp <= 0x10ffff && !(cp >= 0xd800 && cp <= 0xdfff)) {
            xxwidgets_codeview_encode(cp, utf8);
            (void)xxwidgets_codeview_input(widget, utf8);
        }
        return 0;
    }
    if ((message == WM_LBUTTONDOWN || message == WM_LBUTTONDBLCLK) && xxwidgets_focusable(widget) && !widget->app->syncing) {
        SetFocus(handle);
        SetCapture(handle);
        native->die_dragging = 1;
        win32_die_hit(widget, (short)LOWORD(lp), (short)HIWORD(lp), GetKeyState(VK_SHIFT) < 0, message == WM_LBUTTONDBLCLK, 0);
        return 0;
    }
    if (message == WM_MOUSEMOVE && native->die_dragging) {
        win32_die_hit(widget, (short)LOWORD(lp), (short)HIWORD(lp), 1, 0, 0);
        return 0;
    }
    if (message == WM_LBUTTONUP && native->die_dragging) {
        native->die_dragging = 0;
        ReleaseCapture();
        return 0;
    }
    if (message == WM_CONTEXTMENU && xxwidgets_focusable(widget) && !widget->app->syncing && !native->die_dragging) {
        if (widget->kind == XXWIDGETS_CODEVIEW && xxwidgets_codeview_context_events(widget)) {
            /* The application's menu: the caret goes to the clicked place
             * first (a SELECT event), then CONTEXT_MENU with the view point;
             * from the keyboard it opens at the caret. */
            POINT point = {(short)LOWORD(lp), (short)HIWORD(lp)};
            if (lp == (LPARAM)-1) {
                if (GetFocus() != handle || !GetCaretPos(&point)) {
                    point.x = native->die_gutter;
                    point.y = 0;
                }
                point.y += native->die_cell_height;
            } else {
                ScreenToClient(handle, &point);
                SetFocus(handle);
                /* Hit the glyph under the pointer. The ordinary edit hit
                 * rounds to the nearest insertion point instead. */
                win32_die_hit(widget, point.x - native->die_cell_width / 2, point.y, 0, 0, 1);
            }
            if (GetWindowSubclass(handle, win32_die_proc, id, NULL))
                xxwidgets_emit_context(widget, (int)(xxwidgets_codeview_cursor(widget) > INT_MAX ? INT_MAX : xxwidgets_codeview_cursor(widget)), point.x, point.y);
            return 0;
        }
        win32_die_context_menu(widget, handle, lp);
        return 0;
    }
    if (message == WM_CAPTURECHANGED) {
        native->die_dragging = 0;
        return 0;
    }
    if ((message == WM_VSCROLL || message == WM_HSCROLL) && !widget->app->syncing) {
        xxwidgets_codeview_view view;
        SCROLLINFO info = {sizeof(info), SIF_TRACKPOS};
        int vertical = message == WM_VSCROLL, delta = 0;
        xxwidgets_codeview_view_get(widget, &view);
        switch (LOWORD(wp)) {
            case SB_LINEUP: delta = -1; break;
            case SB_LINEDOWN: delta = 1; break;
            case SB_PAGEUP: delta = -(int)(vertical ? native->die_rows : native->die_columns); break;
            case SB_PAGEDOWN: delta = (int)(vertical ? native->die_rows : native->die_columns); break;
            case SB_TOP: delta = -(int)(vertical ? view.first_line : view.first_column); break;
            case SB_BOTTOM: delta = (int)(vertical ? view.line_count : view.max_columns); break;
            case SB_THUMBTRACK:
            case SB_THUMBPOSITION:
                GetScrollInfo(handle, vertical ? SB_VERT : SB_HORZ, &info);
                delta = info.nTrackPos - (int)(vertical ? view.first_line : view.first_column);
                break;
            default: break;
        }
        xxwidgets_codeview_scroll(widget, vertical ? delta : 0, vertical ? 0 : delta);
        win32_die_sync(widget);
        return 0;
    }
    if ((message == WM_MOUSEWHEEL || message == WM_MOUSEHWHEEL) && xxwidgets_focusable(widget) && !widget->app->syncing) {
        int delta, horizontal = message == WM_MOUSEHWHEEL || (LOWORD(wp) & MK_SHIFT);
        native->die_wheel_delta += (short)HIWORD(wp);
        delta = native->die_wheel_delta / WHEEL_DELTA;
        native->die_wheel_delta %= WHEEL_DELTA;
        if (message == WM_MOUSEWHEEL) delta = -delta;
        xxwidgets_codeview_scroll(widget, horizontal ? 0 : delta * 3, horizontal ? delta * 3 : 0);
        win32_die_sync(widget);
        return 0;
    }
    if (message == WM_NCDESTROY) {
        xxwidgets_win32_app *app = widget->app->platform;
        if (native->accessible_line)
            (void)IAccPropServices_ClearHwndProps(app->code_properties, handle, OBJID_CLIENT, CHILDID_SELF, &PROPID_ACC_VALUE, 1);
        RemoveWindowSubclass(handle, win32_die_proc, 1);
    }
    return DefSubclassProc(handle, message, wp, lp);
}

/* A single-line edit reports Enter as ACTIVATE, as GTK's "activate" and the
 * Cocoa action do. It sees Enter only when no button takes it: a modal
 * dialog's focused, default or OK button comes first (win32_poll). */
static LRESULT CALLBACK win32_edit_proc(HWND handle, UINT message, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR data)
{
    xxwidgets_widget *widget = (xxwidgets_widget *)data;
    if (message == WM_GETDLGCODE && lp) {
        const MSG *key = (const MSG *)lp;
        if (key->message == WM_KEYDOWN && key->wParam == VK_RETURN) return DefSubclassProc(handle, message, wp, lp) | DLGC_WANTMESSAGE;
    }
    if (message == WM_KEYDOWN && wp == VK_RETURN) {
        if (!widget->app->syncing && xxwidgets_focusable(widget) && win32_read_text(widget) == XXWIDGETS_OK) xxwidgets_emit(widget, XXWIDGETS_EVENT_ACTIVATE, 0);
        return 0;
    }
    /* The character Enter also makes would only beep. */
    if (message == WM_CHAR && (wp == '\r' || wp == '\n')) return 0;
    if (message == WM_NCDESTROY) RemoveWindowSubclass(handle, win32_edit_proc, id);
    return DefSubclassProc(handle, message, wp, lp);
}

static DWORD win32_edit_alignment(xxwidgets_alignment alignment)
{
    return alignment == XXWIDGETS_ALIGN_CENTER ? ES_CENTER : alignment == XXWIDGETS_ALIGN_RIGHT ? ES_RIGHT : ES_LEFT;
}

static DWORD win32_static_alignment(xxwidgets_alignment alignment)
{
    return alignment == XXWIDGETS_ALIGN_CENTER ? SS_CENTER : alignment == XXWIDGETS_ALIGN_RIGHT ? SS_RIGHT : SS_LEFT;
}

/* An untitled GROUP is a plain frame filling its rect, as Qt draws its
 * frames: a group box would draw its top line half a text line lower. A
 * titled one is the native group box. */
static LRESULT CALLBACK win32_group_proc(HWND handle, UINT message, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR data)
{
    if ((message == WM_PAINT || message == WM_PRINTCLIENT) && GetWindowTextLengthW(handle) == 0) {
        PAINTSTRUCT paint;
        HDC dc = message == WM_PAINT ? BeginPaint(handle, &paint) : (HDC)wp;
        RECT client;
        if (dc && GetClientRect(handle, &client)) {
            COLORREF face = win32_dark((xxwidgets_widget *)data) ? WIN32_DARK_FACE : GetSysColor(COLOR_BTNFACE);
            COLORREF shadow = GetSysColor(COLOR_BTNSHADOW);
            COLORREF frame = RGB((GetRValue(face) + GetRValue(shadow)) / 2, (GetGValue(face) + GetGValue(shadow)) / 2, (GetBValue(face) + GetBValue(shadow)) / 2);
            FrameRect(dc, &client, win32_dc_brush(dc, frame));
        }
        if (message == WM_PAINT) EndPaint(handle, &paint);
        return 0;
    }
    if (message == WM_SETTEXT) InvalidateRect(handle, NULL, TRUE);
    if (message == WM_NCDESTROY) RemoveWindowSubclass(handle, win32_group_proc, id);
    return DefSubclassProc(handle, message, wp, lp);
}

/* Every GROUP of a window at the bottom of its z-order, in creation order:
 * the controls inside a frame paint over it, and tabbing never meets it. */
static void win32_groups_to_bottom(xxwidgets_widget *window)
{
    xxwidgets_widget *child;
    for (child = window->app->widgets; child; child = child->next)
        if (child->parent == window && child->kind == XXWIDGETS_GROUP && child->native)
            SetWindowPos((HWND)child->native, HWND_BOTTOM, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOOWNERZORDER);
}

static xxwidgets_status win32_create(xxwidgets_widget *widget)
{
    xxwidgets_win32_app *state = (xxwidgets_win32_app *)widget->app->platform;
    xxwidgets_win32_widget *native;
    LPCWSTR class_name = NULL;
    DWORD style = WS_CHILD;
    DWORD extended = 0;
    wchar_t *text;
    HWND handle;
    int x, y, width, height;
    xxwidgets_status status;
    switch (widget->kind) {
        case XXWIDGETS_WINDOW:
            class_name = state->class_name;
            style = WS_OVERLAPPEDWINDOW;
            extended = WS_EX_CONTROLPARENT;
            break;
        case XXWIDGETS_LABEL:
            class_name = L"STATIC";
            style |= SS_LEFT | SS_NOPREFIX; /* Label text is data: an '&' is shown (see win32_sync). */
            break;
        case XXWIDGETS_BUTTON:
            class_name = L"BUTTON";
            style |= WS_TABSTOP | BS_PUSHBUTTON;
            break;
        case XXWIDGETS_DIE_SIGNATURE_EDIT:
        case XXWIDGETS_CODEVIEW:
            class_name = L"STATIC";
            style |= SS_NOTIFY | WS_TABSTOP | WS_VSCROLL | WS_HSCROLL;
            extended = WS_EX_CLIENTEDGE;
            break;
        case XXWIDGETS_EDIT:
            class_name = L"EDIT";
            style |= WS_TABSTOP | ES_AUTOHSCROLL;
            extended = WS_EX_CLIENTEDGE;
            break;
        case XXWIDGETS_CHECKBOX:
            class_name = L"BUTTON";
            style |= WS_TABSTOP | BS_AUTOCHECKBOX;
            break;
        case XXWIDGETS_COMBOBOX:
            class_name = L"COMBOBOX";
            style |= WS_TABSTOP | WS_VSCROLL | CBS_DROPDOWNLIST | CBS_HASSTRINGS;
            break;
        case XXWIDGETS_CHECKCOMBOBOX:
            class_name = L"COMBOBOX";
            style |= WS_TABSTOP | CBS_DROPDOWNLIST | CBS_HASSTRINGS;
            break;
        case XXWIDGETS_LISTBOX:
        case XXWIDGETS_ARCHIVEVIEW:
            class_name = L"LISTBOX";
            style |= WS_TABSTOP | WS_VSCROLL | LBS_NOTIFY | LBS_NOINTEGRALHEIGHT;
            if (xxwidgets_formatted_rows(widget)) style |= WS_HSCROLL;
            extended = WS_EX_CLIENTEDGE;
            break;
        case XXWIDGETS_CANVAS:
        case XXWIDGETS_SPLITTER:
            class_name = L"STATIC";
            style |= SS_NOTIFY | WS_TABSTOP;
            break;
        case XXWIDGETS_ENTROPY_PLOT:
            class_name = L"STATIC";
            style |= SS_NOTIFY;
            break;
        case XXWIDGETS_PROGRESS:
            class_name = PROGRESS_CLASSW;
            style |= PBS_SMOOTH;
            break;
        case XXWIDGETS_ARCHIVEBROWSER:
            class_name = state->browser_class_name;
            style |= WS_TABSTOP | WS_CLIPCHILDREN | WS_CLIPSIBLINGS;
            extended = WS_EX_CONTROLPARENT;
            break;
        case XXWIDGETS_SCANRESULTS:
        case XXWIDGET_RESOURCESVIEWER:
        case XXWIDGET_IMPORTSVIEWER:
        case XXWIDGET_EXPORTSVIEWER:
        case XXWIDGET_SYMBOLSVIEWER:
        case XXWIDGETS_DEBUGGER_DISASM:
        case XXWIDGETS_DEBUGGER_REGISTERS:
        case XXWIDGETS_MEMORY_MAP:
        case XXWIDGETS_TABLE:
        case XXWIDGETS_DEBUGGER_STACK:
        case XXWIDGET_SYSTEMPROCESSESVIEWER:
        case XXWIDGETS_ENTROPY_REGIONS:
        case XXWIDGETS_ENTROPY_BYTES:
        case XXWIDGETS_HEXVIEW:
        case XXWIDGETS_DATA_STRUCT_TABLE:
            class_name = WC_LISTVIEWW;
            style |= WS_TABSTOP | LVS_REPORT | LVS_SHOWSELALWAYS | LVS_SINGLESEL;
            if (widget->table_virtual) style |= LVS_OWNERDATA;
            extended = WS_EX_CLIENTEDGE;
            break;
        case XXWIDGETS_TREEVIEW:
            class_name = WC_TREEVIEWW;
            style |= WS_TABSTOP | TVS_HASBUTTONS | TVS_HASLINES | TVS_LINESATROOT | TVS_SHOWSELALWAYS;
            extended = WS_EX_CLIENTEDGE;
            break;
        case XXWIDGETS_VALUE:
            /* Read-only, selectable and focusable: an edit that takes no input. */
            class_name = L"EDIT";
            style |= WS_TABSTOP | ES_READONLY | ES_AUTOHSCROLL | win32_edit_alignment(widget->alignment);
            extended = WS_EX_CLIENTEDGE;
            break;
        case XXWIDGETS_GROUP:
            class_name = L"BUTTON";
            style |= BS_GROUPBOX;
            break;
        default: return XXWIDGETS_INVALID_ARGUMENT;
    }
    status = win32_geometry(widget, style, extended, &x, &y, &width, &height);
    if (status != XXWIDGETS_OK) return status;
    if (widget->kind == XXWIDGETS_COMBOBOX) height += 10 * win32_widget_scale(widget)->cell_height;
    /* The code view paints its own text. Do not retain the initial document as a stale accessible name. */
    status = win32_wide(widget->kind == XXWIDGETS_CODEVIEW ? "" : widget->text, &text);
    if (status != XXWIDGETS_OK) return status;
    native = (xxwidgets_win32_widget *)calloc(1, sizeof(*native));
    if (!native) {
        free(text);
        return XXWIDGETS_OUT_OF_MEMORY;
    }
    native->applied_rect = widget->rect;
    widget->platform = native;
    ++widget->app->syncing;
    handle = CreateWindowExW(extended, class_name, text, style, x, y, width, height, widget->parent ? (HWND)widget->parent->native : NULL, NULL, state->instance, widget);
    free(text);
    if (!handle) {
        --widget->app->syncing;
        win32_free_scale(native->scale);
        free(native);
        widget->platform = NULL;
        return XXWIDGETS_PLATFORM_ERROR;
    }
    widget->native = handle;
    if ((widget->kind == XXWIDGETS_CANVAS || widget->kind == XXWIDGETS_SPLITTER) && !SetWindowSubclass(handle, win32_canvas_proc, 1, (DWORD_PTR)widget)) {
        DestroyWindow(handle);
        widget->native = NULL;
        free(native);
        widget->platform = NULL;
        --widget->app->syncing;
        return XXWIDGETS_PLATFORM_ERROR;
    }
    if (widget->kind == XXWIDGETS_ENTROPY_PLOT && !SetWindowSubclass(handle, win32_plot_proc, 1, (DWORD_PTR)widget)) {
        DestroyWindow(handle);
        widget->native = NULL;
        free(native);
        widget->platform = NULL;
        --widget->app->syncing;
        return XXWIDGETS_PLATFORM_ERROR;
    }
    if (widget->kind != XXWIDGETS_WINDOW) SetWindowLongPtrW(handle, GWLP_USERDATA, (LONG_PTR)widget);
    else {
        UINT (WINAPI *get_dpi)(HWND);
        FARPROC proc = GetProcAddress(GetModuleHandleW(L"user32.dll"), "GetDpiForWindow");
        if (proc) {
            int dpi;
            memcpy(&get_dpi, &proc, sizeof(get_dpi));
            dpi = (int)get_dpi(handle);
            if (dpi && dpi != win32_widget_scale(widget)->dpi && win32_window_scale(widget, dpi, &widget->app->font_options) &&
                win32_geometry(widget, style, extended, &x, &y, &width, &height) == XXWIDGETS_OK)
                SetWindowPos(handle, NULL, 0, 0, width, height, SWP_NOMOVE | SWP_NOACTIVATE | SWP_NOZORDER);
        }
    }
    SendMessageW(handle, WM_SETFONT, (WPARAM)win32_widget_scale(widget)->role_fonts[xxwidgets_widget_font_role(widget)], FALSE);
    if (widget->kind == XXWIDGETS_PROGRESS) SendMessageW(handle, PBM_SETRANGE32, 0, 100);
    if (widget->kind == XXWIDGETS_EDIT) SendMessageW(handle, EM_SETLIMITTEXT, (WPARAM)INT_MAX - 1, 0);
    if (widget->kind == XXWIDGETS_TREEVIEW || widget->table_virtual) SendMessageW(handle, CCM_SETUNICODEFORMAT, TRUE, 0);
    status = widget->kind == XXWIDGETS_ARCHIVEBROWSER ? win32_browser_create_children(widget) : XXWIDGETS_OK;
    if (status == XXWIDGETS_OK && (xxwidgets_tabular_kind(widget))) status = win32_scanresults_columns(widget);
    if (status == XXWIDGETS_OK && widget->kind == XXWIDGETS_TREEVIEW && !SetWindowSubclass(handle, win32_tree_proc, 1, (DWORD_PTR)widget))
        status = XXWIDGETS_PLATFORM_ERROR;
    if (status == XXWIDGETS_OK && widget->kind == XXWIDGETS_HEXVIEW && !SetWindowSubclass(handle, win32_hexview_proc, 1, (DWORD_PTR)widget))
        status = XXWIDGETS_PLATFORM_ERROR;
    if (status == XXWIDGETS_OK && widget->kind == XXWIDGETS_HEXVIEW) status = win32_hexview_create_overview(widget, x, y, width, height);
    if (status == XXWIDGETS_OK && widget->kind == XXWIDGET_SYSTEMPROCESSESVIEWER && !SetWindowSubclass(handle, win32_systemprocessesviewer_proc, 1, (DWORD_PTR)widget))
        status = XXWIDGETS_PLATFORM_ERROR;
    if (status == XXWIDGETS_OK && xxwidgets_table_filterable(widget) && !SetWindowSubclass(handle, win32_table_filter_proc, 7, (DWORD_PTR)widget))
        status = XXWIDGETS_PLATFORM_ERROR;
    if (status == XXWIDGETS_OK && (xxwidgets_binaryviewer_kind(widget) || xxwidgets_debugger_table_kind(widget)) &&
        !SetWindowSubclass(handle, win32_binaryviewer_proc, 1, (DWORD_PTR)widget))
        status = XXWIDGETS_PLATFORM_ERROR;
    if (status == XXWIDGETS_OK && widget->kind == XXWIDGETS_CHECKCOMBOBOX && !SetWindowSubclass(handle, win32_checkcombo_control_proc, 1, (DWORD_PTR)widget))
        status = XXWIDGETS_PLATFORM_ERROR;
    if (status == XXWIDGETS_OK && xxwidgets_codeview_kind(widget) && !SetWindowSubclass(handle, win32_die_proc, 1, (DWORD_PTR)widget))
        status = XXWIDGETS_PLATFORM_ERROR;
    if (status == XXWIDGETS_OK && widget->kind == XXWIDGETS_EDIT && !SetWindowSubclass(handle, win32_edit_proc, 1, (DWORD_PTR)widget)) status = XXWIDGETS_PLATFORM_ERROR;
    if (status == XXWIDGETS_OK && widget->kind == XXWIDGETS_GROUP && !SetWindowSubclass(handle, win32_group_proc, 1, (DWORD_PTR)widget))
        status = XXWIDGETS_PLATFORM_ERROR;
    if (status == XXWIDGETS_OK && widget->kind == XXWIDGETS_VALUE) SendMessageW(handle, EM_SETLIMITTEXT, (WPARAM)INT_MAX - 1, 0);
    /* Frames stay below the controls they surround, also ones made later. */
    if (status == XXWIDGETS_OK && widget->parent) win32_groups_to_bottom(widget->parent);
    if (status == XXWIDGETS_OK) {
        if (widget->kind == XXWIDGETS_WINDOW) win32_refresh_palette(widget, 0);
        else if (win32_dark(widget)) win32_theme_control(widget, 1);
    }
    if (status == XXWIDGETS_OK) status = win32_sync(widget);
    if (status != XXWIDGETS_OK) {
        if (native->hex_container) DestroyWindow(native->hex_container);
        if (IsWindow(handle)) DestroyWindow(handle);
        widget->native = NULL;
        if (native->browser_images) ImageList_Destroy(native->browser_images);
        if (native->die_font) DeleteObject(native->die_font);
        free(native->tree_items);
        win32_free_scale(native->scale);
        free(native);
        widget->platform = NULL;
    }
    --widget->app->syncing;
    return status;
}

/* Tooltips: one control per window, made on first use. Every widget with a
 * tip is a tool of its window's control, identified by its own handle. The
 * V2 size is what both comctl32 5 and 6 accept. */
static HWND win32_tooltip_tool(xxwidgets_widget *widget, TOOLINFOW *tool)
{
    xxwidgets_widget *window = widget;
    xxwidgets_win32_widget *frame;
    while (window && window->kind != XXWIDGETS_WINDOW) window = window->parent;
    frame = window ? (xxwidgets_win32_widget *)window->platform : NULL;
    if (!frame || !window->native || !widget->native) return NULL;
    ZeroMemory(tool, sizeof(*tool));
    tool->cbSize = TTTOOLINFOW_V2_SIZE;
    tool->uFlags = TTF_IDISHWND | TTF_SUBCLASS;
    tool->hwnd = (HWND)window->native;
    tool->uId = (UINT_PTR)widget->native;
    if (!frame->tooltip) {
        INITCOMMONCONTROLSEX controls = {sizeof(controls), ICC_BAR_CLASSES};
        InitCommonControlsEx(&controls);
        frame->tooltip = CreateWindowExW(WS_EX_TOPMOST, TOOLTIPS_CLASSW, NULL, WS_POPUP | TTS_ALWAYSTIP | TTS_NOPREFIX, CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT,
                                         CW_USEDEFAULT, (HWND)window->native, NULL, GetModuleHandleW(NULL), NULL);
        /* Long tips wrap instead of running off the screen. */
        if (frame->tooltip) SendMessageW(frame->tooltip, TTM_SETMAXTIPWIDTH, 0, GetSystemMetrics(SM_CXSCREEN) / 2);
    }
    return frame->tooltip;
}

static xxwidgets_status win32_set_tooltip(xxwidgets_widget *widget, const char *text)
{
    xxwidgets_win32_widget *native = (xxwidgets_win32_widget *)widget->platform;
    TOOLINFOW tool;
    HWND tooltip;
    wchar_t *wide = NULL;
    xxwidgets_status status = XXWIDGETS_OK;
    if (!native) return XXWIDGETS_PLATFORM_ERROR;
    if (!text) {
        if (native->has_tooltip && (tooltip = win32_tooltip_tool(widget, &tool)) != NULL) SendMessageW(tooltip, TTM_DELTOOLW, 0, (LPARAM)&tool);
        native->has_tooltip = 0;
        return XXWIDGETS_OK;
    }
    tooltip = win32_tooltip_tool(widget, &tool);
    if (!tooltip) return XXWIDGETS_PLATFORM_ERROR;
    status = win32_wide(text, &wide);
    if (status != XXWIDGETS_OK) return status;
    tool.lpszText = wide;
    if (native->has_tooltip) SendMessageW(tooltip, TTM_UPDATETIPTEXTW, 0, (LPARAM)&tool);
    else if (SendMessageW(tooltip, TTM_ADDTOOLW, 0, (LPARAM)&tool)) native->has_tooltip = 1;
    else status = XXWIDGETS_PLATFORM_ERROR;
    free(wide);
    return status;
}

static void win32_destroy(xxwidgets_widget *widget)
{
    xxwidgets_win32_widget *native = (xxwidgets_win32_widget *)widget->platform;
    /* A tool outliving its handle could show its tip over a later control. */
    if (native && native->has_tooltip) (void)win32_set_tooltip(widget, NULL);
    if (native && native->tooltip) DestroyWindow(native->tooltip);
    if (native && native->menu) {
        if (widget->native) SetMenu((HWND)widget->native, NULL);
        DestroyMenu(native->menu);
    }
    if (native && native->combo_popup) DestroyWindow(native->combo_popup);
    if (native && native->hex_container) DestroyWindow(native->hex_container);
    else if (widget->native) DestroyWindow((HWND)widget->native);
    widget->native = NULL;
    if (native && native->browser_images) ImageList_Destroy(native->browser_images);
    if (native && native->about_bitmap) DeleteObject(native->about_bitmap);
    if (native && native->about_bold_font) DeleteObject(native->about_bold_font);
    if (native && native->about_link_font) DeleteObject(native->about_link_font);
    if (native && native->preview_font) DeleteObject(native->preview_font);
    if (native && native->die_font) DeleteObject(native->die_font);
    if (native && native->hex_font) DeleteObject(native->hex_font);
    if (native && native->hex_regular_font) DeleteObject(native->hex_regular_font);
    if (native && native->hex_bold_font) DeleteObject(native->hex_bold_font);
    /* Freed after the control: neither one is the control's to free. */
    if (native && native->icon_images) ImageList_Destroy(native->icon_images);
    if (native && native->text_bold_font) DeleteObject(native->text_bold_font);
    if (native) free(native->font_layout);
    if (native) free(native->tree_items);
    if (native) win32_free_scale(native->scale);
    free(widget->platform);
    widget->platform = NULL;
}

static void win32_tree_expansion_input(xxwidgets_widget *widget, size_t index, HTREEITEM item, int expanded)
{
    xxwidgets_win32_widget *native = (xxwidgets_win32_widget *)widget->platform;
    int previous;
    xxwidgets_status result;
    if (!native || !native->tree_initialized || native->tree_content_revision != widget->tree_content_revision || widget->app->syncing ||
        xxwidgets_treeview_get_expanded(widget, index, &previous) != XXWIDGETS_OK || previous == expanded)
        return;
    result = xxwidgets_treeview_expansion_input(widget, index, expanded);
    ++widget->app->syncing;
    if (result == XXWIDGETS_OK) SendMessageW((HWND)widget->native, TVM_SELECTITEM, TVGN_CARET, widget->value < 0 ? 0 : (LPARAM)native->tree_items[widget->value]);
    else SendMessageW((HWND)widget->native, TVM_EXPAND, previous ? TVE_EXPAND : TVE_COLLAPSE, (LPARAM)item);
    --widget->app->syncing;
    if (result == XXWIDGETS_OK) xxwidgets_emit(widget, XXWIDGETS_EVENT_CHANGE, (int)index);
}

static LRESULT CALLBACK win32_tree_proc(HWND handle, UINT message, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR data)
{
    xxwidgets_widget *widget = (xxwidgets_widget *)data;
    (void)id;
    if (message == TVM_EXPAND && !widget->app->syncing && widget->platform && ((xxwidgets_win32_widget *)widget->platform)->tree_initialized) {
        TVITEMW item;
        uint64_t revision = widget->tree_content_revision;
        LRESULT result;
        memset(&item, 0, sizeof(item));
        item.hItem = (HTREEITEM)lp;
        item.mask = TVIF_STATE | TVIF_PARAM;
        item.stateMask = TVIS_EXPANDED;
        if (!SendMessageW(handle, TVM_GETITEMW, 0, (LPARAM)&item)) return DefSubclassProc(handle, message, wp, lp);
        result = DefSubclassProc(handle, message, wp, lp);
        /* TVIS_EXPANDEDONCE suppresses later programmatic notifications. Cache
         * the final state even then; ordinary notifications already cached it.
         * Callbacks may replace the complete hierarchy, invalidating the item. */
        if (revision == widget->tree_content_revision && SendMessageW(handle, TVM_GETITEMW, 0, (LPARAM)&item))
            win32_tree_expansion_input(widget, (size_t)item.lParam, item.hItem, !!(item.state & TVIS_EXPANDED));
        return result;
    }
    if (message == WM_GETDLGCODE && lp) {
        const MSG *key = (const MSG *)lp;
        if (key->message == WM_KEYDOWN && (key->wParam == VK_RETURN || key->wParam == VK_SPACE)) return DefSubclassProc(handle, message, wp, lp) | DLGC_WANTMESSAGE;
    }
    if (message == WM_KEYDOWN && !widget->app->syncing && xxwidgets_focusable(widget) && (wp == VK_RETURN || wp == VK_SPACE)) {
        if (win32_read_value(widget) == XXWIDGETS_OK && widget->value >= 0) {
            size_t index = (size_t)widget->value;
            if (wp == VK_SPACE && xxwidgets_treeview_has_children(widget, index)) {
                int expanded;
                if (xxwidgets_treeview_get_expanded(widget, index, &expanded) == XXWIDGETS_OK) xxwidgets_treeview_user_expand(widget, index, !expanded);
            } else if (wp == VK_RETURN) xxwidgets_treeview_user_activate(widget, index);
        }
        return 0;
    }
    if (message == XXWIDGETS_WIN32_TREE_MORE) {
        /* Ignored once the tree changed or a sync runs: the item it names may be gone.
         * wp (WPARAM)-1 asks for a rebuild after a page could not be inserted. */
        if (widget->app->syncing) return 0;
        if (wp == (WPARAM)-1) {
            ++widget->app->syncing;
            (void)win32_sync_tree(widget);
            --widget->app->syncing;
        } else if (lp == (LPARAM)(uintptr_t)widget->tree_content_revision && xxwidgets_treeview_is_more(widget, (size_t)wp))
            (void)xxwidgets_treeview_user_expand(widget, (size_t)wp, 1);
        return 0;
    }
    if (xxwidgets_treeview_mark_count(widget) && widget->platform) {
        xxwidgets_win32_widget *native = (xxwidgets_win32_widget *)widget->platform;
        if ((message == WM_LBUTTONDOWN || message == WM_LBUTTONDBLCLK) && !widget->app->syncing && xxwidgets_focusable(widget) && native->tree_initialized &&
            native->tree_content_revision == widget->tree_content_revision) {
            TVHITTESTINFO hit;
            RECT bounds;
            size_t mark;
            memset(&hit, 0, sizeof(hit));
            hit.pt.x = (short)LOWORD(lp);
            hit.pt.y = (short)HIWORD(lp);
            hit.hItem = (HTREEITEM)SendMessageW(handle, TVM_HITTEST, 0, (LPARAM)&hit);
            *(HTREEITEM *)&bounds = hit.hItem;
            if (hit.hItem && SendMessageW(handle, TVM_GETITEMRECT, FALSE, (LPARAM)&bounds) &&
                (mark = win32_tree_mark_at(widget, handle, hit.pt.x, bounds.bottom - bounds.top)) != SIZE_MAX) {
                TVITEMW item;
                memset(&item, 0, sizeof(item));
                item.mask = TVIF_PARAM;
                item.hItem = hit.hItem;
                if (SendMessageW(handle, TVM_GETITEMW, 0, (LPARAM)&item) && (xxwidgets_treeview_node_marks(widget, (size_t)item.lParam) >> mark & 1u)) {
                    /* A button, not the row: select it as feedback, then report the
                     * press once (the second press of a double click is eaten). */
                    SetFocus(handle);
                    if (message == WM_LBUTTONDOWN) {
                        uint64_t revision = widget->tree_content_revision;
                        SendMessageW(handle, TVM_SELECTITEM, TVGN_CARET, (LPARAM)hit.hItem);
                        /* The SELECT callback may have replaced the nodes. */
                        if (revision == widget->tree_content_revision) xxwidgets_treeview_mark_click(widget, (size_t)item.lParam, mark);
                    }
                    return 0;
                }
            }
        }
        if (message == WM_CHAR && !widget->app->syncing && xxwidgets_focusable(widget) && win32_read_value(widget) == XXWIDGETS_OK &&
            xxwidgets_treeview_mark_key(widget, (unsigned int)wp))
            return 0;
        if (message == WM_SIZE) InvalidateRect(handle, NULL, FALSE);
        if (message == WM_PAINT) {
            /* Sideways scrolling moves the painted marks with the text. */
            int scroll = GetScrollPos(handle, SB_HORZ);
            if (scroll != native->tree_mark_scroll) {
                native->tree_mark_scroll = scroll;
                InvalidateRect(handle, NULL, FALSE);
            }
        }
    }
    if (message == WM_NCDESTROY) RemoveWindowSubclass(handle, win32_tree_proc, 1);
    return DefSubclassProc(handle, message, wp, lp);
}

static void win32_hex_menu(xxwidgets_widget *widget, unsigned int column, POINT point)
{
    HMENU menu = CreatePopupMenu(), group = menu;
    const char *last = "";
    UINT action;
    if (!menu || column > 3) {
        if (menu) DestroyMenu(menu);
        return;
    }
    if (column < 3) xxwidgets_hexview_activate_column(widget, column);
    for (size_t i = 0; i < xxwidgets_hexview_menu_count(column); ++i) {
        xxwidgets_hex_menu_item entry = xxwidgets_hexview_menu_item(widget, column, i);
        wchar_t *title = NULL;
        if (strcmp(last, entry.group)) {
            group = CreatePopupMenu();
            if (!group || win32_wide(entry.group, &title) != XXWIDGETS_OK) {
                if (group) DestroyMenu(group);
                DestroyMenu(menu);
                return;
            }
            AppendMenuW(menu, MF_POPUP, (UINT_PTR)group, title);
            free(title);
            title = NULL;
            last = entry.group;
        }
        if (win32_wide(entry.title, &title) != XXWIDGETS_OK) {
            DestroyMenu(menu);
            return;
        }
        AppendMenuW(group, MF_STRING | (entry.disabled ? MF_GRAYED : 0) | (entry.checked ? MF_CHECKED : MF_UNCHECKED), (UINT_PTR)i + 1, title);
        free(title);
    }
    action = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_NONOTIFY | TPM_RIGHTBUTTON, point.x, point.y, 0, (HWND)widget->native, NULL);
    DestroyMenu(menu);
    if (action) (void)xxwidgets_hexview_menu_apply(widget, column, action - 1);
}

static LRESULT CALLBACK win32_hexview_proc(HWND handle, UINT message, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR data)
{
    xxwidgets_widget *widget = (xxwidgets_widget *)data;
    xxwidgets_win32_widget *native = widget->platform;
    unsigned int key = 0, modifiers = 0;
    int handled = 0;
    (void)id;
    if (message == WM_STYLECHANGING && (int)wp == GWL_STYLE && lp && native && native->hex_container) ((STYLESTRUCT *)lp)->styleNew &= ~(DWORD)WS_VSCROLL;
    if (message == WM_MOUSEWHEEL && native && native->hex_container && !widget->app->syncing && xxwidgets_focusable(widget)) {
        UINT lines = 3;
        int ticks, top = ListView_GetTopIndex(handle);
        int64_t target;
        native->hex_wheel_delta += (short)HIWORD(wp);
        ticks = native->hex_wheel_delta / WHEEL_DELTA;
        native->hex_wheel_delta %= WHEEL_DELTA;
        SystemParametersInfoW(SPI_GETWHEELSCROLLLINES, 0, &lines, 0);
        if (lines == WHEEL_PAGESCROLL) lines = (UINT)ListView_GetCountPerPage(handle);
        target = (int64_t)top - (int64_t)ticks * lines;
        win32_hexview_scroll_to(widget, target < 0 ? 0 : target > INT_MAX ? INT_MAX : (int)target);
        return 0;
    }
    if (message == WM_LBUTTONUP || message == WM_CAPTURECHANGED || message == WM_CANCELMODE) {
        widget->hex_dragging = 0;
        if (GetCapture() == handle) ReleaseCapture();
        if (message == WM_LBUTTONUP) return 0;
    }
    if (!widget->app->syncing && xxwidgets_focusable(widget)) {
        /* LVM_GETHEADER re-enters this subclass: query it only for WM_NOTIFY,
         * or every message would recurse until the stack overflows. */
        if (message == WM_NOTIFY && lp && ((NMHDR *)lp)->hwndFrom == (HWND)SendMessageW(handle, LVM_GETHEADER, 0, 0)) {
            NMHDR *notification = (NMHDR *)lp;
            if (notification->code == HDN_ITEMCLICKW || notification->code == HDN_ITEMCLICKA) {
                NMHEADERW *event = (NMHEADERW *)lp;
                POINT point;
                GetCursorPos(&point);
                win32_hex_menu(widget, (unsigned)event->iItem, point);
                return 0;
            }
            if (notification->code == NM_RCLICK) {
                POINT point;
                HDHITTESTINFO hit;
                GetCursorPos(&point);
                memset(&hit, 0, sizeof(hit));
                hit.pt = point;
                ScreenToClient(notification->hwndFrom, &hit.pt);
                int index = (int)SendMessageW(notification->hwndFrom, HDM_HITTEST, 0, (LPARAM)&hit);
                if (index >= 0 && index < 3) win32_hex_menu(widget, (unsigned)index, point);
                return 0;
            }
            if (notification->code == HDN_ENDTRACKW || notification->code == HDN_ENDTRACKA) {
                NMHEADERW *event = (NMHEADERW *)lp;
                if (event->iItem >= 0 && event->iItem < 3 && event->pitem && (event->pitem->mask & HDI_WIDTH)) {
                    int cell = win32_hex_cell_width(widget);
                    widget->hex_widths[event->iItem] = (size_t)(event->pitem->cxy / cell < 4 ? 4 : event->pitem->cxy / cell);
                }
            }
        }
        if (message == WM_MOUSEMOVE && !widget->hex_dragging && widget->hex_tooltip_handler) {
            /* A new byte under the pointer: hide the old tip, then show the
             * handler's text (the tooltip control reappears after its delay). */
            POINT point = {(short)LOWORD(lp), (short)HIWORD(lp)};
            size_t bytes;
            unsigned int column;
            size_t offset = win32_hex_hit_at(widget, point, &bytes, &column, 0);
            char tip[1024];
            if (xxwidgets_hexview_tooltip_text(widget, offset, column, tip, sizeof(tip))) {
                TOOLINFOW tool;
                HWND tooltip = win32_tooltip_tool(widget, &tool);
                if (tooltip) SendMessageW(tooltip, TTM_POP, 0, 0);
                (void)win32_set_tooltip(widget, tip[0] ? tip : NULL);
            }
        }
        if (message == WM_MOUSELEAVE) xxwidgets_hexview_tooltip_reset(widget);
        if (message == WM_LBUTTONDOWN || message == WM_LBUTTONDBLCLK || (message == WM_MOUSEMOVE && widget->hex_dragging)) {
            POINT point = {(short)LOWORD(lp), (short)HIWORD(lp)};
            size_t bytes, offset = win32_hex_hit(widget, point, &bytes);
            if (message == WM_MOUSEMOVE && offset == SIZE_MAX && widget->hex_size) {
                RECT client;
                GetClientRect(handle, &client);
                int top = ListView_GetTopIndex(handle), rows = ListView_GetCountPerPage(handle);
                size_t row = point.y < 24 ? (size_t)(top > 0 ? top - 1 : 0) : (size_t)(top + rows);
                offset = row * widget->hex_columns + widget->hex_cursor % widget->hex_columns;
                if (offset >= widget->hex_size) offset = widget->hex_size - 1;
            }
            if (offset != SIZE_MAX) {
                SetFocus(handle);
                if (message != WM_MOUSEMOVE) {
                    SetCapture(handle);
                    widget->hex_dragging = 1;
                }
                (void)xxwidgets_hexview_pointer_span(widget, offset, bytes, message == WM_MOUSEMOVE || GetKeyState(VK_SHIFT) < 0);
            }
            return 0;
        }
        if (message == WM_RBUTTONDOWN) return 0;
        if (message == WM_CONTEXTMENU || (message == WM_KEYDOWN && (wp == VK_F10 || wp == VK_APPS))) {
            POINT point;
            unsigned int column = message == WM_KEYDOWN && wp == VK_F10 && GetKeyState(VK_SHIFT) >= 0 ? widget->hex_header : 3;
            if (message == WM_CONTEXTMENU && (short)LOWORD(lp) != -1) {
                point.x = (short)LOWORD(lp);
                point.y = (short)HIWORD(lp);
                POINT client = point;
                ScreenToClient(handle, &client);
                size_t bytes, offset = win32_hex_hit(widget, client, &bytes);
                if (offset != SIZE_MAX && !xxwidgets_hexview_contains(widget, offset, bytes)) (void)xxwidgets_hexview_pointer_span(widget, offset, bytes, 0);
            } else {
                RECT rect = widget->value >= 0 ? win32_hex_rect(handle, widget->value, 1) : (RECT){0, 24, 0, 24};
                point.x = rect.left;
                point.y = rect.bottom;
                ClientToScreen(handle, &point);
            }
            win32_hex_menu(widget, column, point);
            return 0;
        }
        if (message == WM_KEYDOWN && wp == VK_F6) {
            xxwidgets_hexview_activate_column(widget, (widget->hex_header + 1) % 3);
            return 0;
        }
        if (message == WM_CHAR) {
            key = (unsigned int)wp;
            if (key >= 0xd800 && key <= 0xdbff) {
                widget->hex_pending_surrogate = key;
                return 0;
            }
            if (key >= 0xdc00 && key <= 0xdfff) {
                if (!widget->hex_pending_surrogate) return 0;
                key = 0x10000 + ((widget->hex_pending_surrogate - 0xd800) << 10) + key - 0xdc00;
            }
            widget->hex_pending_surrogate = 0;
        } else if (message == WM_KEYDOWN) {
            switch (wp) {
                case VK_HOME: key = XXWIDGETS_KEY_HOME; break;
                case VK_END: key = XXWIDGETS_KEY_END; break;
                case VK_PRIOR: key = XXWIDGETS_KEY_PAGEUP; break;
                case VK_NEXT: key = XXWIDGETS_KEY_PAGEDOWN; break;
                case VK_UP: key = XXWIDGETS_KEY_UP; break;
                case VK_DOWN: key = XXWIDGETS_KEY_DOWN; break;
                case VK_LEFT: key = XXWIDGETS_KEY_LEFT; break;
                case VK_RIGHT: key = XXWIDGETS_KEY_RIGHT; break;
                default: break;
            }
        }
        if (key) {
            if (GetKeyState(VK_CONTROL) < 0) modifiers |= XXWIDGETS_MOD_CTRL;
            if (GetKeyState(VK_MENU) < 0) modifiers |= XXWIDGETS_MOD_ALT;
            if (GetKeyState(VK_SHIFT) < 0) modifiers |= XXWIDGETS_MOD_SHIFT;
            if (GetKeyState(VK_LWIN) < 0 || GetKeyState(VK_RWIN) < 0) modifiers |= XXWIDGETS_MOD_META;
            (void)xxwidgets_hexview_key_input(widget, key, modifiers, &handled);
            if (handled) return 0;
        }
    }
    if (message == WM_NCDESTROY) RemoveWindowSubclass(handle, win32_hexview_proc, 1);
    LRESULT result = DefSubclassProc(handle, message, wp, lp);
    if (native && native->hex_container && (message == WM_SIZE || message == WM_PAINT || message == WM_SETFONT || message == WM_VSCROLL || message == LVM_ENSUREVISIBLE))
        win32_hexview_overview_sync(widget);
    return result;
}

static LRESULT CALLBACK win32_checkcombo_popup_proc(HWND handle, UINT message, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR data)
{
    xxwidgets_widget *widget = (xxwidgets_widget *)data;
    xxwidgets_win32_widget *state = widget->platform;
    if (message == WM_ACTIVATE && LOWORD(wp) == WA_INACTIVE) {
        POINT cursor;
        RECT control;
        state->combo_skip_mouse_open =
            GetAsyncKeyState(VK_LBUTTON) < 0 && GetCursorPos(&cursor) && GetWindowRect((HWND)widget->native, &control) && PtInRect(&control, cursor);
        ShowWindow(handle, SW_HIDE);
    }
    if (message == WM_NOTIFY && lp && ((NMHDR *)lp)->hwndFrom == state->combo_list && ((NMHDR *)lp)->code == LVN_ITEMCHANGED && !widget->app->syncing &&
        xxwidgets_focusable(widget)) {
        NMLISTVIEW *change = (NMLISTVIEW *)lp;
        if (change->iItem >= 0 && (size_t)change->iItem < widget->item_count && (change->uChanged & LVIF_STATE) &&
            ((change->uOldState ^ change->uNewState) & LVIS_STATEIMAGEMASK)) {
            int checked = ((change->uNewState & LVIS_STATEIMAGEMASK) >> 12) == 2;
            widget->value = change->iItem;
            if (checked != xxwidgets_checkcombobox_checked(widget, (size_t)change->iItem)) xxwidgets_checkcombobox_user_toggle(widget, (size_t)change->iItem);
        }
        return 0;
    }
    if (message == WM_NCDESTROY) RemoveWindowSubclass(handle, win32_checkcombo_popup_proc, id);
    return DefSubclassProc(handle, message, wp, lp);
}

static LRESULT CALLBACK win32_checkcombo_control_proc(HWND handle, UINT message, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR data)
{
    xxwidgets_widget *widget = (xxwidgets_widget *)data;
    xxwidgets_win32_widget *state = (xxwidgets_win32_widget *)widget->platform;
    int opening_key = (message == WM_KEYDOWN && (wp == VK_RETURN || wp == VK_SPACE || wp == VK_F4 || wp == VK_DOWN || wp == VK_UP)) ||
                      (message == WM_SYSKEYDOWN && (wp == VK_DOWN || wp == VK_F4));
    if (message == WM_GETDLGCODE && lp) {
        const MSG *key = (const MSG *)lp;
        if ((key->message == WM_KEYDOWN && (key->wParam == VK_RETURN || key->wParam == VK_SPACE || key->wParam == VK_F4)) ||
            (key->message == WM_SYSKEYDOWN && (key->wParam == VK_DOWN || key->wParam == VK_F4)))
            return DefSubclassProc(handle, message, wp, lp) | DLGC_WANTMESSAGE;
    }
    if (message == CB_GETDROPPEDSTATE) return state && state->combo_popup && IsWindowVisible(state->combo_popup);
    if (message == CB_SHOWDROPDOWN) {
        if (!state) return FALSE;
        if (!wp) {
            if (state->combo_popup) ShowWindow(state->combo_popup, SW_HIDE);
            return TRUE;
        }
        if (state->combo_popup && IsWindowVisible(state->combo_popup)) return TRUE;
        return win32_checkcombo_open(widget) == XXWIDGETS_OK;
    }
    if (message == WM_LBUTTONDOWN || opening_key) {
        if (!widget->app->syncing && xxwidgets_focusable(widget)) {
            if (message == WM_LBUTTONDOWN && state->combo_skip_mouse_open) {
                state->combo_skip_mouse_open = 0;
                SetFocus(handle);
            } else {
                win32_checkcombo_open(widget);
                if (message == WM_LBUTTONDOWN) state->combo_skip_mouse_open = 0;
            }
        }
        return 0;
    }
    if (message == WM_LBUTTONDBLCLK || (message == WM_CHAR && (wp == VK_SPACE || wp == VK_RETURN))) return 0;
    if (message == WM_NCDESTROY) RemoveWindowSubclass(handle, win32_checkcombo_control_proc, id);
    return DefSubclassProc(handle, message, wp, lp);
}

static LRESULT CALLBACK win32_checkcombo_list_proc(HWND handle, UINT message, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR data)
{
    xxwidgets_widget *widget = (xxwidgets_widget *)data;
    xxwidgets_win32_widget *state = widget->platform;
    if ((message == WM_KEYDOWN && (wp == VK_ESCAPE || wp == VK_RETURN || wp == VK_F4)) || (message == WM_SYSKEYDOWN && (wp == VK_UP || wp == VK_DOWN || wp == VK_F4))) {
        ShowWindow(state->combo_popup, SW_HIDE);
        SetFocus((HWND)widget->native);
        return 0;
    }
    if (message == WM_NCDESTROY) RemoveWindowSubclass(handle, win32_checkcombo_list_proc, id);
    return DefSubclassProc(handle, message, wp, lp);
}

static xxwidgets_status win32_checkcombo_open(xxwidgets_widget *widget)
{
    const win32_scale *scale = win32_widget_scale(widget);
    xxwidgets_win32_app *app = widget->app->platform;
    xxwidgets_win32_widget *state = widget->platform;
    RECT button, work;
    MONITORINFO monitor;
    int width, height, x, y, row_height = scale->cell_height;
    TEXTMETRICW metrics;
    xxwidgets_status status;
    if (!xxwidgets_focusable(widget) || !widget->item_count) return XXWIDGETS_OK;
    if (widget->value < 0) widget->value = 0;
    if (state->combo_popup && IsWindowVisible(state->combo_popup)) {
        ShowWindow(state->combo_popup, SW_HIDE);
        return XXWIDGETS_OK;
    }
    if (!state->combo_popup) {
        state->combo_popup = CreateWindowExW(WS_EX_TOOLWINDOW, L"STATIC", L"", WS_POPUP | WS_BORDER | WS_CLIPCHILDREN, 0, 0, 0, 0, (HWND)widget->parent->native, NULL,
                                             app->instance, NULL);
        if (!state->combo_popup || !SetWindowSubclass(state->combo_popup, win32_checkcombo_popup_proc, 1, (DWORD_PTR)widget)) goto create_failed;
        state->combo_list = CreateWindowExW(0, WC_LISTVIEWW, L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP | LVS_REPORT | LVS_NOCOLUMNHEADER | LVS_SINGLESEL, 0, 0, 0, 0,
                                            state->combo_popup, (HMENU)(INT_PTR)1, app->instance, NULL);
        if (!state->combo_list || !SetWindowSubclass(state->combo_list, win32_checkcombo_list_proc, 1, (DWORD_PTR)widget)) goto create_failed;
        SendMessageW(state->combo_list, WM_SETFONT, (WPARAM)scale->role_fonts[XXWIDGETS_FONT_CONTROLS], FALSE);
        SendMessageW(state->combo_list, LVM_SETEXTENDEDLISTVIEWSTYLE, 0, LVS_EX_CHECKBOXES | LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER);
        if (win32_dark(widget)) win32_theme_list(state->combo_list, 1);
        {
            LVCOLUMNW column = {0};
            column.mask = LVCF_WIDTH;
            column.cx = 240;
            if (SendMessageW(state->combo_list, LVM_INSERTCOLUMNW, 0, (LPARAM)&column) == -1) goto create_failed;
        }
        state->combo_initialized = 0;
    }
    ++widget->app->syncing;
    status = win32_sync_combo(widget);
    --widget->app->syncing;
    if (status != XXWIDGETS_OK) return status;
    if (!GetWindowRect((HWND)widget->native, &button)) return XXWIDGETS_PLATFORM_ERROR;
    width = button.right - button.left;
    if (width < 24 * scale->cell_width) width = 24 * scale->cell_width;
    if (win32_font_metrics((HWND)widget->native, scale->role_fonts[XXWIDGETS_FONT_CONTROLS], &metrics) && row_height < metrics.tmHeight + metrics.tmExternalLeading + 6)
        row_height = metrics.tmHeight + metrics.tmExternalLeading + 6;
    height = ((int)(widget->item_count < 10 ? widget->item_count : 10) + 1) * row_height;
    x = button.left;
    y = button.bottom;
    memset(&monitor, 0, sizeof(monitor));
    monitor.cbSize = sizeof(monitor);
    if (GetMonitorInfoW(MonitorFromWindow((HWND)widget->native, MONITOR_DEFAULTTONEAREST), &monitor)) {
        work = monitor.rcWork;
        if (width > work.right - work.left) width = work.right - work.left;
        if (height > work.bottom - work.top) height = work.bottom - work.top;
        if (x + width > work.right) x = work.right - width;
        if (x < work.left) x = work.left;
        if (y + height > work.bottom) y = button.top - height;
        if (y < work.top) y = work.top;
    }
    if (!SetWindowPos(state->combo_popup, HWND_TOP, x, y, width, height, SWP_SHOWWINDOW) ||
        !SetWindowPos(state->combo_list, NULL, 0, 0, width - 2, height - 2, SWP_NOZORDER))
        return XXWIDGETS_PLATFORM_ERROR;
    SendMessageW(state->combo_list, LVM_SETCOLUMNWIDTH, 0, width - GetSystemMetrics(SM_CXVSCROLL) - 4);
    SetFocus(state->combo_list);
    if (widget->value >= 0 && (size_t)widget->value < widget->item_count) {
        LVITEMW item = {0};
        item.stateMask = LVIS_FOCUSED | LVIS_SELECTED;
        item.state = item.stateMask;
        SendMessageW(state->combo_list, LVM_SETITEMSTATE, (WPARAM)widget->value, (LPARAM)&item);
        SendMessageW(state->combo_list, LVM_ENSUREVISIBLE, (WPARAM)widget->value, FALSE);
    }
    return XXWIDGETS_OK;
create_failed:
    if (state->combo_popup) DestroyWindow(state->combo_popup);
    state->combo_popup = state->combo_list = NULL;
    state->combo_initialized = 0;
    return XXWIDGETS_PLATFORM_ERROR;
}

static xxwidgets_status win32_sync_combo(xxwidgets_widget *widget)
{
    xxwidgets_win32_widget *state = widget->platform;
    HWND list = widget->kind == XXWIDGETS_COMBOBOX ? (HWND)widget->native : state->combo_list;
    size_t i;
    int rebuild = !state->combo_initialized || state->combo_revision != widget->combo_revision;
    xxwidgets_status status;
    if (list && rebuild) {
        SendMessageW(list, widget->kind == XXWIDGETS_COMBOBOX ? CB_RESETCONTENT : LVM_DELETEALLITEMS, 0, 0);
        for (i = 0; i < widget->item_count; ++i) {
            wchar_t *label;
            status = win32_wide(widget->items[i], &label);
            if (status != XXWIDGETS_OK) return status;
            if (widget->kind == XXWIDGETS_COMBOBOX) {
                LRESULT result = SendMessageW(list, CB_ADDSTRING, 0, (LPARAM)label);
                free(label);
                if (result == CB_ERR || result == CB_ERRSPACE) return XXWIDGETS_PLATFORM_ERROR;
            } else {
                LVITEMW item = {0};
                LRESULT result;
                item.mask = LVIF_TEXT;
                item.iItem = (int)i;
                item.pszText = label;
                result = SendMessageW(list, LVM_INSERTITEMW, 0, (LPARAM)&item);
                free(label);
                if (result == -1) return XXWIDGETS_PLATFORM_ERROR;
            }
        }
        state->combo_initialized = 1;
        state->combo_revision = widget->combo_revision;
    }
    if (widget->kind == XXWIDGETS_COMBOBOX) {
        SendMessageW(list, CB_SETCURSEL, (WPARAM)widget->value, 0);
    } else {
        wchar_t *label;
        wchar_t *previous;
        status = win32_wide(xxwidgets_combobox_caption(widget), &label);
        if (status != XXWIDGETS_OK) return status;
        status = win32_window_text((HWND)widget->native, &previous);
        if (status != XXWIDGETS_OK) {
            free(label);
            return status;
        }
        if (SendMessageW((HWND)widget->native, CB_GETCOUNT, 0, 0) != 1 || wcscmp(previous, label)) {
            LRESULT result;
            SendMessageW((HWND)widget->native, CB_RESETCONTENT, 0, 0);
            result = SendMessageW((HWND)widget->native, CB_ADDSTRING, 0, (LPARAM)label);
            if (result == CB_ERR || result == CB_ERRSPACE) status = XXWIDGETS_PLATFORM_ERROR;
        }
        if (status == XXWIDGETS_OK && SendMessageW((HWND)widget->native, CB_SETCURSEL, 0, 0) == CB_ERR) status = XXWIDGETS_PLATFORM_ERROR;
        free(previous);
        free(label);
        if (status != XXWIDGETS_OK) return status;
        if (list)
            for (i = 0; i < widget->item_count; ++i) {
                LVITEMW item = {0};
                unsigned int desired = INDEXTOSTATEIMAGEMASK(xxwidgets_checkcombobox_checked(widget, i) ? 2 : 1);
                if ((unsigned int)SendMessageW(list, LVM_GETITEMSTATE, (WPARAM)i, LVIS_STATEIMAGEMASK) == desired) continue;
                item.stateMask = LVIS_STATEIMAGEMASK;
                item.state = desired;
                SendMessageW(list, LVM_SETITEMSTATE, (WPARAM)i, (LPARAM)&item);
            }
        if (state->combo_popup && (!widget->visible || !widget->enabled || !widget->parent->enabled || !widget->item_count)) ShowWindow(state->combo_popup, SW_HIDE);
    }
    return XXWIDGETS_OK;
}

static xxwidgets_status win32_sync_list(xxwidgets_widget *widget)
{
    HWND handle = (HWND)widget->native;
    xxwidgets_win32_widget *native = (xxwidgets_win32_widget *)widget->platform;
    wchar_t **items = NULL;
    LRESULT old_count = SendMessageW(handle, LB_GETCOUNT, 0, 0);
    LRESULT old_selection = SendMessageW(handle, LB_GETCURSEL, 0, 0);
    LRESULT top = SendMessageW(handle, LB_GETTOPINDEX, 0, 0);
    int formatted = xxwidgets_formatted_rows(widget);
    int hexview = widget->kind == XXWIDGETS_HEXVIEW;
    int revision_changed;
    int incremental = 0;
    int rebuild;
    int redraw_disabled = 0;
    int extent = 0;
    HDC dc = NULL;
    HGDIOBJ previous_font = NULL;
    size_t i;
    size_t first, count;
    xxwidgets_status status = XXWIDGETS_OK;
    if (widget->item_count > INT_MAX || old_count == LB_ERR) return XXWIDGETS_PLATFORM_ERROR;
    revision_changed = formatted && native->hex_revision != xxwidgets_row_revision(widget);
    if (hexview && revision_changed && native->list_initialized && (size_t)old_count == native->list_count && native->list_count == widget->item_count &&
        !widget->hex_sync_full && widget->hex_sync_dirty_count <= sizeof(widget->hex_sync_dirty_rows) / sizeof(widget->hex_sync_dirty_rows[0])) {
        incremental = 1;
        for (i = 0; i < widget->hex_sync_dirty_count; ++i)
            if (widget->hex_sync_dirty_rows[i] >= widget->item_count) incremental = 0;
    }
    rebuild = !native->list_initialized || (size_t)old_count != native->list_count || (size_t)old_count > widget->item_count || (hexview && widget->hex_sync_full) ||
              (revision_changed && !incremental);
    first = rebuild ? 0 : (size_t)old_count;
    count = incremental ? widget->hex_sync_dirty_count : widget->item_count - first;
    if (count) {
        items = (wchar_t **)calloc(count, sizeof(*items));
        if (!items) return XXWIDGETS_OUT_OF_MEMORY;
    }
    /* Ordinary list items can only be appended or cleared through the C API. */
    for (i = 0; i < count; ++i) {
        size_t row = incremental ? widget->hex_sync_dirty_rows[i] : first + i;
        status = win32_wide(widget->items[row], &items[i]);
        if (status != XXWIDGETS_OK) goto finish;
    }
    if (formatted && rebuild && count) {
        dc = GetDC(handle);
        if (!dc) {
            status = XXWIDGETS_PLATFORM_ERROR;
            goto finish;
        }
        previous_font = SelectObject(dc, (HFONT)SendMessageW(handle, WM_GETFONT, 0, 0));
        for (i = 0; i < count; ++i) {
            SIZE size;
            if (!GetTextExtentPoint32W(dc, items[i], (int)wcslen(items[i]), &size)) {
                status = XXWIDGETS_PLATFORM_ERROR;
                goto finish;
            }
            if (size.cx > extent) extent = size.cx;
        }
    }
    if (rebuild || count) {
        SendMessageW(handle, WM_SETREDRAW, FALSE, 0);
        redraw_disabled = 1;
        if (rebuild) SendMessageW(handle, LB_RESETCONTENT, 0, 0);
        /* Reserve the rows and their text at once: a list of tens of thousands of rows otherwise grows
         * its storage row by row. */
        if (!incremental && count > 256U) {
            size_t bytes = 0;
            for (i = 0; i < count; ++i) bytes += (wcslen(items[i]) + 1U) * sizeof(wchar_t);
            SendMessageW(handle, LB_INITSTORAGE, (WPARAM)count, (LPARAM)bytes);
        }
    }
    for (i = 0; i < count; ++i) {
        size_t row = incremental ? widget->hex_sync_dirty_rows[i] : first + i;
        LRESULT added;
        if (incremental && SendMessageW(handle, LB_DELETESTRING, (WPARAM)row, 0) == LB_ERR) {
            status = XXWIDGETS_PLATFORM_ERROR;
            goto finish;
        }
        added = SendMessageW(handle, incremental ? LB_INSERTSTRING : LB_ADDSTRING, incremental ? (WPARAM)row : 0, (LPARAM)items[i]);
        if (added == LB_ERR || added == LB_ERRSPACE) {
            status = XXWIDGETS_PLATFORM_ERROR;
            goto finish;
        }
    }
    if (formatted && rebuild) SendMessageW(handle, LB_SETHORIZONTALEXTENT, (WPARAM)(extent ? extent + 4 : 0), 0);
    if (SendMessageW(handle, LB_GETCURSEL, 0, 0) != widget->value) SendMessageW(handle, LB_SETCURSEL, (WPARAM)widget->value, 0);
    if ((rebuild || count) && widget->item_count && top >= 0 && widget->value == old_selection) {
        if ((size_t)top >= widget->item_count) top = (LRESULT)widget->item_count - 1;
        SendMessageW(handle, LB_SETTOPINDEX, (WPARAM)top, 0);
    }
    native->list_count = widget->item_count;
    native->hex_revision = xxwidgets_row_revision(widget);
    native->list_initialized = 1;
finish:
    if (redraw_disabled) {
        SendMessageW(handle, WM_SETREDRAW, TRUE, 0);
        InvalidateRect(handle, NULL, TRUE);
    }
    if (dc) {
        if (previous_font && previous_font != HGDI_ERROR) SelectObject(dc, previous_font);
        ReleaseDC(handle, dc);
    }
    for (i = 0; i < count; ++i) free(items ? items[i] : NULL);
    free(items);
    return status;
}

typedef struct win32_browser_row {
    wchar_t **cells;
    int image;
} win32_browser_row;

static void win32_browser_number(uint64_t value, wchar_t text[32])
{
    wchar_t reverse[32];
    size_t count = 0, i, length = 0;
    do {
        if (count && count % 4 == 3) reverse[count++] = L' ';
        reverse[count++] = (wchar_t)(L'0' + value % 10);
        value /= 10;
    } while (value);
    for (i = count; i; --i) text[length++] = reverse[i - 1];
    text[length] = 0;
}

static xxwidgets_status win32_browser_number_cell(uint64_t value, int known, wchar_t **result)
{
    wchar_t number[32];
    size_t length;
    if (known) win32_browser_number(value, number);
    else number[0] = 0;
    length = wcslen(number) + 1;
    *result = (wchar_t *)malloc(length * sizeof(**result));
    if (!*result) return XXWIDGETS_OUT_OF_MEMORY;
    memcpy(*result, number, length * sizeof(**result));
    return XXWIDGETS_OK;
}

static xxwidgets_status win32_browser_address(xxwidgets_widget *widget)
{
    xxwidgets_win32_widget *native = (xxwidgets_win32_widget *)widget->platform;
    const char *archive = xxwidgets_archivebrowser_archive(widget);
    const char *directory = xxwidgets_archivebrowser_directory(widget);
    size_t archive_length = strlen(archive), directory_length = strlen(directory);
    char *address;
    wchar_t *wide, *current;
    xxwidgets_status status;
    size_t i;
    if (archive_length > SIZE_MAX - directory_length - 2) return XXWIDGETS_INVALID_ARGUMENT;
    address = (char *)malloc(archive_length + directory_length + 2);
    if (!address) return XXWIDGETS_OUT_OF_MEMORY;
    memcpy(address, archive, archive_length);
    if (archive_length) address[archive_length++] = '\\';
    memcpy(address + archive_length, directory, directory_length + 1);
    status = win32_wide(address, &wide);
    free(address);
    if (status != XXWIDGETS_OK) return status;
    for (i = 0; wide[i]; ++i)
        if (wide[i] == L'/') wide[i] = L'\\';
    status = win32_window_text(native->browser_address, &current);
    if (status == XXWIDGETS_OK) {
        if (wcscmp(current, wide) != 0 && !SetWindowTextW(native->browser_address, wide)) status = XXWIDGETS_PLATFORM_ERROR;
        free(current);
    }
    free(wide);
    EnableWindow(native->browser_up, widget->enabled && directory[0]);
    EnableWindow(native->browser_address, widget->enabled);
    EnableWindow(native->browser_list, widget->enabled);
    return status;
}

static xxwidgets_status win32_sync_browser(xxwidgets_widget *widget)
{
    xxwidgets_win32_widget *native = (xxwidgets_win32_widget *)widget->platform;
    HWND list = native->browser_list;
    size_t count = xxwidgets_archivebrowser_visible_count(widget);
    int columns = (int)xxwidgets_archivebrowser_column_count(widget);
    size_t i;
    int column;
    int rebuild;
    int redraw_disabled = 0;
    int old_selection = (int)SendMessageW(list, LVM_GETNEXTITEM, (WPARAM)-1, LVNI_SELECTED);
    int top = (int)SendMessageW(list, LVM_GETTOPINDEX, 0, 0);
    win32_browser_row *rows = NULL;
    xxwidgets_status status;
    LVITEMW item;
    if (count > INT_MAX) return XXWIDGETS_INVALID_ARGUMENT;
    status = win32_browser_address(widget);
    if (status != XXWIDGETS_OK) return status;
    rebuild = !native->list_initialized || native->browser_revision != widget->browser_revision || (size_t)SendMessageW(list, LVM_GETITEMCOUNT, 0, 0) != count;
    if (rebuild && count) {
        rows = (win32_browser_row *)calloc(count, sizeof(*rows));
        if (!rows) return XXWIDGETS_OUT_OF_MEMORY;
        /* Prepare every string before changing the native list. */
        for (i = 0; i < count; ++i) {
            xxwidgets_archive_browser_entry entry;
            size_t source_index;
            status = xxwidgets_archivebrowser_get_entry(widget, i, &source_index, &entry);
            if (status != XXWIDGETS_OK) goto finish;
            rows[i].image = entry.is_directory ? 0 : 1;
            rows[i].cells = (wchar_t **)calloc((size_t)columns, sizeof(*rows[i].cells));
            if (!rows[i].cells) {
                status = XXWIDGETS_OUT_OF_MEMORY;
                goto finish;
            }
            status = win32_wide(xxwidgets_archivebrowser_cell(widget, i, XXWIDGETS_ARCHIVE_COLUMN_NAME), &rows[i].cells[0]);
            if (status != XXWIDGETS_OK) goto finish;
            status = win32_browser_number_cell(entry.size, !!(entry.flags & XXWIDGETS_ARCHIVE_SIZE_KNOWN), &rows[i].cells[1]);
            if (status != XXWIDGETS_OK) goto finish;
            status = win32_browser_number_cell(entry.packed_size, !!(entry.flags & XXWIDGETS_ARCHIVE_PACKED_SIZE_KNOWN), &rows[i].cells[2]);
            if (status != XXWIDGETS_OK) goto finish;
            status = win32_wide(xxwidgets_archivebrowser_cell(widget, i, XXWIDGETS_ARCHIVE_COLUMN_MODIFIED), &rows[i].cells[3]);
            if (status != XXWIDGETS_OK) goto finish;
            status = win32_wide(xxwidgets_archivebrowser_cell(widget, i, XXWIDGETS_ARCHIVE_COLUMN_ATTRIBUTES), &rows[i].cells[4]);
            if (status != XXWIDGETS_OK) goto finish;
            for (column = 5; column < columns; ++column) {
                status = win32_wide(xxwidgets_archivebrowser_cell(widget, i, (xxwidgets_archive_column)column), &rows[i].cells[column]);
                if (status != XXWIDGETS_OK) goto finish;
            }
        }
    }
    if (rebuild) {
        SendMessageW(list, WM_SETREDRAW, FALSE, 0);
        redraw_disabled = 1;
        {
            HWND header = (HWND)SendMessageW(list, LVM_GETHEADER, 0, 0);
            while (SendMessageW(header, HDM_GETITEMCOUNT, 0, 0) > 5)
                if (!SendMessageW(list, LVM_DELETECOLUMN, 5, 0)) {
                    status = XXWIDGETS_PLATFORM_ERROR;
                    goto finish;
                }
            for (column = 5; column < columns; ++column) {
                LVCOLUMNW heading;
                wchar_t *title = NULL;
                size_t length;
                status = win32_wide(xxwidgets_archivebrowser_column_title(widget, (size_t)column), &title);
                if (status != XXWIDGETS_OK) goto finish;
                length = wcslen(title);
                memset(&heading, 0, sizeof(heading));
                heading.mask = LVCF_TEXT | LVCF_WIDTH | LVCF_FMT | LVCF_SUBITEM;
                heading.pszText = title;
                heading.iSubItem = column;
                heading.fmt = LVCFMT_LEFT;
                heading.cx = (int)(length < 12 ? 12 : length > 32 ? 32 : length) * win32_widget_scale(widget)->cell_width;
                if (SendMessageW(list, LVM_INSERTCOLUMNW, (WPARAM)column, (LPARAM)&heading) == -1) status = XXWIDGETS_PLATFORM_ERROR;
                free(title);
                if (status != XXWIDGETS_OK) goto finish;
            }
        }
        if (!SendMessageW(list, LVM_DELETEALLITEMS, 0, 0)) {
            status = XXWIDGETS_PLATFORM_ERROR;
            goto finish;
        }
        for (i = 0; i < count; ++i) {
            memset(&item, 0, sizeof(item));
            item.mask = LVIF_TEXT | LVIF_IMAGE;
            item.iItem = (int)i;
            item.pszText = rows[i].cells[0];
            item.iImage = rows[i].image;
            if (SendMessageW(list, LVM_INSERTITEMW, 0, (LPARAM)&item) == -1) {
                status = XXWIDGETS_PLATFORM_ERROR;
                goto finish;
            }
            for (column = 1; column < columns; ++column) {
                item.mask = LVIF_TEXT;
                item.iSubItem = column;
                item.pszText = rows[i].cells[column];
                if (!SendMessageW(list, LVM_SETITEMW, 0, (LPARAM)&item)) {
                    status = XXWIDGETS_PLATFORM_ERROR;
                    goto finish;
                }
            }
        }
        native->list_count = count;
        native->browser_revision = widget->browser_revision;
        native->list_initialized = 1;
    }
    {
        memset(&item, 0, sizeof(item));
        item.stateMask = LVIS_FOCUSED;
        SendMessageW(list, LVM_SETITEMSTATE, (WPARAM)-1, (LPARAM)&item);
        for (i = 0; i < count; ++i) {
            unsigned int desired = xxwidgets_archivebrowser_row_selected(widget, i) ? LVIS_SELECTED : 0;
            unsigned int actual = (unsigned int)SendMessageW(list, LVM_GETITEMSTATE, (WPARAM)i, LVIS_SELECTED);
            if (desired != actual || (int)i == widget->value) {
                item.stateMask = LVIS_SELECTED | LVIS_FOCUSED;
                item.state = desired | ((int)i == widget->value ? LVIS_FOCUSED : 0);
                SendMessageW(list, LVM_SETITEMSTATE, (WPARAM)i, (LPARAM)&item);
            }
        }
        if (widget->value >= 0 && old_selection != widget->value) SendMessageW(list, LVM_ENSUREVISIBLE, (WPARAM)widget->value, FALSE);
    }
    if (rebuild && count && widget->value == old_selection && top > 0) {
        if ((size_t)top >= count) top = (int)count - 1;
        SendMessageW(list, LVM_ENSUREVISIBLE, (WPARAM)top, FALSE);
    }
    {
        HWND header = (HWND)SendMessageW(list, LVM_GETHEADER, 0, 0);
        for (column = 0; column < columns; ++column) {
            HDITEMW heading;
            memset(&heading, 0, sizeof(heading));
            heading.mask = HDI_FORMAT;
            if (SendMessageW(header, HDM_GETITEMW, (WPARAM)column, (LPARAM)&heading)) {
                heading.fmt &= ~(HDF_SORTUP | HDF_SORTDOWN);
                if (column == (int)xxwidgets_archivebrowser_sort_column(widget))
                    heading.fmt |= xxwidgets_archivebrowser_sort_descending(widget) ? HDF_SORTDOWN : HDF_SORTUP;
                SendMessageW(header, HDM_SETITEMW, (WPARAM)column, (LPARAM)&heading);
            }
        }
    }
    status = XXWIDGETS_OK;
finish:
    if (status == XXWIDGETS_OK) win32_browser_fit_columns(widget, 0);
    if (redraw_disabled) {
        SendMessageW(list, WM_SETREDRAW, TRUE, 0);
        InvalidateRect(list, NULL, TRUE);
    }
    if (rows) {
        for (i = 0; i < count; ++i) {
            if (rows[i].cells)
                for (column = 0; column < columns; ++column) free(rows[i].cells[column]);
            free(rows[i].cells);
        }
        free(rows);
    }
    return status;
}

static int win32_same_rect(xxwidgets_rect a, xxwidgets_rect b)
{
    return a.x == b.x && a.y == b.y && a.width == b.width && a.height == b.height;
}

static xxwidgets_status win32_scanresults_columns(xxwidgets_widget *widget)
{
    static const int scan_widths[4] = {14, 30, 14, 32};
    static const int data_widths[9] = {20, 14, 18, 16, 10, 14, 22, 22, 32};
    const win32_scale *state = win32_widget_scale(widget);
    HWND handle = (HWND)widget->native;
    size_t column, count = xxwidgets_tabular_column_count(widget);
    SendMessageW(handle, LVM_SETEXTENDEDLISTVIEWSTYLE, 0, LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER | LVS_EX_LABELTIP);
    for (column = 0; column < count; ++column) {
        LVCOLUMNW heading;
        wchar_t *title = NULL;
        xxwidgets_status status = win32_wide(xxwidgets_tabular_column_title(widget, column), &title);
        if (status != XXWIDGETS_OK) return status;
        memset(&heading, 0, sizeof(heading));
        heading.mask = LVCF_TEXT | LVCF_WIDTH | LVCF_FMT | LVCF_SUBITEM;
        heading.pszText = title;
        heading.iSubItem = (int)column;
        heading.cx = ((xxwidgets_entropy_table(widget) || widget->kind == XXWIDGETS_HEXVIEW || widget->kind == XXWIDGET_SYSTEMPROCESSESVIEWER ||
                       xxwidgets_binaryviewer_kind(widget) || xxwidgets_debugger_table_kind(widget))
                          ? (int)xxwidgets_tabular_column_width(widget, column)
                      : widget->kind == XXWIDGETS_SCANRESULTS ? scan_widths[column]
                                                              : data_widths[column]) *
                     state->cell_width;
        heading.fmt = widget->kind == XXWIDGETS_MEMORY_MAP && widget->memory_map_compact && column < 3 ? LVCFMT_RIGHT : LVCFMT_LEFT;
        if (SendMessageW(handle, LVM_INSERTCOLUMNW, (WPARAM)column, (LPARAM)&heading) == -1) status = XXWIDGETS_PLATFORM_ERROR;
        free(title);
        if (status != XXWIDGETS_OK) return status;
    }
    if (xxwidgets_table_filterable(widget)) {
        /* The header's own filter bar: a text filter under every title. */
        HWND header = (HWND)SendMessageW(handle, LVM_GETHEADER, 0, 0);
        if (!header) return XXWIDGETS_PLATFORM_ERROR;
        SetWindowLongPtrW(header, GWL_STYLE, GetWindowLongPtrW(header, GWL_STYLE) | HDS_FILTERBAR);
        SendMessageW(header, HDM_SETFILTERCHANGETIMEOUT, 0, 300);
        for (column = 0; column < count; ++column) {
            wchar_t *text = NULL;
            HD_TEXTFILTERW filter;
            HDITEMW item;
            xxwidgets_status status = win32_wide(xxwidgets_table_filter(widget, column), &text);
            if (status != XXWIDGETS_OK) return status;
            filter.pszText = text;
            filter.cchTextMax = 256;
            memset(&item, 0, sizeof(item));
            item.mask = HDI_FILTER;
            item.type = HDFT_ISSTRING;
            item.pvFilter = &filter;
            SendMessageW(header, HDM_SETITEMW, (WPARAM)column, (LPARAM)&item);
            free(text);
        }
        SetWindowPos(handle, NULL, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_FRAMECHANGED);
    }
    return XXWIDGETS_OK;
}

/* Text typed in the header's filter bar goes to the table, which rebuilds the
 * rows it shows. A column of -1 means every filter changed. */
static LRESULT CALLBACK win32_table_filter_proc(HWND handle, UINT message, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR data)
{
    xxwidgets_widget *widget = (xxwidgets_widget *)data;
    if (message == WM_NOTIFY && lp && ((NMHDR *)lp)->hwndFrom == (HWND)SendMessageW(handle, LVM_GETHEADER, 0, 0)) {
        NMHEADERW *change = (NMHEADERW *)lp;
        if (change->hdr.code == HDN_FILTERBTNCLICK) return FALSE;
        if (change->hdr.code == HDN_FILTERCHANGE) {
            int count = (int)xxwidgets_tabular_column_count(widget), column = change->iItem < 0 ? 0 : change->iItem;
            int last = change->iItem < 0 ? count : change->iItem + 1;
            for (; column < last && column < count && !widget->app->syncing && xxwidgets_focusable(widget); ++column) {
                wchar_t buffer[256] = {0};
                char text[1024];
                HD_TEXTFILTERW filter = {buffer, 255};
                HDITEMW item;
                memset(&item, 0, sizeof(item));
                item.mask = HDI_FILTER;
                item.type = HDFT_ISSTRING;
                item.pvFilter = &filter;
                if (!SendMessageW(change->hdr.hwndFrom, HDM_GETITEMW, (WPARAM)column, (LPARAM)&item)) continue;
                if (!WideCharToMultiByte(CP_UTF8, 0, buffer, -1, text, sizeof(text), NULL, NULL)) text[0] = 0;
                (void)xxwidgets_table_filter_input(widget, (size_t)column, text);
            }
            return 0;
        }
    }
    if (message == WM_NCDESTROY) RemoveWindowSubclass(handle, win32_table_filter_proc, id);
    return DefSubclassProc(handle, message, wp, lp);
}

static xxwidgets_status win32_widen_columns(xxwidgets_widget *widget, size_t columns)
{
    HWND handle = (HWND)widget->native;
    int character_width = win32_hex_cell_width(widget);
    for (size_t column = 0; column < columns; ++column) {
        int needed = (int)xxwidgets_tabular_column_width(widget, column) * character_width + 12;
        int current = (int)SendMessageW(handle, LVM_GETCOLUMNWIDTH, (WPARAM)column, 0);
        /* Preserve a user's wider column when replacing the rows. */
        if (needed > current && !SendMessageW(handle, LVM_SETCOLUMNWIDTH, (WPARAM)column, (LPARAM)needed)) return XXWIDGETS_PLATFORM_ERROR;
    }
    return XXWIDGETS_OK;
}

/* The control owns selection and scrolling, but no row strings. Updating
 * an unrelated cell must not scroll the selected item back into view. */
static xxwidgets_status win32_sync_virtual_table(xxwidgets_widget *widget, size_t count, size_t columns, uint64_t revision)
{
    HWND handle = (HWND)widget->native;
    xxwidgets_win32_widget *native = widget->platform;
    int delta = native->list_initialized && widget->table_dirty_count != 0;
    size_t first = delta ? widget->table_dirty_first : 0, end = count;
    if (count > INT_MAX) return XXWIDGETS_INVALID_ARGUMENT;
    if (delta && first < count && widget->table_dirty_count < count - first) end = first + widget->table_dirty_count;
    if (!native->list_initialized || count != native->list_count) {
        /* Rows that disappear cannot be redrawn by LVM_REDRAWITEMS. Clear
         * their old pixels and let Windows clamp an obsolete scroll origin. */
        DWORD flags = LVSICF_NOINVALIDATEALL | LVSICF_NOSCROLL;
        RECT row, vacant;
        int clear = 0;
        if (count < native->list_count) {
            int top = ListView_GetTopIndex(handle);
            if (!count || top < 0 || count <= (size_t)top) flags = 0;
            else if (count <= (size_t)top + (size_t)ListView_GetCountPerPage(handle)) {
                if (GetClientRect(handle, &vacant) && ListView_GetItemRect(handle, (int)count, &row, LVIR_BOUNDS)) {
                    vacant.top = row.top;
                    clear = 1;
                } else flags = 0;
            }
        }
        if (!ListView_SetItemCountEx(handle, (int)count, flags)) goto failed;
        if (clear) InvalidateRect(handle, &vacant, TRUE);
    }
    if (win32_widen_columns(widget, columns) != XXWIDGETS_OK) goto failed;
    if (first < end) {
        int top = ListView_GetTopIndex(handle), page = ListView_GetCountPerPage(handle);
        if (top >= 0 && page >= 0) {
            /* The page count excludes the partly visible last row. */
            size_t bottom = (size_t)top + (size_t)page + 1;
            if (first < (size_t)top) first = (size_t)top;
            if (end > bottom) end = bottom;
        }
        if (first < end && !ListView_RedrawItems(handle, (int)first, (int)(end - 1))) goto failed;
    }
    native->list_initialized = 1;
    native->list_count = count;
    native->scan_revision = revision;
    return XXWIDGETS_OK;
failed:
    native->list_initialized = 0; /* Force the rollback sync to restore the previous count. */
    return XXWIDGETS_PLATFORM_ERROR;
}

static xxwidgets_status win32_sync_scanresults(xxwidgets_widget *widget)
{
    HWND handle = (HWND)widget->native;
    xxwidgets_win32_widget *native = (xxwidgets_win32_widget *)widget->platform;
    size_t row, column, count = xxwidgets_tabular_rows(widget), columns = xxwidgets_tabular_column_count(widget);
    wchar_t **cells = NULL;
    LVITEMW item;
    uint64_t revision = xxwidgets_row_revision(widget);
    int rebuild = !native->list_initialized || native->scan_revision != revision;
    int redraw_disabled = 0;
    xxwidgets_status status = XXWIDGETS_OK;
    if (widget->table_virtual && (rebuild || native->list_count != count)) {
        status = win32_sync_virtual_table(widget, count, columns, revision);
        if (status != XXWIDGETS_OK) return status;
        rebuild = 0;
    }
    if (widget->kind == XXWIDGETS_MEMORY_MAP && (size_t)Header_GetItemCount((HWND)SendMessageW(handle, LVM_GETHEADER, 0, 0)) != columns) {
        while (SendMessageW(handle, LVM_DELETECOLUMN, 0, 0)) {
        }
        status = win32_scanresults_columns(widget);
        if (status != XXWIDGETS_OK) return status;
        rebuild = 1;
    }
    if (widget->kind == XXWIDGETS_HEXVIEW) {
        InvalidateRect(handle, NULL, FALSE);
        for (column = 0; column < 3; ++column) {
            wchar_t *title = NULL;
            LVCOLUMNW heading;
            status = win32_wide(xxwidgets_hexview_title(widget, column), &title);
            if (status != XXWIDGETS_OK) return status;
            memset(&heading, 0, sizeof(heading));
            heading.mask = LVCF_TEXT | LVCF_WIDTH;
            heading.pszText = title;
            heading.cx = (int)xxwidgets_hexview_column_width(widget, column) * win32_hex_cell_width(widget);
            SendMessageW(handle, LVM_SETCOLUMNW, (WPARAM)column, (LPARAM)&heading);
            free(title);
        }
        if (rebuild && native->list_initialized && native->list_count == count && !widget->hex_sync_full) {
            wchar_t *dirty_cells[9] = {0};
            size_t dirty_count = widget->hex_sync_dirty_count;
            if (dirty_count > 3) return XXWIDGETS_PLATFORM_ERROR;
            for (row = 0; row < dirty_count && status == XXWIDGETS_OK; ++row)
                for (column = 0; column < 3 && status == XXWIDGETS_OK; ++column)
                    status = win32_wide(xxwidgets_hexview_cell(widget, widget->hex_sync_dirty_rows[row], column), &dirty_cells[row * 3 + column]);
            if (status == XXWIDGETS_OK) {
                for (row = 0; row < dirty_count; ++row)
                    for (column = 0; column < 3; ++column) {
                        memset(&item, 0, sizeof(item));
                        item.mask = LVIF_TEXT;
                        item.iItem = (int)widget->hex_sync_dirty_rows[row];
                        item.iSubItem = (int)column;
                        item.pszText = dirty_cells[row * 3 + column];
                        if (!SendMessageW(handle, LVM_SETITEMW, 0, (LPARAM)&item)) status = XXWIDGETS_PLATFORM_ERROR;
                    }
            }
            for (row = 0; row < 9; ++row) free(dirty_cells[row]);
            if (status != XXWIDGETS_OK) {
                native->list_initialized = 0;
                return status;
            }
            native->scan_revision = revision;
            rebuild = 0;
        }
    }
    if (rebuild && count) {
        if (!columns || count > SIZE_MAX / (columns * sizeof(*cells))) return XXWIDGETS_INVALID_ARGUMENT;
        cells = (wchar_t **)calloc(count * columns, sizeof(*cells));
        if (!cells) return XXWIDGETS_OUT_OF_MEMORY;
        for (row = 0; row < count; ++row)
            for (column = 0; column < columns; ++column) {
                status = win32_wide(xxwidgets_tabular_cell(widget, row, column), &cells[row * columns + column]);
                if (status != XXWIDGETS_OK) goto finish;
            }
    }
    if (rebuild) {
        SendMessageW(handle, WM_SETREDRAW, FALSE, 0);
        redraw_disabled = 1;
        /* Force rollback to rebuild even if the OS rejects part of replacement. */
        native->list_initialized = 0;
        if (!SendMessageW(handle, LVM_DELETEALLITEMS, 0, 0)) {
            status = XXWIDGETS_PLATFORM_ERROR;
            goto finish;
        }
        for (row = 0; row < count; ++row) {
            memset(&item, 0, sizeof(item));
            item.mask = LVIF_TEXT;
            item.iItem = (int)row;
            item.pszText = cells[row * columns];
            if (SendMessageW(handle, LVM_INSERTITEMW, 0, (LPARAM)&item) == -1) {
                status = XXWIDGETS_PLATFORM_ERROR;
                goto finish;
            }
            for (column = 1; column < columns; ++column) {
                item.iSubItem = (int)column;
                item.pszText = cells[row * columns + column];
                if (!SendMessageW(handle, LVM_SETITEMW, 0, (LPARAM)&item)) {
                    status = XXWIDGETS_PLATFORM_ERROR;
                    goto finish;
                }
            }
        }
        if (xxwidgets_debugger_table_kind(widget)) {
            status = win32_widen_columns(widget, columns);
            if (status != XXWIDGETS_OK) goto finish;
        }
        native->list_count = count;
        native->scan_revision = revision;
        native->list_initialized = 1;
    }
    if (widget->kind == XXWIDGETS_MEMORY_MAP && widget->memory_map_compact) {
        RECT client;
        int width;
        if (!GetClientRect(handle, &client)) {
            status = XXWIDGETS_PLATFORM_ERROR;
            goto finish;
        }
        width = client.right - client.left;
        for (column = 0; column < 3; ++column) width -= (int)SendMessageW(handle, LVM_GETCOLUMNWIDTH, (WPARAM)column, 0);
        if (width < 48) width = 48;
        if (width != (int)SendMessageW(handle, LVM_GETCOLUMNWIDTH, 3, 0) && !SendMessageW(handle, LVM_SETCOLUMNWIDTH, 3, (LPARAM)width)) {
            status = XXWIDGETS_PLATFORM_ERROR;
            goto finish;
        }
    }
    {
        /* The selected model row, where the filters show it. */
        int shown = xxwidgets_table_filterable(widget) ? xxwidgets_tabular_row(widget, widget->value) : widget->value;
        int current = (int)SendMessageW(handle, LVM_GETNEXTITEM, (WPARAM)-1, LVNI_SELECTED);
        if (rebuild || current != shown) {
            memset(&item, 0, sizeof(item));
            item.stateMask = LVIS_SELECTED | LVIS_FOCUSED;
            if (!widget->table_virtual || current >= 0)
                SendMessageW(handle, LVM_SETITEMSTATE, widget->table_virtual ? (WPARAM)current : (WPARAM)-1, (LPARAM)&item);
            if (shown >= 0) {
                item.state = LVIS_SELECTED | LVIS_FOCUSED;
                SendMessageW(handle, LVM_SETITEMSTATE, (WPARAM)shown, (LPARAM)&item);
                SendMessageW(handle, LVM_ENSUREVISIBLE, (WPARAM)shown, FALSE);
            }
        }
    }
finish:
    if (redraw_disabled) {
        SendMessageW(handle, WM_SETREDRAW, TRUE, 0);
        InvalidateRect(handle, NULL, TRUE);
    }
    if (cells)
        for (row = 0; row < count * columns; ++row) free(cells[row]);
    free(cells);
    if (widget->kind == XXWIDGETS_HEXVIEW) win32_hexview_overview_sync(widget);
    return status;
}

/* A lazy tree source appended nodes [first, count) and rewrote node changed
 * since the content revision this control shows: patch the control instead
 * of rebuilding it. UNAVAILABLE when the change is not such a patch; on a
 * control failure the next sync rebuilds. Call with app->syncing raised. */
static xxwidgets_status win32_tree_apply_delta(xxwidgets_widget *widget)
{
    xxwidgets_win32_widget *native = (xxwidgets_win32_widget *)widget->platform;
    HWND handle = (HWND)widget->native;
    size_t count = xxwidgets_treeview_count(widget), first, changed_count, i, k, after_parent = SIZE_MAX;
    const size_t *changed;
    HTREEITEM *items, after = NULL;
    xxwidgets_status status = XXWIDGETS_OK;
    if (!native->tree_initialized || !xxwidgets_treeview_source_delta(widget, native->tree_content_revision, &first, &changed, &changed_count) ||
        first != native->tree_count || first > count)
        return XXWIDGETS_UNAVAILABLE;
    for (k = 0; k < changed_count; ++k)
        if (changed[k] >= first) return XXWIDGETS_UNAVAILABLE;
    if (count > SIZE_MAX / sizeof(*items)) return XXWIDGETS_OUT_OF_MEMORY;
    if (count > first) {
        items = (HTREEITEM *)realloc(native->tree_items, count * sizeof(*items));
        if (!items) return XXWIDGETS_OUT_OF_MEMORY;
        native->tree_items = items;
    }
    items = native->tree_items;
    if (count - first > 64) SendMessageW(handle, WM_SETREDRAW, FALSE, 0);
    for (k = 0; status == XXWIDGETS_OK && k < changed_count; ++k) {
        TVITEMW item;
        wchar_t *text;
        xxwidgets_tree_node node;
        /* New siblings of a replaced "more" item go after it (constant time;
         * TVI_LAST would walk every loaded sibling for each one). */
        xxwidgets_treeview_get_node(widget, changed[k], &node);
        after = items[changed[k]];
        after_parent = node.parent;
        status = win32_wide(xxwidgets_treeview_display_text(widget, changed[k]), &text);
        if (status == XXWIDGETS_OK) {
            memset(&item, 0, sizeof(item));
            item.mask = TVIF_TEXT | TVIF_CHILDREN | TVIF_STATE;
            item.hItem = items[changed[k]];
            item.pszText = text;
            item.cChildren = xxwidgets_treeview_has_children(widget, changed[k]) ? 1 : 0;
            /* A replaced "more" item notifies its first expansion again. */
            item.stateMask = TVIS_EXPANDEDONCE;
            item.state = 0;
            if (!SendMessageW(handle, TVM_SETITEMW, 0, (LPARAM)&item)) status = XXWIDGETS_PLATFORM_ERROR;
            free(text);
        }
    }
    for (i = first; status == XXWIDGETS_OK && i < count; ++i) {
        xxwidgets_tree_node node;
        TVINSERTSTRUCTW insertion;
        wchar_t *text;
        xxwidgets_treeview_get_node(widget, i, &node);
        status = win32_wide(xxwidgets_treeview_display_text(widget, i), &text);
        if (status != XXWIDGETS_OK) break;
        memset(&insertion, 0, sizeof(insertion));
        insertion.hParent = node.parent == SIZE_MAX ? TVI_ROOT : items[node.parent];
        insertion.hInsertAfter = after && node.parent == after_parent ? after : TVI_LAST;
        insertion.item.mask = TVIF_TEXT | TVIF_PARAM | TVIF_CHILDREN;
        insertion.item.pszText = text;
        insertion.item.lParam = (LPARAM)i;
        insertion.item.cChildren = xxwidgets_treeview_has_children(widget, i) ? 1 : 0;
        items[i] = (HTREEITEM)SendMessageW(handle, TVM_INSERTITEMW, 0, (LPARAM)&insertion);
        free(text);
        if (!items[i]) status = XXWIDGETS_PLATFORM_ERROR;
        after = items[i];
        after_parent = node.parent;
    }
    if (count - first > 64) {
        SendMessageW(handle, WM_SETREDRAW, TRUE, 0);
        InvalidateRect(handle, NULL, TRUE);
    }
    if (status != XXWIDGETS_OK) {
        native->tree_initialized = 0; /* Partly patched: the next sync rebuilds. */
        return status;
    }
    native->tree_count = count;
    native->tree_content_revision = widget->tree_content_revision;
    return XXWIDGETS_OK;
}

static xxwidgets_status win32_sync_tree(xxwidgets_widget *widget)
{
    xxwidgets_win32_widget *native = (xxwidgets_win32_widget *)widget->platform;
    HWND handle = (HWND)widget->native;
    size_t count = xxwidgets_treeview_count(widget), i;
    int rebuild = !native->tree_initialized || native->tree_content_revision != widget->tree_content_revision;
    int lazy = xxwidgets_treeview_has_source(widget);
    wchar_t **texts = NULL;
    HTREEITEM *items = NULL, *last = NULL;
    xxwidgets_status status = XXWIDGETS_OK;
    /* A lazy source's page is inserted into the control as it is. */
    if (rebuild && lazy && win32_tree_apply_delta(widget) == XXWIDGETS_OK) rebuild = 0;
    if (rebuild && count) {
        texts = (wchar_t **)calloc(count, sizeof(*texts));
        items = (HTREEITEM *)calloc(count, sizeof(*items));
        /* Last child inserted per parent (count: the roots). Inserting after
         * it is constant time; TVI_LAST walks the sibling list each time. */
        last = (HTREEITEM *)calloc(count + 1, sizeof(*last));
        if (!texts || !items || !last) {
            status = XXWIDGETS_OUT_OF_MEMORY;
            goto finish;
        }
        for (i = 0; i < count; ++i) {
            status = win32_wide(xxwidgets_treeview_display_text(widget, i), &texts[i]);
            if (status != XXWIDGETS_OK) goto finish;
        }
    }
    if (rebuild) {
        native->tree_initialized = 0;
        SendMessageW(handle, WM_SETREDRAW, FALSE, 0);
        SendMessageW(handle, TVM_DELETEITEM, 0, (LPARAM)TVI_ROOT);
        for (i = 0; i < count; ++i) {
            xxwidgets_tree_node node;
            TVINSERTSTRUCTW insertion;
            xxwidgets_treeview_get_node(widget, i, &node);
            memset(&insertion, 0, sizeof(insertion));
            size_t slot = node.parent == SIZE_MAX ? count : node.parent;
            insertion.hParent = node.parent == SIZE_MAX ? TVI_ROOT : items[node.parent];
            insertion.hInsertAfter = last[slot] ? last[slot] : TVI_LAST;
            insertion.item.mask = TVIF_TEXT | TVIF_PARAM;
            insertion.item.pszText = texts[i];
            insertion.item.lParam = (LPARAM)i;
            if (lazy) {
                /* Unloaded children still show an expander. */
                insertion.item.mask |= TVIF_CHILDREN;
                insertion.item.cChildren = xxwidgets_treeview_has_children(widget, i) ? 1 : 0;
            }
            items[i] = (HTREEITEM)SendMessageW(handle, TVM_INSERTITEMW, 0, (LPARAM)&insertion);
            if (!items[i]) {
                status = XXWIDGETS_PLATFORM_ERROR;
                break;
            }
            last[slot] = items[i];
        }
        SendMessageW(handle, WM_SETREDRAW, TRUE, 0);
        InvalidateRect(handle, NULL, TRUE);
        if (status != XXWIDGETS_OK) goto finish;
        free(native->tree_items);
        native->tree_items = items;
        items = NULL;
        native->tree_count = count;
        native->tree_content_revision = widget->tree_content_revision;
        native->tree_initialized = 1;
    }
    for (i = 0; i < count; ++i) {
        int expanded;
        /* The same as has_children without a lazy source. */
        if (!xxwidgets_treeview_children_loaded(widget, i)) continue;
        xxwidgets_treeview_get_expanded(widget, i, &expanded);
        SendMessageW(handle, TVM_EXPAND, expanded ? TVE_EXPAND : TVE_COLLAPSE, (LPARAM)native->tree_items[i]);
    }
    SendMessageW(handle, TVM_SELECTITEM, TVGN_CARET, widget->value < 0 ? 0 : (LPARAM)native->tree_items[widget->value]);
    if (widget->value >= 0) SendMessageW(handle, TVM_ENSUREVISIBLE, 0, (LPARAM)native->tree_items[widget->value]);
    if (!rebuild) InvalidateRect(handle, NULL, FALSE); /* Marks may have changed. */
finish:
    if (texts)
        for (i = 0; i < count; ++i) free(texts[i]);
    free(texts);
    free(items);
    free(last);
    return status;
}

static xxwidgets_status win32_sync(xxwidgets_widget *widget)
{
    HWND handle = (HWND)widget->native;
    xxwidgets_win32_widget *native = (xxwidgets_win32_widget *)widget->platform;
    xxwidgets_status status;
    wchar_t *text;
    wchar_t *current;
    if (!handle || !native) return XXWIDGETS_PLATFORM_ERROR;
    if (widget->kind == XXWIDGETS_WINDOW && widget->has_minimum) {
        /* Windows keeps the frame at least the minimum (WM_GETMINMAXINFO, held
         * to the work area), also for a smaller rect or a raised minimum; the
         * rect says so too. */
        int columns = widget->min_columns, rows = widget->min_rows;
        win32_work_area_cells(widget, handle, &columns, &rows);
        if (widget->rect.width < columns) widget->rect.width = columns;
        if (widget->rect.height < rows) widget->rect.height = rows;
    }
    /* A placed control keeps its frame (win32_place), whatever its rect says. */
    if (!(widget->has_frame && widget->kind != XXWIDGETS_WINDOW) && !win32_same_rect(native->applied_rect, widget->rect)) {
        int x, y, width, height;
        status = win32_geometry(widget, (DWORD)GetWindowLongPtrW(handle, GWL_STYLE), (DWORD)GetWindowLongPtrW(handle, GWL_EXSTYLE), &x, &y, &width, &height);
        if (status != XXWIDGETS_OK) return status;
        if (widget->kind == XXWIDGETS_COMBOBOX) height += 10 * win32_widget_scale(widget)->cell_height;
        if (widget->kind == XXWIDGETS_WINDOW && IsIconic(handle)) {
            /* A minimized window stays in the taskbar: the rect is where it
             * is restored to (moving it would show its caption on screen). */
            WINDOWPLACEMENT placement;
            int dx, dy;
            placement.length = sizeof(placement);
            if (!GetWindowPlacement(handle, &placement)) return XXWIDGETS_PLATFORM_ERROR;
            SetRect(&placement.rcNormalPosition, x, y, x + width, y + height);
            win32_workspace_offset(handle, &dx, &dy);
            OffsetRect(&placement.rcNormalPosition, -dx, -dy);
            /* Not shown if hidden (with its minimized owner, or by the program). */
            placement.showCmd = (GetWindowLongPtrW(handle, GWL_STYLE) & WS_VISIBLE) ? SW_SHOWMINNOACTIVE : SW_HIDE;
            if (!SetWindowPlacement(handle, &placement)) return XXWIDGETS_PLATFORM_ERROR;
        } else if (!SetWindowPos(native->hex_container ? native->hex_container : handle, NULL, x, y, width, height, SWP_NOACTIVATE | SWP_NOZORDER))
            return XXWIDGETS_PLATFORM_ERROR;
        native->applied_rect = widget->rect;
    }
    if (xxwidgets_codeview_kind(widget)) {
        win32_die_sync(widget);
    } else if (xxwidgets_combo_kind(widget)) {
        status = win32_sync_combo(widget);
        if (status != XXWIDGETS_OK) return status;
    } else if (widget->kind == XXWIDGETS_ARCHIVEBROWSER) {
        status = win32_sync_browser(widget);
        if (status != XXWIDGETS_OK) return status;
    } else if (xxwidgets_tabular_kind(widget)) {
        status = win32_sync_scanresults(widget);
        if (status != XXWIDGETS_OK) return status;
    } else if (widget->kind == XXWIDGETS_TREEVIEW) {
        status = win32_sync_tree(widget);
        if (status != XXWIDGETS_OK) return status;
    } else if (xxwidgets_list_kind(widget)) {
        status = win32_sync_list(widget);
        if (status != XXWIDGETS_OK) return status;
    } else {
        status = win32_wide(widget->text, &text);
        if (status != XXWIDGETS_OK) return status;
        status = win32_window_text(handle, &current);
        if (status == XXWIDGETS_OK) {
            if (wcscmp(current, text) != 0 && !SetWindowTextW(handle, text)) status = XXWIDGETS_PLATFORM_ERROR;
            free(current);
        }
        free(text);
        if (status != XXWIDGETS_OK) return status;
    }
    if (widget->kind == XXWIDGETS_CHECKBOX) {
        LONG_PTR style = GetWindowLongPtrW(handle, GWL_STYLE);
        LONG_PTR wanted = widget->checkbox_radio ? BS_RADIOBUTTON : BS_AUTOCHECKBOX;
        if ((style & BS_TYPEMASK) != wanted) SendMessageW(handle, BM_SETSTYLE, (WPARAM)wanted, TRUE);
        SendMessageW(handle, BM_SETCHECK, widget->value ? BST_CHECKED : BST_UNCHECKED, 0);
    }
    if (widget->kind == XXWIDGETS_CANVAS || widget->kind == XXWIDGETS_SPLITTER || widget->kind == XXWIDGETS_ENTROPY_PLOT) InvalidateRect(handle, NULL, FALSE);
    if (widget->kind == XXWIDGETS_PROGRESS) SendMessageW(handle, PBM_SETPOS, (WPARAM)widget->value, 0);
    if (native->die_dragging && (!widget->enabled || !widget->visible)) {
        native->die_dragging = 0;
        if (GetCapture() == handle) ReleaseCapture();
    }
    if (native->hex_overview_dragging && (!widget->enabled || !widget->visible)) {
        native->hex_overview_dragging = 0;
        if (GetCapture() == native->hex_overview) ReleaseCapture();
    }
    if (!(GetWindowLongPtrW(handle, GWL_STYLE) & WS_DISABLED) != !!widget->enabled) EnableWindow(handle, widget->enabled);
    if (native->hex_container && !(GetWindowLongPtrW(native->hex_container, GWL_STYLE) & WS_DISABLED) != !!widget->enabled)
        EnableWindow(native->hex_container, widget->enabled);
    if (widget->kind == XXWIDGETS_WINDOW && (!widget->enabled || !widget->visible)) {
        xxwidgets_widget *child;
        for (child = widget->app->widgets; child; child = child->next)
            if (child->parent == widget && child->kind == XXWIDGETS_CHECKCOMBOBOX) {
                xxwidgets_win32_widget *combo = child->platform;
                if (combo && combo->combo_popup) ShowWindow(combo->combo_popup, SW_HIDE);
            }
    }
    if (widget->kind == XXWIDGETS_LABEL) {
        /* A path too long for its label (keep_end) loses its middle, on one
         * line, rather than its end on a second, clipped one. Label text is
         * data (a file name, a message), as in GTK and Cocoa: an '&' is
         * shown, never taken as a mnemonic. */
        LONG_PTR style = GetWindowLongPtrW(handle, GWL_STYLE);
        LONG_PTR wanted = (style & ~(LONG_PTR)SS_ELLIPSISMASK) | SS_NOPREFIX | (widget->keep_end ? SS_PATHELLIPSIS : 0);
        /* The alignment only once a program set one: a host that styled the
         * label itself keeps its style. */
        if (widget->alignment != XXWIDGETS_ALIGN_LEFT || native->label_aligned) {
            wanted = (wanted & ~(LONG_PTR)SS_TYPEMASK) | win32_static_alignment(widget->alignment);
            native->label_aligned = 1;
        }
        if (wanted != style) {
            SetWindowLongPtrW(handle, GWL_STYLE, wanted);
            InvalidateRect(handle, NULL, TRUE);
        }
    }
    if (widget->kind == XXWIDGETS_VALUE) {
        LONG_PTR style = GetWindowLongPtrW(handle, GWL_STYLE);
        LONG_PTR wanted = (style & ~(LONG_PTR)(ES_LEFT | ES_CENTER | ES_RIGHT)) | win32_edit_alignment(widget->alignment);
        if (wanted != style) {
            SetWindowLongPtrW(handle, GWL_STYLE, wanted);
            InvalidateRect(handle, NULL, TRUE);
        }
    }
    /* Bold, or no longer bold: a host's own font on a plain label stays. */
    if ((widget->kind == XXWIDGETS_LABEL || widget->kind == XXWIDGETS_VALUE) && !native->preview_font && (widget->bold || native->text_bold_font)) {
        HFONT font = win32_text_font(widget, win32_widget_scale(widget)->role_fonts[xxwidgets_widget_font_role(widget)]);
        if ((HFONT)SendMessageW(handle, WM_GETFONT, 0, 0) != font) SendMessageW(handle, WM_SETFONT, (WPARAM)font, TRUE);
    }
    if (widget->kind == XXWIDGETS_TREEVIEW && native->tree_style_applied != widget->tree_style + 1) win32_tree_style(widget);
    /* IsWindowVisible also examines ancestors, so use this control's own bit.
     * A window Windows hid with its minimized owner stays hidden until the
     * owner is restored, when Windows shows it again. */
    HWND root = native->hex_container ? native->hex_container : handle;
    /* WM_SETREDRAW FALSE clears a window's WS_VISIBLE: its visibility is
     * applied when the batch ends (win32_end_update). */
    if (native->redraw_frozen) return XXWIDGETS_OK;
    if (!!(GetWindowLongPtrW(root, GWL_STYLE) & WS_VISIBLE) != !!widget->visible && !(widget->visible && native->owner_hidden)) {
        HWND owner = widget->kind == XXWIDGETS_WINDOW && !widget->visible && GetActiveWindow() == handle ? GetWindow(handle, GW_OWNER) : NULL;
        if (owner && !IsWindowEnabled(owner) && IsWindowVisible(owner)) {
            /* An active modal dialog hidden before its modality ends (About,
             * the text dialogs, Options, Extractor): Windows activates no
             * disabled window, and the next window it finds may be another
             * program's, which then takes the foreground. As EndDialog enables
             * the owner first, the owner is enabled and activated while the
             * dialog hides; it stays disabled until the modality ends. */
            EnableWindow(owner, TRUE);
            SetActiveWindow(owner);
            ShowWindow(root, SW_HIDE);
            EnableWindow(owner, FALSE);
        } else ShowWindow(root, widget->visible ? (widget->kind == XXWIDGETS_WINDOW ? SW_SHOWNORMAL : SW_SHOW) : SW_HIDE);
    }
    return XXWIDGETS_OK;
}

static xxwidgets_status win32_read_text(xxwidgets_widget *widget)
{
    wchar_t *wide;
    char *text;
    int length;
    xxwidgets_status status;
    /* List items and progress captions are maintained by the portable model. */
    if (xxwidgets_codeview_kind(widget) || xxwidgets_list_kind(widget) || xxwidgets_combo_kind(widget) || widget->kind == XXWIDGETS_ARCHIVEBROWSER ||
        widget->kind == XXWIDGETS_PROGRESS)
        return XXWIDGETS_OK;
    if (!widget->native) return XXWIDGETS_PLATFORM_ERROR;
    status = win32_window_text((HWND)widget->native, &wide);
    if (status != XXWIDGETS_OK) return status;
    length = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, wide, -1, NULL, 0, NULL, NULL);
    if (!length) {
        free(wide);
        return XXWIDGETS_PLATFORM_ERROR;
    }
    text = (char *)malloc((size_t)length);
    if (!text) {
        free(wide);
        return XXWIDGETS_OUT_OF_MEMORY;
    }
    if (!WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, wide, -1, text, length, NULL, NULL)) {
        free(wide);
        free(text);
        return XXWIDGETS_PLATFORM_ERROR;
    }
    free(wide);
    status = xxwidgets_store_text(widget, text);
    free(text);
    return status;
}

static xxwidgets_status win32_read_value(xxwidgets_widget *widget)
{
    HWND handle = (HWND)widget->native;
    if (!handle) return XXWIDGETS_PLATFORM_ERROR;
    switch (widget->kind) {
        case XXWIDGETS_COMBOBOX: widget->value = (int)SendMessageW(handle, CB_GETCURSEL, 0, 0); break;
        case XXWIDGETS_CHECKBOX: widget->value = SendMessageW(handle, BM_GETCHECK, 0, 0) == BST_CHECKED; break;
        case XXWIDGETS_LISTBOX:
        case XXWIDGETS_ARCHIVEVIEW: widget->value = (int)SendMessageW(handle, LB_GETCURSEL, 0, 0); break;
        case XXWIDGETS_PROGRESS: widget->value = (int)SendMessageW(handle, PBM_GETPOS, 0, 0); break;
        case XXWIDGETS_SCANRESULTS:
        case XXWIDGET_RESOURCESVIEWER:
        case XXWIDGET_IMPORTSVIEWER:
        case XXWIDGET_EXPORTSVIEWER:
        case XXWIDGET_SYMBOLSVIEWER:
        case XXWIDGETS_DEBUGGER_DISASM:
        case XXWIDGETS_DEBUGGER_REGISTERS:
        case XXWIDGETS_MEMORY_MAP:
        case XXWIDGETS_TABLE:
        case XXWIDGETS_DEBUGGER_STACK:
        case XXWIDGET_SYSTEMPROCESSESVIEWER:
        case XXWIDGETS_ENTROPY_REGIONS:
        case XXWIDGETS_ENTROPY_BYTES:
        case XXWIDGETS_HEXVIEW:
        case XXWIDGETS_DATA_STRUCT_TABLE: {
            int row = (int)SendMessageW(handle, LVM_GETNEXTITEM, (WPARAM)-1, LVNI_SELECTED);
            widget->value = xxwidgets_table_filterable(widget) ? xxwidgets_tabular_value(widget, row) : row;
        } break;
        case XXWIDGETS_TREEVIEW: {
            xxwidgets_win32_widget *native = (xxwidgets_win32_widget *)widget->platform;
            TVITEMW item;
            if (!native || !native->tree_initialized || native->tree_content_revision != widget->tree_content_revision ||
                native->tree_count != xxwidgets_treeview_count(widget))
                return XXWIDGETS_PLATFORM_ERROR;
            memset(&item, 0, sizeof(item));
            item.mask = TVIF_PARAM;
            item.hItem = (HTREEITEM)SendMessageW(handle, TVM_GETNEXTITEM, TVGN_CARET, 0);
            if (!item.hItem) widget->value = -1;
            else if (!SendMessageW(handle, TVM_GETITEMW, 0, (LPARAM)&item) || (size_t)item.lParam >= xxwidgets_treeview_count(widget)) return XXWIDGETS_PLATFORM_ERROR;
            else widget->value = (int)item.lParam;
        } break;
        case XXWIDGETS_ARCHIVEBROWSER: {
            xxwidgets_win32_widget *native = (xxwidgets_win32_widget *)widget->platform;
            widget->value = (int)SendMessageW(native->browser_list, LVM_GETNEXTITEM, (WPARAM)-1, LVNI_FOCUSED);
            if (widget->value < 0 || !xxwidgets_archivebrowser_row_selected(widget, (size_t)widget->value))
                widget->value = (int)SendMessageW(native->browser_list, LVM_GETNEXTITEM, (WPARAM)-1, LVNI_SELECTED);
        } break;
        default: break;
    }
    return XXWIDGETS_OK;
}

static xxwidgets_status win32_focus(xxwidgets_widget *widget)
{
    HWND handle = (HWND)widget->native;
    if (widget->kind == XXWIDGETS_ARCHIVEBROWSER && widget->platform) handle = ((xxwidgets_win32_widget *)widget->platform)->browser_list;
    if (!handle) return XXWIDGETS_PLATFORM_ERROR;
    SetFocus(handle);
    return GetFocus() == handle ? XXWIDGETS_OK : XXWIDGETS_PLATFORM_ERROR;
}

static int win32_shortcut(xxwidgets_widget *window, const MSG *message)
{
    unsigned int key = (unsigned int)message->wParam, modifiers = 0;
    if (!window || (message->message != WM_KEYDOWN && message->message != WM_SYSKEYDOWN)) return 0;
    if (key >= VK_F1 && key <= VK_F24) key = XXWIDGETS_KEY_F1 + key - VK_F1;
    else if (!(key >= 'A' && key <= 'Z') && !(key >= '0' && key <= '9')) {
        switch (key) {
            case VK_ESCAPE: key = XXWIDGETS_KEY_ESCAPE; break;
            case VK_RETURN: key = XXWIDGETS_KEY_ENTER; break;
            case VK_TAB: key = XXWIDGETS_KEY_TAB; break;
            case VK_BACK: key = XXWIDGETS_KEY_BACKSPACE; break;
            case VK_DELETE: key = XXWIDGETS_KEY_DELETE; break;
            case VK_INSERT: key = XXWIDGETS_KEY_INSERT; break;
            case VK_HOME: key = XXWIDGETS_KEY_HOME; break;
            case VK_END: key = XXWIDGETS_KEY_END; break;
            case VK_PRIOR: key = XXWIDGETS_KEY_PAGEUP; break;
            case VK_NEXT: key = XXWIDGETS_KEY_PAGEDOWN; break;
            case VK_UP: key = XXWIDGETS_KEY_UP; break;
            case VK_DOWN: key = XXWIDGETS_KEY_DOWN; break;
            case VK_LEFT: key = XXWIDGETS_KEY_LEFT; break;
            case VK_RIGHT: key = XXWIDGETS_KEY_RIGHT; break;
            case VK_SPACE: key = ' '; break;
            case VK_ADD: key = '+'; break;
            case VK_SUBTRACT:
            case VK_OEM_MINUS: key = '-'; break;
            case VK_OEM_PLUS: key = '='; break;
            case VK_OEM_COMMA: key = ','; break;
            case VK_OEM_PERIOD: key = '.'; break;
            case VK_OEM_1: key = ';'; break;
            case VK_OEM_2: key = '/'; break;
            case VK_OEM_3: key = '`'; break;
            case VK_OEM_4: key = '['; break;
            case VK_OEM_5: key = '\\'; break;
            case VK_OEM_6: key = ']'; break;
            case VK_OEM_7: key = '\''; break;
            default: return 0;
        }
    }
    if (GetKeyState(VK_CONTROL) < 0) modifiers |= XXWIDGETS_MOD_CTRL;
    if (GetKeyState(VK_MENU) < 0) modifiers |= XXWIDGETS_MOD_ALT;
    if (GetKeyState(VK_SHIFT) < 0) modifiers |= XXWIDGETS_MOD_SHIFT;
    if (GetKeyState(VK_LWIN) < 0 || GetKeyState(VK_RWIN) < 0) modifiers |= XXWIDGETS_MOD_META;
    return xxwidgets_shortcut_dispatch(window, key, modifiers);
}

static xxwidgets_status win32_poll(xxwidgets_app *app, int timeout_ms)
{
    DWORD started = GetTickCount();
    unsigned int processed = 0;
    int waited = 0;
    MSG message;
    for (;;) {
        if (PeekMessageW(&message, NULL, 0, 0, PM_REMOVE)) {
            HWND root;
            xxwidgets_widget *window;
            if (message.message == WM_QUIT) {
                /* A caller may own a separate WinAPI loop on this UI thread. */
                PostQuitMessage((int)message.wParam);
                return XXWIDGETS_OK;
            }
            root = message.hwnd ? GetAncestor(message.hwnd, GA_ROOT) : NULL;
            if (message.hwnd && message.hwnd == GetFocus()) {
                xxwidgets_widget *focused = win32_find_widget(app, message.hwnd);
                int handled = 0;
                switch (message.message) {
                    case WM_KEYDOWN: case WM_SYSKEYDOWN: case WM_KEYUP: case WM_SYSKEYUP:
                        handled = win32_display_key(focused, message.message, message.wParam, message.lParam);
                        if (handled == 1) TranslateMessage(&message);
                        break;
                    case WM_CHAR: case WM_SYSCHAR: case WM_UNICHAR:
                    case WM_INPUT:
                        /* The focused display handles translated text and raw
                         * input before the window's dialog navigation. */
                        if (xxwidgets_display_keyboard_ready(focused)) {
                            DispatchMessageW(&message);
                            handled = 1;
                        }
                        break;
                    default:
                        break;
                }
                if (handled) {
                    ++processed;
                    if (app->quit || processed >= 256 || (timeout_ms > 0 && GetTickCount() - started >= (DWORD)timeout_ms)) return XXWIDGETS_OK;
                    continue;
                }
            }
            /* The editor consumes text-editing keys before modal Enter and
             * application accelerators. Unhandled keys remain application keys. */
            if ((message.message == WM_KEYDOWN || message.message == WM_SYSKEYDOWN) && message.hwnd == GetFocus()) {
                xxwidgets_widget *focused = win32_find_widget(app, message.hwnd);
                if (focused && xxwidgets_codeview_kind(focused) && win32_die_key(focused, message.wParam)) {
                    ++processed;
                    if (app->quit || processed >= 256 || (timeout_ms > 0 && GetTickCount() - started >= (DWORD)timeout_ms)) return XXWIDGETS_OK;
                    continue;
                }
                /* Escape and Enter close a dropped combo list (Enter keeping
                 * the highlighted item): they neither close the dialog, click
                 * its default button nor run a shortcut. */
                if (focused && message.message == WM_KEYDOWN && (message.wParam == VK_ESCAPE || message.wParam == VK_RETURN) && xxwidgets_combo_kind(focused) &&
                    SendMessageW(message.hwnd, CB_GETDROPPEDSTATE, 0, 0)) {
                    if (focused->kind == XXWIDGETS_CHECKCOMBOBOX) SendMessageW(message.hwnd, CB_SHOWDROPDOWN, FALSE, 0);
                    else {
                        TranslateMessage(&message);
                        DispatchMessageW(&message);
                    }
                    ++processed;
                    if (app->quit || processed >= 256 || (timeout_ms > 0 && GetTickCount() - started >= (DWORD)timeout_ms)) return XXWIDGETS_OK;
                    continue;
                }
            }
            /* The Shortcuts Editor's field sees a combination before the
             * dialog's own Enter and Escape, and before the edit control. */
            if (app->shortcut_capture && app->modal_window && root == (HWND)app->modal_window->native && app->shortcut_capture_widget &&
                message.hwnd == (HWND)app->shortcut_capture_widget->native && win32_shortcut(app->modal_window, &message)) {
                ++processed;
                if (app->quit || processed >= 256 || (timeout_ms > 0 && GetTickCount() - started >= (DWORD)timeout_ms)) return XXWIDGETS_OK;
                continue;
            }
            if (app->modal_window && root == (HWND)app->modal_window->native && message.message == WM_KEYDOWN) {
                if (message.wParam == VK_ESCAPE) {
                    xxwidgets_emit(app->modal_window, XXWIDGETS_EVENT_CLOSE, 0);
                    continue;
                }
                if (message.wParam == VK_RETURN) {
                    /* Enter clicks the focused button, else the dialog's default
                     * one, else the first one captioned "OK" (also translated, as
                     * on GTK and Cocoa). With none of them it is the focused
                     * control's: a table row or an edit's ACTIVATE. */
                    xxwidgets_widget *button = NULL, *ok = NULL, *candidate;
                    HWND focus = GetFocus();
                    for (candidate = app->widgets; candidate; candidate = candidate->next)
                        if (candidate->parent == app->modal_window && candidate->kind == XXWIDGETS_BUTTON) {
                            if ((HWND)candidate->native == focus) {
                                button = candidate;
                                break;
                            }
                            if (!ok && (!strcmp(candidate->text, "OK") || !strcmp(candidate->text, XXW_TR(app, "OK")))) ok = candidate;
                        }
                    if (!button) button = app->modal_default ? app->modal_default : ok;
                    if (button && button->native) {
                        SendMessageW((HWND)button->native, BM_CLICK, 0, 0);
                        continue;
                    }
                }
            }
            window = root ? win32_find_widget(app, root) : NULL;
            /* Only interpret dialog navigation for windows belonging to this app. */
            if (!win32_shortcut(window, &message) && (!window || !IsDialogMessageW(root, &message))) {
                TranslateMessage(&message);
                DispatchMessageW(&message);
            }
            ++processed;
            if (app->quit || processed >= 256 || (timeout_ms > 0 && GetTickCount() - started >= (DWORD)timeout_ms)) return XXWIDGETS_OK;
            continue;
        }
        if (processed || waited || timeout_ms == 0 || app->quit) return XXWIDGETS_OK;
        {
            DWORD elapsed = GetTickCount() - started;
            DWORD result;
            if (elapsed >= (DWORD)timeout_ms) return XXWIDGETS_OK;
            result = MsgWaitForMultipleObjectsEx(0, NULL, (DWORD)timeout_ms - elapsed, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
            if (result == WAIT_FAILED) return XXWIDGETS_PLATFORM_ERROR;
            if (result == WAIT_TIMEOUT) return XXWIDGETS_OK;
            waited = 1;
        }
    }
}

static xxwidgets_status win32_modal_owner(xxwidgets_widget *dialog, xxwidgets_widget *owner, int active)
{
    HWND window = (HWND)dialog->native, parent = (HWND)owner->native;
    RECT bounds, area;
    SetLastError(0);
    if (!SetWindowLongPtrW(window, GWLP_HWNDPARENT, active ? (LONG_PTR)parent : 0) && GetLastError()) return XXWIDGETS_PLATFORM_ERROR;
    /* Centred on where the owner is, or is restored to when minimized. */
    if (active && GetWindowRect(window, &bounds) && win32_frame_rect(parent, &area)) {
        MONITORINFO monitor = {sizeof(monitor), {0, 0, 0, 0}, {0, 0, 0, 0}, 0};
        int width = bounds.right - bounds.left, height = bounds.bottom - bounds.top, x, y, resized = 0;
        int on_monitor = GetMonitorInfoW(MonitorFromWindow(parent, MONITOR_DEFAULTTONEAREST), &monitor);
        /* A resizable dialog larger than the work area (a large font or
         * scaling) is shrunk to it, though not below its layout minimum (which
         * is itself held to the work area): its RESIZE relayout then keeps the
         * bottom buttons on the screen. */
        if (on_monitor && (GetWindowLongPtrW(window, GWL_STYLE) & WS_THICKFRAME) && !IsIconic(window)) {
            int least_width, least_height;
            if (win32_minimum_frame(dialog, window, &least_width, &least_height)) {
                int most_width = monitor.rcWork.right - monitor.rcWork.left, most_height = monitor.rcWork.bottom - monitor.rcWork.top;
                if (most_width < least_width) most_width = least_width;
                if (most_height < least_height) most_height = least_height;
                if (width > most_width) {
                    width = most_width;
                    resized = 1;
                }
                if (height > most_height) {
                    height = most_height;
                    resized = 1;
                }
            }
        }
        x = area.left + ((area.right - area.left) - width) / 2;
        y = area.top + ((area.bottom - area.top) - height) / 2;
        /* A dialog wider than its owner must still open inside the work area. */
        if (on_monitor) {
            if (x + width > monitor.rcWork.right) x = monitor.rcWork.right - width;
            if (x < monitor.rcWork.left) x = monitor.rcWork.left;
            if (y + height > monitor.rcWork.bottom) y = monitor.rcWork.bottom - height;
            if (y < monitor.rcWork.top) y = monitor.rcWork.top;
        }
        SetWindowPos(window, NULL, x, y, width, height, (resized ? 0 : SWP_NOSIZE) | SWP_NOZORDER);
        if (resized) {
            /* Events are held back here: the rect follows now, RESIZE once they run. */
            win32_window_resized(dialog, window, 0);
            PostMessageW(window, XXWIDGETS_WIN32_RESIZED, 0, 0);
        }
    }
    if (active) {
        SendMessageW(window, WM_SETICON, ICON_BIG, SendMessageW(parent, WM_GETICON, ICON_BIG, 0));
        SendMessageW(window, WM_SETICON, ICON_SMALL, SendMessageW(parent, WM_GETICON, ICON_SMALL, 0));
    }
    if (!active) {
        /* No owner any more: Windows will not show it again for one. */
        xxwidgets_win32_widget *native = (xxwidgets_win32_widget *)dialog->platform;
        if (native) native->owner_hidden = 0;
        SetActiveWindow(parent);
        /* Already active (it took the activation while the dialog hid, see
         * win32_sync), it lost the focus when it was disabled again. */
        if (GetActiveWindow() == parent && !GetFocus()) SetFocus(parent);
    }
    return XXWIDGETS_OK;
}

static xxwidgets_status win32_about_content(xxwidgets_widget *window, const xxwidgets_about_dialog *about, const char *body)
{
    const win32_scale *scale = win32_widget_scale(window);
    xxwidgets_win32_app *app = (xxwidgets_win32_app *)window->app->platform;
    xxwidgets_win32_widget *native = (xxwidgets_win32_widget *)window->platform;
    HWND handle = (HWND)window->native, edit;
    RECT client;
    wchar_t *wide;
    char *lines;
    size_t i, length = strlen(body), used = 0;
    int padding = 2 * scale->cell_width, image_box = 12 * scale->cell_width;
    int text_x = about->image ? image_box + 2 * padding : padding;
    xxwidgets_status status;
    LONG_PTR style = GetWindowLongPtrW(handle, GWL_STYLE);
    /* A text dialog (xxwidgets_text_dialog: no program name, picture or
     * items) shows a log or an error of any length: it can be resized, down
     * to a minimum. About keeps its fixed frame. */
    int resizable = !about->image && !about->item_count && !*about->texts[XXWIDGETS_ABOUT_PROGRAM_NAME];
    if (!resizable) SetWindowLongPtrW(handle, GWL_STYLE, style & ~(WS_THICKFRAME | WS_MAXIMIZEBOX));
    if (!SetWindowPos(handle, NULL, 0, 0, 0, 0, SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER) || !GetClientRect(handle, &client))
        return XXWIDGETS_PLATFORM_ERROR;
    if (length > (SIZE_MAX - 1) / 2) return XXWIDGETS_OUT_OF_MEMORY;
    lines = (char *)malloc(length * 2 + 1);
    if (!lines) return XXWIDGETS_OUT_OF_MEMORY;
    for (i = 0; i < length; ++i) {
        if (body[i] == '\n' && (!i || body[i - 1] != '\r')) lines[used++] = '\r';
        lines[used++] = body[i];
    }
    lines[used] = 0;
    status = win32_wide(lines, &wide);
    free(lines);
    if (status != XXWIDGETS_OK) return status;
    edit = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_VSCROLL | ES_MULTILINE | ES_READONLY | ES_AUTOVSCROLL, text_x,
                           scale->cell_height, client.right - text_x - padding, 17 * scale->cell_height, handle, (HMENU)(INT_PTR)101, app->instance, NULL);
    if (!edit) {
        free(wide);
        return XXWIDGETS_PLATFORM_ERROR;
    }
    native->about_edit = edit;
    if (win32_dark(window)) win32_set_theme(edit, L"DarkMode_CFD");
    if (resizable) {
        /* The buttons, created next, are placed for this grid. */
        native->about_columns = client.right / scale->cell_width;
        native->about_rows = client.bottom / scale->cell_height;
        native->about_resizable = 1;
        win32_about_layout(window, handle);
    }
    SendMessageW(edit, WM_SETFONT, (WPARAM)scale->role_fonts[XXWIDGETS_FONT_TEXT_EDITS], FALSE);
    SendMessageW(edit, EM_SETLIMITTEXT, (WPARAM)INT_MAX - 1, 0);
    if (!SetWindowTextW(edit, wide)) {
        free(wide);
        return XXWIDGETS_PLATFORM_ERROR;
    }
    free(wide);
    if (about->image) {
        BITMAPINFO info;
        unsigned char *pixels;
        HWND picture;
        COLORREF background = win32_dark(window) ? WIN32_DARK_FACE : GetSysColor(COLOR_BTNFACE);
        unsigned int w = (unsigned int)image_box, h = (unsigned int)image_box, x, y;
        if (about->image_width >= about->image_height) h = (unsigned int)((uint64_t)w * about->image_height / about->image_width);
        else w = (unsigned int)((uint64_t)h * about->image_width / about->image_height);
        if (!w) w = 1;
        if (!h) h = 1;
        memset(&info, 0, sizeof(info));
        info.bmiHeader.biSize = sizeof(info.bmiHeader);
        info.bmiHeader.biWidth = (LONG)w;
        info.bmiHeader.biHeight = -(LONG)h;
        info.bmiHeader.biPlanes = 1;
        info.bmiHeader.biBitCount = 32;
        info.bmiHeader.biCompression = BI_RGB;
        native->about_bitmap = CreateDIBSection(NULL, &info, DIB_RGB_COLORS, (void **)&pixels, NULL, 0);
        if (!native->about_bitmap) return XXWIDGETS_PLATFORM_ERROR;
        for (y = 0; y < h; ++y)
            for (x = 0; x < w; ++x) {
                const unsigned char *src =
                    about->image + ((size_t)((uint64_t)y * about->image_height / h) * about->image_width + (size_t)((uint64_t)x * about->image_width / w)) * 4;
                unsigned char *dst = pixels + ((size_t)y * w + x) * 4;
                unsigned int alpha = src[3];
                dst[0] = (unsigned char)((src[2] * alpha + GetBValue(background) * (255 - alpha) + 127) / 255);
                dst[1] = (unsigned char)((src[1] * alpha + GetGValue(background) * (255 - alpha) + 127) / 255);
                dst[2] = (unsigned char)((src[0] * alpha + GetRValue(background) * (255 - alpha) + 127) / 255);
                /* Already composited; a zero reserved byte avoids SS_BITMAP making an alpha copy. */
                dst[3] = 0;
            }
        picture = CreateWindowExW(0, L"STATIC", L"About image", WS_CHILD | WS_VISIBLE | SS_BITMAP | SS_CENTERIMAGE, padding, scale->cell_height, image_box, image_box,
                                  handle, (HMENU)(INT_PTR)102, app->instance, NULL);
        if (!picture) return XXWIDGETS_PLATFORM_ERROR;
        SendMessageW(picture, STM_SETIMAGE, IMAGE_BITMAP, (LPARAM)native->about_bitmap);
    }
    return XXWIDGETS_OK;
}

static xxwidgets_status win32_paste_text(xxwidgets_widget *owner, char *text, size_t capacity, size_t *required)
{
    if (!OpenClipboard((HWND)owner->native)) return XXWIDGETS_PLATFORM_ERROR;
    HANDLE handle = GetClipboardData(CF_UNICODETEXT);
    const wchar_t *wide = handle ? GlobalLock(handle) : NULL;
    xxwidgets_status status = XXWIDGETS_OK;
    int size = wide ? WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, wide, -1, NULL, 0, NULL, NULL) : 1;
    if (size <= 0) status = XXWIDGETS_PLATFORM_ERROR;
    else {
        *required = (size_t)size;
        if (text || capacity) {
            if (capacity < (size_t)size) status = XXWIDGETS_BUFFER_TOO_SMALL;
            else if (wide) {
                if (!WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, wide, -1, text, size, NULL, NULL)) status = XXWIDGETS_PLATFORM_ERROR;
            } else text[0] = 0;
        }
    }
    if (wide) GlobalUnlock(handle);
    CloseClipboard();
    return status;
}

static xxwidgets_status win32_copy_text(xxwidgets_widget *window, const char *text)
{
    wchar_t *wide = NULL;
    HGLOBAL memory;
    wchar_t *target;
    size_t length, i, used = 0;
    xxwidgets_status status = win32_wide(text, &wide);
    if (status != XXWIDGETS_OK) return status;
    length = wcslen(wide);
    if (length > (SIZE_MAX / sizeof(*wide) - 1) / 2) {
        free(wide);
        return XXWIDGETS_OUT_OF_MEMORY;
    }
    length = (length * 2 + 1) * sizeof(*wide);
    memory = GlobalAlloc(GMEM_MOVEABLE, length);
    target = memory ? GlobalLock(memory) : NULL;
    if (!target) {
        if (memory) GlobalFree(memory);
        free(wide);
        return XXWIDGETS_OUT_OF_MEMORY;
    }
    for (i = 0; wide[i]; ++i) {
        if (wide[i] == L'\n' && (!i || wide[i - 1] != L'\r')) target[used++] = L'\r';
        target[used++] = wide[i];
    }
    target[used] = 0;
    GlobalUnlock(memory);
    free(wide);
    status = XXWIDGETS_PLATFORM_ERROR;
    if (OpenClipboard((HWND)window->native)) {
        if (EmptyClipboard() && SetClipboardData(CF_UNICODETEXT, memory)) {
            memory = NULL;
            status = XXWIDGETS_OK;
        }
        CloseClipboard();
    }
    if (memory) GlobalFree(memory);
    return status;
}

static size_t win32_hexview_page_rows(const xxwidgets_widget *widget)
{
    if (!widget->native) return (size_t)(widget->rect.height > 1 ? widget->rect.height - 1 : 1);
    int rows = ListView_GetCountPerPage((HWND)widget->native);
    return rows > 0 ? (size_t)rows : 1;
}

static int win32_has_focus(const xxwidgets_widget *widget)
{
    HWND focus = GetFocus(), native = widget->native;
    return native && focus && (focus == native || IsChild(native, focus));
}

static xxwidgets_status win32_popup_menu(xxwidgets_widget *widget, int x, int y, const char *const *items, size_t count, int *selected)
{
    HWND handle = (HWND)widget->native;
    POINT point = {x, y};
    if (!handle || !ClientToScreen(handle, &point)) return XXWIDGETS_PLATFORM_ERROR;
    HMENU menu = CreatePopupMenu();
    if (!menu) return XXWIDGETS_PLATFORM_ERROR;
    xxwidgets_status status = XXWIDGETS_OK;
    for (size_t i = 0; i < count; ++i) {
        int disabled = items[i][0] == '~';
        int separator = !strcmp(items[i], "-");
        UINT flags = separator ? MF_SEPARATOR : MF_STRING | (disabled ? MF_GRAYED : 0);
        wchar_t *title = NULL;
        if (!separator) status = win32_wide(items[i] + disabled, &title);
        if (status == XXWIDGETS_OK && !AppendMenuW(menu, flags, (UINT_PTR)(i + 1), title)) status = XXWIDGETS_PLATFORM_ERROR;
        free(title);
        if (status != XXWIDGETS_OK) break;
    }
    if (status == XXWIDGETS_OK) {
        int command = (int)TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON | TPM_NONOTIFY, point.x, point.y, 0, handle, NULL);
        *selected = command > 0 && (size_t)command <= count ? command - 1 : -1;
    }
    DestroyMenu(menu);
    return status;
}

static xxwidgets_status win32_window_menu(xxwidgets_widget *window)
{
    xxwidgets_win32_widget *state = window->platform;
    HWND handle = (HWND)window->native;
    HMENU menu = NULL, group = NULL;
    HMENU parent = NULL;
    const char *last = NULL, *sub = NULL;
    xxwidgets_status status = XXWIDGETS_OK;
    if (window->menu_count) {
        menu = CreateMenu();
        if (!menu) return XXWIDGETS_PLATFORM_ERROR;
        for (size_t i = 0; i < window->menu_count; ++i) {
            const xxwidgets_menu_entry *entry = &window->menu_items[i];
            wchar_t *wide = NULL;
            if (!last || strcmp(last, entry->menu)) {
                status = win32_wide(entry->menu, &wide);
                if (status != XXWIDGETS_OK) goto failure;
                group = CreatePopupMenu();
                if (!group || !AppendMenuW(menu, MF_POPUP, (UINT_PTR)group, wide)) {
                    if (group) DestroyMenu(group);
                    free(wide);
                    status = XXWIDGETS_PLATFORM_ERROR;
                    goto failure;
                }
                free(wide);
                wide = NULL;
                last = entry->menu;
                parent = group;
                sub = NULL;
            }
            if (!entry->submenu) group = parent;
            else if (!sub || strcmp(sub, entry->submenu)) {
                status = win32_wide(entry->submenu, &wide);
                if (status != XXWIDGETS_OK) goto failure;
                group = CreatePopupMenu();
                if (!group || !AppendMenuW(parent, MF_POPUP, (UINT_PTR)group, wide)) {
                    if (group) DestroyMenu(group);
                    free(wide);
                    status = XXWIDGETS_PLATFORM_ERROR;
                    goto failure;
                }
                free(wide);
                wide = NULL;
            }
            sub = entry->submenu;
            if (!*entry->label) {
                if (!AppendMenuW(group, MF_SEPARATOR, 0, NULL)) {
                    status = XXWIDGETS_PLATFORM_ERROR;
                    goto failure;
                }
            } else {
                status = win32_wide(entry->label, &wide);
                if (status != XXWIDGETS_OK) goto failure;
                int added = AppendMenuW(group, MF_STRING | (entry->enabled ? MF_ENABLED : MF_GRAYED), (UINT_PTR)(0x1000 + i), wide);
                free(wide);
                if (!added) {
                    status = XXWIDGETS_PLATFORM_ERROR;
                    goto failure;
                }
            }
        }
    }
    if (!SetMenu(handle, menu)) {
        status = XXWIDGETS_PLATFORM_ERROR;
        goto failure;
    }
    if (state->menu) DestroyMenu(state->menu);
    state->menu = menu;
    DrawMenuBar(handle);
    /* Keep the application's content-cell rectangle when the nonclient menu changes. */
    {
        int x, y, width, height;
        DWORD style = (DWORD)GetWindowLongPtrW(handle, GWL_STYLE);
        DWORD extended = (DWORD)GetWindowLongPtrW(handle, GWL_EXSTYLE);
        if (win32_geometry(window, style, extended, &x, &y, &width, &height) == XXWIDGETS_OK)
            SetWindowPos(handle, NULL, 0, 0, width, height, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    }
    return XXWIDGETS_OK;
failure:
    if (menu) DestroyMenu(menu);
    return status;
}

/* Rich About, in the Detect It Easy layout: the image on the left, Info and
 * Libraries tabs on the right. The tab control and its pages live in one
 * container of the private "about" class, so tab changes, link clicks and the
 * page buttons never reach the xxwidgets window procedure. */
#define WIN32_ABOUT_CLASS L"xxwidgets_about_rich"
#define WIN32_ABOUT_TAB 0x7002
#define WIN32_ABOUT_INFO_PAGE 0x7100
#define WIN32_ABOUT_LIBRARY_PAGE 0x7200
#define WIN32_ABOUT_THANKS 0x7301
#define WIN32_ABOUT_DATE 0x7302
#define WIN32_ABOUT_UPDATES 0x7303
#define WIN32_ABOUT_FOLLOW 0x7304
#define WIN32_ABOUT_SOCIAL 0x7310

typedef struct win32_about_view {
    xxwidgets_widget *window;            /* The About window, for clipboard copies. */
    const xxwidgets_about_dialog *about; /* Borrowed: the dialog is showing, so unchanged. */
    xxwidgets_about_item_kind kind;      /* Lines a page draws. */
    int container, lines_top, lines_bottom;
    HWND pages[2];
    HFONT bold, regular, link;
    RECT links[XXWIDGETS_ABOUT_ITEMS_MAX];
    size_t link_items[XXWIDGETS_ABOUT_ITEMS_MAX], link_count;
} win32_about_view;

static void win32_about_activate(win32_about_view *view, HWND owner, const char *link)
{
    wchar_t *wide;
    if (!link || !link[0]) return;
    if (!strncmp(link, "http://", 7) || !strncmp(link, "https://", 8) || !strncmp(link, "mailto:", 7)) {
        if (win32_wide(link, &wide) == XXWIDGETS_OK) {
            ShellExecuteW(owner, L"open", wide, NULL, NULL, SW_SHOWNORMAL);
            free(wide);
        }
        return;
    }
    /* Addresses that are not URLs (PayPal, BTC) are copied, as in DIE. */
    if (win32_copy_text(view->window, link) == XXWIDGETS_OK && win32_wide(XXW_TR(view->window->app, "The value copied to clipboard"), &wide) == XXWIDGETS_OK) {
        wchar_t *title = NULL;
        if (win32_wide(view->about->texts[XXWIDGETS_ABOUT_TITLE], &title) == XXWIDGETS_OK) {
            MessageBoxW(owner, wide, title, MB_OK | MB_ICONINFORMATION);
            free(title);
        }
        free(wide);
    }
}

static int win32_about_text_width(HDC dc, HFONT font, const char *text)
{
    wchar_t *wide;
    SIZE size = {0, 0};
    HGDIOBJ previous;
    if (!text || !text[0] || win32_wide(text, &wide) != XXWIDGETS_OK) return 0;
    previous = SelectObject(dc, font);
    GetTextExtentPoint32W(dc, wide, (int)wcslen(wide), &size);
    SelectObject(dc, previous);
    free(wide);
    return size.cx;
}

static void win32_about_text_out(HDC dc, HFONT font, COLORREF color, int x, int y, const char *text)
{
    wchar_t *wide;
    HGDIOBJ previous;
    if (!text || !text[0] || win32_wide(text, &wide) != XXWIDGETS_OK) return;
    previous = SelectObject(dc, font);
    SetTextColor(dc, color);
    TextOutW(dc, x, y, wide, (int)wcslen(wide));
    SelectObject(dc, previous);
    free(wide);
}

/* Centered bold captions, each followed by its value, a link when one is set. */
static void win32_about_paint_lines(win32_about_view *view, HWND handle, HDC dc)
{
    RECT client;
    TEXTMETRICW metrics;
    HGDIOBJ previous;
    size_t i, count = 0, row = 0;
    int line, top, space, dark = win32_dark(view->window);
    COLORREF text = dark ? WIN32_DARK_TEXT : GetSysColor(COLOR_WINDOWTEXT);
    COLORREF link = dark ? RGB(110, 190, 255) : GetSysColor(COLOR_HOTLIGHT);
    GetClientRect(handle, &client);
    FillRect(dc, &client, dark ? win32_dc_brush(dc, WIN32_DARK_WINDOW) : GetSysColorBrush(COLOR_WINDOW));
    SetBkMode(dc, TRANSPARENT);
    previous = SelectObject(dc, view->bold);
    GetTextMetricsW(dc, &metrics);
    space = win32_about_text_width(dc, view->bold, " ");
    SelectObject(dc, previous);
    for (i = 0; i < view->about->item_count; ++i) count += view->about->items[i].kind == view->kind;
    view->link_count = 0;
    if (!count) return;
    line = (view->lines_bottom - view->lines_top) / (int)count;
    if (line > metrics.tmHeight * 2) line = metrics.tmHeight * 2;
    if (line < metrics.tmHeight) line = metrics.tmHeight;
    top = view->lines_top + (view->lines_bottom - view->lines_top - line * (int)count) / 2;
    if (top < view->lines_top) top = view->lines_top;
    for (i = 0; i < view->about->item_count; ++i) {
        const xxwidgets_about_item *item = &view->about->items[i];
        int caption, value, x, y;
        if (item->kind != view->kind) continue;
        caption = win32_about_text_width(dc, view->bold, item->text);
        value = item->value && item->value[0] ? win32_about_text_width(dc, item->link ? view->link : view->regular, item->value) : 0;
        x = (client.right - caption - (value ? space + value : 0)) / 2;
        if (x < 2) x = 2;
        y = top + (int)row++ * line + (line - metrics.tmHeight) / 2;
        win32_about_text_out(dc, view->bold, text, x, y, item->text);
        if (!value) continue;
        x += caption + (caption ? space : 0);
        win32_about_text_out(dc, item->link ? view->link : view->regular, item->link ? link : text, x, y, item->value);
        if (item->link && view->link_count < XXWIDGETS_ABOUT_ITEMS_MAX) {
            SetRect(&view->links[view->link_count], x, y, x + value, y + metrics.tmHeight);
            view->link_items[view->link_count++] = i;
        }
    }
}

static int win32_about_link_at(const win32_about_view *view, LPARAM position)
{
    POINT point = {(short)LOWORD(position), (short)HIWORD(position)};
    size_t i;
    for (i = 0; i < view->link_count; ++i)
        if (PtInRect(&view->links[i], point)) return (int)i;
    return -1;
}

static void win32_about_show_page(win32_about_view *container, int page)
{
    ShowWindow(container->pages[0], page == 0 ? SW_SHOW : SW_HIDE);
    if (container->pages[1]) ShowWindow(container->pages[1], page == 1 ? SW_SHOW : SW_HIDE);
}

static LRESULT CALLBACK win32_about_proc(HWND handle, UINT message, WPARAM wp, LPARAM lp)
{
    win32_about_view *view = (win32_about_view *)GetWindowLongPtrW(handle, GWLP_USERDATA);
    if (message == WM_NCCREATE) {
        view = (win32_about_view *)((CREATESTRUCTW *)lp)->lpCreateParams;
        SetWindowLongPtrW(handle, GWLP_USERDATA, (LONG_PTR)view);
    }
    if (!view) return DefWindowProcW(handle, message, wp, lp);
    switch (message) {
        case WM_ERASEBKGND: return 1;
        case WM_PRINTCLIENT:
        case WM_PAINT: {
            PAINTSTRUCT paint;
            HDC dc = message == WM_PAINT ? BeginPaint(handle, &paint) : (HDC)wp;
            if (view->container) {
                RECT client;
                GetClientRect(handle, &client);
                FillRect(dc, &client, win32_dark(view->window) ? win32_dc_brush(dc, WIN32_DARK_FACE) : GetSysColorBrush(COLOR_BTNFACE));
            } else win32_about_paint_lines(view, handle, dc);
            if (message == WM_PAINT) EndPaint(handle, &paint);
            return 0;
        }
        case WM_CTLCOLORSTATIC:
        case WM_CTLCOLORBTN:
            if (view->container) break;
            if (win32_dark(view->window)) {
                SetBkColor((HDC)wp, WIN32_DARK_WINDOW);
                SetTextColor((HDC)wp, WIN32_DARK_TEXT);
                return (LRESULT)win32_dc_brush((HDC)wp, WIN32_DARK_WINDOW);
            }
            SetBkColor((HDC)wp, GetSysColor(COLOR_WINDOW));
            SetTextColor((HDC)wp, GetSysColor(COLOR_WINDOWTEXT));
            return (LRESULT)GetSysColorBrush(COLOR_WINDOW);
        case WM_NOTIFY:
            if (view->container && ((NMHDR *)lp)->idFrom == WIN32_ABOUT_TAB && ((NMHDR *)lp)->code == TCN_SELCHANGE) {
                win32_about_show_page(view, TabCtrl_GetCurSel(((NMHDR *)lp)->hwndFrom));
                return 0;
            }
            break;
        case WM_COMMAND:
            if (!view->container && HIWORD(wp) == BN_CLICKED) {
                int id = LOWORD(wp);
                const xxwidgets_about_dialog *about = view->about;
                if (id == WIN32_ABOUT_THANKS) win32_about_activate(view, handle, about->texts[XXWIDGETS_ABOUT_THANKS_URL]);
                else if (id == WIN32_ABOUT_UPDATES) win32_about_activate(view, handle, about->texts[XXWIDGETS_ABOUT_UPDATES_URL]);
                else if (id >= WIN32_ABOUT_SOCIAL && (size_t)(id - WIN32_ABOUT_SOCIAL) < about->item_count)
                    win32_about_activate(view, handle, about->items[id - WIN32_ABOUT_SOCIAL].link);
                return 0;
            }
            break;
        case WM_SETCURSOR:
            if (!view->container && LOWORD(lp) == HTCLIENT) {
                POINT point;
                GetCursorPos(&point);
                ScreenToClient(handle, &point);
                if (win32_about_link_at(view, MAKELPARAM(point.x, point.y)) >= 0) {
                    SetCursor(LoadCursorW(NULL, MAKEINTRESOURCEW(32649)));
                    return TRUE;
                }
            }
            break;
        case WM_LBUTTONUP:
            if (!view->container) {
                int link = win32_about_link_at(view, lp);
                if (link >= 0) win32_about_activate(view, handle, view->about->items[view->link_items[link]].link);
                return 0;
            }
            break;
        case WM_NCDESTROY:
            SetWindowLongPtrW(handle, GWLP_USERDATA, 0);
            free(view);
            break;
        default: break;
    }
    return DefWindowProcW(handle, message, wp, lp);
}

static HWND win32_about_child(HWND parent, const wchar_t *class_name, const char *text, DWORD style, int x, int y, int width, int height, int id, HFONT font)
{
    wchar_t *wide = NULL;
    HWND child;
    if (text && win32_wide(text, &wide) != XXWIDGETS_OK) return NULL;
    child =
        CreateWindowExW(0, class_name, wide ? wide : L"", WS_CHILD | WS_VISIBLE | style, x, y, width, height, parent, (HMENU)(INT_PTR)id, GetModuleHandleW(NULL), NULL);
    free(wide);
    if (child && font) SendMessageW(child, WM_SETFONT, (WPARAM)font, FALSE);
    return child;
}

static HWND win32_about_view_window(HWND parent, win32_about_view *template_view, int container, xxwidgets_about_item_kind kind, RECT bounds, int id)
{
    win32_about_view *view = (win32_about_view *)calloc(1, sizeof(*view));
    HWND handle;
    if (!view) return NULL;
    *view = *template_view;
    view->container = container;
    view->kind = kind;
    view->link_count = 0;
    view->pages[0] = view->pages[1] = NULL;
    view->lines_top = 0;
    view->lines_bottom = bounds.bottom - bounds.top;
    handle = CreateWindowExW(WS_EX_CONTROLPARENT, WIN32_ABOUT_CLASS, L"", WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | WS_CLIPCHILDREN, bounds.left, bounds.top,
                             bounds.right - bounds.left, bounds.bottom - bounds.top, parent, (HMENU)(INT_PTR)id, GetModuleHandleW(NULL), view);
    if (!handle) free(view);
    return handle;
}

/* The image scaled to the content height, smoothly, over the dialog color. */
static HBITMAP win32_about_scaled_image(const xxwidgets_about_dialog *about, int width, int height, COLORREF background)
{
    BITMAPINFO info;
    unsigned char *source_pixels, *pixels;
    HBITMAP source, target;
    HDC screen = GetDC(NULL), from = CreateCompatibleDC(screen), to = CreateCompatibleDC(screen);
    unsigned int x, y;
    HGDIOBJ old_from = NULL, old_to = NULL;
    memset(&info, 0, sizeof(info));
    info.bmiHeader.biSize = sizeof(info.bmiHeader);
    info.bmiHeader.biWidth = (LONG)about->image_width;
    info.bmiHeader.biHeight = -(LONG)about->image_height;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    info.bmiHeader.biCompression = BI_RGB;
    source = CreateDIBSection(screen, &info, DIB_RGB_COLORS, (void **)&source_pixels, NULL, 0);
    info.bmiHeader.biWidth = width;
    info.bmiHeader.biHeight = -height;
    target = CreateDIBSection(screen, &info, DIB_RGB_COLORS, (void **)&pixels, NULL, 0);
    if (source && target && from && to) {
        for (y = 0; y < about->image_height; ++y)
            for (x = 0; x < about->image_width; ++x) {
                const unsigned char *src = about->image + ((size_t)y * about->image_width + x) * 4;
                unsigned char *dst = source_pixels + ((size_t)y * about->image_width + x) * 4;
                unsigned int alpha = src[3];
                dst[0] = (unsigned char)((src[2] * alpha + GetBValue(background) * (255 - alpha) + 127) / 255);
                dst[1] = (unsigned char)((src[1] * alpha + GetGValue(background) * (255 - alpha) + 127) / 255);
                dst[2] = (unsigned char)((src[0] * alpha + GetRValue(background) * (255 - alpha) + 127) / 255);
                dst[3] = 0;
            }
        old_from = SelectObject(from, source);
        old_to = SelectObject(to, target);
        SetStretchBltMode(to, HALFTONE);
        SetBrushOrgEx(to, 0, 0, NULL);
        StretchBlt(to, 0, 0, width, height, from, 0, 0, (int)about->image_width, (int)about->image_height, SRCCOPY);
        GdiFlush();
        for (y = 0; y < (unsigned int)height; ++y)
            for (x = 0; x < (unsigned int)width; ++x) pixels[((size_t)y * (unsigned int)width + x) * 4 + 3] = 0;
        SelectObject(from, old_from);
        SelectObject(to, old_to);
    } else if (target) {
        DeleteObject(target);
        target = NULL;
    }
    if (source) DeleteObject(source);
    if (from) DeleteDC(from);
    if (to) DeleteDC(to);
    ReleaseDC(NULL, screen);
    return target;
}

static xxwidgets_status win32_about_rich_content(xxwidgets_widget *window, const xxwidgets_about_dialog *about)
{
    const win32_scale *app = win32_widget_scale(window);
    xxwidgets_win32_widget *native = (xxwidgets_win32_widget *)window->platform;
    HWND handle = (HWND)window->native, tab, container, info, libraries;
    HFONT font = app->role_fonts[XXWIDGETS_FONT_CONTROLS];
    INITCOMMONCONTROLSEX controls = {sizeof(controls), ICC_TAB_CLASSES};
    WNDCLASSEXW about_class;
    win32_about_view base;
    LOGFONTW description;
    TCITEMW tab_item;
    RECT client, page;
    size_t i, socials = 0, libraries_count = 0;
    int margin = app->cell_width + 2, button = app->cell_height + 6, content_bottom, left, image_width = 0, widest = 0;
    LONG_PTR style = GetWindowLongPtrW(handle, GWL_STYLE);
    SetWindowLongPtrW(handle, GWL_STYLE, style & ~(WS_THICKFRAME | WS_MAXIMIZEBOX));
    if (!SetWindowPos(handle, NULL, 0, 0, 0, 0, SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER) || !GetClientRect(handle, &client))
        return XXWIDGETS_PLATFORM_ERROR;
    InitCommonControlsEx(&controls);
    memset(&about_class, 0, sizeof(about_class));
    about_class.cbSize = sizeof(about_class);
    about_class.lpfnWndProc = win32_about_proc;
    about_class.hInstance = GetModuleHandleW(NULL);
    about_class.hCursor = LoadCursorW(NULL, MAKEINTRESOURCEW(32512));
    about_class.lpszClassName = WIN32_ABOUT_CLASS;
    if (!RegisterClassExW(&about_class) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) return XXWIDGETS_PLATFORM_ERROR;
    if (!GetObjectW(font, sizeof(description), &description)) return XXWIDGETS_PLATFORM_ERROR;
    /* Captions are bold; values regular, and underlined when they are links. */
    description.lfUnderline = TRUE;
    native->about_link_font = CreateFontIndirectW(&description);
    description.lfUnderline = FALSE;
    description.lfWeight = FW_BOLD;
    native->about_bold_font = CreateFontIndirectW(&description);
    if (!native->about_bold_font || !native->about_link_font) return XXWIDGETS_PLATFORM_ERROR;
    memset(&base, 0, sizeof(base));
    base.window = window;
    base.about = about;
    base.bold = native->about_bold_font;
    base.regular = font;
    base.link = native->about_link_font;
    {
        HDC dc = GetDC(handle);
        int space = win32_about_text_width(dc, base.bold, " ");
        for (i = 0; i < about->item_count; ++i) {
            const xxwidgets_about_item *item = &about->items[i];
            int width;
            socials += item->kind == XXWIDGETS_ABOUT_ITEM_SOCIAL;
            libraries_count += item->kind == XXWIDGETS_ABOUT_ITEM_LIBRARY;
            if (item->kind == XXWIDGETS_ABOUT_ITEM_SOCIAL) continue;
            width = win32_about_text_width(dc, base.bold, item->text);
            if (item->value && item->value[0]) width += space + win32_about_text_width(dc, item->link ? base.link : base.regular, item->value);
            if (widest < width) widest = width;
        }
        ReleaseDC(handle, dc);
    }
    /* Content ends above the Close button row placed by the caller. */
    content_bottom = (XXWIDGETS_ABOUT_RICH_HEIGHT - 3) * app->cell_height - margin;
    left = margin;
    if (about->image) {
        int height = content_bottom - margin;
        /* The tabs keep room for the widest line (with page and tab borders);
         * the picture shrinks to make it. */
        int available = client.right - 3 * margin - (widest + 4 * margin);
        HWND picture;
        image_width = (int)((int64_t)height * about->image_width / about->image_height);
        if (available < client.right / 4) available = client.right / 4;
        if (image_width > available) {
            image_width = available;
            height = (int)((int64_t)image_width * about->image_height / about->image_width);
        }
        native->about_bitmap = win32_about_scaled_image(about, image_width, height, win32_dark(window) ? WIN32_DARK_FACE : GetSysColor(COLOR_BTNFACE));
        if (!native->about_bitmap) return XXWIDGETS_PLATFORM_ERROR;
        picture = CreateWindowExW(0, L"STATIC", L"About image", WS_CHILD | WS_VISIBLE | SS_BITMAP, margin, margin, image_width, height, handle, (HMENU)(INT_PTR)0x7001,
                                  GetModuleHandleW(NULL), NULL);
        if (!picture) return XXWIDGETS_PLATFORM_ERROR;
        SendMessageW(picture, STM_SETIMAGE, IMAGE_BITMAP, (LPARAM)native->about_bitmap);
        left = 2 * margin + image_width;
    }
    SetRect(&page, left, margin, client.right - margin, content_bottom);
    container = win32_about_view_window(handle, &base, 1, XXWIDGETS_ABOUT_ITEM_INFO, page, 0x7000);
    if (!container) return XXWIDGETS_PLATFORM_ERROR;
    tab = win32_about_child(container, WC_TABCONTROLW, NULL, WS_CLIPSIBLINGS | WS_TABSTOP, 0, 0, page.right - page.left, page.bottom - page.top, WIN32_ABOUT_TAB, font);
    if (!tab) return XXWIDGETS_PLATFORM_ERROR;
    memset(&tab_item, 0, sizeof(tab_item));
    tab_item.mask = TCIF_TEXT;
    for (i = 0; i < (libraries_count ? 2u : 1u); ++i) {
        wchar_t *label;
        if (win32_wide(XXW_TR(window->app, i ? "Libraries" : "Info"), &label) != XXWIDGETS_OK) return XXWIDGETS_OUT_OF_MEMORY;
        tab_item.pszText = label;
        SendMessageW(tab, TCM_INSERTITEMW, (WPARAM)i, (LPARAM)&tab_item);
        free(label);
    }
    SetRect(&page, 0, 0, page.right - page.left, page.bottom - page.top);
    TabCtrl_AdjustRect(tab, FALSE, &page);
    info = win32_about_view_window(container, &base, 0, XXWIDGETS_ABOUT_ITEM_INFO, page, WIN32_ABOUT_INFO_PAGE);
    libraries = libraries_count ? win32_about_view_window(container, &base, 0, XXWIDGETS_ABOUT_ITEM_LIBRARY, page, WIN32_ABOUT_LIBRARY_PAGE) : NULL;
    if (!info || (libraries_count && !libraries)) return XXWIDGETS_PLATFORM_ERROR;
    /* Children stack in creation order, first on top: keep the pages above the tab body. */
    SetWindowPos(tab, HWND_BOTTOM, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    {
        win32_about_view *container_view = (win32_about_view *)GetWindowLongPtrW(container, GWLP_USERDATA);
        win32_about_view *info_view = (win32_about_view *)GetWindowLongPtrW(info, GWLP_USERDATA);
        int width = page.right - page.left, height = page.bottom - page.top, top = margin, bottom = height - margin;
        container_view->pages[0] = info;
        container_view->pages[1] = libraries;
        if (socials) {
            int gap = margin, label = app->cell_height, x, count = 0, button_width;
            HWND group = win32_about_child(info, L"BUTTON", XXW_TR(window->app, "Follow me"), BS_GROUPBOX, margin, top, width - 2 * margin, label + button + margin,
                                           WIN32_ABOUT_FOLLOW, font);
            if (!group) return XXWIDGETS_PLATFORM_ERROR;
            button_width = (width - 4 * margin - (int)(socials - 1) * gap) / (int)socials;
            x = 2 * margin;
            for (i = 0; i < about->item_count; ++i) {
                if (about->items[i].kind != XXWIDGETS_ABOUT_ITEM_SOCIAL) continue;
                if (!win32_about_child(info, L"BUTTON", about->items[i].text, WS_TABSTOP | BS_PUSHBUTTON, x + count * (button_width + gap), top + label, button_width,
                                       button, WIN32_ABOUT_SOCIAL + (int)i, font))
                    return XXWIDGETS_PLATFORM_ERROR;
                ++count;
            }
            top += label + button + 2 * margin;
        }
        if (about->texts[XXWIDGETS_ABOUT_THANKS_URL][0] || about->texts[XXWIDGETS_ABOUT_UPDATES_URL][0] || about->texts[XXWIDGETS_ABOUT_BUILD_DATE][0]) {
            int y = bottom - button, thanks = 0, updates = 0;
            HDC dc = GetDC(info);
            int thanks_width = win32_about_text_width(dc, font, XXW_TR(window->app, "Thanks")) + 4 * margin;
            int updates_width = win32_about_text_width(dc, font, XXW_TR(window->app, "Check updates")) + 2 * margin;
            ReleaseDC(info, dc);
            if (about->texts[XXWIDGETS_ABOUT_THANKS_URL][0]) {
                if (!win32_about_child(info, L"BUTTON", XXW_TR(window->app, "Thanks"), WS_TABSTOP | BS_PUSHBUTTON, margin, y, thanks_width, button, WIN32_ABOUT_THANKS,
                                       font))
                    return XXWIDGETS_PLATFORM_ERROR;
                thanks = thanks_width + margin;
            }
            if (about->texts[XXWIDGETS_ABOUT_UPDATES_URL][0]) {
                if (!win32_about_child(info, L"BUTTON", XXW_TR(window->app, "Check updates"), WS_TABSTOP | BS_PUSHBUTTON, width - margin - updates_width, y,
                                       updates_width, button, WIN32_ABOUT_UPDATES, font))
                    return XXWIDGETS_PLATFORM_ERROR;
                updates = updates_width + margin;
            }
            if (about->texts[XXWIDGETS_ABOUT_BUILD_DATE][0] &&
                !win32_about_child(info, L"STATIC", about->texts[XXWIDGETS_ABOUT_BUILD_DATE], SS_RIGHT | SS_CENTERIMAGE, margin + thanks, y,
                                   width - 2 * margin - thanks - updates, button, WIN32_ABOUT_DATE, font))
                return XXWIDGETS_PLATFORM_ERROR;
            bottom = y - margin;
        }
        info_view->lines_top = top;
        info_view->lines_bottom = bottom;
        if (libraries) ShowWindow(libraries, SW_HIDE);
    }
    return XXWIDGETS_OK;
}

/* Measured placement (B1-B7). Units are pixels at the system DPI; the sizes
 * follow the Controls font (its line height plus 8 for a field, the line for a
 * caption), so Segoe UI 9 at 96 DPI gives Qt's Windows metrics: 23 px
 * controls, 15 px captions, 9 px margins, 6 px spacing. */

static int win32_dpi(void)
{
    HDC dc = GetDC(NULL);
    int dpi = dc ? GetDeviceCaps(dc, LOGPIXELSY) : 96;
    if (dc) ReleaseDC(NULL, dc);
    return dpi > 0 ? dpi : 96;
}

static int win32_scaled(int pixels, int dpi)
{
    return MulDiv(pixels, dpi, 96);
}

/* A label's or value's font: bold is a copy of its role font in bold weight,
 * made again when that font changes. */
static HFONT win32_text_font(xxwidgets_widget *widget, HFONT font)
{
    xxwidgets_win32_widget *native = (xxwidgets_win32_widget *)widget->platform;
    LOGFONTW logfont;
    HFONT bold;
    if (!native || !font || !widget->bold || (widget->kind != XXWIDGETS_LABEL && widget->kind != XXWIDGETS_VALUE)) return font;
    if (native->text_bold_font && native->text_bold_base == font) return native->text_bold_font;
    if (!GetObjectW(font, sizeof(logfont), &logfont)) return font;
    logfont.lfWeight = FW_BOLD;
    bold = CreateFontIndirectW(&logfont);
    if (!bold) return font;
    /* The control still holds the previous copy until the caller's WM_SETFONT,
     * which follows before anything paints. */
    if (native->text_bold_font) DeleteObject(native->text_bold_font);
    native->text_bold_font = bold;
    native->text_bold_base = font;
    return bold;
}

/* XXWIDGETS_TREE_ARROWS: the Explorer look, arrows without lines, as Qt's
 * tree. SetWindowTheme comes from uxtheme at run time, so the library links
 * nothing new; without it only the lines go. */
static void win32_tree_style(xxwidgets_widget *widget)
{
    xxwidgets_win32_widget *native = (xxwidgets_win32_widget *)widget->platform;
    HWND handle = (HWND)widget->native;
    int arrows = (widget->tree_style & XXWIDGETS_TREE_ARROWS) != 0;
    LONG_PTR style = GetWindowLongPtrW(handle, GWL_STYLE);
    LONG_PTR wanted = arrows ? style & ~(LONG_PTR)TVS_HASLINES : style | TVS_HASLINES;
    if (native->tree_style_applied || arrows) win32_theme_control(widget, win32_dark(widget));
    if (wanted != style) {
        SetWindowLongPtrW(handle, GWL_STYLE, wanted);
        SetWindowPos(handle, NULL, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
    }
    InvalidateRect(handle, NULL, TRUE);
    native->tree_style_applied = widget->tree_style + 1;
}

static xxwidgets_status win32_metrics(xxwidgets_app *app, xxwidgets_metrics *metrics)
{
    xxwidgets_win32_app *platform = (xxwidgets_win32_app *)app->platform;
    if (!platform) return XXWIDGETS_PLATFORM_ERROR;
    xxwidgets_widget *active = win32_find_widget(app, GetActiveWindow());
    const win32_scale *state = active ? win32_widget_scale(active) : &platform->base;
    TEXTMETRICW text;
    HDC dc;
    HGDIOBJ previous;
    int dpi = state->dpi, height = 0, edit_height = 0, icon = GetSystemMetrics(SM_CXSMICON);
    dc = GetDC(NULL);
    if (dc) {
        previous = SelectObject(dc, state->role_fonts[XXWIDGETS_FONT_CONTROLS] ? state->role_fonts[XXWIDGETS_FONT_CONTROLS] : platform->font);
        if (GetTextMetricsW(dc, &text)) height = text.tmHeight;
        /* Edits share the row height H but may have their own, larger font
         * (XXWIDGETS_FONT_TEXT_EDITS): H must hold its line too. */
        if (state->role_fonts[XXWIDGETS_FONT_TEXT_EDITS] && SelectObject(dc, state->role_fonts[XXWIDGETS_FONT_TEXT_EDITS]) && GetTextMetricsW(dc, &text))
            edit_height = text.tmHeight + text.tmExternalLeading;
        if (previous && previous != HGDI_ERROR) SelectObject(dc, previous);
        ReleaseDC(NULL, dc);
    }
    if (height <= 0) height = state->cell_height > 4 ? state->cell_height - 4 : win32_scaled(16, dpi);
    metrics->unit_is_cell = 0;
    metrics->cell_width = state->cell_width;
    metrics->cell_height = state->cell_height;
    /* Segoe UI 9 at 96 DPI: a 15 px line, Qt's 23 px fields and 15 px captions. */
    metrics->control_height = (edit_height > height ? edit_height : height) + win32_scaled(8, dpi);
    metrics->label_height = height;
    metrics->spacing = win32_scaled(6, dpi);
    metrics->margin = win32_scaled(9, dpi);
    metrics->small_icon = icon > 0 ? MulDiv(icon, dpi, platform->base.dpi) : win32_scaled(16, dpi);
    metrics->frame_inset = win32_scaled(5, dpi);
    metrics->panel_inset = win32_scaled(3, dpi);
    metrics->caption_gap = win32_scaled(3, dpi);
    return XXWIDGETS_OK;
}

/* The extent of text (several lines for a label) in the selected font. */
static int win32_text_extent(HDC dc, const wchar_t *text, int lines, SIZE *size)
{
    RECT bounds = {0, 0, 0, 0};
    size->cx = size->cy = 0;
    if (!*text) return 1;
    if (!DrawTextW(dc, text, -1, &bounds, DT_CALCRECT | DT_NOPREFIX | (lines ? 0 : DT_SINGLELINE))) return 0;
    size->cx = bounds.right - bounds.left;
    size->cy = bounds.bottom - bounds.top;
    return 1;
}

static xxwidgets_status win32_measure(xxwidgets_widget *widget, const char *text, int *width, int *height)
{
    const win32_scale *state = win32_widget_scale(widget);
    HWND handle = (HWND)widget->native;
    HFONT font = handle ? (HFONT)SendMessageW(handle, WM_GETFONT, 0, 0) : NULL;
    TEXTMETRICW metrics;
    HDC dc;
    HGDIOBJ previous = NULL;
    SIZE extent = {0, 0};
    wchar_t *wide = NULL;
    xxwidgets_status status = XXWIDGETS_OK;
    int dpi = state->dpi, control, icon = 0, lines = widget->kind == XXWIDGETS_LABEL;
    if (!state) return XXWIDGETS_PLATFORM_ERROR;
    if (!font) font = win32_text_font(widget, state->role_fonts[xxwidgets_widget_font_role(widget)]);
    dc = GetDC(handle);
    if (!dc) return XXWIDGETS_PLATFORM_ERROR;
    if (font) previous = SelectObject(dc, font);
    if (!GetTextMetricsW(dc, &metrics)) status = XXWIDGETS_PLATFORM_ERROR;
    if (status == XXWIDGETS_OK && xxwidgets_combo_kind(widget) && !text) {
        /* As wide as its widest record or caption. */
        size_t i;
        status = win32_wide(xxwidgets_combobox_caption(widget), &wide);
        if (status == XXWIDGETS_OK && !win32_text_extent(dc, wide, 0, &extent)) status = XXWIDGETS_PLATFORM_ERROR;
        for (i = 0; status == XXWIDGETS_OK && i < widget->item_count; ++i) {
            SIZE item = {0, 0};
            free(wide);
            wide = NULL;
            status = win32_wide(widget->items[i], &wide);
            if (status == XXWIDGETS_OK && !win32_text_extent(dc, wide, 0, &item)) status = XXWIDGETS_PLATFORM_ERROR;
            if (status == XXWIDGETS_OK && item.cx > extent.cx) extent.cx = item.cx;
        }
    } else if (status == XXWIDGETS_OK) {
        status = win32_wide(text ? text : widget->text, &wide);
        if (status == XXWIDGETS_OK && !win32_text_extent(dc, wide, lines, &extent)) status = XXWIDGETS_PLATFORM_ERROR;
    }
    free(wide);
    if (previous && previous != HGDI_ERROR) SelectObject(dc, previous);
    ReleaseDC(handle, dc);
    if (status != XXWIDGETS_OK) return status;
    /* An explicit sample asks how wide a list row needs to be in the
     * list's own font. Reserve the client edges and a vertical scrollbar,
     * even if the list has not been populated yet. */
    if (widget->kind == XXWIDGETS_LISTBOX && text) {
        *width = extent.cx + 2 * GetSystemMetrics(SM_CXEDGE) + GetSystemMetrics(SM_CXVSCROLL) + win32_scaled(6, dpi);
        *height = metrics.tmHeight;
        return XXWIDGETS_OK;
    }
    control = metrics.tmHeight + 8;
    if (widget->kind == XXWIDGETS_BUTTON && widget->icon_rgba) icon = win32_scaled((int)widget->icon_width, dpi);
    switch (widget->kind) {
        case XXWIDGETS_LABEL:
            *width = extent.cx;
            *height = extent.cy > metrics.tmHeight ? extent.cy : metrics.tmHeight;
            break;
        case XXWIDGETS_BUTTON:
            if (icon && (widget->icon_flags & XXWIDGETS_ICON_ONLY)) *width = icon + win32_scaled(8, dpi);
            else {
                *width = extent.cx + win32_scaled(16, dpi) + (icon ? icon + win32_scaled(4, dpi) : 0);
                if (!text && handle) {
                    /* comctl32 6 knows its own size (and the icon's); 5 answers nothing. */
                    SIZE ideal = {0, 0};
                    if (SendMessageW(handle, BCM_GETIDEALSIZE, 0, (LPARAM)&ideal) && ideal.cx > *width) *width = ideal.cx;
                }
            }
            *height = control;
            break;
        case XXWIDGETS_EDIT:
        case XXWIDGETS_VALUE:
            *width = extent.cx + win32_scaled(12, dpi);
            *height = control;
            break;
        case XXWIDGETS_CHECKBOX:
            *width = extent.cx + GetSystemMetrics(SM_CXMENUCHECK) + win32_scaled(6, dpi);
            *height = metrics.tmHeight + 1 > GetSystemMetrics(SM_CYMENUCHECK) + 2 ? metrics.tmHeight + 1 : GetSystemMetrics(SM_CYMENUCHECK) + 2;
            break;
        case XXWIDGETS_COMBOBOX:
        case XXWIDGETS_CHECKCOMBOBOX:
            *width = extent.cx + GetSystemMetrics(SM_CXVSCROLL) + win32_scaled(12, dpi);
            *height = control;
            break;
        case XXWIDGETS_GROUP:
            *width = extent.cx + win32_scaled(16, dpi);
            *height = metrics.tmHeight + win32_scaled(10, dpi);
            break;
        case XXWIDGETS_PROGRESS:
            *width = win32_scaled(100, dpi);
            *height = control;
            break;
        default:
            /* Views take the room they are given: what they have now. */
            if (widget->has_frame) {
                *width = widget->frame.width;
                *height = widget->frame.height;
            } else {
                *width = widget->rect.width * state->cell_width;
                *height = widget->rect.height * state->cell_height;
            }
            break;
    }
    return XXWIDGETS_OK;
}

/* The restored size of a minimized or maximized window. */
static xxwidgets_status win32_restored_size(HWND handle, int width, int height)
{
    WINDOWPLACEMENT placement;
    placement.length = sizeof(placement);
    if (!GetWindowPlacement(handle, &placement)) return XXWIDGETS_PLATFORM_ERROR;
    placement.rcNormalPosition.right = placement.rcNormalPosition.left + width;
    placement.rcNormalPosition.bottom = placement.rcNormalPosition.top + height;
    if (IsIconic(handle)) placement.showCmd = (GetWindowLongPtrW(handle, GWL_STYLE) & WS_VISIBLE) ? SW_SHOWMINNOACTIVE : SW_HIDE;
    return SetWindowPlacement(handle, &placement) ? XXWIDGETS_OK : XXWIDGETS_PLATFORM_ERROR;
}

static xxwidgets_status win32_place(xxwidgets_widget *widget)
{
    const win32_scale *state = win32_widget_scale(widget);
    xxwidgets_win32_widget *native = (xxwidgets_win32_widget *)widget->platform;
    HWND handle = (HWND)widget->native, root;
    xxwidgets_rect frame = widget->frame;
    if (!state || !native || !handle) return XXWIDGETS_PLATFORM_ERROR;
    if (widget->kind == XXWIDGETS_WINDOW) {
        /* The client area: the window keeps its place, and Windows holds it
         * to its minimum (WM_GETMINMAXINFO). */
        RECT outer = {0, 0, frame.width, frame.height};
        if (!win32_adjust_frame(widget, &outer, (DWORD)GetWindowLongPtrW(handle, GWL_STYLE), widget->menu_count != 0, (DWORD)GetWindowLongPtrW(handle, GWL_EXSTYLE)))
            return XXWIDGETS_PLATFORM_ERROR;
        if (IsIconic(handle) || IsZoomed(handle)) return win32_restored_size(handle, outer.right - outer.left, outer.bottom - outer.top);
        if (!SetWindowPos(handle, NULL, 0, 0, outer.right - outer.left, outer.bottom - outer.top, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE))
            return XXWIDGETS_PLATFORM_ERROR;
        win32_window_resized(widget, handle, 0);
        return XXWIDGETS_OK;
    }
    root = native->hex_container ? native->hex_container : handle;
    if (widget->kind == XXWIDGETS_GROUP)
        return SetWindowPos(root, HWND_BOTTOM, frame.x, frame.y, frame.width, frame.height, SWP_NOACTIVATE | SWP_NOOWNERZORDER) ? XXWIDGETS_OK : XXWIDGETS_PLATFORM_ERROR;
    /* A drop-down list's window also holds its open list. */
    if (!SetWindowPos(root, NULL, frame.x, frame.y, frame.width, frame.height + (widget->kind == XXWIDGETS_COMBOBOX ? 10 * state->cell_height : 0),
                      SWP_NOACTIVATE | SWP_NOZORDER))
        return XXWIDGETS_PLATFORM_ERROR;
    if (xxwidgets_combo_kind(widget)) {
        /* Its field is as high as its item lets it be: the item takes the difference. */
        RECT field;
        if (GetWindowRect(handle, &field) && field.bottom - field.top != frame.height) {
            LRESULT item = SendMessageW(handle, CB_GETITEMHEIGHT, (WPARAM)-1, 0);
            if (item != CB_ERR && item + frame.height - (field.bottom - field.top) >= 1)
                SendMessageW(handle, CB_SETITEMHEIGHT, (WPARAM)-1, (LPARAM)(item + frame.height - (field.bottom - field.top)));
        }
    }
    return XXWIDGETS_OK;
}

static xxwidgets_status win32_native_frame(const xxwidgets_widget *widget, xxwidgets_rect *frame)
{
    const xxwidgets_win32_widget *native = (const xxwidgets_win32_widget *)widget->platform;
    HWND handle = (HWND)widget->native;
    RECT rect;
    if (!native || !handle) return XXWIDGETS_PLATFORM_ERROR;
    if (widget->kind == XXWIDGETS_WINDOW) {
        if (!GetClientRect(handle, &rect)) return XXWIDGETS_PLATFORM_ERROR;
    } else {
        HWND root = native->hex_container ? native->hex_container : handle;
        if (!GetWindowRect(root, &rect)) return XXWIDGETS_PLATFORM_ERROR;
        MapWindowPoints(NULL, GetParent(root), (POINT *)&rect, 2);
    }
    frame->x = rect.left;
    frame->y = rect.top;
    frame->width = rect.right - rect.left;
    frame->height = rect.bottom - rect.top;
    return XXWIDGETS_OK;
}

/* The minimum is applied by WM_GETMINMAXINFO (win32_minimum_frame); a smaller
 * window grows to it now, where it is, and never shrinks. */
static xxwidgets_status win32_set_minimum_frame(xxwidgets_widget *window)
{
    HWND handle = (HWND)window->native;
    RECT outer;
    int width, height, x, y;
    if (!window->platform || !handle) return XXWIDGETS_PLATFORM_ERROR;
    if (!win32_minimum_frame(window, handle, &width, &height) || !GetWindowRect(handle, &outer)) return XXWIDGETS_OK;
    if (IsIconic(handle) || IsZoomed(handle)) {
        WINDOWPLACEMENT placement;
        placement.length = sizeof(placement);
        if (GetWindowPlacement(handle, &placement)) {
            const RECT *normal = &placement.rcNormalPosition;
            if (normal->right - normal->left < width || normal->bottom - normal->top < height)
                return win32_restored_size(handle, normal->right - normal->left > width ? normal->right - normal->left : width,
                                           normal->bottom - normal->top > height ? normal->bottom - normal->top : height);
        }
        return XXWIDGETS_OK;
    }
    if (outer.right - outer.left >= width && outer.bottom - outer.top >= height) return XXWIDGETS_OK;
    width = outer.right - outer.left > width ? outer.right - outer.left : width;
    height = outer.bottom - outer.top > height ? outer.bottom - outer.top : height;
    x = outer.left;
    y = outer.top;
    {
        MONITORINFO monitor = {sizeof(monitor), {0, 0, 0, 0}, {0, 0, 0, 0}, 0};
        if (GetMonitorInfoW(MonitorFromWindow(handle, MONITOR_DEFAULTTONEAREST), &monitor)) {
            if (x + width > monitor.rcWork.right) x = monitor.rcWork.right - width;
            if (x < monitor.rcWork.left) x = monitor.rcWork.left;
            if (y + height > monitor.rcWork.bottom) y = monitor.rcWork.bottom - height;
            if (y < monitor.rcWork.top) y = monitor.rcWork.top;
        }
    }
    if (!SetWindowPos(handle, NULL, x, y, width, height, SWP_NOZORDER | SWP_NOACTIVATE)) return XXWIDGETS_PLATFORM_ERROR;
    win32_window_resized(window, handle, 0);
    /* Its program lays it out again on the RESIZE, as after any size change. */
    PostMessageW(handle, XXWIDGETS_WIN32_RESIZED, 0, 0);
    return XXWIDGETS_OK;
}

static int win32_supports_kind(xxwidgets_kind kind)
{
    return kind == XXWIDGETS_VALUE || kind == XXWIDGETS_GROUP || kind == XXWIDGETS_CODEVIEW;
}

/* The button's icon as a comctl32 6 image list: 32-bit premultiplied, one
 * image per PBS_* state, the disabled one greyed. comctl32 5 has no image
 * buttons: the button then shows its text, and that is still success. */
static xxwidgets_status win32_set_icon(xxwidgets_widget *button)
{
    xxwidgets_win32_widget *native = (xxwidgets_win32_widget *)button->platform;
    HWND handle = (HWND)button->native;
    HIMAGELIST images = NULL, previous;
    BUTTON_IMAGELIST list;
    if (!native || !handle) return XXWIDGETS_PLATFORM_ERROR;
    ZeroMemory(&list, sizeof(list));
    if (button->icon_rgba) {
        int dpi = win32_widget_scale(button)->dpi, width = win32_scaled((int)button->icon_width, dpi), height = win32_scaled((int)button->icon_height, dpi);
        int state, x, y;
        BITMAPINFO info;
        unsigned char *pixels = NULL;
        HBITMAP bitmap;
        if (width < 1) width = 1;
        if (height < 1) height = 1;
        ZeroMemory(&info, sizeof(info));
        info.bmiHeader.biSize = sizeof(info.bmiHeader);
        info.bmiHeader.biWidth = width * 6;
        info.bmiHeader.biHeight = -height;
        info.bmiHeader.biPlanes = 1;
        info.bmiHeader.biBitCount = 32;
        info.bmiHeader.biCompression = BI_RGB;
        bitmap = CreateDIBSection(NULL, &info, DIB_RGB_COLORS, (void **)&pixels, NULL, 0);
        if (!bitmap || !pixels) {
            if (bitmap) DeleteObject(bitmap);
            return XXWIDGETS_PLATFORM_ERROR;
        }
        for (state = 0; state < 6; ++state)
            for (y = 0; y < height; ++y)
                for (x = 0; x < width; ++x) {
                    /* The nearest source pixel: the icon follows the DPI. */
                    const unsigned char *source =
                        button->icon_rgba +
                        ((size_t)((unsigned)y * button->icon_height / (unsigned)height) * button->icon_width + (unsigned)x * button->icon_width / (unsigned)width) * 4u;
                    unsigned char *target = pixels + ((size_t)y * (size_t)width * 6u + (size_t)state * (size_t)width + (size_t)x) * 4u;
                    unsigned int r = source[0], g = source[1], b = source[2], a = source[3];
                    if (state == 3) { /* PBS_DISABLED - 1 (vsstyle.h) */
                        r = g = b = (r * 299u + g * 587u + b * 114u) / 1000u;
                        a = a * 3u / 5u;
                    }
                    target[0] = (unsigned char)(b * a / 255u);
                    target[1] = (unsigned char)(g * a / 255u);
                    target[2] = (unsigned char)(r * a / 255u);
                    target[3] = (unsigned char)a;
                }
        images = ImageList_Create(width, height, ILC_COLOR32, 6, 0);
        if (!images || ImageList_Add(images, bitmap, NULL) < 0) {
            if (images) ImageList_Destroy(images);
            DeleteObject(bitmap);
            return XXWIDGETS_PLATFORM_ERROR;
        }
        DeleteObject(bitmap);
        list.himl = images;
        /* Icon only: centred, and the text stays the accessible name. */
        list.uAlign = (button->icon_flags & XXWIDGETS_ICON_ONLY) ? BUTTON_IMAGELIST_ALIGN_CENTER : BUTTON_IMAGELIST_ALIGN_LEFT;
        if (!(button->icon_flags & XXWIDGETS_ICON_ONLY)) list.margin.left = win32_scaled(3, dpi);
        if (!SendMessageW(handle, BCM_SETIMAGELIST, 0, (LPARAM)&list)) {
            ImageList_Destroy(images);
            images = NULL;
        }
    } else if (native->icon_images) {
        list.himl = NULL;
        SendMessageW(handle, BCM_SETIMAGELIST, 0, (LPARAM)&list);
    }
    {
        /* comctl32 6 draws the text beside even a centred image: BS_BITMAP
         * keeps it to the image, while the text stays the window text. */
        LONG_PTR style = GetWindowLongPtrW(handle, GWL_STYLE);
        LONG_PTR wanted = images && (button->icon_flags & XXWIDGETS_ICON_ONLY) ? style | BS_BITMAP : style & ~(LONG_PTR)BS_BITMAP;
        if (wanted != style) SetWindowLongPtrW(handle, GWL_STYLE, wanted);
    }
    previous = native->icon_images;
    native->icon_images = images;
    if (previous) ImageList_Destroy(previous);
    InvalidateRect(handle, NULL, TRUE);
    return XXWIDGETS_OK;
}

/* A batch of show, hide and placement: one repaint at the end. A hidden
 * window is not frozen (WM_SETREDRAW TRUE would show it). */
static xxwidgets_status win32_begin_update(xxwidgets_widget *window)
{
    xxwidgets_win32_widget *native = (xxwidgets_win32_widget *)window->platform;
    HWND handle = (HWND)window->native;
    if (!native || !handle) return XXWIDGETS_PLATFORM_ERROR;
    if (!native->redraw_frozen && (GetWindowLongPtrW(handle, GWL_STYLE) & WS_VISIBLE)) {
        SendMessageW(handle, WM_SETREDRAW, FALSE, 0);
        native->redraw_frozen = 1;
    }
    return XXWIDGETS_OK;
}

static xxwidgets_status win32_end_update(xxwidgets_widget *window)
{
    xxwidgets_win32_widget *native = (xxwidgets_win32_widget *)window->platform;
    HWND handle = (HWND)window->native;
    if (!native || !handle) return XXWIDGETS_PLATFORM_ERROR;
    if (!native->redraw_frozen) return XXWIDGETS_OK;
    native->redraw_frozen = 0;
    SendMessageW(handle, WM_SETREDRAW, TRUE, 0);
    RedrawWindow(handle, NULL, NULL, RDW_ERASE | RDW_FRAME | RDW_INVALIDATE | RDW_ALLCHILDREN);
    /* Shown or hidden meanwhile: applied now. */
    return win32_sync(window);
}

static xxwidgets_status win32_set_fullscreen(xxwidgets_widget *window, int fullscreen)
{
    HWND handle;
    xxwidgets_win32_widget *native;
    if (!window || window->kind != XXWIDGETS_WINDOW) return XXWIDGETS_INVALID_ARGUMENT;
    handle = (HWND)window->native;
    native = (xxwidgets_win32_widget *)window->platform;
    if (!handle || !native) return XXWIDGETS_PLATFORM_ERROR;
    fullscreen = fullscreen ? 1 : 0;
    if (fullscreen == native->fullscreen) return XXWIDGETS_OK;
    if (fullscreen) {
        MONITORINFO monitor = {sizeof(monitor), {0, 0, 0, 0}, {0, 0, 0, 0}, 0};
        LONG_PTR style = GetWindowLongPtrW(handle, GWL_STYLE);
        native->saved_placement.length = sizeof(native->saved_placement);
        if (!GetWindowPlacement(handle, &native->saved_placement) ||
            !GetMonitorInfoW(MonitorFromWindow(handle, MONITOR_DEFAULTTONEAREST), &monitor))
            return XXWIDGETS_PLATFORM_ERROR;
        native->saved_style = style;
        /* Drop the caption/border/resize frame, keep everything else (WS_VISIBLE,
         * the menu bar). The borderless popup then covers the whole monitor. */
        SetWindowLongPtrW(handle, GWL_STYLE, (style & ~(LONG_PTR)WS_OVERLAPPEDWINDOW) | WS_POPUP);
        native->fullscreen = 1;
        if (!SetWindowPos(handle, HWND_TOP, monitor.rcMonitor.left, monitor.rcMonitor.top,
                          monitor.rcMonitor.right - monitor.rcMonitor.left,
                          monitor.rcMonitor.bottom - monitor.rcMonitor.top,
                          SWP_NOOWNERZORDER | SWP_FRAMECHANGED)) {
            SetWindowLongPtrW(handle, GWL_STYLE, native->saved_style);
            native->fullscreen = 0;
            return XXWIDGETS_PLATFORM_ERROR;
        }
    } else {
        SetWindowLongPtrW(handle, GWL_STYLE, native->saved_style);
        native->fullscreen = 0;
        SetWindowPlacement(handle, &native->saved_placement);
        SetWindowPos(handle, NULL, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOOWNERZORDER | SWP_FRAMECHANGED);
    }
    /* Relayout the window's contents to the new client size, like any resize. */
    win32_window_resized(window, handle, 0);
    PostMessageW(handle, XXWIDGETS_WIN32_RESIZED, 0, 0);
    return XXWIDGETS_OK;
}

static xxwidgets_status win32_set_topmost(xxwidgets_widget *window, int topmost)
{
    HWND native = (HWND)xxwidgets_widget_native_handle(window);
    if (!native) return XXWIDGETS_UNAVAILABLE;
    return SetWindowPos(native, topmost ? HWND_TOPMOST : HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE) ? XXWIDGETS_OK : XXWIDGETS_PLATFORM_ERROR;
}

const xxwidgets_backend_ops xxwidgets_native_ops = {"WinAPI",
                                                    win32_init,
                                                    win32_shutdown,
                                                    win32_poll,
                                                    win32_create,
                                                    win32_destroy,
                                                    win32_sync,
                                                    win32_read_text,
                                                    win32_read_value,
                                                    win32_focus,
                                                    win32_modal_owner,
                                                    win32_about_content,
                                                    win32_copy_text,
                                                    win32_apply_fonts,
                                                    win32_choose_font,
                                                    win32_preview_font,
                                                    win32_font_options_layout,
                                                    win32_optimization_options_layout,
                                                    win32_choose_file,
                                                    win32_has_focus,
                                                    win32_accept_file_drops,
                                                    win32_hexview_page_rows,
                                                    win32_paste_text,
                                                    win32_hexview_font,
                                                    win32_window_menu,
                                                    win32_about_rich_content,
                                                    NULL, /* translation_changed */
                                                    win32_set_tooltip,
                                                    win32_metrics,
                                                    win32_measure,
                                                    win32_place,
                                                    win32_native_frame,
                                                    win32_set_minimum_frame,
                                                    win32_supports_kind,
                                                    win32_set_icon,
                                                    win32_begin_update,
                                                    win32_end_update,
                                                    win32_display_capture,
                                                    1,
                                                    win32_popup_menu,
                                                    win32_set_fullscreen,
                                                    win32_set_topmost,
                                                    win32_set_color_scheme};
