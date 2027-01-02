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

#include "../xxwidgets_debugger_columns.h"
#include "xxwidgets_internal.h"
#include "../die_engine/xxwidgets_die_signature_edit_internal.h"
#include "../codeview/xxwidgets_codeview_internal.h"

#include <gtk/gtk.h>
#include <xxwidgets/xxwidgets_gtk_shortcut.h>
#include <xxwidgets/debugger/xxwidgets_debugger_number.h>
#include <xxwidgets/xxwidgets_debugger_arch.h>
#include <math.h>
#include <limits.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

/* Style classes: GRID_CLASS marks a window's cell container, CELL_CLASS the
 * one-row controls placed on it, so GRID_CSS reaches nothing else (file
 * choosers, tree headers and popups keep the theme untouched). */
#define GRID_CLASS "xxwidgets-grid"
#define CELL_CLASS "xxwidgets-cell"
/* Pixels left free between vertically adjacent cells (half above, half below
 * each control), so stacked entries and buttons do not touch. */
#define GRID_ROW_GAP 2
/* The copyable text dialog: rows around its text (one above, the button rows
 * below), and the smallest size that keeps "Copy all" and Close apart. */
#define ABOUT_TEXT_SPARE_ROWS 5
#define ABOUT_TEXT_MIN_COLUMNS 40
#define ABOUT_TEXT_MIN_ROWS 10
/* How much wider than the theme font's a font's text runs is measured on
 * these letters, as in the Win32 backend (win32_cell_sample). */
#define CELL_SAMPLE "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz"
/* The cells grow with the Controls font only as far as a dialog this many
 * cells large still fits the primary work area, as on Win32
 * (XXWIDGETS_WIN32_FIT_COLUMNS and _ROWS). */
#define FIT_COLUMNS 120
#define FIT_ROWS 35

/* Themes give buttons, entries and combos a min-height meant for box layouts
 * (30-34 px), taller than a text cell. Only that floor is dropped: each theme
 * keeps its own vertical padding, borders and colors, and the cell height is
 * then measured from the trimmed controls (measure_control_height). The
 * horizontal padding of buttons is narrowed because the grid, not the label,
 * decides a button's width; the label stays centered either way. The combo's
 * cell view already pads its text by 2 px above and below. Selector node
 * names and min-height need GTK 3.20, so older GTK skips this sheet and the
 * measurement simply sees the untrimmed controls. */
static const char GRID_CSS[] = "." GRID_CLASS " > button." CELL_CLASS
                               ","
                               "." GRID_CLASS " > entry." CELL_CLASS
                               ","
                               "." GRID_CLASS " > combobox." CELL_CLASS
                               " > box > button.combo { min-height: 0; }\n"
                               "." GRID_CLASS " > button." CELL_CLASS
                               " { padding-left: 4px; padding-right: 4px; }\n"
                               /* An icon-only button (gtk_set_icon) fits Qt's 24 px
                                * Recent files button: themes give image buttons a
                                * min-width that would override its frame. */
                               "." GRID_CLASS " > button." CELL_CLASS
                               ".image-button"
                               " { min-width: 0; padding-left: 3px; padding-right: 3px; }\n"
                               "." GRID_CLASS " > combobox." CELL_CLASS " > box > button.combo { padding-top: 0; padding-bottom: 0; }\n";

typedef struct gtk_app_state {
    int cell_width;
    int cell_height;
    int base_cell_width; /* From the font; grid_fit widens at most to 1.5x. */
    int fitted;
    guint fit_source;
    gboolean theme_changed;
    /* The theme font's cell (before grid_fit), line height and width of
     * CELL_SAMPLE: a Controls font's cell is measured against them
     * (gtk_cell_size). grid_fit widened the cell from fit_from to fit_to
     * pixels (0 until it ran); a later font keeps that proportion. */
    int theme_cell_width, theme_cell_height, theme_line_height, theme_sample_width;
    int fit_from, fit_to;
    int cap_cell_width;  /* With a Controls font: the widest cell grid_fit may make; 0 otherwise. */
    guint resize_source; /* Reports RESIZE after the cells changed (cells_resized). */
    PangoFontDescription *fonts[XXWIDGETS_FONT_ROLE_COUNT];
    /* One stylesheet per role, attached to every control of that role. */
    GtkCssProvider *font_css[XXWIDGETS_FONT_ROLE_COUNT];
    /* Measured placement (gtk_metrics): the natural height of an untrimmed
     * one-row control and of a caption label in the Controls font; 0 until
     * measured, cleared when the fonts change. */
    int control_height, label_height;
} gtk_app_state;

typedef struct gtk_widget_state {
    GtkWidget *root;       /* Scrolled container for a list, otherwise the control. */
    GtkWidget *filters[9]; /* Tables: a filter entry above each column. */
    GtkWidget *content;    /* A window's GtkLayout. */
    GtkWidget *content_box, *menu_bar;
    int menu_height;
    int frame_width, frame_height; /* WINDOW: last configured client size. */
    gulong options_key_handler; /* WINDOW: active modal key binding, or zero. */
    int fit_position;              /* WINDOW: the next resize is ours; keep the frame on screen. Counts
                                    * the resizes it held for, until the window reached its minimum. */
    int configuring;               /* WINDOW: inside its configure-event, whose sizes can be stale. */
    int min_width, min_height;     /* WINDOW: content size request last applied. */
    void *monitor;                 /* WINDOW: GdkMonitor the minimum was clamped to (GTK 3.22+). */
    GtkWidget *browser_scroll, *browser_address, *browser_up;
    size_t rendered_items;
    uint64_t rendered_hex_revision;
    int memory_map_compact;
    int disasm_bytes_natural, disasm_bytes_minimum, disasm_bytes_auto;
    int browser_value; /* ARCHIVEBROWSER: widget->value the view last agreed with. */
    int scroll_selection;
    int follow_tail; /* LISTBOX: the view is at its end, so it stays there. */
    xxwidgets_rect applied_rect;
    int has_rect;
    GtkWidget *combo_box, *combo_scroll;
    uint64_t combo_revision;
    int combo_initialized;
    GtkTreeIter *tree_iters;
    size_t tree_count;
    uint64_t tree_content_revision;
    int tree_collapsing, tree_before_collapse;
    /* Lazy tree source: an idle fetch of tree_load_node's children, queued by
     * test-expand-row for the content revision it saw. */
    guint tree_load_source;
    int tree_load_node;
    uint64_t tree_load_revision;
    GtkWidget *about_text;  /* Owned by the window's content container. */
    GtkWidget *about_image; /* Owned by the window's content container; NULL without an image. */
    int about_resizable;    /* WINDOW: the copyable text dialog, whose text follows the window size. */
    int about_text_x;       /* WINDOW: left edge of the about text, in pixels. */
    int resize_pending;     /* WINDOW: the cells changed; RESIZE is still to be reported. */
    PangoFontDescription *preview_font;
    GtkCssProvider *preview_css;
    PangoFontDescription *listing_font;
    GtkCssProvider *listing_font_css;
    GtkWidget *hex_scroll, *hex_overview;
    int hex_overview_dragging;
    int has_preview;
    GtkAdjustment *die_vertical, *die_horizontal; /* Owned by native scrollbars. */
    GtkIMContext *die_im;
    GtkIMContext *display_im;
    GObject *display_grab;
    GtkWidget *die_menu; /* The right-click menu, made on first use (gtk_die_menu). */
    int die_adjusting, die_dragging, die_cell_width, die_cell_height, die_gutter;
    size_t die_rows, die_columns;
    int bold_applied;                /* LABEL / VALUE: the bold attribute last applied. */
    int client_width, client_height; /* WINDOW with a frame: content size last reported by RESIZE. */
} gtk_widget_state;

/* Custom-drawn views need the computed RGBA value for their palette and
 * alpha fallback. The boxed color belongs to the property value. */
static GdkRGBA gtk_palette_background(GtkStyleContext *context, GtkStateFlags flags)
{
    GValue property = G_VALUE_INIT;
    gtk_style_context_get_property(context, GTK_STYLE_PROPERTY_BACKGROUND_COLOR, flags, &property);
    const GdkRGBA *color = G_VALUE_HOLDS(&property, GDK_TYPE_RGBA) ? g_value_get_boxed(&property) : NULL;
    GdkRGBA result = color ? *color : (GdkRGBA){0, 0, 0, 0};
    g_value_unset(&property);
    return result;
}

/* Keep the full-file map outside the scrolling content. The adjacent native
 * scrollbar shares the tree's adjustment, so the map itself never scrolls. */
static gboolean gtk_hex_overview_draw(GtkWidget *native, cairo_t *cr, gpointer data)
{
    xxwidgets_widget *widget = data;
    GtkStyleContext *context = gtk_widget_get_style_context(native);
    GtkAllocation allocation;
    GdkRGBA background;
    gtk_widget_get_allocation(native, &allocation);
    background = gtk_palette_background(context, GTK_STATE_FLAG_NORMAL);
    if (background.alpha < 0.1) background = (GdkRGBA){0.88, 0.88, 0.88, 1.0};
    gdk_cairo_set_source_rgba(cr, &background);
    cairo_paint(cr);
    if (allocation.width > 0 && allocation.height > 0) {
        for (int row = 0; row < allocation.height; ++row) {
            uint32_t rgb;
            if (!xxwidgets_hexview_overview_color(widget, (size_t)row, (size_t)allocation.height, &rgb)) continue;
            cairo_set_source_rgb(cr, ((rgb >> 16) & 255) / 255.0, ((rgb >> 8) & 255) / 255.0, (rgb & 255) / 255.0);
            cairo_rectangle(cr, 1, row, allocation.width > 2 ? allocation.width - 2 : allocation.width, 1);
            cairo_fill(cr);
        }
        cairo_set_source_rgba(cr, 0.5, 0.5, 0.5, 0.35);
        cairo_rectangle(cr, 0, 0, 1, allocation.height);
        cairo_rectangle(cr, allocation.width - 1, 0, 1, allocation.height);
        cairo_fill(cr);
    }
    return TRUE;
}

static void gtk_hex_overview_activate(xxwidgets_widget *widget, double y)
{
    gtk_widget_state *state = widget->platform;
    int height = gtk_widget_get_allocated_height(state->hex_overview);
    if (height <= 0 || !xxwidgets_focusable(widget) || widget->app->syncing) return;
    size_t row = y <= 0 ? 0 : y >= height ? (size_t)height - 1 : (size_t)y;
    (void)xxwidgets_hexview_overview_activate(widget, row, (size_t)height);
    gtk_widget_grab_focus(GTK_WIDGET(widget->native));
}

static gboolean gtk_hex_overview_pointer(GtkWidget *native, GdkEventButton *event, gpointer data)
{
    xxwidgets_widget *widget = data;
    gtk_widget_state *state = widget->platform;
    if (event->button != 1) return FALSE;
    if (event->type == GDK_BUTTON_RELEASE) {
        if (state->hex_overview_dragging) {
            state->hex_overview_dragging = 0;
            gtk_grab_remove(native);
        }
        return TRUE;
    }
    if (!xxwidgets_focusable(widget) || widget->app->syncing) return FALSE;
    state->hex_overview_dragging = 1;
    gtk_grab_add(native);
    gtk_hex_overview_activate(widget, event->y);
    return TRUE;
}

static gboolean gtk_hex_overview_motion(GtkWidget *native, GdkEventMotion *event, gpointer data)
{
    xxwidgets_widget *widget = data;
    gtk_widget_state *state = widget->platform;
    if (!state->hex_overview_dragging) return FALSE;
    if (!(event->state & GDK_BUTTON1_MASK)) {
        state->hex_overview_dragging = 0;
        gtk_grab_remove(native);
        return FALSE;
    }
    gtk_hex_overview_activate(widget, event->y);
    return TRUE;
}

static gboolean gtk_hex_overview_grab_broken(GtkWidget *native, GdkEventGrabBroken *event, gpointer data)
{
    gtk_widget_state *state = ((xxwidgets_widget *)data)->platform;
    (void)event;
    if (state && state->hex_overview_dragging) {
        state->hex_overview_dragging = 0;
        gtk_grab_remove(native);
    }
    return FALSE;
}

static PangoFontDescription *gtk_font_description(const xxwidgets_font *font)
{
    PangoFontDescription *description;
    if (!font->family[0] && !font->point_size && !font->bold && !font->italic) return NULL;
    description = pango_font_description_new();
    if (!description) return NULL;
    if (font->family[0]) pango_font_description_set_family(description, font->family);
    if (font->point_size) pango_font_description_set_size(description, (int)font->point_size * PANGO_SCALE);
    pango_font_description_set_weight(description, font->bold ? PANGO_WEIGHT_BOLD : PANGO_WEIGHT_NORMAL);
    pango_font_description_set_style(description, font->italic ? PANGO_STYLE_ITALIC : PANGO_STYLE_NORMAL);
    return description;
}

/* CSS for one font, or an empty sheet to keep the theme's font. GTK CSS fonts
 * are inherited, so a provider on a control's own style context also reaches
 * its label, rows and other children: nothing has to visit them, which kept a
 * long list re-styling every row each time a row was added. */
static gchar *font_css_text(const PangoFontDescription *description)
{
    const char *family;
    GString *css;
    gint size;
    if (!description) return g_strdup("");
    css = g_string_new("* {");
    family = pango_font_description_get_family(description);
    if (family && family[0]) {
        const char *p;
        g_string_append(css, " font-family: \"");
        for (p = family; *p; ++p) {
            if (*p == '"' || *p == '\\') g_string_append_c(css, '\\');
            g_string_append_c(css, *p);
        }
        g_string_append(css, "\";");
    }
    size = pango_font_description_get_size(description);
    if (size > 0) g_string_append_printf(css, " font-size: %dpt;", size / PANGO_SCALE);
    g_string_append_printf(css, " font-weight: %s; font-style: %s; }", pango_font_description_get_weight(description) >= PANGO_WEIGHT_BOLD ? "bold" : "normal",
                           pango_font_description_get_style(description) == PANGO_STYLE_ITALIC ? "italic" : "normal");
    return g_string_free(css, FALSE);
}

static void font_css_load(GtkCssProvider *provider, const PangoFontDescription *description)
{
    gchar *css = font_css_text(description);
    gtk_css_provider_load_from_data(provider, css, -1, NULL);
    g_free(css);
}

static void font_attach(GtkWidget *native, GtkCssProvider *provider, guint priority)
{
    if (native && provider) gtk_style_context_add_provider(gtk_widget_get_style_context(native), GTK_STYLE_PROVIDER(provider), priority);
}

/* Formatted views default to monospace; a role family replaces that default. */
static void row_font_attributes(xxwidgets_widget *widget, GtkWidget *label)
{
    gtk_app_state *app = widget->app->platform;
    gtk_widget_state *state = widget->platform;
    const PangoFontDescription *description = state->has_preview ? state->preview_font : app->fonts[xxwidgets_widget_font_role(widget)];
    PangoAttrList *attributes = NULL;
    if (!description || !pango_font_description_get_family(description)) {
        attributes = pango_attr_list_new();
        pango_attr_list_insert(attributes, pango_attr_family_new("monospace"));
    }
    gtk_label_set_attributes(GTK_LABEL(label), attributes);
    if (attributes) pango_attr_list_unref(attributes);
}

static void rows_font_attributes(xxwidgets_widget *widget)
{
    GList *rows, *row;
    if (widget->kind != XXWIDGETS_ARCHIVEVIEW) return;
    rows = gtk_container_get_children(GTK_CONTAINER(widget->native));
    for (row = rows; row; row = row->next) row_font_attributes(widget, gtk_bin_get_child(GTK_BIN(row->data)));
    g_list_free(rows);
}

/* Once per control: its role's stylesheet, plus the browser's own parts. */
static void fonts_attach(xxwidgets_widget *widget)
{
    gtk_app_state *app = widget->app->platform;
    gtk_widget_state *state = widget->platform;
    GtkCssProvider *role;
    if (widget->kind == XXWIDGETS_WINDOW) return; /* about_content attaches its text */
    /* Debugger listings have their own monospace defaults and independent
     * per-view overrides. The generic table font must not change their size. */
    if (widget->kind == XXWIDGETS_DEBUGGER_STACK || widget->kind == XXWIDGETS_DEBUGGER_REGISTERS) return;
    role = app->font_css[xxwidgets_widget_font_role(widget)];
    font_attach(GTK_WIDGET(widget->native), role, GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
    font_attach(state->combo_box, role, GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
    font_attach(state->browser_address, app->font_css[XXWIDGETS_FONT_TEXT_EDITS], GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
    font_attach(state->browser_up, app->font_css[XXWIDGETS_FONT_CONTROLS], GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
}

static void cells_follow_font(xxwidgets_app *app);
static gboolean grid_fit(gpointer data);

static xxwidgets_status gtk_apply_fonts(xxwidgets_app *app, const xxwidgets_font_options *options)
{
    gtk_app_state *state = app->platform;
    PangoFontDescription *fonts[XXWIDGETS_FONT_ROLE_COUNT] = {0};
    size_t role;
    for (role = 0; role < XXWIDGETS_FONT_ROLE_COUNT; ++role) {
        const xxwidgets_font *font = &options->fonts[role];
        fonts[role] = gtk_font_description(font);
        if (!fonts[role] && (font->family[0] || font->point_size || font->bold || font->italic)) {
            for (size_t i = 0; i < role; ++i)
                if (fonts[i]) pango_font_description_free(fonts[i]);
            return XXWIDGETS_OUT_OF_MEMORY;
        }
    }
    for (role = 0; role < XXWIDGETS_FONT_ROLE_COUNT; ++role) {
        PangoFontDescription *previous = state->fonts[role];
        state->fonts[role] = fonts[role];
        if (previous) pango_font_description_free(previous);
        if (state->font_css[role]) font_css_load(state->font_css[role], fonts[role]);
    }
    for (xxwidgets_widget *widget = app->widgets; widget; widget = widget->next)
        if (widget->platform && widget->native) {
            rows_font_attributes(widget);
            if (xxwidgets_codeview_kind(widget)) gtk_widget_queue_resize(GTK_WIDGET(widget->native));
        }
    /* The frame metrics are measured again in the new font (gtk_metrics). */
    state->control_height = state->label_height = 0;
    /* The cells follow the Controls font; existing windows take the new ones. */
    cells_follow_font(app);
    return XXWIDGETS_OK;
}

static xxwidgets_status gtk_preview_font(xxwidgets_widget *widget, xxwidgets_font_role role, const xxwidgets_font *font)
{
    gtk_widget_state *state = widget->platform;
    PangoFontDescription *description = gtk_font_description(font);
    (void)role;
    if (!description && (font->family[0] || font->point_size || font->bold || font->italic)) return XXWIDGETS_OUT_OF_MEMORY;
    if (state->preview_font) pango_font_description_free(state->preview_font);
    state->preview_font = description;
    state->has_preview = 1;
    if (!state->preview_css) {
        state->preview_css = gtk_css_provider_new();
        font_attach(GTK_WIDGET(widget->native), state->preview_css, GTK_STYLE_PROVIDER_PRIORITY_APPLICATION + 1);
    }
    if (state->preview_css) font_css_load(state->preview_css, description);
    rows_font_attributes(widget);
    if (xxwidgets_codeview_kind(widget)) gtk_widget_queue_resize(GTK_WIDGET(widget->native));
    return XXWIDGETS_OK;
}

static xxwidgets_status gtk_choose_font(xxwidgets_widget *owner, xxwidgets_font_role role, xxwidgets_font *font, int *accepted)
{
    /* One title per role: a role without one falls back to a generic title. */
    static const char *const titles[XXWIDGETS_FONT_ROLE_COUNT] = {XXW_N_("Controls font"),   XXW_N_("Table views font"), XXW_N_("Tree views font"),
                                                                  XXW_N_("Text edits font"), XXW_N_("Hex views font"),   XXW_N_("Disasm views font")};
    const char *title = (int)role >= 0 && (int)role < XXWIDGETS_FONT_ROLE_COUNT && titles[role] ? titles[role] : XXW_N_("Choose font");
    GtkWidget *dialog = gtk_font_chooser_dialog_new(XXW_TR(owner->app, title), GTK_WINDOW(owner->native));
    PangoFontDescription *description = gtk_font_description(font);
    xxwidgets_status status = XXWIDGETS_OK;
    *accepted = 0;
    g_object_ref_sink(dialog);
    gtk_window_set_modal(GTK_WINDOW(dialog), TRUE);
    gtk_window_set_destroy_with_parent(GTK_WINDOW(dialog), TRUE);
    if (description) {
        gtk_font_chooser_set_font_desc(GTK_FONT_CHOOSER(dialog), description);
        pango_font_description_free(description);
    }
    if (gtk_dialog_run(GTK_DIALOG(dialog)) == GTK_RESPONSE_OK) {
        description = gtk_font_chooser_get_font_desc(GTK_FONT_CHOOSER(dialog));
        const char *family = description ? pango_font_description_get_family(description) : NULL;
        int size = description ? pango_font_description_get_size(description) : 0;
        /* GtkFontChooser describes point sizes; the public API uses integers. */
        unsigned int points = size > 0 ? (unsigned int)(size / PANGO_SCALE + (size % PANGO_SCALE >= PANGO_SCALE / 2)) : 0;
        if (!family || strlen(family) >= sizeof(font->family) || points < 4 || points > 96 || pango_font_description_get_size_is_absolute(description))
            status = XXWIDGETS_INVALID_ARGUMENT;
        else {
            xxwidgets_font chosen = {0};
            memcpy(chosen.family, family, strlen(family) + 1);
            chosen.point_size = points;
            chosen.bold = pango_font_description_get_weight(description) >= PANGO_WEIGHT_BOLD;
            chosen.italic = pango_font_description_get_style(description) != PANGO_STYLE_NORMAL;
            if (xxwidgets_font_valid(&chosen)) {
                *font = chosen;
                *accepted = 1;
            } else status = XXWIDGETS_INVALID_ARGUMENT;
        }
        if (description) pango_font_description_free(description);
    }
    gtk_widget_destroy(dialog);
    g_object_unref(dialog);
    return status;
}

static int gtk_hex_cell_width(const xxwidgets_widget *widget)
{
    const gtk_widget_state *state = widget->platform;
    PangoLayout *layout;
    int width;
    if (!state || !widget->native) return 8;
    layout = gtk_widget_create_pango_layout(GTK_WIDGET(widget->native), "0");
    if (state->listing_font) pango_layout_set_font_description(layout, state->listing_font);
    else {
        /* Match the renderer family and inherit the desktop font size. */
        PangoFontDescription *font = pango_font_description_new();
        pango_font_description_set_family(font, "monospace");
        pango_layout_set_font_description(layout, font);
        pango_font_description_free(font);
    }
    pango_layout_get_pixel_size(layout, &width, NULL);
    g_object_unref(layout);
    return width > 0 ? width : 1;
}

static void debugger_fit_columns(xxwidgets_widget *widget, gboolean reset);

static xxwidgets_status gtk_listing_font(xxwidgets_widget *widget, const xxwidgets_font *font)
{
    gtk_widget_state *state = widget->platform;
    xxwidgets_font effective = *font;
    PangoFontDescription *description, *previous;
    GtkCssProvider *provider = state->listing_font_css;
    if (xxwidgets_font_is_monospace(font)) memcpy(effective.family, "Monospace", sizeof("Monospace"));
    description = gtk_font_description(&effective);
    if (!description) return XXWIDGETS_OUT_OF_MEMORY;
    if (!effective.point_size) {
        gchar *name = NULL;
        PangoFontDescription *theme;
        g_object_get(gtk_settings_get_default(), "gtk-font-name", &name, NULL);
        theme = pango_font_description_from_string(name ? name : "Sans 10");
        pango_font_description_set_size(description, theme && pango_font_description_get_size(theme) ? pango_font_description_get_size(theme) : 10 * PANGO_SCALE);
        if (theme) pango_font_description_free(theme);
        g_free(name);
    }
    if (!provider) provider = gtk_css_provider_new();
    if (!provider) {
        pango_font_description_free(description);
        return XXWIDGETS_OUT_OF_MEMORY;
    }
    font_css_load(provider, description);
    if (!state->listing_font_css) font_attach(GTK_WIDGET(widget->native), provider, GTK_STYLE_PROVIDER_PRIORITY_APPLICATION + 2);
    previous = state->listing_font;
    state->listing_font = description;
    state->listing_font_css = provider;
    for (size_t i = 0; i < xxwidgets_tabular_column_count(widget); ++i) {
        GtkTreeViewColumn *column = gtk_tree_view_get_column(GTK_TREE_VIEW(widget->native), (gint)i);
        GList *cells = gtk_cell_layout_get_cells(GTK_CELL_LAYOUT(column));
        for (GList *cell = cells; cell; cell = cell->next) g_object_set(cell->data, "font-desc", description, NULL);
        g_list_free(cells);
        gtk_tree_view_column_queue_resize(column);
        if (widget->kind == XXWIDGETS_HEXVIEW)
            gtk_tree_view_column_set_fixed_width(column, (int)xxwidgets_hexview_column_width(widget, i) * gtk_hex_cell_width(widget));
    }
    if (widget->kind != XXWIDGETS_HEXVIEW) debugger_fit_columns(widget, TRUE);
    if (previous) pango_font_description_free(previous);
    gtk_widget_queue_resize(GTK_WIDGET(widget->native));
    gtk_widget_queue_draw(GTK_WIDGET(widget->native));
    return XXWIDGETS_OK;
}

static int rect_equal(xxwidgets_rect a, xxwidgets_rect b)
{
    return a.x == b.x && a.y == b.y && a.width == b.width && a.height == b.height;
}

static int pixel_rect(xxwidgets_widget *widget, int *x, int *y, int *width, int *height)
{
    gtk_app_state *state = widget->app->platform;
    int64_t px = (int64_t)widget->rect.x * state->cell_width;
    int64_t py = (int64_t)widget->rect.y * state->cell_height;
    int64_t pw = (int64_t)widget->rect.width * state->cell_width;
    int64_t ph = (int64_t)widget->rect.height * state->cell_height;
    if (widget->parent) {
        /* cell_height leaves at least GRID_ROW_GAP above a control's minimum. */
        py += GRID_ROW_GAP / 2;
        ph -= GRID_ROW_GAP;
    }
    if (px < INT_MIN || px > INT_MAX || py < INT_MIN || py > INT_MAX || pw <= 0 || pw > INT_MAX || ph <= 0 || ph > INT_MAX) return 0;
    *x = (int)px;
    *y = (int)py;
    *width = (int)pw;
    *height = (int)ph;
    return 1;
}

static int monitor_workarea(GtkWidget *native, int x, int y, GdkRectangle *area)
{
#if GTK_CHECK_VERSION(3, 22, 0)
    /* A realized window knows its monitor, also where positions are not
     * reported (Wayland); before that, the requested position decides. */
    GdkWindow *window = gtk_widget_get_window(native);
    GdkMonitor *monitor =
        window ? gdk_display_get_monitor_at_window(gtk_widget_get_display(native), window) : gdk_display_get_monitor_at_point(gtk_widget_get_display(native), x, y);
    if (!monitor) return 0;
    gdk_monitor_get_workarea(monitor, area);
#else
    GdkScreen *screen = gtk_widget_get_screen(native);
    gdk_screen_get_monitor_workarea(screen, gdk_screen_get_monitor_at_point(screen, x, y), area);
#endif
    return area->width > 0 && area->height > 0;
}

/* Shrinks and moves a requested window frame into its monitor's work area.
 * The cell rect is left as requested: the configure event that follows
 * reports the fitted size and emits RESIZE, so the application lays out for
 * the size it actually got. */
/* Work area of the monitor at (x, y) and the window manager's frame size;
 * returns 0 when the monitor is unknown. */
static int window_frame_area(xxwidgets_widget *widget, int x, int y, GdkRectangle *area, int *frame_width, int *frame_height)
{
    GtkWidget *native = widget->native;
    GdkWindow *window = gtk_widget_get_window(native);
    /* Room for server-side decorations until the window manager reports them. */
    *frame_width = 16;
    *frame_height = 48;
    if (!monitor_workarea(native, x, y, area)) return 0;
    if (window && gtk_widget_get_mapped(native)) {
        GdkRectangle frame;
        gdk_window_get_frame_extents(window, &frame);
        /* Before the frame exists the extents equal the client: keep the guess. */
        if (frame.width > gdk_window_get_width(window) || frame.height > gdk_window_get_height(window)) {
            *frame_width = frame.width - gdk_window_get_width(window);
            *frame_height = frame.height - gdk_window_get_height(window);
        }
    }
    return 1;
}

/* Moves a frame of the given client size into its monitor's work area. */
static void window_fit_position(xxwidgets_widget *widget, int *x, int *y, int width, int height)
{
    GdkRectangle area;
    int frame_width, frame_height;
    if (!window_frame_area(widget, *x, *y, &area, &frame_width, &frame_height)) return;
    if (*x > area.x + area.width - frame_width - width) *x = area.x + area.width - frame_width - width;
    if (*y > area.y + area.height - frame_height - height) *y = area.y + area.height - frame_height - height;
    if (*x < area.x) *x = area.x;
    if (*y < area.y) *y = area.y;
}

static void window_fit_workarea(xxwidgets_widget *widget, int *x, int *y, int *width, int *height)
{
    gtk_app_state *app = widget->app->platform;
    GdkRectangle area;
    int frame_width, frame_height, max_width, max_height;
    if (!window_frame_area(widget, *x, *y, &area, &frame_width, &frame_height)) return;
    max_width = (area.width - frame_width) / app->cell_width * app->cell_width;
    max_height = (area.height - frame_height) / app->cell_height * app->cell_height;
    if (max_width > 0 && *width > max_width) *width = max_width;
    if (max_height > 0 && *height > max_height) *height = max_height;
    window_fit_position(widget, x, y, *width, *height);
}

/* The content GtkLayout reports no minimum of its own, so this request alone
 * sets how far the user can shrink the window: a fixed-size window's own size,
 * the minimum the application set, or else the cell bounding box of the
 * children, which is what GtkFixed enforced for dialogs that never re-lay
 * out. Native control sizes never feed it, so the window cannot grow itself. */
static void window_update_minimum(xxwidgets_widget *window)
{
    gtk_app_state *app = window->app->platform;
    gtk_widget_state *state = window->platform;
    int64_t columns = 0, rows = 0, width, height, frame_width = 0, frame_height = 0;
    int framed = window->min_frame_width > 0 || window->min_frame_height > 0;
    if (!state || !state->content) return;
    if (!gtk_window_get_resizable(GTK_WINDOW(window->native))) {
        columns = window->rect.width;
        rows = window->rect.height;
    } else if (window->has_minimum || framed) {
        /* xxwidgets_window_set_minimum_size in cells, set_minimum_frame in
         * pixels: the larger of the two. */
        if (window->has_minimum) {
            columns = window->min_columns;
            rows = window->min_rows;
        }
        frame_width = window->min_frame_width;
        frame_height = window->min_frame_height;
    } else if (state->about_resizable) {
        /* Its buttons follow the bottom and right edges: the children's
         * bounding box would grow with every resize. */
        columns = ABOUT_TEXT_MIN_COLUMNS;
        rows = ABOUT_TEXT_MIN_ROWS;
    } else {
        xxwidgets_widget *child;
        for (child = window->app->widgets; child; child = child->next)
            if (child->parent == window && child->visible) {
                if (child->has_frame) {
                    /* Placed in pixels (gtk_place). */
                    if (child->frame.x + child->frame.width > frame_width) frame_width = child->frame.x + child->frame.width;
                    if (child->frame.y + child->frame.height > frame_height) frame_height = child->frame.y + child->frame.height;
                    continue;
                }
                if (child->rect.x + child->rect.width > columns) columns = child->rect.x + child->rect.width;
                if (child->rect.y + child->rect.height > rows) rows = child->rect.y + child->rect.height;
            }
    }
    width = columns * app->cell_width;
    height = rows * app->cell_height;
    if (frame_width > width) width = frame_width;
    if (frame_height > height) height = frame_height;
    {
        /* A minimum taller or wider than the work area would push the frame
         * off a small screen; the layout's last rows are cut off instead. */
        GdkRectangle area;
        int x = 0, y = 0, frame_width, frame_height;
        gtk_window_get_position(GTK_WINDOW(window->native), &x, &y);
        if (window_frame_area(window, x, y, &area, &frame_width, &frame_height)) {
            if (width > area.width - frame_width) width = area.width - frame_width;
            if (height > area.height - frame_height - state->menu_height) height = area.height - frame_height - state->menu_height;
            if (width < 0) width = 0;
            if (height < 0) height = 0;
        }
    }
    if (width > INT_MAX) width = INT_MAX;
    if (height > INT_MAX) height = INT_MAX;
    if (width == state->min_width && height == state->min_height) return;
    {
        /* A larger minimum grows the window: that resize is ours to fit. */
        int current_width = 0, current_height = 0;
        gtk_window_get_size(GTK_WINDOW(window->native), &current_width, &current_height);
        if (width > current_width || height > current_height) {
            GdkWindow *gdk_window = gtk_widget_get_window(window->native);
            GdkRectangle frame = {0, 0, 0, 0};
            state->fit_position = 1;
            if (gdk_window && gtk_widget_get_mapped(window->native)) gdk_window_get_frame_extents(gdk_window, &frame);
            /* Fit the grown frame now too: the configure event that checks it
             * can come after another size change has used up the flag. Only
             * once the window manager has placed and framed the window (it
             * was configured since it mapped, and the frame is larger than
             * the client); until then position and frame are guesses. Not
             * from within a configure event: GDK may still report the size
             * of an earlier map there, and the flag fits the next one. */
            if (gdk_window && !state->configuring && state->frame_width > 0 && frame.width > gdk_window_get_width(gdk_window)) {
                int x, y, fitted_x, fitted_y;
                gtk_window_get_position(GTK_WINDOW(window->native), &x, &y);
                fitted_x = x;
                fitted_y = y;
                window_fit_position(window, &fitted_x, &fitted_y, width > current_width ? (int)width : current_width,
                                    height > current_height ? (int)height : current_height);
                if (fitted_x != x || fitted_y != y) gtk_window_move(GTK_WINDOW(window->native), fitted_x, fitted_y);
            }
        }
    }
    state->min_width = (int)width;
    state->min_height = (int)height;
    gtk_widget_set_size_request(state->content, (int)width, (int)height);
}

/* The first label inside a button's child, at most depth containers down. */
static GtkWidget *nested_label(GtkWidget *widget, int depth)
{
    GList *children, *child;
    GtkWidget *found = NULL;
    if (!widget || GTK_IS_LABEL(widget)) return widget;
    if (depth <= 0 || !GTK_IS_CONTAINER(widget)) return NULL;
    children = gtk_container_get_children(GTK_CONTAINER(widget));
    for (child = children; child && !found; child = child->next) found = nested_label(child->data, depth - 1);
    g_list_free(children);
    return found;
}

static GtkLabel *control_label(GtkWidget *native)
{
    GtkWidget *label = GTK_IS_LABEL(native) ? native : GTK_IS_BIN(native) ? gtk_bin_get_child(GTK_BIN(native)) : NULL;
    /* A button with an image (gtk_button_set_image) holds a box (or an
     * alignment around one) with the image and the label; an icon-only one
     * has no label at all. */
    if (label && !GTK_IS_LABEL(label)) label = nested_label(label, 3);
    return label && GTK_IS_LABEL(label) ? GTK_LABEL(label) : NULL;
}

/* A BUTTON showing only its icon (XXWIDGETS_ICON_ONLY): its text is then the
 * accessible name and the tooltip. */
static int icon_only(const xxwidgets_widget *widget)
{
    return widget && widget->kind == XXWIDGETS_BUTTON && widget->icon_rgba && (widget->icon_flags & XXWIDGETS_ICON_ONLY);
}

/* A label that its cells cut short shows the whole text as its tooltip, and
 * then the tooltip the program set (gtk_set_tooltip) on the next line. An
 * uncut label leaves that tooltip to GTK's default handler. */
static gboolean ellipsis_tooltip(GtkWidget *native, gint x, gint y, gboolean keyboard, GtkTooltip *tooltip, gpointer data)
{
    GtkLabel *label = control_label(native);
    xxwidgets_widget *owner = g_object_get_data(G_OBJECT(native), "xxwidgets-widget");
    gchar *extra;
    (void)x;
    (void)y;
    (void)keyboard;
    (void)data;
    if (icon_only(owner) && owner->text[0]) {
        /* The hidden text first, then the program's tooltip unless it repeats it. */
        extra = gtk_widget_get_tooltip_text(native);
        if (extra && strcmp(extra, owner->text)) {
            gchar *both = g_strconcat(owner->text, "\n", extra, NULL);
            gtk_tooltip_set_text(tooltip, both);
            g_free(both);
        } else gtk_tooltip_set_text(tooltip, owner->text);
        g_free(extra);
        return TRUE;
    }
    if (!label || !pango_layout_is_ellipsized(gtk_label_get_layout(label))) return FALSE;
    extra = gtk_widget_get_tooltip_text(native);
    if (extra) {
        gchar *both = g_strconcat(gtk_label_get_text(label), "\n", extra, NULL);
        gtk_tooltip_set_text(tooltip, both);
        g_free(both);
        g_free(extra);
    } else gtk_tooltip_set_text(tooltip, gtk_label_get_text(label));
    return TRUE;
}

/* Button labels are created lazily by gtk_button_set_label. Ellipsizing caps
 * the control's minimum width, so text that cannot fit its cells is cut with
 * an ellipsis inside the control instead of widening it over its neighbors. */
static void ellipsize_control_label(GtkWidget *native)
{
    GtkLabel *label = control_label(native);
    if (label && GTK_WIDGET(label) != native) gtk_label_set_ellipsize(label, PANGO_ELLIPSIZE_END);
}

/* Prepares a one-row grid control: CSS class, and minimum widths that the
 * text or the toolkit's defaults would otherwise impose beyond its cells. */
static void cell_control(GtkWidget *native)
{
    gtk_style_context_add_class(gtk_widget_get_style_context(native), CELL_CLASS);
    if (GTK_IS_ENTRY(native)) gtk_entry_set_width_chars(GTK_ENTRY(native), 1);
    if (GTK_IS_COMBO_BOX(native)) {
        GList *cells = gtk_cell_layout_get_cells(GTK_CELL_LAYOUT(native));
        for (GList *cell = cells; cell; cell = cell->next)
            if (GTK_IS_CELL_RENDERER_TEXT(cell->data)) g_object_set(cell->data, "ellipsize", PANGO_ELLIPSIZE_END, NULL);
        g_list_free(cells);
    }
    if (GTK_IS_BUTTON(native)) {
        ellipsize_control_label(native);
        gtk_widget_set_has_tooltip(native, TRUE);
        g_signal_connect(native, "query-tooltip", G_CALLBACK(ellipsis_tooltip), NULL);
    }
}

/* Tallest minimum height among the one-row controls as GRID_CSS leaves them,
 * measured on an unshown window so theme rules apply as on a real one. */
static int measure_control_height(void)
{
    GtkWidget *window = gtk_window_new(GTK_WINDOW_TOPLEVEL), *grid = gtk_layout_new(NULL, NULL);
    GtkWidget *controls[5];
    int height = 0;
    size_t i;
    gtk_style_context_add_class(gtk_widget_get_style_context(grid), GRID_CLASS);
    gtk_container_add(GTK_CONTAINER(window), grid);
    controls[0] = gtk_button_new_with_label("Mg");
    controls[1] = gtk_entry_new();
    controls[2] = gtk_combo_box_text_new();
    gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(controls[2]), "Mg");
    gtk_combo_box_set_active(GTK_COMBO_BOX(controls[2]), 0);
    controls[3] = gtk_menu_button_new();
    gtk_button_set_label(GTK_BUTTON(controls[3]), "Mg \xe2\x96\xbe");
    controls[4] = gtk_check_button_new_with_label("Mg");
    for (i = 0; i < sizeof(controls) / sizeof(controls[0]); ++i) {
        int minimum = 0, natural = 0;
        cell_control(controls[i]);
        gtk_layout_put(GTK_LAYOUT(grid), controls[i], 0, 0);
        /* Hidden widgets measure as 0 x 0. */
        gtk_widget_show(controls[i]);
        gtk_widget_get_preferred_height(controls[i], &minimum, &natural);
        if (minimum > height) height = minimum;
    }
    gtk_widget_destroy(window);
    return height;
}

/* Measured placement metrics (spec 3.1, the H and L of the size rules): the
 * natural height of a button, entry and combo box as the theme draws them
 * outside the cell grid (about 34 px with Adwaita), and of a caption label,
 * both in the Controls font. Framed controls keep GRID_CSS's dropped floor,
 * so a frame this tall is always honoured. */
static void measure_frame_metrics(gtk_app_state *state)
{
    GtkWidget *window = gtk_window_new(GTK_WINDOW_TOPLEVEL), *box = gtk_layout_new(NULL, NULL);
    GtkWidget *controls[4];
    int control = 0, label = 0;
    size_t i;
    gtk_container_add(GTK_CONTAINER(window), box);
    controls[0] = gtk_button_new_with_label("Mg");
    controls[1] = gtk_entry_new();
    controls[2] = gtk_combo_box_text_new();
    gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(controls[2]), "Mg");
    gtk_combo_box_set_active(GTK_COMBO_BOX(controls[2]), 0);
    controls[3] = gtk_label_new("Mg");
    for (i = 0; i < sizeof(controls) / sizeof(controls[0]); ++i) {
        int minimum = 0, natural = 0;
        font_attach(controls[i], state->font_css[XXWIDGETS_FONT_CONTROLS], GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
        gtk_layout_put(GTK_LAYOUT(box), controls[i], 0, 0);
        gtk_widget_show(controls[i]);
        gtk_widget_get_preferred_height(controls[i], &minimum, &natural);
        if (natural < minimum) natural = minimum;
        if (i == 3) label = natural;
        else if (natural > control) control = natural;
    }
    gtk_widget_destroy(window);
    state->control_height = control > 0 ? control : state->cell_height - GRID_ROW_GAP;
    state->label_height = label > 0 ? label : state->theme_line_height;
    if (state->control_height < 1) state->control_height = 1;
    if (state->label_height < 1) state->label_height = 1;
}

static void apply_geometry(xxwidgets_widget *widget, int x, int y, int width, int height);

/* The copyable text dialog keeps its text between the top row and the button
 * rows. Its buttons keep their distance from the bottom edge, those in the
 * right half also from the right edge; a RESIZE handler may still move them. */
static void about_text_layout(xxwidgets_widget *window, int old_columns, int old_rows)
{
    gtk_app_state *app = window->app->platform;
    gtk_widget_state *state = window->platform;
    GtkWidget *scroll = state->about_text ? gtk_widget_get_parent(state->about_text) : NULL;
    int width = window->rect.width * app->cell_width - state->about_text_x - 2 * app->cell_width;
    int height = (window->rect.height - ABOUT_TEXT_SPARE_ROWS) * app->cell_height;
    xxwidgets_widget *child;
    if (scroll) gtk_widget_set_size_request(scroll, width > 1 ? width : 1, height > 1 ? height : 1);
    for (child = window->app->widgets; child; child = child->next) {
        xxwidgets_rect rect;
        int x, y, pixel_width, pixel_height;
        if (child->parent != window || child->kind != XXWIDGETS_BUTTON || !child->platform || child->has_frame) continue;
        rect = child->rect;
        rect.y += window->rect.height - old_rows;
        if (2 * rect.x >= old_columns) rect.x += window->rect.width - old_columns;
        if (rect.x < 0) rect.x = 0;
        if (rect.y < 0) rect.y = 0;
        if (rect_equal(rect, child->rect)) continue;
        child->rect = rect;
        if (pixel_rect(child, &x, &y, &pixel_width, &pixel_height)) apply_geometry(child, x, y, pixel_width, pixel_height);
    }
}

/* The width of CELL_SAMPLE, 0 if it cannot be measured, and the line height
 * (ascent plus descent) in font laid over the theme font, as the role
 * stylesheets apply it; NULL measures the theme font itself. */
static int font_sample_width(const PangoFontDescription *font, int *line_height)
{
    GtkWidget *probe = gtk_label_new(NULL);
    PangoContext *context;
    PangoFontDescription *merged;
    int width = 0;
    *line_height = 0;
    g_object_ref_sink(probe);
    context = gtk_widget_get_pango_context(probe);
    merged = context ? pango_font_description_copy(pango_context_get_font_description(context)) : NULL;
    if (merged) {
        PangoLayout *layout = pango_layout_new(context);
        PangoFontMetrics *metrics;
        if (font) pango_font_description_merge(merged, font, TRUE);
        if (layout) {
            pango_layout_set_font_description(layout, merged);
            pango_layout_set_text(layout, CELL_SAMPLE, -1);
            pango_layout_get_pixel_size(layout, &width, NULL);
            g_object_unref(layout);
        }
        metrics = pango_context_get_metrics(context, merged, pango_context_get_language(context));
        if (metrics) {
            *line_height = PANGO_PIXELS_CEIL(pango_font_metrics_get_ascent(metrics) + pango_font_metrics_get_descent(metrics));
            pango_font_metrics_unref(metrics);
        }
        pango_font_description_free(merged);
    }
    gtk_widget_destroy(probe);
    g_object_unref(probe);
    return width > 0 ? width : 0;
}

/* The primary monitor's work area (Wayland has no primary: the first one). */
static int primary_workarea(GdkRectangle *area)
{
#if GTK_CHECK_VERSION(3, 22, 0)
    GdkDisplay *display = gdk_display_get_default();
    GdkMonitor *monitor = display ? gdk_display_get_primary_monitor(display) : NULL;
    if (!monitor && display && gdk_display_get_n_monitors(display) > 0) monitor = gdk_display_get_monitor(display, 0);
    if (!monitor) return 0;
    gdk_monitor_get_workarea(monitor, area);
#else
    GdkScreen *screen = gdk_screen_get_default();
    if (!screen) return 0;
    gdk_screen_get_monitor_workarea(screen, gdk_screen_get_primary_monitor(screen), area);
#endif
    return area->width > 0 && area->height > 0;
}

/* The cells follow the Controls font, measured as win32_cell_size does: the
 * theme font gives the theme cell, and so does a Controls font whose text is
 * no wider and whose lines are no taller. Another font's cell is the theme
 * cell widened as much as its text runs wider (rounded up from a quarter of
 * a pixel) and taller by as much as its lines are, so a control keeps the
 * theme's padding and border around the larger text. It is never smaller
 * than the theme cell, nor larger than the cell in which a FIT_COLUMNS x
 * FIT_ROWS dialog fits the primary work area (with the frame guessed as in
 * window_frame_area), unless the theme cell already is: a larger font is
 * clipped there, and the dialog's buttons stay on the screen. *cap is that
 * widest cell for grid_fit, 0 for the theme font. */
static void gtk_cell_size(const gtk_app_state *state, int *width, int *height, int *cap)
{
    const PangoFontDescription *font = state->fonts[XXWIDGETS_FONT_CONTROLS];
    GdkRectangle area;
    int line = 0, sample;
    *width = state->theme_cell_width;
    *height = state->theme_cell_height;
    *cap = 0;
    if (!font || state->theme_sample_width <= 0 || (sample = font_sample_width(font, &line)) <= 0) return;
    if (sample > state->theme_sample_width) {
        int64_t widened = ((int64_t)state->theme_cell_width * sample + (int64_t)state->theme_sample_width * 3 / 4) / state->theme_sample_width;
        if (widened > *width) *width = widened > 4096 ? 4096 : (int)widened;
    }
    if (state->theme_line_height > 0 && line > state->theme_line_height) {
        int64_t taller = (int64_t)state->theme_cell_height + line - state->theme_line_height;
        *height = taller > 4096 ? 4096 : (int)taller;
    }
    if (primary_workarea(&area)) {
        int most_width = (area.width - 16) / FIT_COLUMNS, most_height = (area.height - 48) / FIT_ROWS;
        if (most_width < state->theme_cell_width) most_width = state->theme_cell_width;
        if (most_height < state->theme_cell_height) most_height = state->theme_cell_height;
        if (*width > most_width) *width = most_width;
        if (*height > most_height) *height = most_height;
        *cap = most_width;
    }
}

/* Reports RESIZE to the windows cells_follow_font re-laid out, once events
 * run, as the Win32 backend posts XXWIDGETS_WIN32_RESIZED. One window per
 * call: its handler may destroy widgets, or the whole app (whose shutdown
 * then removes this source). */
static gboolean cells_resized(gpointer data)
{
    xxwidgets_app *app = data;
    xxwidgets_widget *widget;
    for (widget = app->widgets; widget; widget = widget->next) {
        gtk_widget_state *state = widget->platform;
        if (widget->kind == XXWIDGETS_WINDOW && state && state->resize_pending) {
            state->resize_pending = 0;
            if (!app->syncing) xxwidgets_emit(widget, XXWIDGETS_EVENT_RESIZE, 0);
            return G_SOURCE_CONTINUE;
        }
    }
    ((gtk_app_state *)app->platform)->resize_source = 0;
    return G_SOURCE_REMOVE;
}

/* After the fonts changed: the cells follow the Controls font (gtk_cell_size),
 * widened in the proportion grid_fit widened the cell it found, within the
 * same cap. As in win32_cells_relayout, every control then takes its rect in
 * the new cells and every window its rect's new size where it is, held to
 * its work area (apply_geometry); the configure event that follows reports a
 * held window's smaller size. Each window reports RESIZE once events run, so
 * a program that places controls in pixels places them again. Before the
 * first fit, grid_fit measures the new font itself. */
static void cells_follow_font(xxwidgets_app *app)
{
    gtk_app_state *state = app->platform;
    xxwidgets_widget *widget;
    int width, height, cap, cell_width;
    gtk_cell_size(state, &width, &height, &cap);
    state->base_cell_width = width;
    state->cap_cell_width = cap;
    cell_width = width;
    if (state->fitted && state->fit_from > 0 && state->fit_to > state->fit_from) {
        int64_t widened = ((int64_t)width * state->fit_to + state->fit_from - 1) / state->fit_from;
        int64_t theme = ((int64_t)state->theme_cell_width * state->fit_to + state->fit_from - 1) / state->fit_from;
        if (cap > 0 && widened > cap) widened = cap;
        if (widened < theme) widened = theme;
        if (widened > 4096) widened = 4096;
        if (widened > cell_width) cell_width = (int)widened;
    }
    if (cell_width == state->cell_width && height == state->cell_height) return;
    state->cell_width = cell_width;
    state->cell_height = height;
    for (widget = app->widgets; widget; widget = widget->next) {
        int x, y, pixel_width, pixel_height;
        if (!widget->platform || !widget->native || (widget->parent && (!widget->parent->platform || !((gtk_widget_state *)widget->parent->platform)->content))) continue;
        /* Placed in pixels (gtk_place): the program lays it out again on the
         * RESIZE reported below. */
        if (widget->has_frame) continue;
        if (widget->kind == XXWIDGETS_WINDOW && gtk_widget_get_mapped(GTK_WIDGET(widget->native)) && gtk_window_is_maximized(GTK_WINDOW(widget->native))) {
            /* A maximized window keeps its frame, as on Win32, and no
             * configure event follows: its rect becomes what that frame
             * holds in the new cells, never less than its minimum. */
            gtk_widget_state *native = widget->platform;
            int columns, rows;
            gtk_window_get_size(GTK_WINDOW(widget->native), &pixel_width, &pixel_height);
            columns = pixel_width / cell_width;
            rows = (pixel_height - native->menu_height) / height;
            if (widget->has_minimum) {
                if (columns < widget->min_columns) columns = widget->min_columns;
                if (rows < widget->min_rows) rows = widget->min_rows;
            }
            if (columns > 0 && rows > 0) {
                widget->rect.width = columns;
                widget->rect.height = rows;
                native->applied_rect = widget->rect;
            }
            continue;
        }
        if (pixel_rect(widget, &x, &y, &pixel_width, &pixel_height)) apply_geometry(widget, x, y, pixel_width, pixel_height);
    }
    for (widget = app->widgets; widget; widget = widget->next) {
        gtk_widget_state *native = widget->platform;
        if (!native || !widget->native) continue;
        if (widget->kind == XXWIDGETS_CHECKCOMBOBOX && native->combo_scroll)
            gtk_widget_set_size_request(native->combo_scroll, 24 * cell_width, (int)(widget->item_count < 10 ? widget->item_count : 10) * height + 8);
        if (widget->kind != XXWIDGETS_WINDOW || !native->content) continue;
        if (native->about_text) {
            /* gtk_about_content placed the text, and the image, in cells. */
            GtkWidget *scroll = gtk_widget_get_parent(native->about_text);
            int padding = 2 * cell_width;
            native->about_text_x = native->about_image ? 12 * cell_width + 2 * padding : padding;
            if (scroll && gtk_widget_get_parent(scroll) == native->content) {
                gtk_layout_move(GTK_LAYOUT(native->content), scroll, native->about_text_x, height);
                if (!native->about_resizable) gtk_widget_set_size_request(scroll, widget->rect.width * cell_width - native->about_text_x - padding, 17 * height);
            }
            if (native->about_image && gtk_widget_get_parent(native->about_image) == native->content)
                gtk_layout_move(GTK_LAYOUT(native->content), native->about_image, padding, height);
            if (native->about_resizable) about_text_layout(widget, widget->rect.width, widget->rect.height);
        }
        native->min_width = native->min_height = -1;
        window_update_minimum(widget);
        native->resize_pending = 1;
    }
    /* The proportion above is a first guess: a button's padding is pixels,
     * not a share of the font. Measure the buttons again in the new font, as
     * at start, before the RESIZE below (grid_fit only widens, within its cap). */
    if (state->fitted && !state->fit_source) state->fit_source = g_idle_add_full(G_PRIORITY_HIGH_IDLE, grid_fit, app, NULL);
    if (!state->resize_source) state->resize_source = g_idle_add(cells_resized, app);
}

static gboolean window_close(GtkWidget *native, GdkEvent *event, gpointer data)
{
    xxwidgets_widget *widget = data;
    (void)native;
    (void)event;
    if (!widget->app->syncing) xxwidgets_emit(widget, XXWIDGETS_EVENT_CLOSE, 0);
    /* The handler may hide the window or quit. Destruction belongs to the core. */
    return TRUE;
}

static gboolean window_configure(GtkWidget *native, GdkEventConfigure *event, gpointer data)
{
    xxwidgets_widget *widget = data;
    gtk_app_state *app_state = widget->app->platform;
    gtk_widget_state *state = widget->platform;
    /* The event's size includes client-side decorations (the shadows and title
     * bar GTK draws itself on Wayland or without a window manager); the
     * window's size is its content alone. */
    int content_width = event->width, content_height = event->height;
    int width, height;
    if (gtk_widget_get_mapped(native)) gtk_window_get_size(GTK_WINDOW(native), &content_width, &content_height);
    /* Round down: a layout for the rounded-up count would overhang the edge. */
    width = content_width / app_state->cell_width;
    height = (content_height - state->menu_height) / app_state->cell_height;
    if ((event->width != state->frame_width || event->height != state->frame_height) && gtk_widget_get_mapped(native)) {
        /* A size change the toolkit caused (the first map, its minimum, a wider
         * grid) must not push the window off its monitor. Resizes and moves by
         * the user are theirs and are left alone. */
        if (state->fit_position) {
            int x, y, fitted_x, fitted_y;
            gtk_window_get_position(GTK_WINDOW(native), &x, &y);
            fitted_x = x;
            fitted_y = y;
            window_fit_position(widget, &fitted_x, &fitted_y, event->width, event->height);
            if (fitted_x != x || fitted_y != y) gtk_window_move(GTK_WINDOW(native), fitted_x, fitted_y);
        }
        /* A window still short of the minimum it was given grows again, and
         * that size is ours too (a configure can report the size from before
         * the minimum); a few resizes at most, so later ones stay the user's. */
        if (state->fit_position && state->fit_position < 4 && (content_width < state->min_width || content_height < state->min_height + state->menu_height))
            ++state->fit_position;
        else state->fit_position = 0;
    }
    state->frame_width = event->width;
    state->frame_height = event->height;
#if GTK_CHECK_VERSION(3, 22, 0)
    {
        /* The minimum is clamped to one monitor's work area: redo it on another. */
        GdkWindow *window = gtk_widget_get_window(native);
        void *monitor = window ? (void *)gdk_display_get_monitor_at_window(gtk_widget_get_display(native), window) : NULL;
        if (monitor && monitor != state->monitor) {
            state->monitor = monitor;
            state->min_width = state->min_height = -1;
            state->configuring = 1;
            window_update_minimum(widget);
            state->configuring = 0;
        }
    }
#endif
    /* Never report less than the minimum: dialogs pass the size on to views
     * that reject anything smaller. Where the work area is smaller than the
     * minimum (window_update_minimum), the layout's last cells are cut off. */
    if (widget->has_minimum) {
        if (width < widget->min_columns) width = widget->min_columns;
        if (height < widget->min_rows) height = widget->min_rows;
    } else if (state->about_resizable) {
        if (width < ABOUT_TEXT_MIN_COLUMNS) width = ABOUT_TEXT_MIN_COLUMNS;
        if (height < ABOUT_TEXT_MIN_ROWS) height = ABOUT_TEXT_MIN_ROWS;
    }
    /* A fixed-size window keeps its own size in rect: a work-area clamp on a
     * small screen must not become the size it returns to on a larger one. */
    if (!widget->app->syncing && width > 0 && height > 0 && gtk_window_get_resizable(GTK_WINDOW(native)) &&
        (width != widget->rect.width || height != widget->rect.height)) {
        int old_columns = widget->rect.width, old_rows = widget->rect.height;
        widget->rect.width = width;
        widget->rect.height = height;
        state->applied_rect = widget->rect;
        if (state->about_resizable) about_text_layout(widget, old_columns, old_rows);
        state->client_width = content_width;
        state->client_height = content_height - state->menu_height;
        xxwidgets_emit(widget, XXWIDGETS_EVENT_RESIZE, 0);
    } else if (!widget->app->syncing && widget->has_frame && gtk_widget_get_mapped(native) &&
               (content_width != state->client_width || content_height - state->menu_height != state->client_height)) {
        /* A window laid out in pixels (gtk_place) follows every pixel of a
         * resize, also one that keeps the cell count. */
        state->client_width = content_width;
        state->client_height = content_height - state->menu_height;
        xxwidgets_emit(widget, XXWIDGETS_EVENT_RESIZE, 0);
    }
    return FALSE;
}

static void button_clicked(GtkButton *native, gpointer data)
{
    xxwidgets_widget *widget = data;
    (void)native;
    if (!widget->app->syncing) xxwidgets_emit(widget, XXWIDGETS_EVENT_CLICK, 0);
}

static xxwidgets_status gtk_focus_backend(xxwidgets_widget *widget);
static int gtk_has_focus(const xxwidgets_widget *widget);

static int gtk_key_input(GdkEventKey *event, unsigned int *out_key, unsigned int *out_modifiers)
{
    unsigned int key = xxwidgets_gtk_navigation_key(event->keyval), modifiers = 0;
    if (key >= GDK_KEY_F1 && key <= GDK_KEY_F24) key = XXWIDGETS_KEY_F1 + key - GDK_KEY_F1;
    else switch (key) {
            case GDK_KEY_Escape: key = XXWIDGETS_KEY_ESCAPE; break;
            case GDK_KEY_Return:
            case GDK_KEY_KP_Enter: key = XXWIDGETS_KEY_ENTER; break;
            case GDK_KEY_Tab:
            case GDK_KEY_ISO_Left_Tab:
            case GDK_KEY_KP_Tab: key = XXWIDGETS_KEY_TAB; break;
            case GDK_KEY_BackSpace: key = XXWIDGETS_KEY_BACKSPACE; break;
            case GDK_KEY_Delete: key = XXWIDGETS_KEY_DELETE; break;
            case GDK_KEY_Insert: key = XXWIDGETS_KEY_INSERT; break;
            case GDK_KEY_Home: key = XXWIDGETS_KEY_HOME; break;
            case GDK_KEY_End: key = XXWIDGETS_KEY_END; break;
            case GDK_KEY_Page_Up: key = XXWIDGETS_KEY_PAGEUP; break;
            case GDK_KEY_Page_Down: key = XXWIDGETS_KEY_PAGEDOWN; break;
            case GDK_KEY_Up: key = XXWIDGETS_KEY_UP; break;
            case GDK_KEY_Down: key = XXWIDGETS_KEY_DOWN; break;
            case GDK_KEY_Left: key = XXWIDGETS_KEY_LEFT; break;
            case GDK_KEY_Right: key = XXWIDGETS_KEY_RIGHT; break;
            default: key = gdk_keyval_to_unicode(key); break;
        }
    if (!key) return 0;
    if (event->state & GDK_CONTROL_MASK) modifiers |= XXWIDGETS_MOD_CTRL;
    if (event->state & GDK_MOD1_MASK) modifiers |= XXWIDGETS_MOD_ALT;
    if (event->state & GDK_SHIFT_MASK) modifiers |= XXWIDGETS_MOD_SHIFT;
    if (event->state & (GDK_SUPER_MASK | GDK_META_MASK)) modifiers |= XXWIDGETS_MOD_META;
    *out_key = key;
    *out_modifiers = modifiers;
    return 1;
}

/* Only translate shortcut events. Keep text input, the IM context and
 * forwarded keyboard events in the active layout. */
static int gtk_shortcut_input(GdkEventKey *event, unsigned int *key, unsigned int *mods)
{
    if (!(event->state & GDK_CONTROL_MASK) || event->keyval < 128) return gtk_key_input(event, key, mods);
    GdkEventKey binding = *event;
    binding.keyval = xxwidgets_gtk_shortcut_key(event);
    return gtk_key_input(&binding, key, mods);
}

static void edit_activated(GtkEntry *native, gpointer data)
{
    xxwidgets_widget *widget = data;
    (void)native;
    if (!widget->app->syncing) xxwidgets_emit(widget, XXWIDGETS_EVENT_ACTIVATE, 0);
}

/* GtkListBox makes every row a Tab stop; Tab and Shift+Tab leave the list
 * for the next or previous control instead, as in the other backends. */
static const char *debug_binding(xxwidgets_widget *widget, const char *name)
{
    const char *value = widget->debugger_shortcut ? widget->debugger_shortcut(widget->debugger_shortcut_data, name) : NULL;
    if (value) return value;
    if (!strcmp(name, "Go to address...") || !strcmp(name, "Find register...")) return "Ctrl+G";
    if (!strcmp(name, "Back")) return "Alt+Left";
    if (!strcmp(name, "Toggle breakpoint")) return "F2";
    if (!strcmp(name, "Copy line")) return "Ctrl+C";
    if (!strcmp(name, "Context menu")) return "Shift+F10";
    return "";
}

static GtkWidget *debug_menu_label(xxwidgets_widget *widget, const char *name, GtkWidget *item)
{
    const char *binding = debug_binding(widget, name);
    const char *title = XXW_TR(widget->app, name);
    char *label = *binding && (strcmp(name, "Copy line") || strcmp(binding, "Ctrl+C")) ? g_strdup_printf("%s (%s)", title, binding) : NULL;
    if (label) title = label;
    if (!item) item = gtk_menu_item_new_with_label(title);
    else if (g_strcmp0(gtk_menu_item_get_label(GTK_MENU_ITEM(item)), title)) gtk_menu_item_set_label(GTK_MENU_ITEM(item), title);
    g_free(label);
    return item;
}

static GtkWidget *debug_menu_item(xxwidgets_widget *widget, const char *name)
{
    return debug_menu_label(widget, name, NULL);
}

static gboolean plain_menu_key(const GdkEventKey *event)
{
    return event->keyval == GDK_KEY_Menu && !(event->state & gtk_accelerator_get_default_mod_mask());
}

static gboolean debug_match(xxwidgets_widget *widget, GdkEventKey *event, const char *name)
{
    const char *value = debug_binding(widget, name);
    unsigned int key, mods, expected, mask;
    if (!*value || !gtk_shortcut_input(event, &key, &mods) || xxwidgets_shortcut_parse(value, &expected, &mask) != XXWIDGETS_OK) return FALSE;
    if (key >= 'a' && key <= 'z') key -= 'a' - 'A';
    return key == expected && mods == mask;
}

enum {
    DEBUG_HEX_ADDRESS, DEBUG_HEX_RANGE, DEBUG_HEX_SIZE,
    DEBUG_HEX_UNSIGNED_LE, DEBUG_HEX_SIGNED_LE, DEBUG_HEX_UNSIGNED_BE, DEBUG_HEX_SIGNED_BE
};
static const char *const debug_hex_copy_names[] = {
    XXW_N_("Copy address"), XXW_N_("Copy address range"), XXW_N_("Copy selection size"),
    XXW_N_("Copy unsigned (LE)"), XXW_N_("Copy signed (LE)"), XXW_N_("Copy unsigned (BE)"), XXW_N_("Copy signed (BE)")
};

/* Use the absolute selection, independently of column display mode.
 * The inclusive last byte also works at the top of the address space. */
static char *debug_hex_copy_text(const xxwidgets_widget *w, unsigned int action)
{
    size_t size = w->hex_selection_length;
    if (!size || w->hex_selection >= w->hex_size || size > w->hex_size - w->hex_selection) return NULL;
    if (action >= DEBUG_HEX_UNSIGNED_LE) {
        gboolean big = action == DEBUG_HEX_UNSIGNED_BE || action == DEBUG_HEX_SIGNED_BE;
        gboolean signed_value = action == DEBUG_HEX_SIGNED_LE || action == DEBUG_HEX_SIGNED_BE;
        char raw[XXNUM_RAW_SIZE], text[XXNUM_TEXT_SIZE];
        if (!w->hex_data || !xxwidgets_debug_memory_number(w->hex_data + w->hex_selection, size, big, raw)) return NULL;
        return g_strdup(xxwidgets_debug_number(raw, signed_value ? XXNUM_SIGNED : XXNUM_UNSIGNED, text));
    }
    if (action == DEBUG_HEX_SIZE) return g_strdup_printf("%" G_GSIZE_FORMAT, (gsize)size);
    if (w->hex_selection > G_MAXUINT64 - w->hex_base) return NULL;
    guint64 start = w->hex_base + w->hex_selection;
    if (action == DEBUG_HEX_ADDRESS) return g_strdup_printf("0x%" G_GINT64_MODIFIER "x", start);
    if (size - 1 > G_MAXUINT64 - start) return NULL;
    return g_strdup_printf("0x%" G_GINT64_MODIFIER "x-0x%" G_GINT64_MODIFIER "x", start, start + (size - 1));
}

static gboolean debug_navigation_key(xxwidgets_widget *w, GdkEventKey *event)
{
    if (!w->debugger_navigation || !xxwidgets_focusable(w)) return FALSE;
    gboolean regs = w->kind == XXWIDGETS_DEBUGGER_REGISTERS, code = w->kind == XXWIDGETS_DEBUGGER_DISASM;
    gboolean hex = w->kind == XXWIDGETS_HEXVIEW, stack = w->kind == XXWIDGETS_DEBUGGER_STACK;
    if (hex) {
        for (unsigned int i = 0; i < G_N_ELEMENTS(debug_hex_copy_names); ++i) {
            if (!debug_match(w, event, debug_hex_copy_names[i])) continue;
            char *text = debug_hex_copy_text(w, i);
            if (!text) return FALSE;
            gtk_clipboard_set_text(gtk_widget_get_clipboard(w->native, GDK_SELECTION_CLIPBOARD), text, -1);
            g_free(text);
            return TRUE;
        }
    }
    if (w->debugger_target_actions_disabled) return FALSE;
    int index = w->value;
    if (hex) index = w->hex_selection_length && w->hex_selection <= G_MAXINT ? (int)w->hex_selection : -1;
    if (debug_match(w, event, regs ? "Find register..." : "Go to address...")) xxwidgets_emit(w, XXWIDGETS_EVENT_GOTO_ADDRESS, 0);
    else if (!regs && debug_match(w, event, "Forward")) xxwidgets_emit(w, XXWIDGETS_EVENT_NAVIGATE_FORWARD, 0);
    else if (!regs && debug_match(w, event, "Back")) xxwidgets_emit(w, XXWIDGETS_EVENT_NAVIGATE_BACK, 0);
    else if ((code || hex) && debug_match(w, event, "Go to PC")) xxwidgets_emit(w, XXWIDGETS_EVENT_GOTO_PC, 0);
    else if ((stack || hex) && debug_match(w, event, "Go to SP")) xxwidgets_emit(w, XXWIDGETS_EVENT_GOTO_SP, 0);
    else if ((stack || hex) && w->debugger_frame_navigation > 0 && debug_match(w, event, "Go to FP")) xxwidgets_emit(w, XXWIDGETS_EVENT_GOTO_FP, 0);
    else if (hex && debug_match(w, event, "Find in Hex...")) xxwidgets_emit(w, XXWIDGETS_EVENT_HEX_FIND, 0);
    else if (hex && debug_match(w, event, "Next match")) xxwidgets_emit(w, XXWIDGETS_EVENT_HEX_FIND_NEXT, 0);
    else if (hex && debug_match(w, event, "Previous match")) xxwidgets_emit(w, XXWIDGETS_EVENT_HEX_FIND_PREVIOUS, 0);
    else if (hex && w->debugger_row_query && debug_match(w, event, "Next changed byte")) xxwidgets_emit(w, XXWIDGETS_EVENT_NEXT_CHANGE, 0);
    else if (hex && w->debugger_row_query && debug_match(w, event, "Previous changed byte")) xxwidgets_emit(w, XXWIDGETS_EVENT_PREVIOUS_CHANGE, 0);
    else if (hex && w->debugger_row_query && debug_match(w, event, "Copy changes")) xxwidgets_emit(w, XXWIDGETS_EVENT_COPY_CHANGES, 0);
    else if (index < 0) return FALSE;
    else if (w->debugger_bookmark_query && debug_match(w, event, "Add bookmark")) {
        if (w->debugger_bookmark_query(w->debugger_bookmark_data, w, index))
            xxwidgets_emit(w, XXWIDGETS_EVENT_ADD_BOOKMARK, index);
    } else if (debug_match(w, event, "Copy module + offset")) xxwidgets_emit(w, XXWIDGETS_EVENT_COPY_MODULE_OFFSET, index);
    else if (code && w->debugger_row_query && debug_match(w, event, "Follow operand"))
        xxwidgets_emit(w, XXWIDGETS_EVENT_FOLLOW_OPERAND, index);
    else if (code && w->debugger_row_query && debug_match(w, event, "Follow operand in Hex"))
        xxwidgets_emit(w, XXWIDGETS_EVENT_OPERAND_HEX, index);
    else if (code && w->debugger_row_query && debug_match(w, event, "Follow operand in Disasm"))
        xxwidgets_emit(w, XXWIDGETS_EVENT_OPERAND_DISASM, index);
    else if (code && w->debugger_row_query && debug_match(w, event, "Copy operand address"))
        xxwidgets_emit(w, XXWIDGETS_EVENT_COPY_OPERAND_ADDRESS, index);
    else if (code && debug_match(w, event, "Toggle breakpoint")) xxwidgets_emit(w, XXWIDGETS_EVENT_TOGGLE_BREAKPOINT, index);
    else if (!hex && debug_match(w, event, "Follow in Hex")) xxwidgets_emit(w, XXWIDGETS_EVENT_FOLLOW_HEX, index);
    else if (!code && debug_match(w, event, "Follow in Disasm")) xxwidgets_emit(w, XXWIDGETS_EVENT_FOLLOW_DISASM, index);
    else if (!code && debug_match(w, event, "Follow in Stack")) xxwidgets_emit(w, XXWIDGETS_EVENT_FOLLOW_STACK, index);
    else if (stack && debug_match(w, event, "Show stack slot in Hex")) xxwidgets_emit(w, XXWIDGETS_EVENT_STACK_SLOT_HEX, index);
    else return FALSE;
    return TRUE;
}

/* Stable command names for the read-only Hex body menu, in menu index order. */
static const char *const debug_hex_actions[] = {
    "Dump to file", "Go to beginning", "Go to end", "Go to selection start", "Go to selection end",
    "Select all", "Select row", "Clear selection", "Copy as hex", "Copy as text", "Copy as C array", "Copy offset"
};

static void gtk_hex_menu(xxwidgets_widget *widget, unsigned int column, guint button, guint32 time);
static gboolean list_key(GtkWidget *native, GdkEventKey *event, gpointer data)
{
    xxwidgets_widget *widget = data, *candidate;
    GPtrArray *order;
    guint at = 0, count, k;
    int backward;
    (void)native;
    if (widget->kind == XXWIDGETS_HEXVIEW && !widget->app->syncing && xxwidgets_focusable(widget)) {
        unsigned int key, modifiers;
        int handled = 0;
        if (debug_navigation_key(widget, event)) return TRUE;
        if (plain_menu_key(event) || (widget->debugger_shortcut && debug_match(widget, event, "Context menu"))) {
            gtk_hex_menu(widget, 3, 0, event->time);
            return TRUE;
        }
        if (gtk_key_input(event, &key, &modifiers)) {
            if (widget->debugger_navigation && widget->debugger_shortcut) {
                if (debug_match(widget, event, "Copy selection")) {
                    xxwidgets_hexview_key_input(widget, 'C', XXWIDGETS_MOD_CTRL, &handled);
                    return TRUE;
                }
                for (size_t i = 0; i < G_N_ELEMENTS(debug_hex_actions); ++i) {
                    if (!debug_match(widget, event, debug_hex_actions[i])) continue;
                    if (!xxwidgets_hexview_menu_item(widget, 3, i).disabled) xxwidgets_hexview_menu_apply(widget, 3, i);
                    return TRUE;
                }
                /* Do not fall through to the original Hex accelerator after remapping. */
                if (modifiers == XXWIDGETS_MOD_CTRL && strchr("aAcCdD", (int)key) && key < 128) return TRUE;
                if (key == XXWIDGETS_KEY_F1 + 9 && modifiers == XXWIDGETS_MOD_SHIFT) return TRUE;
            }
            if (key == XXWIDGETS_KEY_F1 + 5) {
                xxwidgets_hexview_activate_column(widget, (widget->hex_header + 1) % 3);
                return TRUE;
            }
            if (key == XXWIDGETS_KEY_F1 + 9 && (!modifiers || modifiers == XXWIDGETS_MOD_SHIFT)) {
                gtk_hex_menu(widget, modifiers ? 3 : widget->hex_header, 0, event->time);
                return TRUE;
            }
            (void)xxwidgets_hexview_key_input(widget, key, modifiers, &handled);
            if (handled) {
                if (xxwidgets_focusable(widget)) gtk_focus_backend(widget);
                return TRUE;
            }
        }
    }
    if (event->keyval != GDK_KEY_Tab && event->keyval != GDK_KEY_ISO_Left_Tab && event->keyval != GDK_KEY_KP_Tab) return FALSE;
    if (event->state & (GDK_CONTROL_MASK | GDK_MOD1_MASK)) return FALSE;
    backward = event->keyval == GDK_KEY_ISO_Left_Tab || (event->state & GDK_SHIFT_MASK);
    /* The other focusable controls of this window, in Tab (creation) order;
     * 'at' is where this list sits among them. */
    order = g_ptr_array_new();
    for (candidate = widget->app->widgets; candidate; candidate = candidate->next) {
        if (candidate == widget) {
            at = order->len;
            continue;
        }
        if (candidate->parent == widget->parent && xxwidgets_focusable(candidate)) g_ptr_array_add(order, candidate);
    }
    count = order->len;
    for (k = 0; k < count; ++k) {
        candidate = (xxwidgets_widget *)g_ptr_array_index(order, backward ? (at + count - 1 - k) % count : (at + k) % count);
        gtk_focus_backend(candidate);
        if (gtk_has_focus(candidate)) break;
    }
    g_ptr_array_free(order, TRUE);
    return TRUE;
}

static void edit_changed(GtkEditable *native, gpointer data)
{
    xxwidgets_widget *widget = data;
    if (widget->app->syncing) return;
    if (xxwidgets_store_text(widget, gtk_entry_get_text(GTK_ENTRY(native))) == XXWIDGETS_OK) xxwidgets_emit(widget, XXWIDGETS_EVENT_CHANGE, 0);
}

static void combo_changed(GtkComboBox *native, gpointer data)
{
    xxwidgets_widget *widget = data;
    if (widget->app->syncing) return;
    widget->value = gtk_combo_box_get_active(native);
    xxwidgets_emit(widget, XXWIDGETS_EVENT_SELECT, widget->value);
}

static void combo_checked(GtkToggleButton *native, gpointer data)
{
    xxwidgets_widget *widget = data;
    size_t index = (size_t)GPOINTER_TO_UINT(g_object_get_data(G_OBJECT(native), "xxwidgets-index"));
    if (widget->app->syncing || !xxwidgets_focusable(widget) || index >= widget->item_count) return;
    widget->value = (int)index;
    if (!!gtk_toggle_button_get_active(native) != xxwidgets_checkcombobox_checked(widget, index)) xxwidgets_checkcombobox_user_toggle(widget, index);
}

static void checkbox_changed(GtkToggleButton *native, gpointer data)
{
    xxwidgets_widget *widget = data;
    if (widget->app->syncing) return;
    widget->value = gtk_toggle_button_get_active(native) ? 1 : 0;
    xxwidgets_emit(widget, XXWIDGETS_EVENT_CHANGE, widget->value);
}

static void list_selected(GtkListBox *native, GtkListBoxRow *row, gpointer data)
{
    xxwidgets_widget *widget = data;
    (void)native;
    if (widget->app->syncing) return;
    if (widget->kind == XXWIDGETS_HEXVIEW) {
        int value = row ? gtk_list_box_row_get_index(row) : -1;
        if (xxwidgets_hexview_selection_input(widget, value) != XXWIDGETS_OK) return;
    } else widget->value = row ? gtk_list_box_row_get_index(row) : -1;
    xxwidgets_emit(widget, XXWIDGETS_EVENT_SELECT, widget->value);
}

static void scanresults_selection_read(xxwidgets_widget *widget)
{
    GtkTreeSelection *selection = gtk_tree_view_get_selection(GTK_TREE_VIEW(widget->native));
    GtkTreeModel *model;
    GtkTreeIter iter;
    widget->value = -1;
    if (gtk_tree_selection_get_selected(selection, &model, &iter)) {
        GtkTreePath *path = gtk_tree_model_get_path(model, &iter);
        if (path) {
            /* The store holds the rows the filters show. */
            int row = gtk_tree_path_get_indices(path)[0];
            widget->value = xxwidgets_table_filterable(widget) ? xxwidgets_tabular_value(widget, row) : row;
            gtk_tree_path_free(path);
        }
    }
}

static void table_filter_changed(GtkEditable *entry, gpointer data)
{
    xxwidgets_widget *widget = data;
    size_t column = (size_t)GPOINTER_TO_UINT(g_object_get_data(G_OBJECT(entry), "xxwidgets-filter-column"));
    if (widget->app->syncing || !xxwidgets_focusable(widget)) return;
    (void)xxwidgets_table_filter_input(widget, column, gtk_entry_get_text(GTK_ENTRY(entry)));
}

/* A filter entry is as wide as the column under it. */
static void table_column_resized(GObject *object, GParamSpec *spec, gpointer data)
{
    GtkWidget *entry = data;
    (void)spec;
    gtk_widget_set_size_request(entry, gtk_tree_view_column_get_width(GTK_TREE_VIEW_COLUMN(object)), -1);
}

typedef struct debug_follow_request {
    xxwidgets_widget *widget;
    uint64_t revision;
    int index;
    xxwidgets_event_type type;
} debug_follow_request;

static void debug_table_follow(GtkMenuItem *item, gpointer data)
{
    debug_follow_request *request = data;
    xxwidgets_widget *widget = request->widget;
    (void)item;
    if (!widget->debugger_target_actions_disabled && xxwidgets_row_revision(widget) == request->revision && xxwidgets_focusable(widget))
        xxwidgets_emit(widget, request->type, request->index);
}

/* Only the debugger Hex popup is retained. The attached menu owns its
 * children. Refresh every action and its snapshot data before showing it. */
typedef struct hex_popup {
    GPtrArray *follow, *actions;
    guint used;
    GtkWidget *numbers, *copy[G_N_ELEMENTS(debug_hex_copy_names)];
} hex_popup;

static void hex_popup_free(gpointer data)
{
    hex_popup *popup = data;
    g_ptr_array_unref(popup->follow);
    g_ptr_array_unref(popup->actions);
    g_free(popup);
}

static void hex_popup_detach(GtkWidget *tree, GtkMenu *menu)
{
    if (g_object_get_data(G_OBJECT(tree), "hex-popup") == menu)
        g_object_set_data(G_OBJECT(tree), "hex-popup", NULL);
}

static void debug_follow_item(GtkWidget *menu, xxwidgets_widget *widget, xxwidgets_event_type type, int index)
{
    const char *title;
    switch (type) {
        case XXWIDGETS_EVENT_FOLLOW_HEX: title = XXW_N_("Follow in Hex"); break;
        case XXWIDGETS_EVENT_FOLLOW_DISASM: title = XXW_N_("Follow in Disasm"); break;
        case XXWIDGETS_EVENT_FOLLOW_STACK: title = XXW_N_("Follow in Stack"); break;
        case XXWIDGETS_EVENT_STACK_SLOT_HEX: title = XXW_N_("Show stack slot in Hex"); break;
        case XXWIDGETS_EVENT_GOTO_ADDRESS:
            title = widget->kind == XXWIDGETS_DEBUGGER_REGISTERS ? XXW_N_("Find register...") : XXW_N_("Go to address...");
            break;
        case XXWIDGETS_EVENT_GOTO_PC: title = XXW_N_("Go to PC"); break;
        case XXWIDGETS_EVENT_GOTO_FP: title = XXW_N_("Go to FP"); break;
        case XXWIDGETS_EVENT_GOTO_SP: title = XXW_N_("Go to SP"); break;
        case XXWIDGETS_EVENT_NAVIGATE_FORWARD: title = XXW_N_("Forward"); break;
        case XXWIDGETS_EVENT_NAVIGATE_BACK: title = XXW_N_("Back"); break;
        case XXWIDGETS_EVENT_HEX_FIND: title = XXW_N_("Find in Hex..."); break;
        case XXWIDGETS_EVENT_HEX_FIND_NEXT: title = XXW_N_("Next match"); break;
        case XXWIDGETS_EVENT_HEX_FIND_PREVIOUS: title = XXW_N_("Previous match"); break;
        case XXWIDGETS_EVENT_NEXT_CHANGE: title = XXW_N_("Next changed byte"); break;
        case XXWIDGETS_EVENT_PREVIOUS_CHANGE: title = XXW_N_("Previous changed byte"); break;
        case XXWIDGETS_EVENT_COPY_CHANGES: title = XXW_N_("Copy changes"); break;
        case XXWIDGETS_EVENT_FOLLOW_OPERAND: title = XXW_N_("Follow operand"); break;
        case XXWIDGETS_EVENT_OPERAND_HEX: title = XXW_N_("Follow operand in Hex"); break;
        case XXWIDGETS_EVENT_OPERAND_DISASM: title = XXW_N_("Follow operand in Disasm"); break;
        case XXWIDGETS_EVENT_COPY_OPERAND_ADDRESS: title = XXW_N_("Copy operand address"); break;
        case XXWIDGETS_EVENT_EDIT_VALUE: title = XXW_N_("Edit value..."); break;
        case XXWIDGETS_EVENT_INCREMENT_VALUE: title = XXW_N_("Increment"); break;
        case XXWIDGETS_EVENT_DECREMENT_VALUE: title = XXW_N_("Decrement"); break;
        case XXWIDGETS_EVENT_ADD_BOOKMARK: title = XXW_N_("Add bookmark"); break;
        case XXWIDGETS_EVENT_COPY_MODULE_OFFSET: title = XXW_N_("Copy module + offset"); break;
        case XXWIDGETS_EVENT_RUN_CURSOR: title = XXW_N_("Run to Cursor"); break;
        case XXWIDGETS_EVENT_TOGGLE_BREAKPOINT: title = XXW_N_("Toggle breakpoint"); break;
        default: return;
    }
    hex_popup *popup = g_object_get_data(G_OBJECT(menu), "hex-actions");
    GtkWidget *item = popup && popup->used < popup->follow->len ? g_ptr_array_index(popup->follow, popup->used) : NULL;
    debug_follow_request *request;
    if (item) {
        debug_menu_label(widget, title, item);
        request = g_object_get_data(G_OBJECT(item), "debug-follow");
    } else {
        item = debug_menu_item(widget, title);
        request = g_new(debug_follow_request, 1);
        g_object_set_data_full(G_OBJECT(item), "debug-follow", request, g_free);
        g_signal_connect(item, "activate", G_CALLBACK(debug_table_follow), request);
        if (popup) {
            gtk_menu_shell_insert(GTK_MENU_SHELL(menu), item, (gint)popup->used);
            g_ptr_array_add(popup->follow, item);
        } else gtk_menu_shell_append(GTK_MENU_SHELL(menu), item);
    }
    if (popup) ++popup->used;
    *request = (debug_follow_request){widget, xxwidgets_row_revision(widget), index, type};
    gtk_widget_set_sensitive(item, index >= 0 && !widget->debugger_target_actions_disabled);
}

static void debug_stack_pointers(GtkWidget *menu, xxwidgets_widget *widget)
{
    debug_follow_item(menu, widget, XXWIDGETS_EVENT_GOTO_SP, 0);
    if (widget->debugger_frame_navigation)
        debug_follow_item(menu, widget, XXWIDGETS_EVENT_GOTO_FP, widget->debugger_frame_navigation > 0 ? 0 : -1);
}

static void debug_address_items(GtkWidget *menu, xxwidgets_widget *widget, int index)
{
    if (widget->debugger_shortcut && widget->debugger_shortcut(widget->debugger_shortcut_data, "Copy module + offset"))
        debug_follow_item(menu, widget, XXWIDGETS_EVENT_COPY_MODULE_OFFSET, index);
    if (widget->debugger_bookmark_query) {
        gboolean enabled = index >= 0 && widget->debugger_bookmark_query(widget->debugger_bookmark_data, widget, index);
        debug_follow_item(menu, widget, XXWIDGETS_EVENT_ADD_BOOKMARK, enabled ? index : -1);
    }
}

static void debug_history_items(GtkWidget *menu, xxwidgets_widget *widget)
{
    debug_follow_item(menu, widget, XXWIDGETS_EVENT_NAVIGATE_BACK, widget->debugger_back_disabled ? -1 : 0);
    if (widget->debugger_shortcut && widget->debugger_shortcut(widget->debugger_shortcut_data, "Forward"))
        debug_follow_item(menu, widget, XXWIDGETS_EVENT_NAVIGATE_FORWARD, widget->debugger_forward_disabled ? -1 : 0);
}

static void debug_table_copy(GtkWidget *item, gpointer text);

static void hex_popup_copy(GtkWidget *item, gpointer unused)
{
    (void)unused;
    debug_table_copy(item, g_object_get_data(G_OBJECT(item), "debug-address"));
}

static void gtk_hex_pick(GtkMenuItem *item, gpointer data)
{
    xxwidgets_widget *widget = data;
    size_t action = GPOINTER_TO_UINT(g_object_get_data(G_OBJECT(item), "hex-action"));
    /* Direct activation (including accessibility actions) can leave a
     * popup mapped. Release its grab before invoking a command or dialog. */
    GtkWidget *menu = g_object_get_data(G_OBJECT(widget->native), "hex-popup");
    if (action / 1000 == 3 && menu && gtk_widget_get_mapped(menu)) gtk_menu_popdown(GTK_MENU(menu));
    if (xxwidgets_focusable(widget)) (void)xxwidgets_hexview_menu_apply(widget, (unsigned)(action / 1000), action % 1000);
}
/* Keyboard menus belong to the selected row even if the pointer is
 * outside the debugger. Mouse menus and Hex header menus keep their
 * pointer positioning. */
static void show_table_menu(GtkTreeView *tree, GtkWidget *menu, gboolean row_menu, guint button, guint32 time)
{
    gtk_widget_show_all(menu);
#if GTK_CHECK_VERSION(3, 22, 0)
    GdkEvent *trigger = gtk_get_current_event();
    if (trigger) {
        if (row_menu && !button && trigger->type == GDK_KEY_PRESS) {
            GtkTreePath *path = NULL;
            gtk_tree_view_get_cursor(tree, &path, NULL);
            GdkWindow *bin = gtk_tree_view_get_bin_window(tree);
            if (path && bin) {
                GdkRectangle area, visible;
                gtk_tree_view_get_cell_area(tree, path, gtk_tree_view_get_column(tree, 0), &area);
                gtk_tree_view_get_visible_rect(tree, &visible);
                gtk_tree_view_convert_tree_to_bin_window_coords(tree, visible.x, visible.y, &visible.x, &visible.y);
                area.x = MAX(area.x, visible.x);
                area.y = CLAMP(area.y, visible.y, visible.y + MAX(0, visible.height - area.height));
                gtk_menu_popup_at_rect(GTK_MENU(menu), bin, &area, GDK_GRAVITY_SOUTH_WEST, GDK_GRAVITY_NORTH_WEST, trigger);
            } else {
                gtk_menu_popup_at_widget(GTK_MENU(menu), GTK_WIDGET(tree), GDK_GRAVITY_NORTH_WEST, GDK_GRAVITY_NORTH_WEST, trigger);
            }
            if (path) gtk_tree_path_free(path);
        } else {
            gtk_menu_popup_at_pointer(GTK_MENU(menu), trigger);
        }
        gdk_event_free(trigger);
        return;
    }
#else
    (void)tree;
    (void)row_menu;
#endif
    /* GTK before 3.22 and programmatic activations without a GdkEvent. */
    G_GNUC_BEGIN_IGNORE_DEPRECATIONS
    gtk_menu_popup(GTK_MENU(menu), NULL, NULL, NULL, NULL, button, time);
    G_GNUC_END_IGNORE_DEPRECATIONS
}

static void gtk_hex_menu(xxwidgets_widget *widget, unsigned int column, guint button, guint32 time)
{
    GtkWidget *menu, *group;
    const char *last = "";
    if (!xxwidgets_focusable(widget) || column > 3) return;
    if (column < 3) xxwidgets_hexview_activate_column(widget, column);
    gboolean body = column == 3 && widget->debugger_navigation;
    menu = body ? g_object_get_data(G_OBJECT(widget->native), "hex-popup") : NULL;
    hex_popup *popup = NULL;
    if (menu) {
        if (gtk_widget_get_mapped(menu)) gtk_menu_popdown(GTK_MENU(menu));
        popup = g_object_get_data(G_OBJECT(menu), "hex-actions");
        popup->used = 0;
    } else {
        menu = gtk_menu_new();
        gtk_menu_attach_to_widget(GTK_MENU(menu), GTK_WIDGET(widget->native), body ? hex_popup_detach : NULL);
        if (body) {
            popup = g_new0(hex_popup, 1);
            popup->follow = g_ptr_array_new();
            popup->actions = g_ptr_array_new();
            g_object_set_data_full(G_OBJECT(menu), "hex-actions", popup, hex_popup_free);
            g_object_set_data(G_OBJECT(widget->native), "hex-popup", menu);
        } else g_signal_connect_swapped(menu, "selection-done", G_CALLBACK(gtk_widget_destroy), menu);
    }
    group = menu;
    if (body) {
        int offset = widget->hex_selection_length && widget->hex_selection <= G_MAXINT ? (int)widget->hex_selection : -1;
        debug_follow_item(menu, widget, XXWIDGETS_EVENT_FOLLOW_DISASM, offset);
        debug_follow_item(menu, widget, XXWIDGETS_EVENT_FOLLOW_STACK, offset);
        debug_follow_item(menu, widget, XXWIDGETS_EVENT_GOTO_ADDRESS, 0);
        debug_follow_item(menu, widget, XXWIDGETS_EVENT_GOTO_PC, 0);
        debug_stack_pointers(menu, widget);
        debug_history_items(menu, widget);
        if (widget->debugger_shortcut && widget->debugger_shortcut(widget->debugger_shortcut_data, "Find in Hex...")) {
            debug_follow_item(menu, widget, XXWIDGETS_EVENT_HEX_FIND, widget->hex_size ? 0 : -1);
            debug_follow_item(menu, widget, XXWIDGETS_EVENT_HEX_FIND_NEXT, widget->hex_size ? 0 : -1);
            debug_follow_item(menu, widget, XXWIDGETS_EVENT_HEX_FIND_PREVIOUS, widget->hex_size ? 0 : -1);
        }
        if (widget->debugger_row_query) {
            int changes = widget->debugger_row_query(widget->debugger_row_data, widget, 0) ? 0 : -1;
            debug_follow_item(menu, widget, XXWIDGETS_EVENT_NEXT_CHANGE, changes);
            debug_follow_item(menu, widget, XXWIDGETS_EVENT_PREVIOUS_CHANGE, changes);
            debug_follow_item(menu, widget, XXWIDGETS_EVENT_COPY_CHANGES, changes);
        }
        debug_address_items(menu, widget, offset);
        while (popup->follow->len > popup->used)
            gtk_widget_destroy(g_ptr_array_remove_index(popup->follow, popup->follow->len - 1));
        gboolean create = !popup->numbers;
        if (create) {
            popup->numbers = gtk_menu_item_new();
            gtk_menu_item_set_submenu(GTK_MENU_ITEM(popup->numbers), gtk_menu_new());
        }
        GtkWidget *parent = popup->numbers;
        GtkWidget *numbers = gtk_menu_item_get_submenu(GTK_MENU_ITEM(parent));
        gtk_menu_item_set_label(GTK_MENU_ITEM(parent), XXW_TR(widget->app, "Copy as integer"));
        gtk_widget_set_sensitive(parent, widget->hex_selection_length > 0 && widget->hex_selection_length <= XXNUM_MAX_BYTES);
        for (unsigned int i = 0; i < G_N_ELEMENTS(debug_hex_copy_names); ++i) {
            GtkWidget *copy = debug_menu_label(widget, debug_hex_copy_names[i], popup->copy[i]);
            popup->copy[i] = copy;
            char *text = debug_hex_copy_text(widget, i);
            gtk_widget_set_sensitive(copy, text != NULL);
            g_object_set_data_full(G_OBJECT(copy), "debug-address", text, g_free);
            if (create) {
                g_signal_connect(copy, "activate", G_CALLBACK(hex_popup_copy), NULL);
                gtk_menu_shell_append(GTK_MENU_SHELL(i >= DEBUG_HEX_UNSIGNED_LE ? numbers : menu), copy);
            }
        }
        if (create) {
            gtk_menu_shell_append(GTK_MENU_SHELL(menu), parent);
            gtk_menu_shell_append(GTK_MENU_SHELL(menu), gtk_separator_menu_item_new());
        }
    }
    for (size_t i = 0; i < xxwidgets_hexview_menu_count(column); ++i) {
        xxwidgets_hex_menu_item entry = xxwidgets_hexview_menu_item(widget, column, i);
        GtkWidget *existing = popup && i < popup->actions->len ? g_ptr_array_index(popup->actions, i) : NULL;
        if (existing && strcmp(last, entry.group)) {
            group = gtk_widget_get_parent(existing);
            gtk_menu_item_set_label(GTK_MENU_ITEM(gtk_menu_get_attach_widget(GTK_MENU(group))), entry.group);
            last = entry.group;
        } else if (strcmp(last, entry.group)) {
            GtkWidget *parent = gtk_menu_item_new_with_label(entry.group);
            group = gtk_menu_new();
            gtk_menu_item_set_submenu(GTK_MENU_ITEM(parent), group);
            gtk_menu_shell_append(GTK_MENU_SHELL(menu), parent);
            last = entry.group;
        }
        char *caption = NULL;
        if (column == 3 && widget->debugger_shortcut && i < G_N_ELEMENTS(debug_hex_actions)) {
            const char *binding = debug_binding(widget, debug_hex_actions[i]);
            if (*binding && !(i == 0 && !strcmp(binding, "Ctrl+D")) && !(i == 5 && !strcmp(binding, "Ctrl+A"))) {
                caption = g_strdup_printf("%s (%s)", entry.title, binding);
            }
        }
        const char *label = caption ? caption : entry.title;
        GtkWidget *item = existing;
        if (!item) item = column == 3 ? gtk_menu_item_new_with_label(label) : gtk_check_menu_item_new_with_label(label);
        else if (g_strcmp0(gtk_menu_item_get_label(GTK_MENU_ITEM(item)), label)) gtk_menu_item_set_label(GTK_MENU_ITEM(item), label);
        g_free(caption);
        if (column != 3) {
            gtk_check_menu_item_set_draw_as_radio(GTK_CHECK_MENU_ITEM(item), TRUE);
            gtk_check_menu_item_set_active(GTK_CHECK_MENU_ITEM(item), entry.checked);
        }
        gtk_widget_set_sensitive(item, !entry.disabled);
        if (existing) continue;
        if (popup) g_ptr_array_add(popup->actions, item);
        g_object_set_data(G_OBJECT(item), "hex-action", GUINT_TO_POINTER(column * 1000 + (unsigned)i));
        g_signal_connect(item, "activate", G_CALLBACK(gtk_hex_pick), widget);
        gtk_menu_shell_append(GTK_MENU_SHELL(group), item);
    }
    show_table_menu(GTK_TREE_VIEW(widget->native), menu, column == 3, button, time);
}
static PangoLayout *gtk_hex_layout(GtkWidget *native, GtkCellRenderer *cell, const char *text)
{
    PangoLayout *layout = gtk_widget_create_pango_layout(native, text);
    PangoFontDescription *font = NULL;
    if (cell) g_object_get(cell, "font-desc", &font, NULL);
    if (font) {
        pango_layout_set_font_description(layout, font);
        pango_font_description_free(font);
    }
    pango_layout_set_auto_dir(layout, FALSE);
    return layout;
}
static double gtk_hex_character_width(PangoLayout *layout)
{
    int width;
    pango_layout_set_text(layout, "0", 1);
    pango_layout_get_size(layout, &width, NULL);
    return width > 0 ? (double)width / PANGO_SCALE : 1;
}
typedef struct {
    GtkCellRendererText parent;
} GtkHexSymbolRenderer;
typedef struct {
    GtkCellRendererTextClass parent;
} GtkHexSymbolRendererClass;
G_DEFINE_TYPE(GtkHexSymbolRenderer, gtk_hex_symbol_renderer, GTK_TYPE_CELL_RENDERER_TEXT)
static void gtk_hex_draw_symbol(PangoLayout *layout, cairo_t *cr, const char *text, int length, double left, double width, const GdkRectangle *cell_area)
{
    PangoRectangle logical;
    /* Consecutive identical symbols (for example padding bytes) can use
     * the shaped glyphs already in this row's layout. */
    const char *previous = pango_layout_get_text(layout);
    if (strlen(previous) != (size_t)length || memcmp(previous, text, (size_t)length)) pango_layout_set_text(layout, text, length);
    pango_layout_get_pixel_extents(layout, NULL, &logical);
    double scale = logical.width > width ? width / logical.width : 1;
    cairo_save(cr);
    cairo_translate(cr, left + (width - logical.width * scale) / 2, cell_area->y + (cell_area->height - logical.height) / 2);
    cairo_scale(cr, scale, 1);
    cairo_move_to(cr, -logical.x, -logical.y);
    pango_cairo_show_layout(cr, layout);
    cairo_restore(cr);
}
static void apply_color_span(PangoAttrList *list, const xxwidgets_color_span *span)
{
    uint32_t colors[] = {span->foreground, span->background};
    for (int i = 0; i < 2; ++i) {
        uint32_t rgb = colors[i];
        if (rgb > 0xffffff || !span->length) continue;
        guint16 r = (rgb >> 16) * 257, g = ((rgb >> 8) & 255) * 257, b = (rgb & 255) * 257;
        PangoAttribute *a = i ? pango_attr_background_new(r, g, b) : pango_attr_foreground_new(r, g, b);
        a->start_index = (guint)span->start;
        a->end_index = (guint)(span->start + span->length);
        pango_attr_list_change(list, a);
    }
}

static xxwidgets_color_span hex_color(xxwidgets_widget *w, size_t column, const char *text, const xxwidgets_hex_span *unit)
{
    xxwidgets_color_span color = {0, 0, UINT32_MAX, UINT32_MAX};
    char part[128];
    int byte = -1;
    if (unit) {
        if (unit->length >= sizeof(part) || unit->start + unit->length > strlen(text)) return color;
        memcpy(part, text + unit->start, unit->length);
        part[unit->length] = 0;
        text = part;
        if (unit->bytes == 1 && unit->offset < w->hex_size) byte = w->hex_data[unit->offset];
    }
    const xxwidgets_cell_info info = {column, text, "", "", "", byte,
                                      unit ? w->hex_base + unit->offset : 0, unit ? unit->bytes : 0};
    if (w->cell_colors && w->cell_colors(w->cell_colors_context, &info, &color, 1)) {
        if (unit) color.start += unit->start;
        return color;
    }
    return (xxwidgets_color_span){0, 0, UINT32_MAX, UINT32_MAX};
}

static void draw_rgb(cairo_t *cr, uint32_t rgb)
{
    cairo_set_source_rgb(cr, ((rgb >> 16) & 255) / 255.0, ((rgb >> 8) & 255) / 255.0, (rgb & 255) / 255.0);
}

static void gtk_hex_symbol_render(GtkCellRenderer *cell, cairo_t *cr, GtkWidget *native, const GdkRectangle *background_area, const GdkRectangle *cell_area,
                                  GtkCellRendererState flags)
{
    xxwidgets_widget *w = g_object_get_data(G_OBJECT(cell), "hex-widget");
    size_t row = (size_t)GPOINTER_TO_UINT(g_object_get_data(G_OBJECT(cell), "hex-row"));
    if (!w || row >= w->item_count) return;
    (void)flags;
    GdkRGBA foreground, background, selected, selected_text, disabled;
    GtkStyleContext *style = gtk_widget_get_style_context(native);
    gtk_style_context_get_color(style, GTK_STATE_FLAG_NORMAL, &foreground);
    background = gtk_palette_background(style, GTK_STATE_FLAG_NORMAL);
    gboolean have_selection_colors = FALSE, have_padding_color = FALSE;
    PangoLayout *layout = gtk_hex_layout(native, cell, "0");
    double width = gtk_hex_character_width(layout);
    gint xpad, ypad;
    gtk_cell_renderer_get_padding(cell, &xpad, &ypad);
    (void)ypad;
    const char *text = xxwidgets_hexview_cell(w, row, 2);
    xxwidgets_hex_span spans[64];
    size_t count = xxwidgets_hexview_spans(w, row, 2, spans);
    cairo_save(cr);
    cairo_rectangle(cr, background_area->x, background_area->y, background_area->width, background_area->height);
    cairo_clip(cr);
    gdk_cairo_set_source_rgba(cr, &background);
    cairo_paint(cr);
    for (size_t i = 0; i < count; ++i) {
        size_t cell_offset, cells;
        xxwidgets_hexview_symbol_layout(w, row, &spans[i], &cell_offset, &cells);
        double left = cell_area->x + xpad + cell_offset * width;
        double extent = cells * width;
        int highlighted = xxwidgets_hexview_contains(w, spans[i].offset, spans[i].bytes);
        xxwidgets_color_span color = hex_color(w, 2, text, &spans[i]);
        if (!highlighted && color.background <= 0xffffff) {
            draw_rgb(cr, color.background);
            cairo_rectangle(cr, left, background_area->y, extent, background_area->height);
            cairo_fill(cr);
        }
        uint32_t tint;
        if (!highlighted && w->hex_highlight_count && xxwidgets_hexview_highlight_span(w, spans[i].offset, spans[i].bytes, &tint)) {
            cairo_set_source_rgba(cr, ((tint >> 16) & 255) / 255.0, ((tint >> 8) & 255) / 255.0, (tint & 255) / 255.0, 0.45);
            cairo_rectangle(cr, left, background_area->y, extent, background_area->height);
            cairo_fill(cr);
        }
        if (highlighted) {
            if (!have_selection_colors) {
                gtk_style_context_get_color(style, GTK_STATE_FLAG_SELECTED, &selected_text);
                selected = gtk_palette_background(style, GTK_STATE_FLAG_SELECTED);
                have_selection_colors = TRUE;
            }
            gdk_cairo_set_source_rgba(cr, &selected);
            cairo_rectangle(cr, left, background_area->y, extent, background_area->height);
            cairo_fill(cr);
        }
        if (spans[i].length) {
            if (!highlighted && color.foreground <= 0xffffff) draw_rgb(cr, color.foreground);
            else gdk_cairo_set_source_rgba(cr, highlighted ? &selected_text : &foreground);
            gtk_hex_draw_symbol(layout, cr, text + spans[i].start, (int)spans[i].length, left, width, cell_area);
        }
        size_t first_padding = spans[i].length ? 1 : 0;
        if (first_padding >= cells) continue;
        if (!have_padding_color) {
            gtk_style_context_get_color(style, GTK_STATE_FLAG_INSENSITIVE, &disabled);
            have_padding_color = TRUE;
        }
        gdk_cairo_set_source_rgba(cr, &disabled);
        for (size_t byte = first_padding; byte < cells; ++byte) gtk_hex_draw_symbol(layout, cr, "\xc2\xb7", 2, left + byte * width, width, cell_area);
    }
    cairo_restore(cr);
    g_object_unref(layout);
}
static void gtk_hex_symbol_renderer_class_init(GtkHexSymbolRendererClass *klass)
{
    GTK_CELL_RENDERER_CLASS(klass)->render = gtk_hex_symbol_render;
}
static void gtk_hex_symbol_renderer_init(GtkHexSymbolRenderer *renderer)
{
    (void)renderer;
}
static size_t gtk_hex_hit(xxwidgets_widget *w, double x, double y, size_t *bytes, unsigned *hover_column)
{
    *bytes = 1;
    GtkTreeView *tree = GTK_TREE_VIEW(w->native);
    GtkTreePath *path = NULL;
    GtkTreeViewColumn *column;
    int cell_x, cell_y, index = 0, trailing = 0;
    if (!gtk_tree_view_get_path_at_pos(tree, (int)x, (int)y, &path, &column, &cell_x, &cell_y)) return SIZE_MAX;
    size_t row = (size_t)gtk_tree_path_get_indices(path)[0];
    unsigned col = GPOINTER_TO_UINT(g_object_get_data(G_OBJECT(column), "hex-column"));
    GList *cells = gtk_cell_layout_get_cells(GTK_CELL_LAYOUT(column));
    GtkCellRenderer *cell = cells ? cells->data : NULL;
    PangoLayout *layout = gtk_hex_layout(GTK_WIDGET(tree), cell, xxwidgets_hexview_cell(w, row, col));
    gint xpad = 0;
    if (cell) g_object_get(cell, "xpad", &xpad, NULL);
    size_t offset = SIZE_MAX;
    if (col == 2) {
        double width = gtk_hex_character_width(layout);
        size_t byte = cell_x > xpad ? (size_t)((cell_x - xpad) / width) : 0;
        xxwidgets_hex_span span;
        if (xxwidgets_hexview_hit_span(w, row, col, byte, &span)) {
            offset = span.offset;
            *bytes = span.bytes;
        }
    } else {
        pango_layout_xy_to_index(layout, (cell_x - xpad) * PANGO_SCALE, 0, &index, &trailing);
        offset = xxwidgets_hexview_hit(w, row, col, (size_t)(index < 0 ? 0 : index));
    }
    g_list_free(cells);
    g_object_unref(layout);
    gtk_tree_path_free(path);
    if (hover_column) *hover_column = col;
    else if (offset != SIZE_MAX) xxwidgets_hexview_activate_column(w, col);
    return offset;
}
static gboolean gtk_hex_tooltip(GtkWidget *native, gint x, gint y, gboolean keyboard, GtkTooltip *tip, gpointer data)
{
    xxwidgets_widget *w = data;
    if (!w->hex_tooltip_handler || w->hex_dragging || w->app->syncing) return FALSE;
    unsigned column = 1;
    size_t bytes, offset = w->hex_cursor;
    if (!keyboard) {
        gint bx, by;
        gtk_tree_view_convert_widget_to_bin_window_coords(GTK_TREE_VIEW(native), x, y, &bx, &by);
        offset = gtk_hex_hit(w, bx, by, &bytes, &column);
    }
    /* GTK requests the current text even when the pointer has not moved
     * since the previous query (for example after refreshing the data). */
    char text[1024];
    xxwidgets_hexview_tooltip_reset(w);
    if (!xxwidgets_hexview_tooltip_text(w, offset, column, text, sizeof(text)) ||
        !*text || !g_utf8_validate(text, -1, NULL)) return FALSE;
    gtk_tooltip_set_text(tip, text);
    return TRUE;
}

static gboolean gtk_hex_pointer(GtkWidget *native, GdkEventButton *event, gpointer data)
{
    xxwidgets_widget *w = data;
    if (w->app->syncing || !xxwidgets_focusable(w)) return FALSE;
    if (event->type == GDK_BUTTON_RELEASE) {
        w->hex_dragging = 0;
        return event->button == 1;
    }
    if (event->button != 1 && event->button != 3) return FALSE;
    gtk_widget_grab_focus(native);
    size_t bytes, at = gtk_hex_hit(w, event->x, event->y, &bytes, NULL);
    if (event->button == 1) {
        w->hex_dragging = at != SIZE_MAX;
        if (at != SIZE_MAX) (void)xxwidgets_hexview_pointer_span(w, at, bytes, (event->state & GDK_SHIFT_MASK) != 0);
    } else {
        if (at != SIZE_MAX && !xxwidgets_hexview_contains(w, at, bytes)) (void)xxwidgets_hexview_pointer_span(w, at, bytes, 0);
        gtk_hex_menu(w, 3, event->button, event->time);
    }
    return TRUE;
}
static gboolean gtk_hex_motion(GtkWidget *native, GdkEventMotion *event, gpointer data)
{
    xxwidgets_widget *w = data;
    if (!w->hex_dragging || !(event->state & GDK_BUTTON1_MASK) || !xxwidgets_focusable(w)) return FALSE;
    size_t bytes, at = gtk_hex_hit(w, event->x, event->y, &bytes, NULL);
    if (at == SIZE_MAX) {
        GtkTreePath *first = NULL, *last = NULL;
        if (gtk_tree_view_get_visible_range(GTK_TREE_VIEW(native), &first, &last)) {
            size_t row = (size_t)gtk_tree_path_get_indices(event->y < 0 ? first : last)[0];
            if (event->y < 0 && row) --row;
            else if (event->y >= 0 && row + 1 < w->item_count) ++row;
            at = row * w->hex_columns + w->hex_cursor % w->hex_columns;
            if (at >= w->hex_size) at = w->hex_size - 1;
            gtk_tree_path_free(first);
            gtk_tree_path_free(last);
        }
    }
    if (at != SIZE_MAX) (void)xxwidgets_hexview_pointer_span(w, at, bytes, 1);
    return TRUE;
}
static void debug_table_copy(GtkWidget *item, gpointer text)
{
    if (text && *(const char *)text) gtk_clipboard_set_text(gtk_widget_get_clipboard(item, GDK_SELECTION_CLIPBOARD), text, -1);
}

#include <xxwidgets/xxwidgets_debugger_tables.h>

static const char *debug_format_number(xxwidgets_widget *widget, const char *name, const char *raw, unsigned mode, char buf[XXNUM_TEXT_SIZE])
{
    if (mode == XXNUM_BINARY && widget->kind == XXWIDGETS_DEBUGGER_REGISTERS) {
        const xxwidgets_debugger_view_profile *profile = xxwidgets_debugger_table_profile(widget, NULL);
        xxwidgets_debugger_register row = {name, raw, 0};
        xxwidgets_debugger_register_info info;
        if (profile && xxwidgets_debugger_describe_register(profile->arch, &row, &info))
            return xxwidgets_debug_number_bits(raw, mode, info.bits, buf);
    }
    return xxwidgets_debug_number(raw, mode, buf);
}

/* A pane is reused across launches. A name such as C may be a one-bit
 * carry flag on one CPU and an eight-bit register on another. Share choices
 * between instruction modes of one architecture (e.g. ARM and Thumb). */
static GHashTable *debug_number_formats(xxwidgets_widget *widget, gboolean create)
{
    GObject *tree = G_OBJECT(widget->native);
    GHashTable *profiles = g_object_get_data(tree, "debug-number-formats");
    if (!profiles) {
        if (!create) return NULL;
        profiles = g_hash_table_new_full(g_direct_hash, g_direct_equal, NULL, (GDestroyNotify)g_hash_table_unref);
        g_object_set_data_full(tree, "debug-number-formats", profiles, (GDestroyNotify)g_hash_table_unref);
    }
    const xxwidgets_debugger_view_profile *profile = xxwidgets_debugger_table_profile(widget, NULL);
    gpointer arch = GUINT_TO_POINTER(profile ? profile->arch : XXWIDGETS_DEBUGGER_ARCH_UNKNOWN);
    GHashTable *formats = g_hash_table_lookup(profiles, arch);
    if (!formats && create) {
        formats = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);
        g_hash_table_insert(profiles, arch, formats);
    }
    return formats;
}

/* Store presentation only on the view. Navigation and editing must continue
 * to consume the original hexadecimal model, never a formatted decimal. */
static const char *debug_display_value(xxwidgets_widget *widget, const char *name, const char *raw, char buf[XXNUM_TEXT_SIZE])
{
    GHashTable *formats = debug_number_formats(widget, FALSE);
    if (!formats) return raw;
    const char *key = widget->kind == XXWIDGETS_DEBUGGER_STACK ? "" : name;
    unsigned mode = key ? GPOINTER_TO_UINT(g_hash_table_lookup(formats, key)) : 0;
    return debug_format_number(widget, name, raw, mode, buf);
}

static void debug_choose_format(GtkWidget *item, gpointer data)
{
    if (!gtk_check_menu_item_get_active(GTK_CHECK_MENU_ITEM(item))) return;
    GtkTreeView *tree = data;
    GHashTable *formats = g_object_get_data(G_OBJECT(item), "debug-number-scope");
    const char *key = g_object_get_data(G_OBJECT(item), "debug-number-key");
    gpointer mode = g_object_get_data(G_OBJECT(item), "debug-number-mode");
    if (mode) g_hash_table_replace(formats, g_strdup(key), mode);
    else g_hash_table_remove(formats, key);
    gtk_widget_queue_draw(GTK_WIDGET(tree));
}

static void debug_reset_formats(GtkWidget *tree, GHashTable *formats)
{
    if (!formats || !g_hash_table_size(formats)) return;
    g_hash_table_remove_all(formats);
    gtk_widget_queue_draw(tree);
}

static void debug_reset_formats_activate(GtkWidget *item, gpointer tree)
{
    /* A different CPU can be displayed by the time the menu is activated. */
    debug_reset_formats(GTK_WIDGET(tree), g_object_get_data(G_OBJECT(item), "debug-number-scope"));
}

static void debug_number_menu(xxwidgets_widget *widget, GtkWidget *menu, const char *key, const char *raw)
{
    static const char *const labels[] = {XXW_N_("Hexadecimal"), XXW_N_("Signed decimal"), XXW_N_("Unsigned decimal"), XXW_N_("Binary"),
                                         XXW_N_("Hex bytes"), XXW_N_("Hex 16-bit groups"), XXW_N_("Hex 32-bit groups"), XXW_N_("Hex 64-bit groups"),
                                         XXW_N_("Float32"), XXW_N_("Float64")};
    GtkTreeView *tree = GTK_TREE_VIEW(widget->native);
    GHashTable *formats = debug_number_formats(widget, TRUE);
    if (widget->kind == XXWIDGETS_DEBUGGER_STACK) key = "";
    unsigned selected = GPOINTER_TO_UINT(g_hash_table_lookup(formats, key));
    char buf[XXNUM_TEXT_SIZE];
    gboolean numeric = xxwidgets_debug_number(raw, XXNUM_BINARY, buf) == buf;
    if (selected >= XXNUM_HEX8 && xxwidgets_debug_number(raw, selected, buf) != buf) selected = XXNUM_HEX;
    GtkWidget *display = debug_menu_item(widget, "Display as");
    GtkWidget *copy = debug_menu_item(widget, "Copy as");
    GtkWidget *options = gtk_menu_new(), *copies = gtk_menu_new();
    gtk_menu_item_set_submenu(GTK_MENU_ITEM(display), options);
    gtk_menu_item_set_submenu(GTK_MENU_ITEM(copy), copies);
    gtk_widget_set_sensitive(display, numeric);
    gtk_widget_set_sensitive(copy, numeric);
    GSList *group = NULL;
    for (unsigned i = 0; i < XXNUM_COUNT; ++i) {
        if (i >= XXNUM_HEX8 && xxwidgets_debug_number(raw, i, buf) != buf) continue;
        const char *label = XXW_TR(widget->app, labels[i]);
        GtkWidget *choice = gtk_radio_menu_item_new_with_label(group, label);
        group = gtk_radio_menu_item_get_group(GTK_RADIO_MENU_ITEM(choice));
        gtk_check_menu_item_set_active(GTK_CHECK_MENU_ITEM(choice), selected == i);
        g_object_set_data_full(G_OBJECT(choice), "debug-number-scope", g_hash_table_ref(formats), (GDestroyNotify)g_hash_table_unref);
        g_object_set_data_full(G_OBJECT(choice), "debug-number-key", g_strdup(key), g_free);
        g_object_set_data(G_OBJECT(choice), "debug-number-mode", GUINT_TO_POINTER(i));
        g_signal_connect_object(choice, "toggled", G_CALLBACK(debug_choose_format), tree, 0);
        gtk_menu_shell_append(GTK_MENU_SHELL(options), choice);
        GtkWidget *item = gtk_menu_item_new_with_label(label);
        char *text = g_strdup(debug_format_number(widget, key, raw, i, buf));
        if (numeric) {
            gtk_widget_set_tooltip_text(choice, text);
            gtk_widget_set_tooltip_text(item, text);
        }
        g_object_set_data_full(G_OBJECT(item), "debug-table-text", text, g_free);
        g_signal_connect(item, "activate", G_CALLBACK(debug_table_copy), text);
        gtk_menu_shell_append(GTK_MENU_SHELL(copies), item);
    }
    gtk_menu_shell_append(GTK_MENU_SHELL(menu), display);
    gtk_menu_shell_append(GTK_MENU_SHELL(menu), copy);
    GtkWidget *reset = debug_menu_item(widget, XXW_N_("Reset display formats"));
    gtk_widget_set_sensitive(reset, g_hash_table_size(formats) != 0);
    g_object_set_data_full(G_OBJECT(reset), "debug-number-scope", g_hash_table_ref(formats), (GDestroyNotify)g_hash_table_unref);
    g_signal_connect_object(reset, "activate", G_CALLBACK(debug_reset_formats_activate), tree, 0);
    gtk_menu_shell_append(GTK_MENU_SHELL(menu), reset);
    gtk_menu_shell_append(GTK_MENU_SHELL(menu), gtk_separator_menu_item_new());
}

/* Capture the displayed row when the menu opens. A session refresh may
 * replace the model before the user activates an item. */
static char *debug_table_text(xxwidgets_widget *widget, int column, gboolean display)
{
    GtkTreeView *tree = GTK_TREE_VIEW(widget->native);
    GtkTreeModel *model;
    GtkTreeIter iter;
    if (!gtk_tree_selection_get_selected(gtk_tree_view_get_selection(tree), &model, &iter)) return NULL;
    GString *text = g_string_new(NULL);
    for (int i = 1; i < (int)gtk_tree_view_get_n_columns(tree); ++i) {
        if (column && column != i) continue;
        char *value = NULL;
        gtk_tree_model_get(model, &iter, i, &value, -1);
        if (value && *value) {
            if (text->len) g_string_append_c(text, '\t');
            if (i == 2 && display) {
                char *name = NULL, buf[XXNUM_TEXT_SIZE];
                gtk_tree_model_get(model, &iter, 1, &name, -1);
                g_string_append(text, debug_display_value(widget, name, value, buf));
                g_free(name);
            } else g_string_append(text, value);
        }
        g_free(value);
    }
    return g_string_free(text, FALSE);
}

static char *debug_stack_bytes(xxwidgets_widget *widget, const char *raw, gboolean label)
{
    if (widget->kind != XXWIDGETS_DEBUGGER_STACK) return NULL;
    int big = 0;
    const xxwidgets_debugger_view_profile *profile = xxwidgets_debugger_table_profile(widget, &big);
    char bytes[24];
    if (!profile || !xxwidgets_debug_memory_bytes(raw, profile->word_size, big, bytes)) return NULL;
    if (!label) return g_strdup(bytes);
    return g_strdup_printf("%s (%s)  %s", XXW_TR(widget->app, "Memory bytes"), big ? "BE" : "LE", bytes);
}

static char *debug_selected_stack_bytes(xxwidgets_widget *widget)
{
    char *raw = debug_table_text(widget, 2, FALSE);
    char *bytes = debug_stack_bytes(widget, raw, FALSE);
    g_free(raw);
    return bytes;
}

static char *debug_stack_expression(xxwidgets_widget *widget, int frame)
{
    char text[64];
    return xxwidgets_stack_expression(widget, widget->value, frame, text) ? g_strdup(text) : NULL;
}

static char *debug_string_preview(xxwidgets_widget *widget)
{
    return g_strdup(widget->debugger_string_query(widget->debugger_string_data, widget->value));
}

/* Use the named fields already supplied by the CPU formatter. The summary
 * must reflect the stopped snapshot, independent of display radix. */
static char *debug_flag_tip(xxwidgets_widget *widget, const char *name)
{
    static const struct { const char *name, *description; } fields[] = {
        {"CF", XXW_N_("Carry")}, {"PF", XXW_N_("Even parity of the low byte")}, {"AF", XXW_N_("Auxiliary carry")},
        {"ZF", XXW_N_("Zero")}, {"SF", XXW_N_("Sign")}, {"TF", XXW_N_("Single-step trap")},
        {"IF", XXW_N_("Interrupt enable")}, {"DF", XXW_N_("String operation direction")}, {"OF", XXW_N_("Signed overflow")},
        {"IOPL", XXW_N_("I/O privilege level")}, {"NT", XXW_N_("Nested task")}, {"RF", XXW_N_("Resume")},
        {"VM", XXW_N_("Virtual 8086 mode")}, {"AC", XXW_N_("Alignment check")}, {"VIF", XXW_N_("Virtual interrupt flag")},
        {"VIP", XXW_N_("Virtual interrupt pending")}, {"ID", XXW_N_("Identification")},
        {"N", XXW_N_("Negative")}, {"Z", XXW_N_("Zero")}, {"C", XXW_N_("Carry")}, {"V", XXW_N_("Signed overflow")},
        {"Q", XXW_N_("Cumulative saturation")}, {"GE", XXW_N_("Greater than or equal flags")}, {"E", XXW_N_("Endianness")},
        {"A", XXW_N_("Asynchronous abort mask")}, {"I", XXW_N_("IRQ mask")}, {"F", XXW_N_("FIQ mask")},
        {"T", XXW_N_("Thumb state")}, {"M", XXW_N_("Processor mode")}, {"D", XXW_N_("Debug exception mask")},
        {"EL", XXW_N_("Exception level")}, {"SPSel", XXW_N_("Stack pointer selection")}
    };
    if (!name) return NULL;
    const xxwidgets_debugger_view_profile *profile = xxwidgets_debugger_table_profile(widget, NULL);
    /* This dictionary only describes the x86, ARM and M68K status bits.
     * Other CPUs reuse the same names for unrelated registers (A, D, F). */
    if (profile && profile->arch != XXWIDGETS_DEBUGGER_ARCH_X86_16 && profile->arch != XXWIDGETS_DEBUGGER_ARCH_X86_32 &&
        profile->arch != XXWIDGETS_DEBUGGER_ARCH_X86_64 && profile->arch != XXWIDGETS_DEBUGGER_ARCH_ARM32 &&
        profile->arch != XXWIDGETS_DEBUGGER_ARCH_ARM64 && profile->arch != XXWIDGETS_DEBUGGER_ARCH_M68K) return NULL;
    gboolean m68k = profile && profile->arch == XXWIDGETS_DEBUGGER_ARCH_M68K;
    gboolean summary = (m68k && !strcmp(name, "SR")) || !strcmp(name, "CPSR") || !strcmp(name, "RFLAGS") || !strcmp(name, "EFLAGS") || !strcmp(name, "FLAGS");
    if (!summary) {
        if (m68k) return NULL; /* The register summary already describes each SR field. */
        for (size_t i = 0; i < G_N_ELEMENTS(fields); ++i)
            if (!strcmp(fields[i].name, name)) return g_strdup_printf("%s — %s", name, XXW_TR(widget->app, fields[i].description));
        return NULL;
    }
    GString *text = g_string_new(name);
    unsigned count = 0;
    for (size_t row = 0; row < widget->item_count; ++row) {
        const char *key = xxwidgets_debugger_table_cell(widget, row, 1);
        if (profile) {
            xxwidgets_debugger_register_info info;
            xxwidgets_debugger_register reg;
            if (xxwidgets_debugger_registers_get_row(widget, row, &reg) == XXWIDGETS_OK &&
                xxwidgets_debugger_describe_register(profile->arch, &reg, &info) && info.parent && !strcmp(info.parent, name))
                g_string_append_printf(text, "%s%s=%s", count++ % 5 == 0 ? "\n" : "  ", key, reg.value);
            continue;
        }
        for (size_t i = 0; i < G_N_ELEMENTS(fields); ++i) {
            if (strcmp(fields[i].name, key)) continue;
            const char *value = xxwidgets_debugger_table_cell(widget, row, 2);
            g_string_append_printf(text, "%s%s=%s", count++ % 5 == 0 ? "\n" : "  ", key, value);
            break;
        }
    }
    return g_string_free(text, count == 0);
}

/* Lane zero is the least significant lane, independent of host byte order.
 * Keep FP special values and rounding consistent with Display as. */
static char *debug_vector_tip(xxwidgets_widget *widget, const char *name, const char *raw)
{
    if (!name || !raw) return NULL;
    const char *index = g_str_has_prefix(name, "XMM") ? name + 3 : name[0] == 'V' ? name + 1 : NULL;
    if (!index || !*index || index[strspn(index, "0123456789")]) return NULL;
    const char *digits = g_ascii_strncasecmp(raw, "0x", 2) == 0 ? raw + 2 : raw;
    if (strlen(digits) != 32) return NULL;
    char words[XXNUM_TEXT_SIZE], singles[XXNUM_TEXT_SIZE], doubles[XXNUM_TEXT_SIZE];
    if (xxwidgets_debug_number(raw, XXNUM_HEX32, words) != words ||
        xxwidgets_debug_number(raw, XXNUM_FLOAT32, singles) != singles ||
        xxwidgets_debug_number(raw, XXNUM_FLOAT64, doubles) != doubles) return NULL;
    return g_strdup_printf("\n%s\nHex32    %s\nFloat32  %s\nFloat64  %s",
                           XXW_TR(widget->app, "Hex high to low, floats low to high"), words, singles, doubles);
}

static gboolean debug_register_summary(xxwidgets_widget *widget, const char *name, const char *value, char summary[192])
{
    const xxwidgets_debugger_view_profile *profile = xxwidgets_debugger_table_profile(widget, NULL);
    xxwidgets_debugger_register row = {name, value, 0};
    return profile && xxwidgets_debugger_register_summary(profile->arch, &row, summary, 192) == XXWIDGETS_OK;
}

static gboolean debug_summary_contains(const char *summary, const char *comment)
{
    if (!comment || !*comment) return FALSE;
    const char *detail = strchr(summary, '\n');
    if (detail && !strcmp(detail + 1, comment)) return TRUE;
    if (!g_str_has_prefix(summary, comment)) return FALSE;
    const char *suffix = summary + strlen(comment);
    return !strcmp(suffix, " (1-bit)") || !strcmp(suffix, " (3-bit)");
}

static char *debug_value_details(xxwidgets_widget *widget)
{
    GtkTreeView *tree = GTK_TREE_VIEW(widget->native);
    GtkTreeModel *model;
    GtkTreeIter iter;
    if (!gtk_tree_selection_get_selected(gtk_tree_view_get_selection(tree), &model, &iter)) return NULL;
    char *name = NULL, *raw = NULL, *comment = NULL;
    gtk_tree_model_get(model, &iter, 1, &name, 2, &raw, 3, &comment, -1);
    GString *text = g_string_new(NULL);
    if (name && *name && raw && *raw) {
        g_string_append_printf(text, "%s\t%s", name, raw);
        char summary[192] = {0};
        gboolean described = widget->kind == XXWIDGETS_DEBUGGER_REGISTERS && debug_register_summary(widget, name, raw, summary);
        if (comment && *comment && !debug_summary_contains(summary, comment)) g_string_append_printf(text, "\n%s", comment);
        if (widget->kind == XXWIDGETS_DEBUGGER_REGISTERS) {
            if (described) g_string_append_printf(text, "\n%s", summary);
            char *flags = debug_flag_tip(widget, name);
            if (flags) {
                const char *fields = strchr(flags, '\n');
                g_string_append_printf(text, "\n%s", fields ? fields + 1 : flags);
            }
            g_free(flags);
        }
        char *memory = debug_stack_bytes(widget, raw, TRUE);
        if (memory) g_string_append_printf(text, "\n%s", memory);
        g_free(memory);
        static const struct { unsigned format; const char *label; } formats[] = {
            {XXNUM_HEX8, XXW_N_("Hex bytes")}, {XXNUM_SIGNED, XXW_N_("Signed decimal")},
            {XXNUM_UNSIGNED, XXW_N_("Unsigned decimal")}, {XXNUM_FLOAT32, XXW_N_("Float32")},
            {XXNUM_FLOAT64, XXW_N_("Float64")}, {XXNUM_BINARY, XXW_N_("Binary")}
        };
        for (size_t i = 0; i < G_N_ELEMENTS(formats); ++i) {
            char buf[XXNUM_TEXT_SIZE];
            if (debug_format_number(widget, name, raw, formats[i].format, buf) == buf)
                g_string_append_printf(text, "\n%s\t%s", XXW_TR(widget->app, formats[i].label), buf);
        }
    }
    g_free(name);
    g_free(raw);
    g_free(comment);
    return g_string_free(text, FALSE);
}

static char *debug_instruction_heading(xxwidgets_widget *widget, GtkTreePath *path)
{
    xxwidgets_debugger_instruction row;
    if (gtk_tree_path_get_depth(path) != 1 ||
        xxwidgets_debugger_disasm_get_row(widget, gtk_tree_path_get_indices(path)[0], &row) != XXWIDGETS_OK)
        return NULL;
    const xxwidgets_debugger_view_profile *profile = xxwidgets_debugger_table_profile(widget, NULL);
    if (profile && profile->arch == XXWIDGETS_DEBUGGER_ARCH_IA64)
        return g_strdup_printf("IP 0x%" G_GINT64_MODIFIER "X    Slot %u\nBundle 0x%" G_GINT64_MODIFIER "X    16 bytes",
                               (guint64)row.address, (unsigned)(row.address & 15), (guint64)(row.address & ~UINT64_C(15)));
    /* Only infer a size for complete, space-separated byte cells. */
    const char *p = row.bytes;
    size_t count = 0;
    while (p && *p) {
        if (!g_ascii_isxdigit(p[0]) || !g_ascii_isxdigit(p[1])) break;
        p += 2;
        ++count;
        if (!*p) return g_strdup_printf("0x%" G_GINT64_MODIFIER "X    %" G_GSIZE_FORMAT " %s",
                                        (guint64)row.address, (gsize)count, count == 1 ? "byte" : "bytes");
        if (*p++ != ' ') break;
    }
    return g_strdup_printf("0x%" G_GINT64_MODIFIER "X", (guint64)row.address);
}

static gboolean debug_row_tooltip(GtkWidget *native, gint x, gint y, gboolean keyboard, GtkTooltip *tip, gpointer data)
{
    xxwidgets_widget *widget = data;
    GtkTreeView *tree = GTK_TREE_VIEW(native);
    GtkTreeModel *model;
    GtkTreeIter iter;
    GtkTreePath *path;
    if (!widget->debugger_navigation ||
        !gtk_tree_view_get_tooltip_context(tree, &x, &y, keyboard, &model, &path, &iter)) return FALSE;
    int column = widget->kind == XXWIDGETS_DEBUGGER_DISASM ? 4 : 3;
    char *value = NULL, *comment = NULL;
    gtk_tree_model_get(model, &iter, 2, &value, column, &comment, -1);
    gboolean code = widget->kind == XXWIDGETS_DEBUGGER_DISASM;
    char buf[XXNUM_TEXT_SIZE];
    if (!code && value) {
        char *name = NULL;
        gtk_tree_model_get(model, &iter, 1, &name, -1);
        if (widget->kind == XXWIDGETS_DEBUGGER_REGISTERS && (!comment || !*comment)) {
            g_free(comment);
            comment = debug_flag_tip(widget, name);
            if (!comment) comment = debug_vector_tip(widget, name, value);
        }
        char summary[192];
        if (widget->kind == XXWIDGETS_DEBUGGER_REGISTERS && debug_register_summary(widget, name, value, summary)) {
            gboolean included = debug_summary_contains(summary, comment);
            /* The compact SR annotation lists active flags. Keep the full
             * table, including cleared bits, available on hover. */
            if (included && !strcmp(name, "SR")) {
                g_free(comment);
                comment = debug_flag_tip(widget, name);
                included = FALSE;
            }
            char *combined = g_strjoin("\n", summary, comment && *comment && !included ? comment : NULL, NULL);
            g_free(comment);
            comment = combined;
        }
        char *memory = debug_stack_bytes(widget, value, TRUE);
        if (debug_display_value(widget, name, value, buf) == buf) {
            const char *prefix = g_ascii_strncasecmp(value, "0x", 2) == 0 ? "\n" : "\n0x";
            char *both = g_strconcat(buf, prefix, value, NULL);
            g_free(value);
            value = both;
        }
        if (name && *name) {
            char *heading = g_strconcat(name, "  ", value, NULL);
            g_free(value);
            value = heading;
        }
        if (memory) {
            char *details = g_strjoin("\n", memory, comment && *comment ? comment : NULL, NULL);
            g_free(comment);
            comment = details;
            g_free(memory);
        }
        g_free(name);
    }
    gboolean show = (comment && *comment) || (code && value && *value) || (value && strchr(value, '\n')) ||
                    (widget->kind == XXWIDGETS_DEBUGGER_REGISTERS && value && strlen(value) > 16);
    if (show) {
        char *instruction = NULL;
        if (code) {
            gtk_tree_model_get(model, &iter, 3, &instruction, -1);
            char *heading = debug_instruction_heading(widget, path);
            if (heading) {
                char *bytes = g_strjoin("\n", heading, value, NULL);
                g_free(heading);
                g_free(value);
                value = bytes;
            }
        }
        char *text = code ? g_strjoin("\n", value ? value : "", instruction ? instruction : "",
                                      comment && *comment ? comment : NULL, NULL) :
                            g_strjoin("\n", value, comment && *comment ? comment : NULL, NULL);
        g_free(instruction);
        gtk_tooltip_set_text(tip, text);
        gtk_tree_view_set_tooltip_row(tree, tip, path);
        g_free(text);
    }
    gtk_tree_path_free(path);
    g_free(comment);
    g_free(value);
    return show;
}

static const char *const *debug_copy_labels(xxwidgets_widget *widget)
{
    static const char *const code[] = {XXW_N_("Copy line"), XXW_N_("Copy address"), XXW_N_("Copy bytes"), XXW_N_("Copy instruction"), XXW_N_("Copy comment")};
    static const char *const regs[] = {XXW_N_("Copy line"), XXW_N_("Copy register"), XXW_N_("Copy value"), XXW_N_("Copy comment")};
    static const char *const stack[] = {XXW_N_("Copy line"), XXW_N_("Copy address"), XXW_N_("Copy value"), XXW_N_("Copy comment")};
    return widget->kind == XXWIDGETS_DEBUGGER_REGISTERS ? regs : widget->kind == XXWIDGETS_DEBUGGER_STACK ? stack : code;
}

enum { DEBUG_CODE_LISTING, DEBUG_CODE_INSTRUCTIONS, DEBUG_CODE_BYTES };
static const char *const debug_code_copy_names[] = {
    XXW_N_("Copy visible listing"), XXW_N_("Copy visible instructions"), XXW_N_("Copy visible bytes")
};

/* Use the current viewport, including partially visible boundary rows.
 * Take the same snapshot at popup time as the single-row copy actions.
 * No cursor movement or new reads from the debuggee are needed. */
static char *debug_visible_code(GtkTreeView *tree, unsigned int format)
{
    GtkTreePath *first = NULL, *last = NULL;
    if (!gtk_tree_view_get_visible_range(tree, &first, &last)) return NULL;
    GtkTreeModel *model = gtk_tree_view_get_model(tree);
    GtkTreeIter iter;
    int count = gtk_tree_path_get_indices(last)[0] - gtk_tree_path_get_indices(first)[0] + 1;
    gboolean valid = gtk_tree_model_get_iter(model, &iter, first);
    gtk_tree_path_free(first);
    gtk_tree_path_free(last);
    GString *text = g_string_new(NULL);
    for (; valid && count > 0; --count, valid = gtk_tree_model_iter_next(model, &iter)) {
        if (format == DEBUG_CODE_LISTING) {
            char *address = NULL, *bytes = NULL, *instruction = NULL, *comment = NULL;
            gtk_tree_model_get(model, &iter, 1, &address, 2, &bytes, 3, &instruction, 4, &comment, -1);
            if (text->len) g_string_append_c(text, '\n');
            g_string_append_printf(text, "%s\t%s\t%s", address ? address : "", bytes ? bytes : "", instruction ? instruction : "");
            if (comment && *comment) {
                g_string_append_c(text, '\t');
                g_string_append(text, comment);
            }
            g_free(address);
            g_free(bytes);
            g_free(instruction);
            g_free(comment);
        } else {
            char *value = NULL;
            gtk_tree_model_get(model, &iter, format == DEBUG_CODE_BYTES ? 2 : 3, &value, -1);
            if (value && *value) {
                if (text->len) g_string_append_c(text, format == DEBUG_CODE_BYTES ? ' ' : '\n');
                g_string_append(text, value);
            }
            g_free(value);
        }
    }
    return g_string_free(text, FALSE);
}

static const char *const debug_register_copy_names[] = {XXW_N_("Copy all registers"), XXW_N_("Copy changed registers")};
static const char *const debug_stack_copy_names[] = {XXW_N_("Copy all stack words"), XXW_N_("Copy changed stack words")};

static const char *const *debug_block_labels(const xxwidgets_widget *widget)
{
    if (widget->kind == XXWIDGETS_DEBUGGER_REGISTERS) return debug_register_copy_names;
    if (widget->kind == XXWIDGETS_DEBUGGER_STACK) return debug_stack_copy_names;
    return NULL;
}

static gboolean debug_row_changed(const xxwidgets_widget *widget, size_t i)
{
    if (widget->kind == XXWIDGETS_DEBUGGER_REGISTERS) {
        xxwidgets_debugger_register row;
        return xxwidgets_debugger_registers_get_row(widget, i, &row) == XXWIDGETS_OK && (row.flags & XXWIDGETS_DEBUGGER_CHANGED);
    }
    xxwidgets_debugger_stack_entry row;
    return xxwidgets_debugger_stack_get_row(widget, i, &row) == XXWIDGETS_OK && (row.flags & XXWIDGETS_DEBUGGER_CHANGED);
}

static char *debug_value_block(xxwidgets_widget *widget, gboolean changed_only)
{
    GString *all = g_string_new(NULL);
    for (size_t i = 0; i < widget->item_count; ++i) {
        if (changed_only && !debug_row_changed(widget, i)) continue;
        if (all->len) g_string_append_c(all, '\n');
        char buf[XXNUM_TEXT_SIZE];
        const char *name = xxwidgets_debugger_table_cell(widget, i, 1);
        const char *value = xxwidgets_debugger_table_cell(widget, i, 2);
        g_string_append_printf(all, "%s\t%s", name, debug_display_value(widget, name, value, buf));
    }
    return g_string_free(all, FALSE);
}

static gboolean debug_scalar_value(const char *value)
{
    const char *digits = value && g_ascii_strncasecmp(value, "0x", 2) == 0 ? value + 2 : value;
    return digits && *digits && strlen(digits) <= 16 && strspn(digits, "0123456789abcdefABCDEF") == strlen(digits);
}

/* Both entry points must consult the controller about the current stop and
 * the selected word. The event opens the editor, including for +/- previews. */
static int debug_edit_row(xxwidgets_widget *widget, const char *value)
{
    int row = widget->value;
    if (widget->debugger_target_actions_disabled || row < 0 || !widget->debugger_row_query || !debug_scalar_value(value)) return -1;
    return widget->debugger_row_query(widget->debugger_row_data, widget, row) ? row : -1;
}

/* Own the snapshot until the popup closes, even if the selection changes. */
static void debug_copy_item(GtkWidget *menu, xxwidgets_widget *widget, const char *label, char *text)
{
    GtkWidget *item = debug_menu_item(widget, label);
    gtk_widget_set_sensitive(item, text && *text);
    g_object_set_data_full(G_OBJECT(item), "debug-table-text", text, g_free);
    g_signal_connect(item, "activate", G_CALLBACK(debug_table_copy), text);
    gtk_menu_shell_append(GTK_MENU_SHELL(menu), item);
}

static gboolean debug_table_popup(GtkWidget *native, gpointer data)
{
    xxwidgets_widget *widget = data;
    const char *const *labels = debug_copy_labels(widget);
    size_t count = xxwidgets_debugger_table_column_count(widget);
    if (!xxwidgets_focusable(widget) || !gtk_tree_selection_count_selected_rows(gtk_tree_view_get_selection(GTK_TREE_VIEW(native)))) return FALSE;
    GtkWidget *menu = gtk_menu_new();
    gtk_menu_attach_to_widget(GTK_MENU(menu), native, NULL);
    g_signal_connect_swapped(menu, "selection-done", G_CALLBACK(gtk_widget_destroy), menu);
    if (widget->kind == XXWIDGETS_DEBUGGER_DISASM) {
        if (widget->debugger_navigation) {
            if (widget->debugger_row_query) {
                int row = widget->debugger_row_query(widget->debugger_row_data, widget, widget->value) ? widget->value : -1;
                debug_follow_item(menu, widget, XXWIDGETS_EVENT_FOLLOW_OPERAND, row);
                debug_follow_item(menu, widget, XXWIDGETS_EVENT_OPERAND_HEX, row);
                debug_follow_item(menu, widget, XXWIDGETS_EVENT_OPERAND_DISASM, row);
                debug_follow_item(menu, widget, XXWIDGETS_EVENT_COPY_OPERAND_ADDRESS, row);
            }
            debug_follow_item(menu, widget, XXWIDGETS_EVENT_FOLLOW_HEX, widget->value);
            debug_follow_item(menu, widget, XXWIDGETS_EVENT_GOTO_ADDRESS, 0);
            debug_follow_item(menu, widget, XXWIDGETS_EVENT_GOTO_PC, 0);
            debug_history_items(menu, widget);
            debug_address_items(menu, widget, widget->value);
            debug_follow_item(menu, widget, XXWIDGETS_EVENT_TOGGLE_BREAKPOINT, widget->value);
            if (widget->debugger_shortcut && widget->debugger_shortcut(widget->debugger_shortcut_data, "Run to Cursor")) {
                const char *text = widget->value >= 0 ? xxwidgets_debugger_table_cell(widget, widget->value, 3) : NULL;
                int decoded = text && *text && strcmp(text, "(bad)") != 0;
                debug_follow_item(menu, widget, XXWIDGETS_EVENT_RUN_CURSOR, decoded ? widget->value : -1);
            }
            gtk_menu_shell_append(GTK_MENU_SHELL(menu), gtk_separator_menu_item_new());
        }
    } else {
        char *value = debug_table_text(widget, 2, FALSE);
        gboolean valid = debug_scalar_value(value);
        if (widget->debugger_navigation) {
            char *key = debug_table_text(widget, 1, FALSE);
            debug_number_menu(widget, menu, key, value);
            if (widget->debugger_row_query) {
                int row = debug_edit_row(widget, value);
                debug_follow_item(menu, widget, XXWIDGETS_EVENT_EDIT_VALUE, row);
                debug_follow_item(menu, widget, XXWIDGETS_EVENT_INCREMENT_VALUE, row);
                debug_follow_item(menu, widget, XXWIDGETS_EVENT_DECREMENT_VALUE, row);
                gtk_menu_shell_append(GTK_MENU_SHELL(menu), gtk_separator_menu_item_new());
            }
            g_free(key);
        }
        g_free(value);
        debug_follow_item(menu, widget, XXWIDGETS_EVENT_FOLLOW_HEX, valid ? widget->value : -1);
        debug_follow_item(menu, widget, XXWIDGETS_EVENT_FOLLOW_DISASM, valid ? widget->value : -1);
        if (widget->debugger_navigation) {
            debug_address_items(menu, widget, valid ? widget->value : -1);
            debug_follow_item(menu, widget, XXWIDGETS_EVENT_FOLLOW_STACK, valid ? widget->value : -1);
            if (widget->kind == XXWIDGETS_DEBUGGER_STACK) {
                debug_follow_item(menu, widget, XXWIDGETS_EVENT_STACK_SLOT_HEX, widget->value);
                debug_stack_pointers(menu, widget);
                debug_history_items(menu, widget);
            }
            debug_follow_item(menu, widget, XXWIDGETS_EVENT_GOTO_ADDRESS, 0);
        }
        gtk_menu_shell_append(GTK_MENU_SHELL(menu), gtk_separator_menu_item_new());
    }
    for (guint i = 0; i < count; ++i)
        debug_copy_item(menu, widget, labels[i], debug_table_text(widget, (int)i, TRUE));
    if (widget->kind == XXWIDGETS_DEBUGGER_STACK && xxwidgets_debugger_table_profile(widget, NULL)) {
        debug_copy_item(menu, widget, XXW_N_("Copy memory bytes"), debug_selected_stack_bytes(widget));
        debug_copy_item(menu, widget, XXW_N_("Copy SP expression"), debug_stack_expression(widget, 0));
        debug_copy_item(menu, widget, XXW_N_("Copy frame expression"), debug_stack_expression(widget, 1));
    }
    if (widget->debugger_string_query)
        debug_copy_item(menu, widget, XXW_N_("Copy string"), debug_string_preview(widget));
    if (widget->kind == XXWIDGETS_DEBUGGER_DISASM) {
        gtk_menu_shell_append(GTK_MENU_SHELL(menu), gtk_separator_menu_item_new());
        for (unsigned int i = 0; i < G_N_ELEMENTS(debug_code_copy_names); ++i)
            debug_copy_item(menu, widget, debug_code_copy_names[i], debug_visible_code(GTK_TREE_VIEW(native), i));
    }
    const char *const *blocks = debug_block_labels(widget);
    if (blocks) {
        debug_copy_item(menu, widget, XXW_N_("Copy value details"), debug_value_details(widget));
        for (unsigned i = 0; i < 2; ++i)
            debug_copy_item(menu, widget, blocks[i], debug_value_block(widget, i != 0));
    }
    show_table_menu(GTK_TREE_VIEW(native), menu, TRUE, 0, gtk_get_current_event_time());
    return TRUE;
}

static gboolean debug_table_button(GtkWidget *native, GdkEventButton *event, gpointer data)
{
    GtkTreePath *path;
    GtkTreeView *tree = GTK_TREE_VIEW(native);
    if (event->button != 3 || event->window != gtk_tree_view_get_bin_window(tree) ||
        !gtk_tree_view_get_path_at_pos(tree, event->x, event->y, &path, NULL, NULL, NULL)) return FALSE;
    gtk_widget_grab_focus(native);
    gtk_tree_view_set_cursor(tree, path, NULL, FALSE);
    gtk_tree_path_free(path);
    return debug_table_popup(native, data);
}

static gboolean debug_table_key(GtkWidget *native, GdkEventKey *event, gpointer data)
{
    if (debug_navigation_key(data, event)) return TRUE;
    if (plain_menu_key(event) || debug_match(data, event, "Context menu")) return debug_table_popup(native, data);
    xxwidgets_widget *widget = data;
    if ((widget->kind == XXWIDGETS_DEBUGGER_REGISTERS || widget->kind == XXWIDGETS_DEBUGGER_STACK) &&
        widget->debugger_navigation && xxwidgets_focusable(widget) && debug_match(widget, event, "Reset display formats")) {
        debug_reset_formats(native, debug_number_formats(widget, FALSE));
        return TRUE;
    }
    if ((widget->kind == XXWIDGETS_DEBUGGER_REGISTERS || widget->kind == XXWIDGETS_DEBUGGER_STACK) &&
        widget->debugger_navigation && widget->debugger_row_query && xxwidgets_focusable(widget)) {
        static const struct {
            const char *name;
            xxwidgets_event_type type;
        } edits[] = {{"Edit value...", XXWIDGETS_EVENT_EDIT_VALUE}, {"Increment", XXWIDGETS_EVENT_INCREMENT_VALUE},
                     {"Decrement", XXWIDGETS_EVENT_DECREMENT_VALUE}};
        for (size_t i = 0; i < G_N_ELEMENTS(edits); ++i) {
            if (!debug_match(widget, event, edits[i].name)) continue;
            char *raw = debug_table_text(widget, 2, FALSE);
            int row = debug_edit_row(widget, raw);
            g_free(raw);
            if (row >= 0) xxwidgets_emit(widget, edits[i].type, row);
            return TRUE;
        }
    }
    if (widget->kind == XXWIDGETS_DEBUGGER_DISASM) {
        for (unsigned int i = 0; i < G_N_ELEMENTS(debug_code_copy_names); ++i) {
            if (!debug_match(widget, event, debug_code_copy_names[i])) continue;
            char *block = debug_visible_code(GTK_TREE_VIEW(native), i);
            debug_table_copy(native, block);
            g_free(block);
            return TRUE;
        }
    }
    char *text = NULL;
    const char *const *blocks = debug_block_labels(widget);
    if (widget->debugger_string_query && debug_match(widget, event, "Copy string"))
        text = debug_string_preview(widget);
    else if (widget->kind == XXWIDGETS_DEBUGGER_STACK && debug_match(widget, event, "Copy memory bytes"))
        text = debug_selected_stack_bytes(widget);
    else if (widget->kind == XXWIDGETS_DEBUGGER_STACK && debug_match(widget, event, "Copy SP expression"))
        text = debug_stack_expression(widget, 0);
    else if (widget->kind == XXWIDGETS_DEBUGGER_STACK && debug_match(widget, event, "Copy frame expression"))
        text = debug_stack_expression(widget, 1);
    else if (blocks && debug_match(widget, event, "Copy value details")) text = debug_value_details(widget);
    else if (blocks && debug_match(widget, event, blocks[0])) text = debug_value_block(widget, FALSE);
    else if (blocks && debug_match(widget, event, blocks[1])) text = debug_value_block(widget, TRUE);
    else {
        const char *const *labels = debug_copy_labels(widget);
        size_t count = xxwidgets_debugger_table_column_count(widget), i = 0;
        while (i < count && !debug_match(widget, event, labels[i])) ++i;
        if (i == count) {
            /* GTK also binds Shift+F10 to popup-menu. Once the debugger
             * remaps it, do not let the built-in binding open a second path. */
            return widget->debugger_navigation && widget->debugger_shortcut && event->keyval == GDK_KEY_F10 &&
                   (event->state & gtk_accelerator_get_default_mod_mask()) == GDK_SHIFT_MASK;
        }
        text = debug_table_text(widget, (int)i, TRUE);
    }
    debug_table_copy(native, text);
    g_free(text);
    return TRUE;
}

static void debug_value_cell(GtkTreeViewColumn *column, GtkCellRenderer *cell, GtkTreeModel *model, GtkTreeIter *iter, gpointer data)
{
    xxwidgets_widget *w = data;
    size_t col = GPOINTER_TO_UINT(g_object_get_data(G_OBJECT(column), "debug-column"));
    GtkTreePath *path = gtk_tree_model_get_path(model, iter);
    size_t row = xxwidgets_tabular_model_row(w, (size_t)gtk_tree_path_get_indices(path)[0]);
    gtk_tree_path_free(path);
    xxwidgets_cell_info info = {col, xxwidgets_debugger_table_cell(w, row, col), xxwidgets_debugger_table_cell(w, row, 0),
                                xxwidgets_debugger_table_cell(w, row, 1), xxwidgets_debugger_table_cell(w, row, 3), -1, 0, 0};
    char buf[XXNUM_TEXT_SIZE];
    if (col == 2) {
        info.text = debug_display_value(w, info.name, info.text, buf);
        g_object_set(cell, "text", info.text, NULL);
    }
    gboolean changed = col == 2 && strchr(info.marker, '*');
    const char *accent = NULL;
    if (changed && !w->cell_colors) {
        GdkRGBA fg = {0};
        GtkWidget *tree = gtk_tree_view_column_get_tree_view(column);
        if (tree) gtk_style_context_get_color(gtk_widget_get_style_context(tree), GTK_STATE_FLAG_NORMAL, &fg);
        accent = fg.red + fg.green + fg.blue > 1.5 ? "#ff947d" : "#a32d19";
    }
    PangoAttrList *attrs = NULL;
    if (w->cell_colors && !gtk_tree_selection_iter_is_selected(gtk_tree_view_get_selection(GTK_TREE_VIEW(w->native)), iter)) {
        xxwidgets_color_span spans[4];
        size_t count = w->cell_colors(w->cell_colors_context, &info, spans, G_N_ELEMENTS(spans));
        if (count) {
            attrs = pango_attr_list_new();
            for (size_t i = 0; i < count && i < G_N_ELEMENTS(spans); ++i) apply_color_span(attrs, &spans[i]);
        }
    }
    gtk_widget_state *state = w->platform;
    gboolean bold = state->listing_font && pango_font_description_get_weight(state->listing_font) >= PANGO_WEIGHT_BOLD;
    g_object_set(cell, "weight", changed || bold ? PANGO_WEIGHT_BOLD : PANGO_WEIGHT_NORMAL,
                 "foreground", accent, "attributes", attrs, NULL);
    if (attrs) pango_attr_list_unref(attrs);
}

static void gtk_disasm_cell(GtkTreeViewColumn *column, GtkCellRenderer *cell, GtkTreeModel *model, GtkTreeIter *iter, gpointer data)
{
    xxwidgets_widget *w = data;
    gtk_app_state *app = w->app->platform;
    GtkTreePath *path = gtk_tree_model_get_path(model, iter);
    int *indices = gtk_tree_path_get_indices(path);
    size_t row = indices ? (size_t)indices[0] : SIZE_MAX;
    size_t col = (size_t)GPOINTER_TO_UINT(g_object_get_data(G_OBJECT(column), "disasm-column"));
    gtk_widget_state *state = w->platform;
    const PangoFontDescription *font = state->listing_font ? state->listing_font : app->fonts[XXWIDGETS_FONT_DISASM_VIEWS];
    g_object_set(cell, "font-desc", font, "family", font && pango_font_description_get_family(font) ? pango_font_description_get_family(font) : "monospace", NULL);
    int selected = gtk_tree_selection_iter_is_selected(gtk_tree_view_get_selection(GTK_TREE_VIEW(w->native)), iter);
    xxwidgets_disasm_span spans[128];
    size_t count = xxwidgets_disasm_spans(w, row, col, selected, spans, 128);
    PangoAttrList *attributes = count ? pango_attr_list_new() : NULL;
    for (size_t i = 0; i < count; ++i) apply_color_span(attributes, &spans[i]);
    g_object_set(cell, "attributes", attributes, NULL);
    if (attributes) pango_attr_list_unref(attributes);
    gtk_tree_path_free(path);
}

static void gtk_hex_cell(GtkTreeViewColumn *column, GtkCellRenderer *cell, GtkTreeModel *model, GtkTreeIter *iter, gpointer data)
{
    xxwidgets_widget *w = data;
    GtkTreePath *path = gtk_tree_model_get_path(model, iter);
    size_t row = (size_t)gtk_tree_path_get_indices(path)[0];
    size_t col = GPOINTER_TO_UINT(g_object_get_data(G_OBJECT(column), "hex-column"));
    if (col == 2) {
        g_object_set_data(G_OBJECT(cell), "hex-widget", w);
        g_object_set_data(G_OBJECT(cell), "hex-row", GUINT_TO_POINTER((guint)row));
        /* The symbol renderer paints its own text, highlights and selection.
         * Keep the GTK cell background but skip unused text attributes. */
        GdkRGBA background = gtk_palette_background(gtk_widget_get_style_context(GTK_WIDGET(w->native)), GTK_STATE_FLAG_NORMAL);
        g_object_set(cell, "cell-background-rgba", &background, NULL);
        gtk_tree_path_free(path);
        return;
    }
    xxwidgets_hex_span spans[64];
    /* Numeric cells cannot cross a row boundary. Symbol cells can, and
     * are handled by gtk_hex_symbol_render above. */
    size_t count = 0;
    if (col == 1 && w->hex_selection_length && w->hex_columns &&
        row >= w->hex_selection / w->hex_columns && row <= (w->hex_selection + w->hex_selection_length - 1) / w->hex_columns)
        count = xxwidgets_hexview_selection_spans(w, row, col, spans);
    int bold_nonzero = 0;
    if (col == 1) xxwidgets_hexview_get_bold_nonzero(w, &bold_nonzero);
    gboolean have_highlights = col == 1 && w->hex_highlight_count;
    PangoAttrList *attributes = (count || bold_nonzero || have_highlights || w->cell_colors) ? pango_attr_list_new() : NULL;
    if (bold_nonzero) {
        /* Weight is the only overridden font attribute; family, size and style
         * continue to come from the configured table font. */
        pango_attr_list_insert(attributes, pango_attr_weight_new(PANGO_WEIGHT_NORMAL));
        xxwidgets_hex_span bold[64];
        size_t bold_count = xxwidgets_hexview_bold_spans(w, row, col, bold);
        for (size_t i = 0; i < bold_count; ++i) {
            PangoAttribute *weight = pango_attr_weight_new(PANGO_WEIGHT_BOLD);
            weight->start_index = (guint)bold[i].start;
            weight->end_index = (guint)(bold[i].start + bold[i].length);
            pango_attr_list_change(attributes, weight);
        }
    }
    GdkRGBA foreground, background, selected, selected_text;
    GtkStyleContext *style = gtk_widget_get_style_context(GTK_WIDGET(w->native));
    gtk_style_context_get_color(style, GTK_STATE_FLAG_NORMAL, &foreground);
    background = gtk_palette_background(style, GTK_STATE_FLAG_NORMAL);
    if (count) {
        gtk_style_context_get_color(style, GTK_STATE_FLAG_SELECTED, &selected_text);
        selected = gtk_palette_background(style, GTK_STATE_FLAG_SELECTED);
    }
    xxwidgets_hex_span all[64];
    size_t all_count = col == 1 && (w->cell_colors || have_highlights) ? xxwidgets_hexview_spans(w, row, col, all) : 0;
    if (w->cell_colors) {
        const char *text = xxwidgets_hexview_cell(w, row, col);
        if (!col) {
            xxwidgets_color_span color = hex_color(w, col, text, NULL);
            apply_color_span(attributes, &color);
        }
        for (size_t i = 0; i < all_count; ++i) {
            xxwidgets_color_span color = hex_color(w, col, text, &all[i]);
            apply_color_span(attributes, &color);
        }
    }
    for (size_t i = 0; have_highlights && i < all_count; ++i) {
        uint32_t rgb;
        if (!xxwidgets_hexview_highlight_span(w, all[i].offset, all[i].bytes, &rgb)) continue;
        PangoAttribute *tint = pango_attr_background_new((guint16)(((rgb >> 16) & 255) * 257), (guint16)(((rgb >> 8) & 255) * 257), (guint16)((rgb & 255) * 257));
        tint->start_index = (guint)all[i].start;
        tint->end_index = (guint)(all[i].start + all[i].length);
        pango_attr_list_change(attributes, tint);
    }
    for (size_t i = 0; i < count; ++i) {
        PangoAttribute *bg = pango_attr_background_new((guint16)(selected.red * 65535), (guint16)(selected.green * 65535), (guint16)(selected.blue * 65535));
        PangoAttribute *fg =
            pango_attr_foreground_new((guint16)(selected_text.red * 65535), (guint16)(selected_text.green * 65535), (guint16)(selected_text.blue * 65535));
        bg->start_index = fg->start_index = (guint)spans[i].start;
        bg->end_index = fg->end_index = (guint)(spans[i].start + spans[i].length);
        pango_attr_list_change(attributes, bg);
        pango_attr_list_change(attributes, fg);
    }
    /* A renderer-wide foreground overrides a Pango span starting at byte zero
     * (most noticeably the address column). Let the theme supply the fallback. */
    g_object_set(cell, "attributes", attributes, "foreground-rgba", &foreground, "foreground-set", !w->cell_colors,
                 "cell-background-rgba", &background, NULL);
    if (attributes) pango_attr_list_unref(attributes);
    gtk_tree_path_free(path);
}
static void gtk_hex_header(GtkTreeViewColumn *column, gpointer data)
{
    gtk_hex_menu(data, GPOINTER_TO_UINT(g_object_get_data(G_OBJECT(column), "hex-column")), 0, gtk_get_current_event_time());
}
static gboolean gtk_hex_header_right(GtkWidget *button, GdkEventButton *event, gpointer data)
{
    if (event->button != 3) return FALSE;
    gtk_hex_menu(data, GPOINTER_TO_UINT(g_object_get_data(G_OBJECT(button), "hex-column")), 3, event->time);
    return TRUE;
}
static gboolean disasm_relayout(GtkWidget *tree, GdkFrameClock *clock, gpointer data)
{
    (void)clock;
    (void)data;
    gtk_widget_queue_resize(tree);
    return G_SOURCE_REMOVE;
}

/* Reserve room for the mnemonic when the pane gets narrow. Remember
 * the last automatic width so a user resize survives subsequent stops. */
static void fit_disasm_bytes(GtkWidget *native, GtkAllocation *allocation, gpointer data)
{
    xxwidgets_widget *widget = data;
    gtk_widget_state *state = widget->platform;
    if (!widget->debugger_navigation || !state || !state->disasm_bytes_natural) return;
    GtkTreeViewColumn *bytes = gtk_tree_view_get_column(GTK_TREE_VIEW(native), 2);
    int fixed = gtk_tree_view_column_get_fixed_width(bytes);
    if (state->disasm_bytes_auto && fixed != state->disasm_bytes_auto) return;
    int width = allocation ? allocation->width : gtk_widget_get_allocated_width(native);
    int budget = MAX(state->disasm_bytes_minimum, width / 4);
    int target = MIN(state->disasm_bytes_natural, budget);
    state->disasm_bytes_auto = target;
    if (fixed != target) {
        gtk_tree_view_column_set_fixed_width(bytes, target);
        /* GTK ignores resize requests made inside size-allocate. The
         * widget owns this one-shot callback, even on early destruction. */
        if (allocation) gtk_widget_add_tick_callback(native, disasm_relayout, NULL, NULL);
    }
}

static void debugger_fit_columns(xxwidgets_widget *widget, gboolean reset)
{
    GtkTreeView *tree = GTK_TREE_VIEW(widget->native);
    size_t column, columns = xxwidgets_tabular_column_count(widget);
    for (column = 0; column < columns; ++column) {
        GtkTreeViewColumn *native_column = gtk_tree_view_get_column(tree, (gint)column);
        GList *cells = gtk_cell_layout_get_cells(GTK_CELL_LAYOUT(native_column));
        PangoLayout *layout = gtk_hex_layout(GTK_WIDGET(tree), cells ? cells->data : NULL, "0");
        double cell_width = gtk_hex_character_width(layout);
        int needed = (int)ceil(xxwidgets_tabular_column_width(widget, column) * cell_width) + 12;
        /* Leave room for pointer strings beside scalar registers.
         * Wide vector values remain available by resizing or hovering. */
        if (widget->debugger_navigation && widget->kind == XXWIDGETS_DEBUGGER_REGISTERS && column == 2)
            needed = (int)ceil(18 * cell_width) + 12;
        int current = gtk_tree_view_column_get_width(native_column);
        int fixed = gtk_tree_view_column_get_fixed_width(native_column);
        if (fixed > current) current = fixed;
        /* Grow for a wider model without undoing manual widening. */
        if (widget->debugger_navigation && widget->kind == XXWIDGETS_DEBUGGER_DISASM && column == 2) {
            gtk_widget_state *state = widget->platform;
            state->disasm_bytes_natural = needed;
            state->disasm_bytes_minimum = (int)ceil(8 * cell_width) + 12;
            fit_disasm_bytes(GTK_WIDGET(tree), NULL, widget);
        } else if (reset || needed > current) gtk_tree_view_column_set_fixed_width(native_column, needed);
        g_object_unref(layout);
        g_list_free(cells);
    }
}

static void gtk_hex_resized(GObject *column, GParamSpec *property, gpointer data)
{
    xxwidgets_widget *widget = data;
    size_t index = GPOINTER_TO_UINT(g_object_get_data(column, "hex-column"));
    (void)property;
    if (!widget->app->syncing && index < 3) {
        int cell = gtk_hex_cell_width(widget);
        int pixels = gtk_tree_view_column_get_width(GTK_TREE_VIEW_COLUMN(column));
        /* Automatic allocation must not pin the layout to the old row size. */
        if (pixels != (int)xxwidgets_hexview_column_width(widget, index) * cell &&
            pixels == gtk_tree_view_column_get_fixed_width(GTK_TREE_VIEW_COLUMN(column)))
            widget->hex_widths[index] = MAX(4, (pixels + cell / 2) / cell);
    }
}

static void scanresults_selected(GtkTreeSelection *selection, gpointer data)
{
    xxwidgets_widget *widget = data;
    (void)selection;
    if (widget->app->syncing || !xxwidgets_focusable(widget)) return;
    int previous = widget->value;
    scanresults_selection_read(widget);
    if (widget->kind == XXWIDGETS_HEXVIEW) {
        int selected = widget->value;
        widget->value = previous;
        if (xxwidgets_hexview_selection_input(widget, selected) != XXWIDGETS_OK) return;
    }
    xxwidgets_emit(widget, XXWIDGETS_EVENT_SELECT, widget->value);
}

static void sync_tabular_store(const xxwidgets_widget *widget, GtkListStore *store)
{
    const gtk_widget_state *state = widget->platform;
    size_t rows = xxwidgets_tabular_rows(widget), first = 0, end = rows;
    size_t current = (size_t)gtk_tree_model_iter_n_children(GTK_TREE_MODEL(store), NULL);
    /* Clearing the model makes GTK align the new cursor with the top
     * of the viewport, even when the next instruction was visible. */
    gboolean reuse = widget->debugger_navigation && rows == current, splice = FALSE;
    if (widget->kind == XXWIDGETS_TABLE && widget->table_dirty_count && state->rendered_hex_revision + 1 == xxwidgets_row_revision(widget)) {
        /* One edit can enter or leave a filter. The store already holds
         * the unchanged suffix and GTK shifts it on insertion/removal. */
        size_t row = widget->table_dirty_first;
        GtkTreeIter iter;
        if (row == SIZE_MAX && rows == current) return;
        if (current == rows + 1 && row < current && gtk_tree_model_iter_nth_child(GTK_TREE_MODEL(store), &iter, NULL, (gint)row)) {
            gtk_list_store_remove(store, &iter);
            return;
        }
        if (row < rows && (rows == current || rows == current + 1)) {
            splice = TRUE;
            first = row;
            end = row + 1;
            reuse = rows == current;
        }
    }
    if (!reuse && !splice) gtk_list_store_clear(store);
    /* Publish complete rows. Updating one cell at a time emits a
     * row-changed signal and invalidates the layout for every cell. */
    size_t columns = xxwidgets_tabular_column_count(widget);
    gint *indices = g_new(gint, columns);
    GValue *values = g_new0(GValue, columns);
    for (size_t column = 0; column < columns; ++column) {
        indices[column] = (gint)column;
        g_value_init(&values[column], G_TYPE_STRING);
    }
    for (size_t row = first; row < end; ++row) {
        GtkTreeIter iter;
        for (size_t column = 0; column < columns; ++column)
            g_value_set_string(&values[column], xxwidgets_tabular_cell(widget, row, column));
        if (reuse) {
            gtk_tree_model_iter_nth_child(GTK_TREE_MODEL(store), &iter, NULL, (gint)row);
            gtk_list_store_set_valuesv(store, &iter, indices, values, (gint)columns);
        } else {
            gtk_list_store_insert_with_valuesv(store, &iter, splice ? (gint)row : -1, indices, values, (gint)columns);
        }
    }
    for (size_t column = 0; column < columns; ++column) g_value_unset(&values[column]);
    g_free(values);
    g_free(indices);
}

static void scanresults_sync(xxwidgets_widget *widget)
{
    gtk_widget_state *state = widget->platform;
    GtkTreeView *tree = GTK_TREE_VIEW(widget->native);
    GtkTreeSelection *selection = gtk_tree_view_get_selection(tree);
    GtkListStore *store = GTK_LIST_STORE(gtk_tree_view_get_model(tree));
    int refreshed = state->rendered_hex_revision != xxwidgets_row_revision(widget);
    int previous = widget->value;
    if (widget->kind == XXWIDGETS_MEMORY_MAP && state->memory_map_compact != widget->memory_map_compact) {
        size_t columns = xxwidgets_tabular_column_count(widget);
        for (size_t i = 0; i < 6; ++i) {
            GtkTreeViewColumn *column = gtk_tree_view_get_column(tree, (gint)i);
            gtk_tree_view_column_set_visible(column, i < columns);
            if (state->filters[i]) gtk_widget_set_visible(state->filters[i], i < columns);
            if (i < columns) {
                gtk_tree_view_column_set_title(column, xxwidgets_tabular_column_title(widget, i));
                gtk_tree_view_column_set_fixed_width(column, (int)xxwidgets_tabular_column_width(widget, i) * 8 + 12);
            }
        }
        state->memory_map_compact = widget->memory_map_compact;
    }
    if (widget->kind == XXWIDGETS_HEXVIEW) {
        gtk_widget_queue_draw(GTK_WIDGET(tree));
        if (state->hex_overview) gtk_widget_queue_draw(state->hex_overview);
        int cell_width = gtk_hex_cell_width(widget);
        for (size_t i = 0; i < 3; ++i) {
            GtkTreeViewColumn *column = gtk_tree_view_get_column(tree, (gint)i);
            const char *title = xxwidgets_hexview_title(widget, i);
            int width = (int)xxwidgets_hexview_column_width(widget, i) * cell_width;
            if (g_strcmp0(gtk_tree_view_column_get_title(column), title)) gtk_tree_view_column_set_title(column, title);
            if (gtk_tree_view_column_get_fixed_width(column) != width) gtk_tree_view_column_set_fixed_width(column, width);
        }
        if (refreshed && !widget->hex_sync_full && state->rendered_items == widget->item_count) {
            for (size_t i = 0; i < widget->hex_sync_dirty_count; ++i) {
                GtkTreeIter iter;
                if (gtk_tree_model_iter_nth_child(GTK_TREE_MODEL(store), &iter, NULL, (gint)widget->hex_sync_dirty_rows[i]))
                    for (size_t col = 0; col < 3; ++col)
                        gtk_list_store_set(store, &iter, (gint)col, xxwidgets_hexview_cell(widget, widget->hex_sync_dirty_rows[i], col), -1);
            }
            state->rendered_hex_revision = widget->hex_revision;
            refreshed = 0;
        }
    }
    if (refreshed) {
        /* Debugger listings have fixed-width columns and a single line per
         * row. Measure one row per font instead of every row on each step. */
        if (widget->debugger_navigation && !gtk_tree_view_get_fixed_height_mode(tree))
            gtk_tree_view_set_fixed_height_mode(tree, TRUE);
        if (xxwidgets_debugger_table_kind(widget)) debugger_fit_columns(widget, FALSE);
        sync_tabular_store(widget, store);
        state->rendered_items = widget->item_count;
        state->rendered_hex_revision = xxwidgets_row_revision(widget);
    }
    for (size_t column = 0; column < 9 && xxwidgets_table_filterable(widget); ++column)
        if (state->filters[column] && strcmp(gtk_entry_get_text(GTK_ENTRY(state->filters[column])), xxwidgets_table_filter(widget, column)))
            gtk_entry_set_text(GTK_ENTRY(state->filters[column]), xxwidgets_table_filter(widget, column));
    scanresults_selection_read(widget);
    if (refreshed || widget->value != previous) {
        int shown = xxwidgets_table_filterable(widget) ? xxwidgets_tabular_row(widget, previous) : previous;
        gtk_tree_selection_unselect_all(selection);
        if (shown >= 0) {
            GtkTreePath *path = gtk_tree_path_new_from_indices(shown, -1);
            gtk_tree_selection_select_path(selection, path);
            gtk_tree_view_set_cursor(tree, path, NULL, FALSE);
            gtk_tree_view_scroll_to_cell(tree, path, NULL, FALSE, 0, 0);
            gtk_tree_path_free(path);
        }
    }
    widget->value = previous;
    atk_object_set_name(gtk_widget_get_accessible(GTK_WIDGET(tree)), widget->text);
}

static void treeview_selection_read(xxwidgets_widget *widget)
{
    GtkTreeModel *model;
    GtkTreeIter iter;
    widget->value = -1;
    if (gtk_tree_selection_get_selected(gtk_tree_view_get_selection(GTK_TREE_VIEW(widget->native)), &model, &iter))
        gtk_tree_model_get(model, &iter, 1, &widget->value, -1);
}

static void treeview_selection_apply(xxwidgets_widget *widget)
{
    gtk_widget_state *state = widget->platform;
    GtkTreeView *tree = GTK_TREE_VIEW(widget->native);
    GtkTreeSelection *selection = gtk_tree_view_get_selection(tree);
    int previous = widget->value;
    treeview_selection_read(widget);
    if (widget->value != previous) {
        ++widget->app->syncing;
        gtk_tree_selection_unselect_all(selection);
        if (previous >= 0 && (size_t)previous < state->tree_count) {
            GtkTreeModel *model = gtk_tree_view_get_model(tree);
            GtkTreePath *path = gtk_tree_model_get_path(model, &state->tree_iters[previous]);
            if (path) {
                gtk_tree_selection_select_path(selection, path);
                gtk_tree_view_set_cursor(tree, path, NULL, FALSE);
                gtk_tree_view_scroll_to_cell(tree, path, NULL, FALSE, 0, 0);
                gtk_tree_path_free(path);
            }
        }
        --widget->app->syncing;
    }
    widget->value = previous;
}

static void treeview_selected(GtkTreeSelection *selection, gpointer data)
{
    xxwidgets_widget *widget = data;
    (void)selection;
    if (widget->app->syncing || !xxwidgets_focusable(widget) || ((gtk_widget_state *)widget->platform)->tree_collapsing) return;
    treeview_selection_read(widget);
    xxwidgets_emit(widget, XXWIDGETS_EVENT_SELECT, widget->value);
}

static gboolean treeview_before_collapse(GtkTreeView *native, GtkTreeIter *iter, GtkTreePath *path, gpointer data)
{
    xxwidgets_widget *widget = data;
    gtk_widget_state *state = widget->platform;
    (void)native;
    (void)iter;
    (void)path;
    if (!widget->app->syncing) {
        state->tree_collapsing = 1;
        state->tree_before_collapse = widget->value;
    }
    return FALSE;
}

static void treeview_expand_visible(xxwidgets_widget *widget)
{
    gtk_widget_state *state = widget->platform;
    GtkTreeView *tree = GTK_TREE_VIEW(widget->native);
    GtkTreeModel *model = gtk_tree_view_get_model(tree);
    size_t node;
    ++widget->app->syncing;
    for (node = 0; node < state->tree_count; ++node) {
        int expanded;
        if (xxwidgets_treeview_row_of_node(widget, node) != SIZE_MAX && xxwidgets_treeview_get_expanded(widget, node, &expanded) == XXWIDGETS_OK && expanded) {
            GtkTreePath *path = gtk_tree_model_get_path(model, &state->tree_iters[node]);
            if (path) {
                gtk_tree_view_expand_row(tree, path, FALSE);
                gtk_tree_path_free(path);
            }
        }
    }
    --widget->app->syncing;
}

static void treeview_expansion(GtkTreeView *native, GtkTreeIter *iter, GtkTreePath *path, xxwidgets_widget *widget, int expanded)
{
    gtk_widget_state *state = widget->platform;
    int node = -1;
    if (widget->app->syncing || !xxwidgets_focusable(widget)) return;
    gtk_tree_model_get(gtk_tree_view_get_model(native), iter, 1, &node, -1);
    if (node < 0) return;
    if (!expanded && state->tree_collapsing) widget->value = state->tree_before_collapse;
    state->tree_collapsing = 0;
    if (xxwidgets_treeview_expansion_input(widget, (size_t)node, expanded) != XXWIDGETS_OK) {
        ++widget->app->syncing;
        if (expanded) gtk_tree_view_collapse_row(native, path);
        else gtk_tree_view_expand_row(native, path, FALSE);
        --widget->app->syncing;
        if (!expanded) treeview_expand_visible(widget);
        treeview_selection_apply(widget);
        return;
    }
    if (expanded) treeview_expand_visible(widget);
    state->rendered_hex_revision = widget->tree_revision;
    treeview_selection_apply(widget);
    xxwidgets_emit(widget, XXWIDGETS_EVENT_CHANGE, node);
}

static gboolean treeview_load_idle(gpointer data)
{
    xxwidgets_widget *widget = data;
    gtk_widget_state *state = widget->platform;
    size_t node = (size_t)state->tree_load_node;
    state->tree_load_source = 0;
    if (!widget->app->syncing && state->tree_load_revision == widget->tree_content_revision && xxwidgets_treeview_pending(widget, node))
        (void)xxwidgets_treeview_user_expand(widget, node, 1);
    return FALSE;
}

/* A lazy source's unloaded node (or "... N more" item) has a placeholder
 * child row: its expansion is refused here and the children are fetched from
 * an idle callback (the model must not change under this signal), which then
 * opens the row. */
static gboolean treeview_test_expand(GtkTreeView *native, GtkTreeIter *iter, GtkTreePath *path, gpointer data)
{
    xxwidgets_widget *widget = data;
    gtk_widget_state *state = widget->platform;
    int node = -1;
    (void)path;
    if (widget->app->syncing) return FALSE;
    gtk_tree_model_get(gtk_tree_view_get_model(native), iter, 1, &node, -1);
    if (node < 0 || !xxwidgets_treeview_pending(widget, (size_t)node)) return FALSE;
    if (xxwidgets_focusable(widget) && !state->tree_load_source) {
        state->tree_load_node = node;
        state->tree_load_revision = widget->tree_content_revision;
        state->tree_load_source = g_idle_add(treeview_load_idle, widget);
    }
    return TRUE;
}

static void treeview_expanded(GtkTreeView *native, GtkTreeIter *iter, GtkTreePath *path, gpointer data)
{
    treeview_expansion(native, iter, path, data, 1);
}

static void treeview_collapsed(GtkTreeView *native, GtkTreeIter *iter, GtkTreePath *path, gpointer data)
{
    treeview_expansion(native, iter, path, data, 0);
}

static gboolean treeview_key(GtkWidget *native, GdkEventKey *key, gpointer data)
{
    xxwidgets_widget *widget = data;
    int expanded;
    (void)native;
    if (widget->app->syncing || !xxwidgets_focusable(widget) || widget->value < 0) return FALSE;
    if (key->keyval == GDK_KEY_Return || key->keyval == GDK_KEY_KP_Enter) {
        /* A lazy tree's "... N more" item loads its next page instead. */
        xxwidgets_treeview_user_activate(widget, (size_t)widget->value);
        return TRUE;
    }
    /* A mark's first character presses it on the selected row (S, ?). */
    if (!(key->state & (GDK_CONTROL_MASK | GDK_MOD1_MASK | GDK_META_MASK)) && xxwidgets_treeview_mark_key(widget, (unsigned int)gdk_keyval_to_unicode(key->keyval)))
        return TRUE;
    if (key->keyval == GDK_KEY_space) {
        if (xxwidgets_treeview_has_children(widget, (size_t)widget->value) && xxwidgets_treeview_get_expanded(widget, (size_t)widget->value, &expanded) == XXWIDGETS_OK)
            xxwidgets_treeview_user_expand(widget, (size_t)widget->value, !expanded);
        else xxwidgets_emit(widget, XXWIDGETS_EVENT_SELECT, widget->value);
        return TRUE;
    }
    return FALSE;
}

static void treeview_cell_color(GtkTreeViewColumn *column, GtkCellRenderer *cell, GtkTreeModel *model, GtkTreeIter *iter, gpointer data)
{
    int node = -1;
    uint32_t color, background;
    GdkRGBA foreground, backdrop;
    GtkWidget *view = gtk_tree_view_column_get_tree_view(column);
    GtkStyleContext *context = gtk_widget_get_style_context(view);
    xxwidgets_tree_color colors;
    int dark;
    (void)column;
    gtk_tree_model_get(model, iter, 1, &node, -1);
    colors = xxwidgets_treeview_node_color((xxwidgets_widget *)data, (size_t)node);
    gtk_style_context_get_color(context, GTK_STATE_FLAG_NORMAL, &foreground);
    backdrop = gtk_palette_background(context, GTK_STATE_FLAG_NORMAL);
    dark = foreground.red + foreground.green + foreground.blue > backdrop.red + backdrop.green + backdrop.blue;
    color = dark ? colors.dark_foreground : colors.foreground;
    background = dark ? colors.dark_background : colors.background;
    if (color == UINT32_MAX) g_object_set(cell, "foreground-set", FALSE, NULL);
    else {
        foreground.red = ((color >> 16) & 255) / 255.0;
        foreground.green = ((color >> 8) & 255) / 255.0;
        foreground.blue = (color & 255) / 255.0;
        foreground.alpha = 1;
        g_object_set(cell, "foreground-rgba", &foreground, "foreground-set", TRUE, NULL);
    }
    if (background == UINT32_MAX) g_object_set(cell, "cell-background-set", FALSE, NULL);
    else {
        backdrop.red = ((background >> 16) & 255) / 255.0;
        backdrop.green = ((background >> 8) & 255) / 255.0;
        backdrop.blue = (background & 255) / 255.0;
        backdrop.alpha = 1;
        g_object_set(cell, "cell-background-rgba", &backdrop, "cell-background-set", TRUE, NULL);
    }
}

/* Mark columns follow the text column; each knows its mark index plus one. */
static void treeview_mark_cell(GtkTreeViewColumn *column, GtkCellRenderer *cell, GtkTreeModel *model, GtkTreeIter *iter, gpointer data)
{
    xxwidgets_widget *widget = data;
    size_t mark = (size_t)GPOINTER_TO_INT(g_object_get_data(G_OBJECT(column), "xxwidgets-mark")) - 1;
    int node = -1;
    /* The marks take the row's colours, as its text does (B7). */
    treeview_cell_color(column, cell, model, iter, data);
    gtk_tree_model_get(model, iter, 1, &node, -1);
    g_object_set(cell, "text", node >= 0 && (xxwidgets_treeview_node_marks(widget, (size_t)node) >> mark & 1u) ? xxwidgets_treeview_mark_label(widget, mark) : "", NULL);
}

static gboolean treeview_mark_press(GtkWidget *native, GdkEventButton *button, gpointer data)
{
    xxwidgets_widget *widget = data;
    GtkTreePath *path = NULL;
    GtkTreeViewColumn *column = NULL;
    GtkTreeIter iter;
    int node = -1, mark;
    if (button->type != GDK_BUTTON_PRESS || button->button != 1 || widget->app->syncing || !xxwidgets_focusable(widget) || !xxwidgets_treeview_mark_count(widget) ||
        !gtk_tree_view_get_path_at_pos(GTK_TREE_VIEW(native), (gint)button->x, (gint)button->y, &path, &column, NULL, NULL))
        return FALSE;
    mark = column ? GPOINTER_TO_INT(g_object_get_data(G_OBJECT(column), "xxwidgets-mark")) - 1 : -1;
    if (mark >= 0 && gtk_tree_model_get_iter(gtk_tree_view_get_model(GTK_TREE_VIEW(native)), &iter, path))
        gtk_tree_model_get(gtk_tree_view_get_model(GTK_TREE_VIEW(native)), &iter, 1, &node, -1);
    if (node < 0 || !(xxwidgets_treeview_node_marks(widget, (size_t)node) >> mark & 1u)) {
        gtk_tree_path_free(path);
        return FALSE;
    }
    {
        /* A button, not the row: select it as feedback, then report the press. */
        uint64_t revision = widget->tree_content_revision;
        gtk_tree_selection_select_path(gtk_tree_view_get_selection(GTK_TREE_VIEW(native)), path);
        gtk_tree_path_free(path);
        if (revision == widget->tree_content_revision) xxwidgets_treeview_mark_click(widget, (size_t)node, (size_t)mark);
    }
    return TRUE;
}

static void treeview_activated(GtkTreeView *native, GtkTreePath *path, GtkTreeViewColumn *column, gpointer data)
{
    xxwidgets_widget *widget = data;
    GtkTreeIter iter;
    int node, expanded;
    (void)column;
    if (widget->app->syncing || !xxwidgets_focusable(widget)) return;
    if (!gtk_tree_model_get_iter(gtk_tree_view_get_model(native), &iter, path)) return;
    gtk_tree_model_get(gtk_tree_view_get_model(native), &iter, 1, &node, -1);
    if (node < 0) return;
    if (xxwidgets_treeview_has_children(widget, (size_t)node) && xxwidgets_treeview_get_expanded(widget, (size_t)node, &expanded) == XXWIDGETS_OK)
        xxwidgets_treeview_user_expand(widget, (size_t)node, !expanded);
    else xxwidgets_emit(widget, XXWIDGETS_EVENT_ACTIVATE, node);
}

static xxwidgets_status treeview_sync(xxwidgets_widget *widget)
{
    gtk_widget_state *state = widget->platform;
    GtkTreeView *tree = GTK_TREE_VIEW(widget->native);
    GtkTreeStore *store = GTK_TREE_STORE(gtk_tree_view_get_model(tree));
    int refreshed = state->tree_content_revision != widget->tree_content_revision;
    size_t count = xxwidgets_treeview_count(widget), node;
    if (refreshed) {
        if (count > SIZE_MAX / sizeof(GtkTreeIter)) return XXWIDGETS_OUT_OF_MEMORY;
        GtkTreeIter *iters = count ? malloc(count * sizeof(*iters)) : NULL;
        if (count && !iters) return XXWIDGETS_OUT_OF_MEMORY;
        gtk_tree_store_clear(store);
        for (node = 0; node < count; ++node) {
            xxwidgets_tree_node entry;
            xxwidgets_treeview_get_node(widget, node, &entry);
            gtk_tree_store_append(store, &iters[node], entry.parent == SIZE_MAX ? NULL : &iters[entry.parent]);
            gtk_tree_store_set(store, &iters[node], 0, xxwidgets_treeview_display_text(widget, node), 1, (int)node, -1);
            if (xxwidgets_treeview_pending(widget, node)) {
                /* Unloaded lazy children: a placeholder row (node -1) shows the expander. */
                GtkTreeIter placeholder;
                gtk_tree_store_append(store, &placeholder, &iters[node]);
                gtk_tree_store_set(store, &placeholder, 0, "", 1, -1, -1);
            }
        }
        free(state->tree_iters);
        state->tree_iters = iters;
        state->tree_count = count;
        state->tree_content_revision = widget->tree_content_revision;
    }
    if (refreshed || state->rendered_hex_revision != widget->tree_revision) {
        gtk_tree_view_collapse_all(tree);
        treeview_expand_visible(widget);
        state->rendered_hex_revision = widget->tree_revision;
    }
    treeview_selection_apply(widget);
    for (node = 0; node < XXWIDGETS_TREE_MARKS_MAX; ++node) {
        GtkTreeViewColumn *column = gtk_tree_view_get_column(tree, (gint)node + 1);
        if (column) gtk_tree_view_column_set_visible(column, node < xxwidgets_treeview_mark_count(widget));
    }
    gtk_widget_queue_draw(GTK_WIDGET(tree));
    atk_object_set_name(gtk_widget_get_accessible(GTK_WIDGET(tree)), widget->text);
    return XXWIDGETS_OK;
}

/* changed: the user changed the selection; otherwise only reading it. */
static void browser_selection_read(xxwidgets_widget *widget, int changed)
{
    GtkTreeView *tree = GTK_TREE_VIEW(widget->native);
    GList *paths = gtk_tree_selection_get_selected_rows(gtk_tree_view_get_selection(tree), NULL), *item;
    GtkTreePath *cursor = NULL;
    int previous = widget->value, first = -1, at = -1;
    widget->value = -1;
    xxwidgets_archivebrowser_selection_clear(widget);
    for (item = paths; item; item = item->next) {
        int row = gtk_tree_path_get_indices(item->data)[0];
        xxwidgets_archivebrowser_selection_input(widget, (size_t)row, 1);
        if (first < 0) first = row;
    }
    g_list_free_full(paths, (GDestroyNotify)gtk_tree_path_free);
    /* The current row: after a selection change the cursor's, when it is
     * selected; else the one that was current while it stays selected
     * (Ctrl+arrows move only the cursor, and the status line names that one);
     * else the first selected. */
    gtk_tree_view_get_cursor(tree, &cursor, NULL);
    if (cursor) {
        int row = gtk_tree_path_get_indices(cursor)[0];
        if (xxwidgets_archivebrowser_row_selected(widget, (size_t)row)) at = row;
        gtk_tree_path_free(cursor);
    }
    if (previous >= 0 && (size_t)previous < widget->item_count && !xxwidgets_archivebrowser_row_selected(widget, (size_t)previous)) previous = -1;
    widget->value = changed ? (at >= 0 ? at : previous) : (previous >= 0 ? previous : at);
    if (widget->value < 0) widget->value = first;
    ((gtk_widget_state *)widget->platform)->browser_value = widget->value;
}

static void browser_selected(GtkTreeSelection *selection, gpointer data)
{
    xxwidgets_widget *widget = data;
    (void)selection;
    if (widget->app->syncing) return;
    browser_selection_read(widget, 1);
    xxwidgets_emit(widget, XXWIDGETS_EVENT_SELECT, widget->value);
}

static void browser_activated(GtkTreeView *native, GtkTreePath *path, GtkTreeViewColumn *column, gpointer data)
{
    xxwidgets_widget *widget = data;
    (void)native;
    (void)column;
    if (!widget->app->syncing) xxwidgets_archivebrowser_user_activate(widget, gtk_tree_path_get_indices(path)[0]);
}

static void browser_up_clicked(GtkButton *native, gpointer data)
{
    xxwidgets_widget *widget = data;
    (void)native;
    if (!widget->app->syncing) xxwidgets_archivebrowser_user_up(widget);
}

static void browser_context_at(xxwidgets_widget *widget, int x, int y)
{
    gtk_widget_state *state = widget->platform;
    int local_x = x, local_y = y;
    if (!xxwidgets_focusable(widget) || widget->app->syncing) return;
    gtk_widget_translate_coordinates(GTK_WIDGET(widget->native), state->root, x, y, &local_x, &local_y);
    xxwidgets_emit_context(widget, widget->value, local_x, local_y);
}

static gboolean browser_popup_menu(GtkWidget *native, gpointer data)
{
    xxwidgets_widget *widget = data;
    GtkTreeView *tree = GTK_TREE_VIEW(native);
    int x = 8, y = 8;
    if (!xxwidgets_focusable(widget) || widget->app->syncing) return TRUE;
    if (widget->value >= 0 && (size_t)widget->value < widget->item_count) {
        GtkTreePath *path = gtk_tree_path_new_from_indices(widget->value, -1);
        GdkRectangle area;
        gtk_tree_view_scroll_to_cell(tree, path, NULL, FALSE, 0, 0);
        gtk_tree_view_get_cell_area(tree, path, gtk_tree_view_get_column(tree, 0), &area);
        x = area.x + 16;
        y = area.y + area.height / 2;
        gtk_tree_path_free(path);
    }
    gtk_tree_view_convert_bin_window_to_widget_coords(tree, x, y, &x, &y);
    browser_context_at(widget, x, y);
    return TRUE;
}

static gboolean browser_button_press(GtkWidget *native, GdkEventButton *event, gpointer data)
{
    xxwidgets_widget *widget = data;
    GtkTreeView *tree = GTK_TREE_VIEW(native);
    GtkTreeSelection *selection;
    GtkTreePath *path = NULL;
    int x = (int)event->x, y = (int)event->y;
    int bin_x = x, bin_y = y;
    if (event->button == 1 && event->type == GDK_BUTTON_PRESS && (event->state & (GDK_SHIFT_MASK | GDK_CONTROL_MASK)) && !gtk_widget_has_focus(native) &&
        xxwidgets_focusable(widget) && !widget->app->syncing) {
        /* GtkTreeView extends or toggles the selection on a Shift/Ctrl click
         * only when it already has focus: take it first, so that click counts. */
        gtk_widget_grab_focus(native);
        return FALSE;
    }
    if (event->button != 3) return FALSE;
    /* Rows only: a column header's press arrives here too, in the header's
     * own coordinates, and must not clear the selection. */
    if (event->window != gtk_tree_view_get_bin_window(tree)) return FALSE;
    if (!xxwidgets_focusable(widget) || widget->app->syncing) return TRUE;
    gtk_tree_view_convert_bin_window_to_widget_coords(tree, x, y, &x, &y);
    selection = gtk_tree_view_get_selection(tree);
    /* Select before dispatch without exposing an intermediate callback that
     * could replace the browser model while its hit-test path is borrowed. */
    ++widget->app->syncing;
    if (gtk_tree_view_get_path_at_pos(tree, bin_x, bin_y, &path, NULL, NULL, NULL)) {
        /* The clicked row also becomes the keyboard cursor, so Enter and the
         * arrows act on the row the status line names. set_cursor selects
         * only that row: a selection it already belongs to is kept. */
        GList *kept = gtk_tree_selection_path_is_selected(selection, path) ? gtk_tree_selection_get_selected_rows(selection, NULL) : NULL, *item;
        gtk_tree_view_set_cursor(tree, path, NULL, FALSE);
        for (item = kept; item; item = item->next) gtk_tree_selection_select_path(selection, item->data);
        if (kept) {
            /* Each re-select moved the Shift-range anchor; it belongs on the clicked row. */
            gtk_tree_selection_unselect_path(selection, path);
            gtk_tree_selection_select_path(selection, path);
        }
        g_list_free_full(kept, (GDestroyNotify)gtk_tree_path_free);
        widget->value = gtk_tree_path_get_indices(path)[0];
        gtk_tree_path_free(path);
    } else {
        gtk_tree_selection_unselect_all(selection);
        widget->value = -1;
    }
    --widget->app->syncing;
    {
        int clicked = widget->value;
        browser_selection_read(widget, 1);
        widget->value = clicked;
        ((gtk_widget_state *)widget->platform)->browser_value = clicked;
    }
    xxwidgets_emit(widget, XXWIDGETS_EVENT_SELECT, widget->value);
    gtk_widget_grab_focus(native);
    browser_context_at(widget, x, y);
    return TRUE;
}

static gboolean systemprocessesviewer_button_press(GtkWidget *native, GdkEventButton *event, gpointer data)
{
    xxwidgets_widget *widget = data;
    GtkTreeView *tree = GTK_TREE_VIEW(native);
    GtkTreePath *path = NULL;
    int x = (int)event->x, y = (int)event->y;
    if (event->button != 3 || event->window != gtk_tree_view_get_bin_window(tree)) return FALSE;
    if (!xxwidgets_focusable(widget) || widget->app->syncing) return TRUE;
    ++widget->app->syncing;
    if (gtk_tree_view_get_path_at_pos(tree, x, y, &path, NULL, NULL, NULL)) {
        gtk_tree_view_set_cursor(tree, path, NULL, FALSE);
        widget->value = gtk_tree_path_get_indices(path)[0];
        gtk_tree_path_free(path);
    } else {
        gtk_tree_selection_unselect_all(gtk_tree_view_get_selection(tree));
        widget->value = -1;
    }
    --widget->app->syncing;
    gtk_widget_grab_focus(native);
    xxwidgets_emit(widget, XXWIDGETS_EVENT_SELECT, widget->value);
    /* The same coordinate translation serves any table inside a scroller. */
    gtk_tree_view_convert_bin_window_to_widget_coords(tree, x, y, &x, &y);
    browser_context_at(widget, x, y);
    return TRUE;
}

static gboolean systemprocessesviewer_key(GtkWidget *native, GdkEventKey *event, gpointer data)
{
    if (event->keyval == GDK_KEY_Menu || (event->keyval == GDK_KEY_F10 && (event->state & GDK_SHIFT_MASK))) return browser_popup_menu(native, data);
    return FALSE;
}

static void table_activated(GtkTreeView *native, GtkTreePath *path, GtkTreeViewColumn *column, gpointer data)
{
    xxwidgets_widget *widget = data;
    int row = gtk_tree_path_get_indices(path)[0];
    (void)native;
    (void)column;
    if (widget->app->syncing || !xxwidgets_focusable(widget) || row < 0 || (size_t)row >= xxwidgets_tabular_rows(widget)) return;
    widget->value = xxwidgets_table_filterable(widget) ? xxwidgets_tabular_value(widget, row) : row;
    xxwidgets_emit(widget, XXWIDGETS_EVENT_ACTIVATE, widget->value);
}

static gboolean gtk_die_key(GtkWidget *, GdkEventKey *, gpointer);
static gboolean gtk_canvas_display_key(GtkWidget *, GdkEventKey *, gpointer);
static gboolean window_shortcut(GtkWidget *native, GdkEventKey *event, gpointer data)
{
    xxwidgets_widget *window = data;
    GtkWidget *focused = gtk_window_get_focus(GTK_WINDOW(native));
    unsigned int key, modifiers;
    for (xxwidgets_widget *candidate = window->app->widgets; candidate; candidate = candidate->next) {
        if (candidate->native != focused) continue;
        if (xxwidgets_codeview_kind(candidate) && gtk_die_key(focused, event, candidate)) return TRUE;
        if (gtk_canvas_display_key(focused, event, candidate)) return TRUE;
    }
    if (!gtk_shortcut_input(event, &key, &modifiers)) return FALSE;
    return xxwidgets_shortcut_dispatch(data, key, modifiers);
}

static gboolean browser_key(GtkWidget *native, GdkEventKey *event, gpointer data)
{
    xxwidgets_widget *widget = data;
    if (event->keyval == GDK_KEY_Menu || (event->keyval == GDK_KEY_F10 && (event->state & GDK_SHIFT_MASK))) return browser_popup_menu(native, data);
    if (event->keyval == GDK_KEY_BackSpace && !widget->app->syncing) {
        xxwidgets_archivebrowser_user_up(widget);
        return TRUE;
    }
    return FALSE;
}

static void browser_sort_clicked(GtkTreeViewColumn *column, gpointer data)
{
    xxwidgets_widget *widget = data;
    if (!widget->app->syncing)
        xxwidgets_archivebrowser_user_sort(widget, (xxwidgets_archive_column)GPOINTER_TO_INT(g_object_get_data(G_OBJECT(column), "xxwidgets-column")));
}

static void browser_sync(xxwidgets_widget *widget)
{
    gtk_widget_state *state = widget->platform;
    GtkTreeView *tree = GTK_TREE_VIEW(widget->native);
    GtkListStore *store = GTK_LIST_STORE(gtk_tree_view_get_model(tree));
    const char *directory = xxwidgets_archivebrowser_directory(widget);
    const char *archive = xxwidgets_archivebrowser_archive(widget);
    /* No archive yet: an empty path bar rather than a bare ":/". */
    char *address = archive[0] ? g_strdup_printf("%s:/%s", archive, directory) : g_strdup(directory);
    size_t row;
    int column, rebuilt = 0;
    int columns = (int)xxwidgets_archivebrowser_column_count(widget);
    if (address) {
        gtk_entry_set_text(GTK_ENTRY(state->browser_address), address);
        /* The archive name and folder are at the end of a long path. */
        gtk_editable_set_position(GTK_EDITABLE(state->browser_address), -1);
        g_free(address);
    }
    if (!directory[0] && gtk_widget_is_focus(state->browser_up)) gtk_widget_grab_focus(GTK_WIDGET(tree)); /* Up is about to become insensitive */
    gtk_widget_set_sensitive(state->browser_up, directory[0] != '\0');
    if (state->rendered_hex_revision != widget->browser_revision) {
        GType *types = g_new(GType, columns + 1);
        rebuilt = 1;
        for (column = 0; column <= columns; ++column) types[column] = G_TYPE_STRING;
        store = gtk_list_store_newv(columns + 1, types);
        g_free(types);
        gtk_tree_view_set_model(tree, GTK_TREE_MODEL(store));
        g_object_unref(store);
        /* A new model resets the type-ahead column to the first string one. */
        gtk_tree_view_set_search_column(tree, 1);
        /* Columns only grow by default: a long name from an earlier listing
         * would keep pushing the other columns out of view. */
        gtk_tree_view_columns_autosize(tree);
        while (gtk_tree_view_get_n_columns(tree) > 5) gtk_tree_view_remove_column(tree, gtk_tree_view_get_column(tree, 5));
        for (column = 5; column < columns; ++column) {
            GtkCellRenderer *renderer = gtk_cell_renderer_text_new();
            GtkTreeViewColumn *view_column =
                gtk_tree_view_column_new_with_attributes(xxwidgets_archivebrowser_column_title(widget, (size_t)column), renderer, "text", column + 1, NULL);
            gtk_tree_view_column_set_resizable(view_column, TRUE);
            gtk_tree_view_column_set_clickable(view_column, TRUE);
            gtk_tree_view_column_set_min_width(view_column, 100);
            g_object_set_data(G_OBJECT(view_column), "xxwidgets-column", GINT_TO_POINTER(column));
            g_signal_connect(view_column, "clicked", G_CALLBACK(browser_sort_clicked), widget);
            gtk_tree_view_append_column(tree, view_column);
        }
        gtk_list_store_clear(store);
        for (row = 0; row < widget->item_count; ++row) {
            GtkTreeIter iter;
            xxwidgets_archive_browser_entry entry;
            size_t source;
            if (xxwidgets_archivebrowser_get_entry(widget, row, &source, &entry) != XXWIDGETS_OK) continue;
            gtk_list_store_append(store, &iter);
            gtk_list_store_set(store, &iter, 0, entry.is_directory ? "folder" : "text-x-generic", 1,
                               xxwidgets_archivebrowser_cell(widget, row, XXWIDGETS_ARCHIVE_COLUMN_NAME), 2,
                               xxwidgets_archivebrowser_cell(widget, row, XXWIDGETS_ARCHIVE_COLUMN_SIZE), 3,
                               xxwidgets_archivebrowser_cell(widget, row, XXWIDGETS_ARCHIVE_COLUMN_PACKED_SIZE), 4,
                               xxwidgets_archivebrowser_cell(widget, row, XXWIDGETS_ARCHIVE_COLUMN_MODIFIED), 5,
                               xxwidgets_archivebrowser_cell(widget, row, XXWIDGETS_ARCHIVE_COLUMN_ATTRIBUTES), -1);
            for (column = 5; column < columns; ++column)
                gtk_list_store_set(store, &iter, column + 1, xxwidgets_archivebrowser_cell(widget, row, (xxwidgets_archive_column)column), -1);
        }
        state->rendered_hex_revision = widget->browser_revision;
    }
    for (column = 0; column < columns; ++column) {
        GtkTreeViewColumn *native_column = gtk_tree_view_get_column(tree, column);
        gtk_tree_view_column_set_sort_indicator(native_column, column == (int)xxwidgets_archivebrowser_sort_column(widget));
        gtk_tree_view_column_set_sort_order(native_column, xxwidgets_archivebrowser_sort_descending(widget) ? GTK_SORT_DESCENDING : GTK_SORT_ASCENDING);
    }
    if (widget->value >= 0) {
        /* A new listing or folder has no keyboard cursor, and Enter acts on the
         * cursor row only. Set it before the selection, which it would reset.
         * When the program has made another row current since the view last
         * agreed (a folder shown, then a member chosen in it), the cursor
         * follows; a cursor the user moved off the selection stays. */
        GtkTreePath *cursor = NULL;
        gtk_tree_view_get_cursor(tree, &cursor, NULL);
        if (cursor) {
            int depth = 0, *at = gtk_tree_path_get_indices_with_depth(cursor, &depth);
            if (depth < 1 || (at[0] != widget->value && widget->value != state->browser_value)) {
                gtk_tree_path_free(cursor);
                cursor = NULL;
            }
        }
        if (!cursor) {
            GtkTreePath *path = gtk_tree_path_new_from_indices(widget->value, -1);
            gtk_tree_view_set_cursor(tree, path, NULL, FALSE);
            gtk_tree_path_free(path);
        } else gtk_tree_path_free(cursor);
    }
    {
        GtkTreeSelection *selection = gtk_tree_view_get_selection(tree);
        size_t i;
        /* Selecting a row moves GTK's Shift-range anchor, so the selection is
         * applied again only when the view's differs (a new listing, or the
         * program changed it); a layout pass keeps the user's anchor. */
        int same = !rebuilt;
        for (i = 0; same && i < widget->item_count; ++i) {
            GtkTreePath *path = gtk_tree_path_new_from_indices((int)i, -1);
            int wanted = xxwidgets_archivebrowser_row_selected(widget, i) || (int)i == widget->value;
            if (!gtk_tree_selection_path_is_selected(selection, path) != !wanted) same = 0;
            gtk_tree_path_free(path);
        }
        if (!same) {
            gtk_tree_selection_unselect_all(selection);
            for (i = 0; i < widget->item_count; ++i)
                if (xxwidgets_archivebrowser_row_selected(widget, i)) {
                    GtkTreePath *path = gtk_tree_path_new_from_indices((int)i, -1);
                    gtk_tree_selection_select_path(selection, path);
                    gtk_tree_path_free(path);
                }
        }
        if (widget->value >= 0) {
            GtkTreePath *path = gtk_tree_path_new_from_indices(widget->value, -1);
            if (!same) {
                /* The anchor belongs on the current row, as after a click there. */
                gtk_tree_selection_unselect_path(selection, path);
                gtk_tree_selection_select_path(selection, path);
            }
            gtk_tree_view_scroll_to_cell(tree, path, NULL, FALSE, 0, 0);
            gtk_tree_path_free(path);
        }
    }
    state->browser_value = widget->value;
    atk_object_set_name(gtk_widget_get_accessible(GTK_WIDGET(tree)), widget->text);
}

static void hex_allocated(GtkWidget *native, GtkAllocation *allocation, gpointer data)
{
    xxwidgets_widget *widget = data;
    gtk_widget_state *state = widget->platform;
    GtkListBoxRow *row;
    GtkAllocation row_rect;
    GtkAdjustment *adjustment;
    double top, page, bottom;
    (void)allocation;
    if (!state || !state->scroll_selection || widget->value < 0) return;
    row = gtk_list_box_get_row_at_index(GTK_LIST_BOX(native), widget->value);
    if (!row || !gtk_widget_get_mapped(GTK_WIDGET(row))) return;
    gtk_widget_get_allocation(GTK_WIDGET(row), &row_rect);
    if (row_rect.height <= 1) return;
    adjustment = gtk_scrolled_window_get_vadjustment(GTK_SCROLLED_WINDOW(state->root));
    top = gtk_adjustment_get_value(adjustment);
    page = gtk_adjustment_get_page_size(adjustment);
    bottom = row_rect.y + row_rect.height;
    if (row_rect.y < top) top = row_rect.y;
    else if (bottom > top + page) top = bottom - page;
    gtk_adjustment_set_value(adjustment, top);
    state->scroll_selection = 0;
}

/* A plain list (an operation log) remembers whether its view is at the end... */
static void list_scrolled(GtkAdjustment *adjustment, gpointer data)
{
    xxwidgets_widget *widget = data;
    gtk_widget_state *state = widget->platform;
    if (state) state->follow_tail = gtk_adjustment_get_value(adjustment) + gtk_adjustment_get_page_size(adjustment) >= gtk_adjustment_get_upper(adjustment) - 2.0;
}

/* ...and stays there when its height or content changes. A user who scrolled
 * up keeps that position. */
static void list_resized(GtkAdjustment *adjustment, gpointer data)
{
    xxwidgets_widget *widget = data;
    gtk_widget_state *state = widget->platform;
    double end;
    if (!state || !state->follow_tail || widget->value < 0 || (size_t)widget->value + 1 != widget->item_count) return;
    end = gtk_adjustment_get_upper(adjustment) - gtk_adjustment_get_page_size(adjustment);
    if (gtk_adjustment_get_value(adjustment) != end) gtk_adjustment_set_value(adjustment, end);
}

/* GDK keeps one GdkMonitor per output and changes its geometry in place:
 * re-clamp every window's minimum when the screen layout changes. */
static void screen_changed(GdkScreen *screen, gpointer data)
{
    xxwidgets_app *app = data;
    xxwidgets_widget *widget;
    (void)screen;
    for (widget = app->widgets; widget; widget = widget->next)
        if (widget->kind == XXWIDGETS_WINDOW && widget->platform) {
            gtk_widget_state *state = widget->platform;
            state->min_width = state->min_height = -1;
            window_update_minimum(widget);
        }
}

/* Let GTK finish replacing the theme's CSS before measuring controls.
 * The two settings often change together. Coalesce them with grid_fit. */
static void grid_theme_changed(GtkSettings *settings, GParamSpec *property, gpointer data)
{
    xxwidgets_app *app = data;
    gtk_app_state *state = app->platform;
    (void)settings;
    (void)property;
    state->theme_changed = TRUE;
    if (!state->fit_source) state->fit_source = g_idle_add_full(G_PRIORITY_HIGH_IDLE, grid_fit, app, NULL);
}

static xxwidgets_status gtk_init_backend(xxwidgets_app *app)
{
    gtk_app_state *state;
    GtkWidget *probe;
    PangoContext *context;
    PangoFontMetrics *metrics;
    int control_height;
    if (!gtk_init_check(NULL, NULL)) return XXWIDGETS_UNAVAILABLE;
    state = calloc(1, sizeof(*state));
    if (!state) return XXWIDGETS_OUT_OF_MEMORY;
    state->cell_width = 8;
    state->cell_height = 20;
    if (!gtk_check_version(3, 20, 0)) {
        static int installed;
        GtkCssProvider *css;
        if (!installed && (css = gtk_css_provider_new()) != NULL) {
            /* Installed once per process: the screen keeps the provider. */
            if (gtk_css_provider_load_from_data(css, GRID_CSS, -1, NULL))
                gtk_style_context_add_provider_for_screen(gdk_screen_get_default(), GTK_STYLE_PROVIDER(css), GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
            g_object_unref(css);
            installed = 1;
        }
    }
    probe = gtk_label_new("M");
    g_object_ref_sink(probe);
    context = gtk_widget_get_pango_context(probe);
    metrics = pango_context_get_metrics(context, pango_context_get_font_description(context), pango_context_get_language(context));
    if (metrics) {
        int width = PANGO_PIXELS_CEIL(pango_font_metrics_get_approximate_char_width(metrics));
        int height = PANGO_PIXELS_CEIL(pango_font_metrics_get_ascent(metrics) + pango_font_metrics_get_descent(metrics)) + 4;
        if (width > 0) state->cell_width = width;
        if (height > 0) state->cell_height = height;
        pango_font_metrics_unref(metrics);
    }
    gtk_widget_destroy(probe);
    g_object_unref(probe);
    /* One-row controls get the whole cell minus GRID_ROW_GAP, so the cell
     * must hold the tallest of them; labels alone would need only the text. */
    control_height = measure_control_height();
    if (control_height + GRID_ROW_GAP > state->cell_height) state->cell_height = control_height + GRID_ROW_GAP;
    state->base_cell_width = state->cell_width;
    state->theme_cell_width = state->cell_width;
    state->theme_cell_height = state->cell_height;
    state->theme_sample_width = font_sample_width(NULL, &state->theme_line_height);
    g_signal_connect(gdk_screen_get_default(), "monitors-changed", G_CALLBACK(screen_changed), app);
    g_signal_connect(gdk_screen_get_default(), "size-changed", G_CALLBACK(screen_changed), app);
    for (size_t role = 0; role < XXWIDGETS_FONT_ROLE_COUNT; ++role) {
        state->font_css[role] = gtk_css_provider_new();
        if (state->font_css[role]) font_css_load(state->font_css[role], NULL);
    }
    app->platform = state;
    g_signal_connect(gtk_settings_get_default(), "notify::gtk-theme-name", G_CALLBACK(grid_theme_changed), app);
    g_signal_connect(gtk_settings_get_default(), "notify::gtk-application-prefer-dark-theme", G_CALLBACK(grid_theme_changed), app);
    return XXWIDGETS_OK;
}

static void gtk_shutdown_backend(xxwidgets_app *app)
{
    gtk_app_state *state = app->platform;
    if (state && state->fit_source) g_source_remove(state->fit_source);
    if (state && state->resize_source) g_source_remove(state->resize_source);
    if (state) g_signal_handlers_disconnect_by_data(gdk_screen_get_default(), app);
    if (state) g_signal_handlers_disconnect_by_data(gtk_settings_get_default(), app);
    if (state)
        for (size_t role = 0; role < XXWIDGETS_FONT_ROLE_COUNT; ++role) {
            if (state->fonts[role]) pango_font_description_free(state->fonts[role]);
            if (state->font_css[role]) g_object_unref(state->font_css[role]);
        }
    free(app->platform);
    app->platform = NULL;
}

static gboolean poll_timeout(gpointer data)
{
    *(int *)data = 1;
    return G_SOURCE_REMOVE;
}

static xxwidgets_status gtk_poll_backend(xxwidgets_app *app, int timeout_ms)
{
    GSource *timer = NULL;
    gint64 deadline = g_get_monotonic_time() + (gint64)timeout_ms * 1000;
    int expired = 0;
    unsigned processed = 0;
    if (timeout_ms > 0) {
        timer = g_timeout_source_new((guint)timeout_ms);
        g_source_set_callback(timer, poll_timeout, &expired, NULL);
        g_source_attach(timer, NULL);
    }
    /* Keep continuously busy native event queues from monopolizing the caller. */
    while (!app->quit && processed < 256) {
        if (g_main_context_iteration(NULL, FALSE)) {
            ++processed;
            if (timeout_ms > 0 && g_get_monotonic_time() >= deadline) break;
            continue;
        }
        if (processed || timeout_ms == 0 || expired || g_get_monotonic_time() >= deadline) break;
        if (g_main_context_iteration(NULL, TRUE)) ++processed;
    }
    if (timer) {
        g_source_destroy(timer);
        g_source_unref(timer);
    }
    return XXWIDGETS_OK;
}

static xxwidgets_status gtk_sync_backend(xxwidgets_widget *widget);
static void gtk_destroy_backend(xxwidgets_widget *widget);

static GdkAtom file_uri_target(void)
{
    return gdk_atom_intern_static_string("text/uri-list");
}

static gboolean file_drag_motion(GtkWidget *native, GdkDragContext *context, gint x, gint y, guint time, gpointer data)
{
    xxwidgets_widget *widget = data, *window = widget->parent ? widget->parent : widget;
    (void)native;
    (void)x;
    (void)y;
    if (!window->accept_file_drops || !g_list_find(gdk_drag_context_list_targets(context), file_uri_target())) return FALSE;
    gdk_drag_status(context, xxwidgets_can_drop_files(window) && (gdk_drag_context_get_actions(context) & GDK_ACTION_COPY) ? GDK_ACTION_COPY : 0, time);
    return TRUE;
}

static gboolean file_drag_drop(GtkWidget *native, GdkDragContext *context, gint x, gint y, guint time, gpointer data)
{
    xxwidgets_widget *widget = data, *window = widget->parent ? widget->parent : widget;
    (void)x;
    (void)y;
    if (!window->accept_file_drops || !g_list_find(gdk_drag_context_list_targets(context), file_uri_target())) return FALSE;
    if (xxwidgets_can_drop_files(window) && (gdk_drag_context_get_actions(context) & GDK_ACTION_COPY)) gtk_drag_get_data(native, context, file_uri_target(), time);
    else gtk_drag_finish(context, FALSE, FALSE, time);
    return TRUE;
}

static void file_drag_received(GtkWidget *native, GdkDragContext *context, gint x, gint y, GtkSelectionData *selection, guint info, guint time, gpointer data)
{
    xxwidgets_widget *widget = data, *window = widget->parent ? widget->parent : widget;
    gchar **uris = NULL, **paths = NULL;
    size_t count = 0, i;
    int accepted = 0;
    (void)x;
    (void)y;
    (void)info;
    if (gtk_selection_data_get_target(selection) != file_uri_target()) return;
    g_signal_stop_emission_by_name(native, "drag-data-received");
    if (!xxwidgets_can_drop_files(window) || !(gdk_drag_context_get_actions(context) & GDK_ACTION_COPY)) goto done;
    uris = gtk_selection_data_get_uris(selection);
    if (!uris || !uris[0]) goto done;
    count = g_strv_length(uris);
    paths = g_try_new0(gchar *, count + 1);
    if (!paths) goto done;
    for (i = 0; i < count; ++i) {
        gchar *host = NULL, *filename = g_filename_from_uri(uris[i], &host, NULL);
        if (!filename || (host && *host && g_ascii_strcasecmp(host, "localhost"))) {
            g_free(host);
            g_free(filename);
            goto done;
        }
        g_free(host);
        paths[i] = g_filename_to_utf8(filename, -1, NULL, NULL, NULL);
        g_free(filename);
        if (!paths[i]) goto done;
    }
    accepted = xxwidgets_emit_drop_files(window, (const char *const *)paths, count);
done:
    g_strfreev(paths);
    g_strfreev(uris);
    gtk_drag_finish(context, accepted, FALSE, time);
}

static xxwidgets_status gtk_accept_file_drops(xxwidgets_widget *window, int accept)
{
    GtkTargetEntry target = {(gchar *)"text/uri-list", 0, 0};
    if (accept) gtk_drag_dest_set(GTK_WIDGET(window->native), 0, &target, 1, GDK_ACTION_COPY);
    else gtk_drag_dest_unset(GTK_WIDGET(window->native));
    return XXWIDGETS_OK;
}

static void gtk_plot_draw(void *user, int kind, double x, double y, double x2, double y2, uint32_t rgb, const char *text)
{
    cairo_t *cr = user;
    cairo_set_source_rgb(cr, ((rgb >> 16) & 255) / 255.0, ((rgb >> 8) & 255) / 255.0, (rgb & 255) / 255.0);
    if (kind == 0) {
        cairo_move_to(cr, x, y);
        cairo_line_to(cr, x2, y2);
        cairo_stroke(cr);
    } else if (kind == 1) {
        cairo_rectangle(cr, x, y, x2 - x, y2 - y);
        cairo_fill(cr);
    } else {
        cairo_select_font_face(cr, "monospace", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_NORMAL);
        cairo_set_font_size(cr, 12);
        cairo_move_to(cr, x, y + 12);
        cairo_show_text(cr, text);
    }
}
/* A theme whose text is lighter than mid grey is dark. Drawing areas have no
 * background color of their own to compare with (theirs is transparent). */
static int gtk_dark_theme(GtkWidget *native)
{
    GtkStyleContext *context = gtk_widget_get_style_context(native);
    GdkRGBA color;
    gtk_style_context_get_color(context, gtk_style_context_get_state(context), &color);
    return 0.299 * color.red + 0.587 * color.green + 0.114 * color.blue > 0.5;
}
static gboolean gtk_canvas_paint(GtkWidget *native, cairo_t *cr, gpointer data)
{
    xxwidgets_widget *w = data;
    int width = gtk_widget_get_allocated_width(native), height = gtk_widget_get_allocated_height(native), dark = gtk_dark_theme(native);
    double grey = dark ? 0.20 : 0.92;
    if (!w->canvas_picture) {
        cairo_set_source_rgb(cr, grey, grey, grey);
        cairo_paint(cr);
    }
    if (w->kind == XXWIDGETS_SPLITTER) {
        grey = dark ? 0.38 : 0.55;
        cairo_set_source_rgb(cr, grey, grey, grey);
        cairo_paint(cr);
        return FALSE;
    }
    xxwidgets_imageview_prepare(w, width, height);
    if (!w->canvas_pixels || !w->canvas_width || !w->canvas_height) return FALSE;
    size_t n = (size_t)w->canvas_width * w->canvas_height;
    uint32_t *pixels = malloc(n * 4);
    if (!pixels) return FALSE;
    for (size_t i = 0; i < n; ++i) {
        uint32_t c = w->canvas_pixels[i];
        unsigned a = c & 255, r = (c >> 24), g = (c >> 16) & 255, b = (c >> 8) & 255;
        pixels[i] = (a << 24) | ((r * a / 255) << 16) | ((g * a / 255) << 8) | (b * a / 255);
    }
    cairo_surface_t *surface = cairo_image_surface_create_for_data((unsigned char *)pixels, CAIRO_FORMAT_ARGB32, w->canvas_width, w->canvas_height, w->canvas_width * 4);
    double x, y, rw, rh;
    xxwidgets_canvas_fit(w, width, height, &x, &y, &rw, &rh);
    cairo_save(cr);
    cairo_translate(cr, x, y);
    cairo_scale(cr, rw / w->canvas_width, rh / w->canvas_height);
    cairo_set_source_surface(cr, surface, 0, 0);
    cairo_pattern_set_filter(cairo_get_source(cr), w->canvas_picture ? CAIRO_FILTER_BEST : CAIRO_FILTER_NEAREST);
    cairo_paint(cr);
    cairo_restore(cr);
    cairo_surface_destroy(surface);
    free(pixels);
    for (size_t i = 0; i < w->canvas_label_count; ++i) {
        xxwidgets_canvas_label *l = w->canvas_labels + i;
        uint32_t c = l->color;
        cairo_set_source_rgb(cr, (c >> 24) / 255.0, ((c >> 16) & 255) / 255.0, ((c >> 8) & 255) / 255.0);
        cairo_set_font_size(cr, 11);
        cairo_move_to(cr, x + l->x * rw / w->canvas_width, y + l->y * rh / w->canvas_height + 11);
        cairo_show_text(cr, l->text);
    }
    if (w->value >= 0) {
        cairo_set_source_rgb(cr, 1, 0, 0);
        cairo_rectangle(cr, x + (w->value % w->canvas_width) * rw / w->canvas_width, y + (w->value / w->canvas_width) * rh / w->canvas_height,
                        fmax(2, rw / w->canvas_width), fmax(2, rh / w->canvas_height));
        cairo_stroke(cr);
    }
    return FALSE;
}
static xxwidgets_status gtk_display_capture(xxwidgets_widget *widget, int captured)
{
    gtk_widget_state *state = widget->platform;
    if (!captured) {
        if (state->display_grab) {
            GObject *grab = state->display_grab;
            state->display_grab = NULL;
#if GTK_CHECK_VERSION(3, 20, 0)
            gdk_seat_ungrab(GDK_SEAT(grab));
#else
            gdk_device_ungrab(GDK_DEVICE(grab), GDK_CURRENT_TIME);
#endif
            g_object_unref(grab);
        }
        if (state->display_im) gtk_im_context_reset(state->display_im);
        return XXWIDGETS_OK;
    }
    if (xxwidgets_display_input_mode(widget) == XXWIDGETS_DISPLAY_KEYBOARD) return XXWIDGETS_OK;
    GtkWidget *native = widget->native;
    GdkWindow *window = gtk_widget_get_window(native);
    if (!window || !gtk_widget_get_mapped(native)) return XXWIDGETS_UNAVAILABLE;
    GdkDisplay *display = gtk_widget_get_display(native);
#if GTK_CHECK_VERSION(3, 20, 0)
    GdkSeat *seat = gdk_display_get_default_seat(display);
    if (!seat || gdk_seat_grab(seat, window, GDK_SEAT_CAPABILITY_POINTER, FALSE, NULL, NULL, NULL, NULL) != GDK_GRAB_SUCCESS)
        return XXWIDGETS_UNAVAILABLE;
    state->display_grab = G_OBJECT(g_object_ref(seat));
#else
    GdkDevice *pointer = gdk_device_manager_get_client_pointer(gdk_display_get_device_manager(display));
    if (!pointer || gdk_device_grab(pointer, window, GDK_OWNERSHIP_WINDOW, FALSE,
                                    GDK_BUTTON_PRESS_MASK | GDK_BUTTON_RELEASE_MASK | GDK_POINTER_MOTION_MASK | GDK_SCROLL_MASK,
                                    NULL, GDK_CURRENT_TIME) != GDK_GRAB_SUCCESS) return XXWIDGETS_UNAVAILABLE;
    state->display_grab = G_OBJECT(g_object_ref(pointer));
#endif
    return XXWIDGETS_OK;
}

static unsigned gtk_display_usage(unsigned code)
{
    /* XKB's common evdev layout places Linux key codes eight slots higher. */
    if (code < 8) return 0;
    code -= 8;
    if (code < 89) return xxwidgets_display_pc_usage(code, 0);
    if (code >= 183 && code <= 194) return 0x68 + code - 183;
    switch (code) {
        case 96: return 0x58; /* Keypad Enter */
        case 97: return 0xe4;
        case 98: return 0x54;
        case 99: return 0x46;
        case 100: return 0xe6;
        case 102: return 0x4a;
        case 103: return 0x52;
        case 104: return 0x4b;
        case 105: return 0x50;
        case 106: return 0x4f;
        case 107: return 0x4d;
        case 108: return 0x51;
        case 109: return 0x4e;
        case 110: return 0x49;
        case 111: return 0x4c;
        case 119: return 0x48;
        case 125: return 0xe3;
        case 126: return 0xe7;
        case 127: return 0x65;
        default: return 0;
    }
}

static void gtk_display_text(GtkIMContext *im, gchar *text, gpointer data)
{
    (void)im;
    xxwidgets_display_text(data, text);
}

static gboolean gtk_canvas_display_key(GtkWidget *native, GdkEventKey *event, gpointer data)
{
    xxwidgets_widget *widget = data;
    if (xxwidgets_display_input_mode(widget) == XXWIDGETS_DISPLAY_DISABLED) return FALSE;
    gtk_widget_state *state = widget->platform;
    GdkKeymap *keymap = gdk_keymap_get_for_display(gtk_widget_get_display(native));
    unsigned locks = (gdk_keymap_get_caps_lock_state(keymap) ? XXWIDGETS_DISPLAY_MOD_CAPS_LOCK : 0) |
                     (gdk_keymap_get_num_lock_state(keymap) ? XXWIDGETS_DISPLAY_MOD_NUM_LOCK : 0);
#if GTK_CHECK_VERSION(3, 18, 0)
    if (gdk_keymap_get_scroll_lock_state(keymap)) locks |= XXWIDGETS_DISPLAY_MOD_SCROLL_LOCK;
#endif
    xxwidgets_display_locks(widget, locks);
    int handled = xxwidgets_display_key(widget, gtk_display_usage(event->hardware_keycode), event->type == GDK_KEY_PRESS, 0);
    if (handled != 1) return handled != 0;
    if (!state->display_im) {
        state->display_im = gtk_im_multicontext_new();
        g_signal_connect(state->display_im, "commit", G_CALLBACK(gtk_display_text), widget);
        gtk_im_context_set_client_window(state->display_im, gtk_widget_get_window(native));
        gtk_im_context_focus_in(state->display_im);
    }
    gtk_im_context_filter_keypress(state->display_im, event);
    return TRUE;
}

static gboolean gtk_canvas_display_focus(GtkWidget *native, GdkEventFocus *event, gpointer data)
{
    xxwidgets_widget *widget = data;
    gtk_widget_state *state = widget->platform;
    if (!event->in) xxwidgets_display_reset(widget);
    if (state->display_im) {
        if (event->in) {
            gtk_im_context_set_client_window(state->display_im, gtk_widget_get_window(native));
            gtk_im_context_focus_in(state->display_im);
        } else {
            gtk_im_context_focus_out(state->display_im);
            gtk_im_context_reset(state->display_im);
        }
    }
    return FALSE;
}

static gboolean gtk_canvas_display_grab_broken(GtkWidget *native, GdkEventGrabBroken *event, gpointer data)
{
    (void)native;
    xxwidgets_widget *widget = data;
    gtk_widget_state *state = widget->platform;
    if (state->display_grab && !event->keyboard && !event->implicit) {
        /* Our grab already ended. Leave a new native owner alone. */
        g_clear_object(&state->display_grab);
        xxwidgets_display_reset(widget);
    }
    return FALSE;
}

static int gtk_canvas_display_position(GtkWidget *native, xxwidgets_widget *widget, double x, double y)
{
    return xxwidgets_display_position(widget, x, y, gtk_widget_get_allocated_width(native), gtk_widget_get_allocated_height(native));
}

static gboolean gtk_canvas_display_scroll(GtkWidget *native, GdkEventScroll *event, gpointer data)
{
    xxwidgets_widget *widget = data;
    if (xxwidgets_display_input_mode(widget) == XXWIDGETS_DISPLAY_DISABLED) return FALSE;
    double dx = 0, dy = 0;
    if (gtk_canvas_display_position(native, widget, event->x, event->y)) {
        if (!gdk_event_get_scroll_deltas((const GdkEvent *)event, &dx, &dy)) {
            if (event->direction == GDK_SCROLL_UP) dy = -1;
            else if (event->direction == GDK_SCROLL_DOWN) dy = 1;
            else if (event->direction == GDK_SCROLL_LEFT) dx = -1;
            else if (event->direction == GDK_SCROLL_RIGHT) dx = 1;
        }
        xxwidgets_display_wheel(widget, (int)lround(dx * 120), (int)lround(-dy * 120));
    }
    return TRUE;
}

static gboolean gtk_canvas_pointer(GtkWidget *native, GdkEventButton *event, gpointer data)
{
    xxwidgets_widget *w = data;
    if (xxwidgets_display_input_mode(w) != XXWIDGETS_DISPLAY_DISABLED) {
        unsigned button = event->button;
        int pressed = event->type == GDK_BUTTON_PRESS;
        if (!pressed && event->type != GDK_BUTTON_RELEASE) return TRUE;
        int inside = gtk_canvas_display_position(native, w, event->x, event->y);
        if (pressed && inside) gtk_widget_grab_focus(native);
        if (button == 2) button = 3;
        else if (button == 3) button = 2;
        else if (button == 8 || button == 9) button -= 4;
        else if (button != 1) return TRUE;
        xxwidgets_display_button(w, button, pressed, inside);
        return TRUE;
    }
    if (event->type == GDK_BUTTON_RELEASE) return FALSE;
    if (event->button != 1) return FALSE;
    gtk_widget_grab_focus(native);
    if (w->kind == XXWIDGETS_SPLITTER) xxwidgets_splitter_input(w, event->x, event->y, gtk_widget_get_allocated_width(native), gtk_widget_get_allocated_height(native));
    else xxwidgets_canvas_input(w, event->x, event->y, gtk_widget_get_allocated_width(native), gtk_widget_get_allocated_height(native));
    return TRUE;
}
static gboolean gtk_canvas_motion(GtkWidget *native, GdkEventMotion *event, gpointer data)
{
    xxwidgets_widget *w = data;
    if (xxwidgets_display_input_mode(w) != XXWIDGETS_DISPLAY_DISABLED) {
        if (gtk_canvas_display_position(native, w, event->x, event->y)) xxwidgets_display_motion(w, 0, 0, 0);
        return TRUE;
    }
    /* Hover (UNBUILT here: GTK is not built on Windows; mirrors the Win32
     * WM_MOUSEMOVE / WM_MOUSELEAVE handling). */
    if (w->kind == XXWIDGETS_CANVAS && w->imageview)
        xxwidgets_imageview_motion(w, event->x, event->y, gtk_widget_get_allocated_width(native), gtk_widget_get_allocated_height(native));
    if (!(event->state & GDK_BUTTON1_MASK)) return w->kind == XXWIDGETS_CANVAS && w->imageview;
    if (w->kind == XXWIDGETS_SPLITTER) xxwidgets_splitter_input(w, event->x, event->y, gtk_widget_get_allocated_width(native), gtk_widget_get_allocated_height(native));
    else xxwidgets_canvas_input(w, event->x, event->y, gtk_widget_get_allocated_width(native), gtk_widget_get_allocated_height(native));
    return TRUE;
}
static gboolean gtk_canvas_leave(GtkWidget *native, GdkEventCrossing *event, gpointer data)
{
    xxwidgets_widget *w = data;
    (void)native;
    /* A grab or ungrab crossing is not the pointer leaving the view. */
    if (event->mode != GDK_CROSSING_NORMAL) return FALSE;
    return xxwidgets_imageview_leave(w) ? TRUE : FALSE;
}
static gboolean gtk_canvas_key(GtkWidget *native, GdkEventKey *event, gpointer data)
{
    unsigned key = 0, mods = 0;
    xxwidgets_widget *w = data;
    if (xxwidgets_display_input_mode(w) != XXWIDGETS_DISPLAY_DISABLED) return gtk_canvas_display_key(native, event, data);
    if (event->type != GDK_KEY_PRESS) return FALSE;
    if (!gtk_key_input(event, &key, &mods)) return FALSE;
    return w->kind == XXWIDGETS_SPLITTER ? xxwidgets_splitter_key(w, (int)key) : xxwidgets_canvas_key(w, (int)key);
}

static gboolean gtk_plot_paint(GtkWidget *native, cairo_t *cr, gpointer data)
{
    xxwidgets_entropy_draw(data, gtk_widget_get_allocated_width(native), gtk_widget_get_allocated_height(native), 7, 14, gtk_plot_draw, cr);
    return FALSE;
}
static gboolean gtk_plot_click(GtkWidget *native, GdkEventButton *event, gpointer data)
{
    if (event->button == 1) xxwidgets_entropy_plot_input(data, event->x, gtk_widget_get_allocated_width(native), 7);
    return TRUE;
}

/* Native signature viewport: the shared model owns source, selection and
 * history. Scrolling never creates a second text buffer. */
static PangoLayout *gtk_die_layout(xxwidgets_widget *widget)
{
    gtk_widget_state *state = widget->platform;
    gtk_app_state *app = widget->app->platform;
    PangoFontDescription *font;
    const PangoFontDescription *configured = state->has_preview ? state->preview_font : app->fonts[xxwidgets_widget_font_role(widget)];
    PangoLayout *layout = gtk_widget_create_pango_layout(GTK_WIDGET(widget->native), "0");
    font = configured ? pango_font_description_copy(configured) : pango_font_description_new();
    if (!pango_font_description_get_family(font)) pango_font_description_set_family(font, "monospace");
    pango_layout_set_font_description(layout, font);
    pango_font_description_free(font);
    pango_layout_get_pixel_size(layout, &state->die_cell_width, &state->die_cell_height);
    if (state->die_cell_width < 1) state->die_cell_width = 1;
    if (state->die_cell_height < 1) state->die_cell_height = 1;
    return layout;
}

static void gtk_die_sync(xxwidgets_widget *widget)
{
    gtk_widget_state *state = widget->platform;
    xxwidgets_codeview_view view;
    int width = gtk_widget_get_allocated_width(GTK_WIDGET(widget->native));
    int height = gtk_widget_get_allocated_height(GTK_WIDGET(widget->native));
    PangoLayout *layout = gtk_die_layout(widget);
    size_t rows, columns;
    g_object_unref(layout);
    xxwidgets_codeview_view_get(widget, &view);
    state->die_gutter = view.gutter_columns ? (int)(view.gutter_columns + 2) * state->die_cell_width : state->die_cell_width / 2;
    rows = height > 0 ? (size_t)(height / state->die_cell_height) : 1;
    columns = width > state->die_gutter ? (size_t)((width - state->die_gutter) / state->die_cell_width) : 1;
    if (!rows) rows = 1;
    if (!columns) columns = 1;
    if (rows != state->die_rows || columns != state->die_columns) {
        state->die_rows = rows;
        state->die_columns = columns;
        xxwidgets_codeview_page(widget, rows, columns);
        xxwidgets_codeview_view_get(widget, &view);
    }
    state->die_adjusting = 1;
    gtk_adjustment_configure(state->die_vertical, (double)view.first_line, 0, (double)(view.line_count > rows ? view.line_count : rows), 1, (double)rows, (double)rows);
    gtk_adjustment_configure(state->die_horizontal, (double)view.first_column, 0, (double)(view.max_columns + 1 > columns ? view.max_columns + 1 : columns), 1,
                             (double)columns, (double)columns);
    state->die_adjusting = 0;
    gtk_widget_queue_draw(GTK_WIDGET(widget->native));
}

static void gtk_die_adjusted(GtkAdjustment *adjustment, gpointer data)
{
    xxwidgets_widget *widget = data;
    gtk_widget_state *state = widget->platform;
    xxwidgets_codeview_view view;
    int delta;
    if (state->die_adjusting || widget->app->syncing) return;
    xxwidgets_codeview_view_get(widget, &view);
    delta = (int)gtk_adjustment_get_value(adjustment) - (int)(adjustment == state->die_vertical ? view.first_line : view.first_column);
    xxwidgets_codeview_scroll(widget, adjustment == state->die_vertical ? delta : 0, adjustment == state->die_horizontal ? delta : 0);
    gtk_die_sync(widget);
}

static void gtk_die_rgb(cairo_t *cr, uint32_t rgb)
{
    cairo_set_source_rgb(cr, ((rgb >> 16) & 255) / 255.0, ((rgb >> 8) & 255) / 255.0, (rgb & 255) / 255.0);
}

static gboolean gtk_die_draw(GtkWidget *native, cairo_t *cr, gpointer data)
{
    xxwidgets_widget *widget = data;
    gtk_widget_state *state = widget->platform;
    GtkStyleContext *context = gtk_widget_get_style_context(native);
    xxwidgets_codeview_view view;
    PangoLayout *layout = gtk_die_layout(widget);
    GdkRGBA text, selection, selected_text;
    int width = gtk_widget_get_allocated_width(native), height = gtk_widget_get_allocated_height(native);
    size_t current = xxwidgets_codeview_caret_line(widget), count;
    xxwidgets_codeview_cell *cells;
    int dark = gtk_dark_theme(native);
    /* A copy: the layout frees its own description when a styled one is set. */
    PangoFontDescription *base = pango_layout_get_font_description(layout) ? pango_font_description_copy(pango_layout_get_font_description(layout)) : NULL;
    /* The view paints its own white (or, in a dark theme, near-black) page. */
    text = dark ? (GdkRGBA){0.86, 0.86, 0.86, 1} : (GdkRGBA){0, 0, 0, 1};
    selection = gtk_palette_background(context, GTK_STATE_FLAG_SELECTED);
    gtk_style_context_get_color(context, GTK_STATE_FLAG_SELECTED, &selected_text);
    if (selection.alpha < 0.1) selection = (GdkRGBA){0.20, 0.40, 0.70, 1};
    if (selected_text.alpha < 0.1) selected_text = (GdkRGBA){1, 1, 1, 1};
    if (dark) cairo_set_source_rgb(cr, 0.12, 0.12, 0.12);
    else cairo_set_source_rgb(cr, 1, 1, 1);
    cairo_paint(cr);
    xxwidgets_codeview_view_get(widget, &view);
    count = width > state->die_gutter ? (size_t)((width - state->die_gutter) / state->die_cell_width + 1) : 1;
    cells = calloc(count, sizeof(*cells));
    if (!cells) {
        if (base) pango_font_description_free(base);
        g_object_unref(layout);
        return TRUE;
    }
    for (size_t row = 0; row < (size_t)(height / state->die_cell_height + 1); ++row) {
        size_t line = view.first_line + row;
        int y = (int)row * state->die_cell_height;
        char number[32];
        int breakpoint, execution;
        uint32_t marker;
        if (line >= view.line_count) break;
        xxwidgets_codeview_line_marker(widget, line, dark, &breakpoint, &execution, &marker);
        if (execution || marker != XXWIDGETS_CODE_COLOR_DEFAULT || (!view.read_only && line == current)) {
            if (execution) {
                if (dark) gtk_die_rgb(cr, 0x4a3e17);
                else cairo_set_source_rgb(cr, 1, 0.91, 0.64);
            } else if (marker != XXWIDGETS_CODE_COLOR_DEFAULT) gtk_die_rgb(cr, marker);
            else if (dark) gtk_die_rgb(cr, 0x29323c);
            else cairo_set_source_rgb(cr, 1, 1, 0.88);
            cairo_rectangle(cr, state->die_gutter, y, width - state->die_gutter, state->die_cell_height);
            cairo_fill(cr);
        }
        if (view.gutter_columns) {
            if (dark) cairo_set_source_rgb(cr, 0.18, 0.18, 0.18);
            else cairo_set_source_rgb(cr, 0.93, 0.93, 0.93);
            cairo_rectangle(cr, 0, y, state->die_gutter - state->die_cell_width / 2, state->die_cell_height);
            cairo_fill(cr);
            if (breakpoint) {
                double radius = MIN(state->die_cell_width, state->die_cell_height) * 0.325;
                cairo_set_source_rgb(cr, 0.82, 0.12, 0.12);
                cairo_arc(cr, state->die_cell_width * 0.5, y + state->die_cell_height * 0.5, radius, 0, 6.283185307179586);
                cairo_fill(cr);
            }
            if (execution) {
                double left = state->die_cell_width + 1, right = state->die_cell_width * 2 - 1;
                double middle = y + state->die_cell_height * 0.5, head = right - state->die_cell_width * 0.35;
                cairo_set_source_rgb(cr, 0.82, 0.43, 0.02);
                cairo_move_to(cr, left, middle - state->die_cell_height * 0.2);
                cairo_line_to(cr, head, middle - state->die_cell_height * 0.2);
                cairo_line_to(cr, head, middle - state->die_cell_height * 0.36);
                cairo_line_to(cr, right, middle);
                cairo_line_to(cr, head, middle + state->die_cell_height * 0.36);
                cairo_line_to(cr, head, middle + state->die_cell_height * 0.2);
                cairo_line_to(cr, left, middle + state->die_cell_height * 0.2);
                cairo_close_path(cr);
                cairo_fill(cr);
            }
            g_snprintf(number, sizeof(number), "%zu", line + 1);
            pango_layout_set_text(layout, number, -1);
            {
                int nwidth;
                pango_layout_get_pixel_size(layout, &nwidth, NULL);
                if (dark) cairo_set_source_rgb(cr, 0.6, 0.6, 0.6);
                else cairo_set_source_rgb(cr, 0.4, 0.4, 0.4);
                cairo_move_to(cr, state->die_gutter - state->die_cell_width - nwidth, y);
                pango_cairo_show_layout(cr, layout);
            }
        }
        xxwidgets_codeview_render_line(widget, line, view.first_column, cells, count);
        for (size_t column = 0; column < count; ++column) {
            int x = state->die_gutter + (int)column * state->die_cell_width, bold, italic;
            char utf8[5];
            uint32_t foreground, background;
            xxwidgets_codeview_style_colors(widget, cells[column].style, dark, &foreground, &background, &bold, &italic);
            if (cells[column].selected || background != XXWIDGETS_CODE_COLOR_DEFAULT) {
                if (cells[column].selected) gdk_cairo_set_source_rgba(cr, &selection);
                else gtk_die_rgb(cr, background);
                cairo_rectangle(cr, x, y, state->die_cell_width, state->die_cell_height);
                cairo_fill(cr);
            }
            if (cells[column].scalar >= 32) {
                xxwidgets_codeview_encode(cells[column].scalar, utf8);
                pango_layout_set_text(layout, utf8, -1);
                if (cells[column].selected) gdk_cairo_set_source_rgba(cr, &selected_text);
                else if (foreground == XXWIDGETS_CODE_COLOR_DEFAULT) gdk_cairo_set_source_rgba(cr, &text);
                else gtk_die_rgb(cr, foreground);
                if ((bold || italic) && base) {
                    PangoFontDescription *styled = pango_font_description_copy(base);
                    if (bold) pango_font_description_set_weight(styled, PANGO_WEIGHT_BOLD);
                    if (italic) pango_font_description_set_style(styled, PANGO_STYLE_ITALIC);
                    pango_layout_set_font_description(layout, styled);
                    pango_font_description_free(styled);
                }
                cairo_save(cr);
                cairo_rectangle(cr, x, y, state->die_cell_width, state->die_cell_height);
                cairo_clip(cr);
                cairo_move_to(cr, x, y);
                pango_cairo_show_layout(cr, layout);
                cairo_restore(cr);
                if ((bold || italic) && base) pango_layout_set_font_description(layout, base);
            }
            if (cells[column].caret && gtk_widget_has_focus(native)) {
                gdk_cairo_set_source_rgba(cr, &text);
                cairo_rectangle(cr, x, y, 1, state->die_cell_height);
                cairo_fill(cr);
            }
        }
    }
    free(cells);
    if (base) pango_font_description_free(base);
    g_object_unref(layout);
    return TRUE;
}

static void gtk_die_commit(GtkIMContext *context, const gchar *text, gpointer data)
{
    xxwidgets_widget *widget = data;
    (void)context;
    if (xxwidgets_focusable(widget) && !widget->app->syncing) (void)xxwidgets_codeview_input(widget, text);
}

static gboolean gtk_die_key(GtkWidget *native, GdkEventKey *event, gpointer data)
{
    xxwidgets_widget *widget = data;
    gtk_widget_state *state = widget->platform;
    unsigned int key, modifiers;
    if (widget->app->syncing || !xxwidgets_focusable(widget)) return FALSE;
    if (event->type == GDK_KEY_RELEASE) return gtk_im_context_filter_keypress(state->die_im, event);
    if (gtk_key_input(event, &key, &modifiers)) {
        if (xxwidgets_codeview_byte_key(widget, (int)key, modifiers)) return TRUE;
        if (key == XXWIDGETS_KEY_TAB && (modifiers & (XXWIDGETS_MOD_CTRL | XXWIDGETS_MOD_META))) {
            GdkEventKey navigation = *event;
            navigation.state &= ~(GDK_CONTROL_MASK | GDK_SUPER_MASK | GDK_META_MASK);
            return list_key(native, &navigation, data);
        }
        /* Let the input method translate printable keys, including dead-key
         * composition and AltGr. Only commands/navigation bypass the IM. */
        if ((key >= 0x110000 || ((modifiers & (XXWIDGETS_MOD_CTRL | XXWIDGETS_MOD_META)) && !(modifiers & XXWIDGETS_MOD_ALT))) &&
            xxwidgets_codeview_key(widget, (int)key, modifiers)) {
            gtk_im_context_reset(state->die_im);
            return TRUE;
        }
        if ((modifiers & (XXWIDGETS_MOD_CTRL | XXWIDGETS_MOD_META)) && !(modifiers & XXWIDGETS_MOD_ALT)) return FALSE;
    }
    return gtk_im_context_filter_keypress(state->die_im, event);
}

static void gtk_die_hit(xxwidgets_widget *widget, double x, double y, int extend, int activate, int context)
{
    gtk_widget_state *state = widget->platform;
    xxwidgets_codeview_view view;
    int row = (int)floor(y / state->die_cell_height);
    int column = (int)floor((x - state->die_gutter + state->die_cell_width / 2) / state->die_cell_width);
    xxwidgets_codeview_view_get(widget, &view);
    if (row < 0) {
        xxwidgets_codeview_scroll(widget, -1, 0);
        row = 0;
        xxwidgets_codeview_view_get(widget, &view);
    } else if ((size_t)row >= state->die_rows) {
        xxwidgets_codeview_scroll(widget, 1, 0);
        row = (int)state->die_rows - 1;
        xxwidgets_codeview_view_get(widget, &view);
    }
    if (column < 0) column = 0;
    if (context) xxwidgets_codeview_context_point(widget, view.first_line + (size_t)row, view.first_column + (size_t)column);
    else xxwidgets_codeview_point(widget, view.first_line + (size_t)row, view.first_column + (size_t)column, extend, activate);
}

static void gtk_die_menu_activate(GtkMenuItem *item, gpointer data)
{
    xxwidgets_widget *widget = data;
    int key = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(item), "xxwidgets-die-key"));
    if (key && xxwidgets_focusable(widget) && !widget->app->syncing) (void)xxwidgets_codeview_key(widget, key, XXWIDGETS_MOD_CTRL);
}

/* The macOS editor's right-click menu (Undo, Redo, Cut, Copy, Paste and
 * Select All), each item sent as the editor's own Ctrl shortcut. It is made
 * once and kept: a menu destroyed when it closes would lose its activated
 * item. Its captions are translated, and items enabled, each time it opens. */
static gboolean gtk_die_menu(xxwidgets_widget *widget, GtkWidget *native, GdkEventButton *event)
{
    static const char *const titles[] = {XXW_N_("Undo"), XXW_N_("Redo"), NULL, XXW_N_("Cut"), XXW_N_("Copy"), XXW_N_("Paste"), XXW_N_("Select All")};
    static const char keys[] = {'z', 'y', 0, 'x', 'c', 'v', 'a'};
    gtk_widget_state *state = widget->platform;
    GList *items, *item;
    size_t index = 0, offset = 0, length = 0;
    int read_only = !xxwidgets_codeview_editable(widget);
    if (!state->die_menu) {
        state->die_menu = gtk_menu_new();
        g_object_ref_sink(state->die_menu);
        for (index = 0; index < sizeof(keys); ++index) {
            GtkWidget *entry = keys[index] ? gtk_menu_item_new_with_label("") : gtk_separator_menu_item_new();
            if (keys[index]) {
                g_object_set_data(G_OBJECT(entry), "xxwidgets-die-key", GINT_TO_POINTER((int)keys[index]));
                g_signal_connect(entry, "activate", G_CALLBACK(gtk_die_menu_activate), widget);
            }
            gtk_menu_shell_append(GTK_MENU_SHELL(state->die_menu), entry);
        }
        gtk_widget_show_all(state->die_menu);
        gtk_menu_attach_to_widget(GTK_MENU(state->die_menu), native, NULL);
    }
    (void)xxwidgets_codeview_get_selection(widget, &offset, &length);
    items = gtk_container_get_children(GTK_CONTAINER(state->die_menu));
    for (item = items, index = 0; item && index < sizeof(keys); item = item->next, ++index) {
        int enabled;
        if (!keys[index]) continue;
        /* As the macOS menu validates them: Copy and Cut need a selection,
         * and all but Copy and Select All an editable text. */
        if (keys[index] == 'a') enabled = 1;
        else if (keys[index] == 'c') enabled = length != 0;
        else enabled = !read_only && (keys[index] != 'x' || length != 0);
        gtk_menu_item_set_label(GTK_MENU_ITEM(item->data), XXW_TR(widget->app, titles[index]));
        gtk_widget_set_sensitive(GTK_WIDGET(item->data), enabled);
    }
    g_list_free(items);
#if GTK_CHECK_VERSION(3, 22, 0)
    gtk_menu_popup_at_pointer(GTK_MENU(state->die_menu), (GdkEvent *)event);
#else
    gtk_menu_popup(GTK_MENU(state->die_menu), NULL, NULL, NULL, NULL, event->button, event->time);
#endif
    return TRUE;
}

static gboolean gtk_die_pointer(GtkWidget *native, GdkEventButton *event, gpointer data)
{
    xxwidgets_widget *widget = data;
    gtk_widget_state *state = widget->platform;
    if (event->button == 3 && event->type == GDK_BUTTON_PRESS) {
        if (!xxwidgets_focusable(widget) || widget->app->syncing) return FALSE;
        gtk_widget_grab_focus(native);
        if (widget->kind == XXWIDGETS_CODEVIEW && xxwidgets_codeview_context_events(widget)) {
            if (!state->die_cell_width || !state->die_cell_height || !state->die_rows) return TRUE;
            /* Context hits select the cell under the pointer. Text insertion
             * elsewhere still rounds to the nearest caret boundary. */
            gtk_die_hit(widget, event->x - state->die_cell_width / 2, event->y, 0, 0, 1);
            size_t caret = xxwidgets_codeview_cursor(widget);
            xxwidgets_emit_context(widget, (int)MIN(caret, (size_t)INT_MAX), (int)event->x, (int)event->y);
            return TRUE;
        }
        return gtk_die_menu(widget, native, event);
    }
    if (event->button != 1) return FALSE;
    if (event->type == GDK_BUTTON_RELEASE) {
        if (state->die_dragging) {
            state->die_dragging = 0;
            gtk_grab_remove(native);
        }
        return TRUE;
    }
    if (!xxwidgets_focusable(widget) || widget->app->syncing) return FALSE;
    gtk_widget_grab_focus(native);
    state->die_dragging = 1;
    gtk_grab_add(native);
    gtk_die_hit(widget, event->x, event->y, !!(event->state & GDK_SHIFT_MASK), event->type == GDK_2BUTTON_PRESS, 0);
    return TRUE;
}

static gboolean gtk_die_motion(GtkWidget *native, GdkEventMotion *event, gpointer data)
{
    gtk_widget_state *state = ((xxwidgets_widget *)data)->platform;
    if (!state->die_dragging) return FALSE;
    if (!(event->state & GDK_BUTTON1_MASK)) {
        state->die_dragging = 0;
        gtk_grab_remove(native);
        return FALSE;
    }
    gtk_die_hit(data, event->x, event->y, 1, 0, 0);
    return TRUE;
}

static gboolean gtk_die_scroll(GtkWidget *native, GdkEventScroll *event, gpointer data)
{
    xxwidgets_widget *widget = data;
    double dx = 0, dy = 0;
    (void)native;
    if (!xxwidgets_focusable(widget) || widget->app->syncing) return FALSE;
    if (!gdk_event_get_scroll_deltas((GdkEvent *)event, &dx, &dy)) {
        if (event->direction == GDK_SCROLL_UP) dy = -1;
        else if (event->direction == GDK_SCROLL_DOWN) dy = 1;
        else if (event->direction == GDK_SCROLL_LEFT) dx = -1;
        else if (event->direction == GDK_SCROLL_RIGHT) dx = 1;
    }
    if (event->state & GDK_SHIFT_MASK) {
        dx += dy;
        dy = 0;
    }
    xxwidgets_codeview_scroll(widget, (int)(dy < 0 ? floor(dy * 3) : ceil(dy * 3)), (int)(dx < 0 ? floor(dx * 3) : ceil(dx * 3)));
    gtk_die_sync(widget);
    return TRUE;
}

static gboolean gtk_die_focus(GtkWidget *native, GdkEventFocus *event, gpointer data)
{
    gtk_widget_state *state = ((xxwidgets_widget *)data)->platform;
    if (event->in) {
        gtk_im_context_set_client_window(state->die_im, gtk_widget_get_window(native));
        gtk_im_context_focus_in(state->die_im);
    } else {
        gtk_im_context_focus_out(state->die_im);
        gtk_im_context_reset(state->die_im);
    }
    gtk_widget_queue_draw(native);
    return FALSE;
}

static void gtk_die_allocate(GtkWidget *native, GtkAllocation *allocation, gpointer data)
{
    (void)native;
    (void)allocation;
    gtk_die_sync(data);
}

static gboolean gtk_die_grab_broken(GtkWidget *native, GdkEventGrabBroken *event, gpointer data)
{
    gtk_widget_state *state = ((xxwidgets_widget *)data)->platform;
    (void)event;
    if (state->die_dragging) {
        state->die_dragging = 0;
        gtk_grab_remove(native);
    }
    return FALSE;
}

static xxwidgets_status gtk_create_backend(xxwidgets_widget *widget)
{
    GtkWidget *native = NULL;
    gtk_widget_state *state;
    xxwidgets_status status;
    if (!g_utf8_validate(widget->text, -1, NULL)) return XXWIDGETS_INVALID_ARGUMENT;
    state = calloc(1, sizeof(*state));
    if (!state) return XXWIDGETS_OUT_OF_MEMORY;
    widget->platform = state;
    switch (widget->kind) {
        case XXWIDGETS_WINDOW:
            native = gtk_window_new(GTK_WINDOW_TOPLEVEL);
            /* A GtkLayout, unlike GtkFixed, requests no size from its children
             * and clips them to the client area: overflowing controls can neither
             * grow the window nor paint outside it, and the window can shrink.
             * Its minimum comes from window_update_minimum alone. */
            state->content = gtk_layout_new(NULL, NULL);
            /* Cleared if another client destroys the window, which frees the layout. */
            g_object_add_weak_pointer(G_OBJECT(state->content), (gpointer *)&state->content);
            gtk_style_context_add_class(gtk_widget_get_style_context(state->content), GRID_CLASS);
            state->content_box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
            gtk_container_add(GTK_CONTAINER(native), state->content_box);
            gtk_box_pack_end(GTK_BOX(state->content_box), state->content, TRUE, TRUE, 0);
            gtk_widget_show(state->content_box);
            gtk_widget_show(state->content);
            g_signal_connect(native, "delete-event", G_CALLBACK(window_close), widget);
            g_signal_connect(native, "key-press-event", G_CALLBACK(window_shortcut), widget);
            g_signal_connect(native, "configure-event", G_CALLBACK(window_configure), widget);
            state->fit_position = 1;
            state->min_width = state->min_height = -1;
            break;
        case XXWIDGETS_LABEL:
            native = gtk_label_new("");
            gtk_label_set_xalign(GTK_LABEL(native), 0.0f);
            gtk_label_set_ellipsize(GTK_LABEL(native), PANGO_ELLIPSIZE_END);
            gtk_widget_set_has_tooltip(native, TRUE);
            g_signal_connect(native, "query-tooltip", G_CALLBACK(ellipsis_tooltip), NULL);
            break;
        case XXWIDGETS_BUTTON:
            native = gtk_button_new_with_label(widget->text);
            g_signal_connect(native, "clicked", G_CALLBACK(button_clicked), widget);
            /* ellipsis_tooltip shows an icon-only button's text. */
            g_object_set_data(G_OBJECT(native), "xxwidgets-widget", widget);
            break;
        case XXWIDGETS_VALUE:
            /* Read-only but focusable and selectable, as Qt's read-only line
             * edits; alignment and bold are applied by sync. */
            native = gtk_entry_new();
            gtk_editable_set_editable(GTK_EDITABLE(native), FALSE);
            gtk_entry_set_alignment(GTK_ENTRY(native), 0.5f);
            break;
        case XXWIDGETS_GROUP:
            /* An untitled frame drawn around sibling controls: no input, no focus. */
            native = gtk_frame_new(NULL);
            gtk_widget_set_can_focus(native, FALSE);
            break;
        case XXWIDGETS_DIE_SIGNATURE_EDIT:
        case XXWIDGETS_CODEVIEW: {
            GtkWidget *vertical, *horizontal;
            native = gtk_drawing_area_new();
            state->root = gtk_grid_new();
            g_object_ref_sink(state->root);
            state->die_vertical = GTK_ADJUSTMENT(gtk_adjustment_new(0, 0, 1, 1, 1, 1));
            state->die_horizontal = GTK_ADJUSTMENT(gtk_adjustment_new(0, 0, 1, 1, 1, 1));
            vertical = gtk_scrollbar_new(GTK_ORIENTATION_VERTICAL, state->die_vertical);
            horizontal = gtk_scrollbar_new(GTK_ORIENTATION_HORIZONTAL, state->die_horizontal);
            gtk_widget_set_hexpand(native, TRUE);
            gtk_widget_set_vexpand(native, TRUE);
            gtk_grid_attach(GTK_GRID(state->root), native, 0, 0, 1, 1);
            gtk_grid_attach(GTK_GRID(state->root), vertical, 1, 0, 1, 1);
            gtk_grid_attach(GTK_GRID(state->root), horizontal, 0, 1, 1, 1);
            gtk_widget_show(native);
            gtk_widget_show(vertical);
            gtk_widget_show(horizontal);
            gtk_widget_set_can_focus(native, TRUE);
            gtk_widget_add_events(native, GDK_BUTTON_PRESS_MASK | GDK_BUTTON_RELEASE_MASK | GDK_POINTER_MOTION_MASK | GDK_KEY_PRESS_MASK | GDK_KEY_RELEASE_MASK |
                                              GDK_FOCUS_CHANGE_MASK | GDK_SCROLL_MASK | GDK_SMOOTH_SCROLL_MASK);
            state->die_im = gtk_im_multicontext_new();
            g_signal_connect(state->die_im, "commit", G_CALLBACK(gtk_die_commit), widget);
            g_signal_connect(state->die_vertical, "value-changed", G_CALLBACK(gtk_die_adjusted), widget);
            g_signal_connect(state->die_horizontal, "value-changed", G_CALLBACK(gtk_die_adjusted), widget);
            g_signal_connect(native, "draw", G_CALLBACK(gtk_die_draw), widget);
            g_signal_connect(native, "key-press-event", G_CALLBACK(gtk_die_key), widget);
            g_signal_connect(native, "key-release-event", G_CALLBACK(gtk_die_key), widget);
            g_signal_connect(native, "button-press-event", G_CALLBACK(gtk_die_pointer), widget);
            g_signal_connect(native, "button-release-event", G_CALLBACK(gtk_die_pointer), widget);
            g_signal_connect(native, "motion-notify-event", G_CALLBACK(gtk_die_motion), widget);
            g_signal_connect(native, "scroll-event", G_CALLBACK(gtk_die_scroll), widget);
            g_signal_connect(native, "focus-in-event", G_CALLBACK(gtk_die_focus), widget);
            g_signal_connect(native, "focus-out-event", G_CALLBACK(gtk_die_focus), widget);
            g_signal_connect(native, "size-allocate", G_CALLBACK(gtk_die_allocate), widget);
            g_signal_connect(native, "grab-broken-event", G_CALLBACK(gtk_die_grab_broken), widget);
            break;
        }
        case XXWIDGETS_EDIT:
            native = gtk_entry_new();
            g_signal_connect(native, "changed", G_CALLBACK(edit_changed), widget);
            g_signal_connect(native, "activate", G_CALLBACK(edit_activated), widget);
            break;
        case XXWIDGETS_CHECKBOX:
            native = gtk_check_button_new_with_label(widget->text);
            g_signal_connect(native, "toggled", G_CALLBACK(checkbox_changed), widget);
            break;
        case XXWIDGETS_COMBOBOX:
            native = gtk_combo_box_text_new();
            g_signal_connect(native, "changed", G_CALLBACK(combo_changed), widget);
            break;
        case XXWIDGETS_CHECKCOMBOBOX: {
            GtkWidget *popover, *scroll;
            native = gtk_menu_button_new();
            popover = gtk_popover_new(native);
            scroll = gtk_scrolled_window_new(NULL, NULL);
            state->combo_scroll = scroll;
            state->combo_box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
            gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroll), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
            gtk_container_add(GTK_CONTAINER(scroll), state->combo_box);
            gtk_container_add(GTK_CONTAINER(popover), scroll);
            gtk_menu_button_set_popover(GTK_MENU_BUTTON(native), popover);
            gtk_widget_show_all(scroll);
            break;
        }
        case XXWIDGETS_LISTBOX:
        case XXWIDGETS_ARCHIVEVIEW:
            native = gtk_list_box_new();
            gtk_list_box_set_selection_mode(GTK_LIST_BOX(native), GTK_SELECTION_SINGLE);
            state->root = gtk_scrolled_window_new(NULL, NULL);
            g_object_ref_sink(state->root);
            gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(state->root), GTK_POLICY_AUTOMATIC, GTK_POLICY_AUTOMATIC);
            gtk_scrolled_window_set_shadow_type(GTK_SCROLLED_WINDOW(state->root), GTK_SHADOW_IN);
            /* The rows take focus. A focusable scrolled window would take it itself
             * when the list is empty: a Tab stop with nothing drawn for it. */
            gtk_widget_set_can_focus(state->root, FALSE);
            gtk_container_add(GTK_CONTAINER(state->root), native);
            gtk_widget_show(native);
            g_signal_connect(native, "row-selected", G_CALLBACK(list_selected), widget);
            g_signal_connect(native, "key-press-event", G_CALLBACK(list_key), widget);
            if (widget->kind == XXWIDGETS_LISTBOX) {
                GtkAdjustment *adjustment = gtk_scrolled_window_get_vadjustment(GTK_SCROLLED_WINDOW(state->root));
                state->follow_tail = 1;
                g_signal_connect(adjustment, "value-changed", G_CALLBACK(list_scrolled), widget);
                g_signal_connect(adjustment, "changed", G_CALLBACK(list_resized), widget);
            }
            /* Keeps the selected row in view, e.g. the newest log line. */
            g_signal_connect(native, "size-allocate", G_CALLBACK(hex_allocated), widget);
            break;
        case XXWIDGETS_CANVAS:
        case XXWIDGETS_SPLITTER:
            native = gtk_drawing_area_new();
            gtk_widget_set_can_focus(native, TRUE);
            gtk_widget_add_events(native, GDK_BUTTON_PRESS_MASK | GDK_BUTTON_RELEASE_MASK | GDK_POINTER_MOTION_MASK |
                                          GDK_KEY_PRESS_MASK | GDK_KEY_RELEASE_MASK | GDK_FOCUS_CHANGE_MASK |
                                          GDK_SCROLL_MASK | GDK_SMOOTH_SCROLL_MASK | GDK_LEAVE_NOTIFY_MASK);
            g_signal_connect(native, "draw", G_CALLBACK(gtk_canvas_paint), widget);
            g_signal_connect(native, "leave-notify-event", G_CALLBACK(gtk_canvas_leave), widget);
            g_signal_connect(native, "button-press-event", G_CALLBACK(gtk_canvas_pointer), widget);
            g_signal_connect(native, "button-release-event", G_CALLBACK(gtk_canvas_pointer), widget);
            g_signal_connect(native, "motion-notify-event", G_CALLBACK(gtk_canvas_motion), widget);
            g_signal_connect(native, "key-press-event", G_CALLBACK(gtk_canvas_key), widget);
            g_signal_connect(native, "key-release-event", G_CALLBACK(gtk_canvas_key), widget);
            g_signal_connect(native, "focus-in-event", G_CALLBACK(gtk_canvas_display_focus), widget);
            g_signal_connect(native, "focus-out-event", G_CALLBACK(gtk_canvas_display_focus), widget);
            g_signal_connect(native, "grab-broken-event", G_CALLBACK(gtk_canvas_display_grab_broken), widget);
            g_signal_connect(native, "scroll-event", G_CALLBACK(gtk_canvas_display_scroll), widget);
            break;
        case XXWIDGETS_ENTROPY_PLOT:
            native = gtk_drawing_area_new();
            gtk_widget_add_events(native, GDK_BUTTON_PRESS_MASK);
            g_signal_connect(native, "draw", G_CALLBACK(gtk_plot_paint), widget);
            g_signal_connect(native, "button-press-event", G_CALLBACK(gtk_plot_click), widget);
            break;
        case XXWIDGETS_PROGRESS: native = gtk_progress_bar_new(); break;
        case XXWIDGETS_TREEVIEW: {
            GtkTreeStore *store = gtk_tree_store_new(2, G_TYPE_STRING, G_TYPE_INT);
            GtkCellRenderer *renderer = gtk_cell_renderer_text_new();
            GtkTreeViewColumn *column = gtk_tree_view_column_new_with_attributes("", renderer, "text", 0, NULL);
            gtk_tree_view_column_set_cell_data_func(column, renderer, treeview_cell_color, widget, NULL);
            native = gtk_tree_view_new_with_model(GTK_TREE_MODEL(store));
            g_object_unref(store);
            gtk_tree_view_set_headers_visible(GTK_TREE_VIEW(native), FALSE);
            gtk_tree_view_append_column(GTK_TREE_VIEW(native), column);
            gtk_tree_view_column_set_expand(column, TRUE);
            g_object_set(renderer, "single-paragraph-mode", TRUE, NULL);
            for (int mark = 0; mark < XXWIDGETS_TREE_MARKS_MAX; ++mark) {
                GtkCellRenderer *label = gtk_cell_renderer_text_new();
                GtkTreeViewColumn *marks = gtk_tree_view_column_new();
                g_object_set(label, "xalign", 0.5, "xpad", 6, NULL);
                gtk_tree_view_column_pack_start(marks, label, TRUE);
                gtk_tree_view_column_set_cell_data_func(marks, label, treeview_mark_cell, widget, NULL);
                g_object_set_data(G_OBJECT(marks), "xxwidgets-mark", GINT_TO_POINTER(mark + 1));
                gtk_tree_view_column_set_visible(marks, FALSE);
                gtk_tree_view_append_column(GTK_TREE_VIEW(native), marks);
            }
            g_signal_connect(native, "button-press-event", G_CALLBACK(treeview_mark_press), widget);
            gtk_tree_selection_set_mode(gtk_tree_view_get_selection(GTK_TREE_VIEW(native)), GTK_SELECTION_SINGLE);
            state->root = gtk_scrolled_window_new(NULL, NULL);
            g_object_ref_sink(state->root);
            gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(state->root), GTK_POLICY_AUTOMATIC, GTK_POLICY_AUTOMATIC);
            gtk_scrolled_window_set_shadow_type(GTK_SCROLLED_WINDOW(state->root), GTK_SHADOW_IN);
            gtk_container_add(GTK_CONTAINER(state->root), native);
            g_signal_connect(gtk_tree_view_get_selection(GTK_TREE_VIEW(native)), "changed", G_CALLBACK(treeview_selected), widget);
            g_signal_connect(native, "row-expanded", G_CALLBACK(treeview_expanded), widget);
            g_signal_connect(native, "row-collapsed", G_CALLBACK(treeview_collapsed), widget);
            g_signal_connect(native, "test-collapse-row", G_CALLBACK(treeview_before_collapse), widget);
            g_signal_connect(native, "test-expand-row", G_CALLBACK(treeview_test_expand), widget);
            g_signal_connect(native, "key-press-event", G_CALLBACK(treeview_key), widget);
            g_signal_connect(native, "row-activated", G_CALLBACK(treeview_activated), widget);
            gtk_widget_show(native);
            break;
        }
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
            static const int scan_widths[] = {100, 220, 100, 260};
            static const int data_widths[] = {160, 110, 130, 120, 80, 110, 180, 180, 260};
            GType types[9];
            size_t column, columns = xxwidgets_tabular_column_count(widget);
            GtkListStore *store;
            for (column = 0; column < columns; ++column) types[column] = G_TYPE_STRING;
            store = gtk_list_store_newv((gint)columns, types);
            native = gtk_tree_view_new_with_model(GTK_TREE_MODEL(store));
            g_object_unref(store);
            gtk_tree_selection_set_mode(gtk_tree_view_get_selection(GTK_TREE_VIEW(native)), GTK_SELECTION_SINGLE);
            state->root = gtk_scrolled_window_new(NULL, NULL);
            g_object_ref_sink(state->root);
            gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(state->root), GTK_POLICY_AUTOMATIC, GTK_POLICY_AUTOMATIC);
            gtk_scrolled_window_set_shadow_type(GTK_SCROLLED_WINDOW(state->root), GTK_SHADOW_IN);
            gtk_container_add(GTK_CONTAINER(state->root), native);
            for (column = 0; column < columns; ++column) {
                GtkCellRenderer *renderer =
                    widget->kind == XXWIDGETS_HEXVIEW && column == 2 ? g_object_new(gtk_hex_symbol_renderer_get_type(), NULL) : gtk_cell_renderer_text_new();
                GtkTreeViewColumn *view_column =
                    gtk_tree_view_column_new_with_attributes(xxwidgets_tabular_column_title(widget, column), renderer, "text", (gint)column, NULL);
                gtk_tree_view_column_set_resizable(view_column, TRUE);
                gtk_tree_view_column_set_sizing(view_column, GTK_TREE_VIEW_COLUMN_FIXED);
                gtk_tree_view_column_set_fixed_width(
                    view_column, (xxwidgets_entropy_table(widget) || widget->kind == XXWIDGETS_HEXVIEW || widget->kind == XXWIDGET_SYSTEMPROCESSESVIEWER ||
                                  xxwidgets_binaryviewer_kind(widget) || xxwidgets_debugger_table_kind(widget))
                                     ? (int)xxwidgets_tabular_column_width(widget, column) * 8
                                 : widget->kind == XXWIDGETS_SCANRESULTS ? scan_widths[column]
                                                                         : data_widths[column]);
                gtk_tree_view_column_set_min_width(view_column, xxwidgets_debugger_table_kind(widget) && column == 0 ? 16 : 60);
                /* GTK otherwise gives spare space to the last (PID) column,
                 * leaving the process name at its narrow initial width. */
                if (widget->kind == XXWIDGET_SYSTEMPROCESSESVIEWER) gtk_tree_view_column_set_expand(view_column, column == 0);
                g_object_set(renderer, "single-paragraph-mode", TRUE, "ellipsize", PANGO_ELLIPSIZE_END, NULL);
                gtk_tree_view_append_column(GTK_TREE_VIEW(native), view_column);
                if (xxwidgets_table_filterable(widget) && column < 9) {
                    GtkWidget *entry = gtk_entry_new();
                    gtk_entry_set_placeholder_text(GTK_ENTRY(entry), XXW_TR(widget->app, "Filter"));
                    gtk_entry_set_width_chars(GTK_ENTRY(entry), 1);
                    gtk_widget_set_size_request(entry, gtk_tree_view_column_get_fixed_width(view_column), -1);
                    g_object_set_data(G_OBJECT(entry), "xxwidgets-filter-column", GUINT_TO_POINTER((unsigned)column));
                    g_signal_connect(entry, "changed", G_CALLBACK(table_filter_changed), widget);
                    g_signal_connect(view_column, "notify::width", G_CALLBACK(table_column_resized), entry);
                    state->filters[column] = entry;
                }
                if (xxwidgets_debugger_table_kind(widget)) g_object_set(renderer, "family", "monospace", NULL);
                if (widget->kind == XXWIDGETS_DEBUGGER_REGISTERS || widget->kind == XXWIDGETS_DEBUGGER_STACK) {
                    g_object_set_data(G_OBJECT(view_column), "debug-column", GUINT_TO_POINTER((unsigned)column));
                    gtk_tree_view_column_set_cell_data_func(view_column, renderer, debug_value_cell, widget, NULL);
                }
                if (widget->kind == XXWIDGETS_DEBUGGER_DISASM) {
                    g_object_set_data(G_OBJECT(view_column), "disasm-column", GUINT_TO_POINTER((unsigned)column));
                    gtk_tree_view_column_set_cell_data_func(view_column, renderer, gtk_disasm_cell, widget, NULL);
                }
                if (widget->kind == XXWIDGETS_HEXVIEW) {
                    GtkWidget *button = gtk_tree_view_column_get_button(view_column);
                    g_object_set(renderer, "family", "monospace", "ellipsize", PANGO_ELLIPSIZE_NONE, NULL);
                    gtk_tree_view_column_set_cell_data_func(view_column, renderer, gtk_hex_cell, widget, NULL);
                    gtk_tree_view_column_set_clickable(view_column, TRUE);
                    g_object_set_data(G_OBJECT(view_column), "hex-column", GUINT_TO_POINTER((unsigned)column));
                    g_object_set_data(G_OBJECT(button), "hex-column", GUINT_TO_POINTER((unsigned)column));
                    g_signal_connect(view_column, "clicked", G_CALLBACK(gtk_hex_header), widget);
                    g_signal_connect(view_column, "notify::width", G_CALLBACK(gtk_hex_resized), widget);
                    g_signal_connect(button, "button-press-event", G_CALLBACK(gtk_hex_header_right), widget);
                }
            }
            if (xxwidgets_table_filterable(widget)) {
                /* The filters in a row above the column titles; GTK gives
                 * header buttons the clicks a header entry would need. */
                GtkWidget *scroll = state->root, *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
                GtkWidget *filters = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
                for (column = 0; column < columns && column < 9; ++column)
                    if (state->filters[column]) gtk_box_pack_start(GTK_BOX(filters), state->filters[column], FALSE, FALSE, 0);
                gtk_box_pack_start(GTK_BOX(box), filters, FALSE, FALSE, 0);
                gtk_box_pack_start(GTK_BOX(box), scroll, TRUE, TRUE, 0);
                g_object_unref(scroll);
                g_object_ref_sink(box);
                gtk_widget_show_all(filters);
                gtk_widget_show(scroll);
                state->root = box;
            }
            g_signal_connect(gtk_tree_view_get_selection(GTK_TREE_VIEW(native)), "changed", G_CALLBACK(scanresults_selected), widget);
            if (widget->kind == XXWIDGETS_DEBUGGER_DISASM || widget->kind == XXWIDGETS_DEBUGGER_REGISTERS || widget->kind == XXWIDGETS_DEBUGGER_STACK) {
                gtk_widget_set_has_tooltip(native, TRUE);
                if (widget->kind == XXWIDGETS_DEBUGGER_DISASM)
                    g_signal_connect(native, "size-allocate", G_CALLBACK(fit_disasm_bytes), widget);
                g_signal_connect(native, "query-tooltip", G_CALLBACK(debug_row_tooltip), widget);
                g_signal_connect(native, "button-press-event", G_CALLBACK(debug_table_button), widget);
                g_signal_connect(native, "popup-menu", G_CALLBACK(debug_table_popup), widget);
                g_signal_connect(native, "key-press-event", G_CALLBACK(debug_table_key), widget);
            }
            if (widget->kind == XXWIDGET_SYSTEMPROCESSESVIEWER) {
                gtk_widget_add_events(native, GDK_BUTTON_PRESS_MASK);
                g_signal_connect(native, "button-press-event", G_CALLBACK(systemprocessesviewer_button_press), widget);
                g_signal_connect(native, "popup-menu", G_CALLBACK(browser_popup_menu), widget);
                g_signal_connect(native, "key-press-event", G_CALLBACK(systemprocessesviewer_key), widget);
                g_signal_connect(native, "row-activated", G_CALLBACK(table_activated), widget);
            }
            if (xxwidgets_binaryviewer_kind(widget) || xxwidgets_debugger_table_kind(widget))
                g_signal_connect(native, "row-activated", G_CALLBACK(table_activated), widget);
            if (widget->kind == XXWIDGETS_HEXVIEW) {
                GtkWidget *bar;
                GtkPolicyType vertical_policy = GTK_POLICY_NEVER;
                gtk_widget_set_has_tooltip(native, TRUE);
                g_signal_connect(native, "query-tooltip", G_CALLBACK(gtk_hex_tooltip), widget);
                state->hex_scroll = state->root;
                state->root = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
                g_object_ref_sink(state->root);
                /* The content keeps its horizontal scrollbar. Only the vertical
                 * scrollbar moves outside, with the overview on its left. */
#if GTK_CHECK_VERSION(3, 16, 0)
                vertical_policy = GTK_POLICY_EXTERNAL;
#endif
                gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(state->hex_scroll), GTK_POLICY_AUTOMATIC, vertical_policy);
                state->hex_overview = gtk_drawing_area_new();
                gtk_widget_set_size_request(state->hex_overview, 12, -1);
                gtk_widget_set_tooltip_text(state->hex_overview, XXW_TR(widget->app, "File overview: click or drag to go to a file offset"));
                atk_object_set_name(gtk_widget_get_accessible(state->hex_overview), XXW_TR(widget->app, "File overview"));
                gtk_widget_add_events(state->hex_overview, GDK_BUTTON_PRESS_MASK | GDK_BUTTON_RELEASE_MASK | GDK_POINTER_MOTION_MASK);
                g_signal_connect(state->hex_overview, "draw", G_CALLBACK(gtk_hex_overview_draw), widget);
                g_signal_connect(state->hex_overview, "button-press-event", G_CALLBACK(gtk_hex_overview_pointer), widget);
                g_signal_connect(state->hex_overview, "button-release-event", G_CALLBACK(gtk_hex_overview_pointer), widget);
                g_signal_connect(state->hex_overview, "motion-notify-event", G_CALLBACK(gtk_hex_overview_motion), widget);
                g_signal_connect(state->hex_overview, "grab-broken-event", G_CALLBACK(gtk_hex_overview_grab_broken), widget);
                bar = gtk_scrollbar_new(GTK_ORIENTATION_VERTICAL, gtk_scrolled_window_get_vadjustment(GTK_SCROLLED_WINDOW(state->hex_scroll)));
                gtk_box_pack_start(GTK_BOX(state->root), state->hex_scroll, TRUE, TRUE, 0);
                gtk_box_pack_start(GTK_BOX(state->root), state->hex_overview, FALSE, FALSE, 0);
                gtk_box_pack_start(GTK_BOX(state->root), bar, FALSE, FALSE, 0);
                /* The box now owns the scroller; its original root reference
                 * must not survive the box's destruction. */
                g_object_unref(state->hex_scroll);
                gtk_widget_show(state->hex_scroll);
                gtk_widget_show(state->hex_overview);
                gtk_widget_show(bar);
                g_signal_connect(native, "key-press-event", G_CALLBACK(list_key), widget);
                gtk_widget_add_events(native, GDK_BUTTON_PRESS_MASK | GDK_BUTTON_RELEASE_MASK | GDK_POINTER_MOTION_MASK);
                g_signal_connect(native, "button-press-event", G_CALLBACK(gtk_hex_pointer), widget);
                g_signal_connect(native, "button-release-event", G_CALLBACK(gtk_hex_pointer), widget);
                g_signal_connect(native, "motion-notify-event", G_CALLBACK(gtk_hex_motion), widget);
            }
            gtk_widget_show(native);
            break;
        }
        case XXWIDGETS_ARCHIVEBROWSER: {
            static const char *titles[] = {XXW_N_("Name"), XXW_N_("Size"), XXW_N_("Packed Size"), XXW_N_("Modified"), XXW_N_("Attributes")};
            GtkListStore *store = gtk_list_store_new(6, G_TYPE_STRING, G_TYPE_STRING, G_TYPE_STRING, G_TYPE_STRING, G_TYPE_STRING, G_TYPE_STRING);
            GtkWidget *address_bar = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 2);
            int column;
            native = gtk_tree_view_new_with_model(GTK_TREE_MODEL(store));
            g_object_unref(store);
            gtk_tree_selection_set_mode(gtk_tree_view_get_selection(GTK_TREE_VIEW(native)), GTK_SELECTION_MULTIPLE);
            state->root = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);
            g_object_ref_sink(state->root);
            state->browser_up = gtk_button_new_from_icon_name("go-up", GTK_ICON_SIZE_BUTTON);
            gtk_widget_set_tooltip_text(state->browser_up, XXW_TR(widget->app, "Up one folder (Backspace)"));
            state->browser_address = gtk_entry_new();
            gtk_editable_set_editable(GTK_EDITABLE(state->browser_address), FALSE);
            gtk_box_pack_start(GTK_BOX(address_bar), state->browser_up, FALSE, FALSE, 0);
            gtk_box_pack_start(GTK_BOX(address_bar), state->browser_address, TRUE, TRUE, 0);
            gtk_box_pack_start(GTK_BOX(state->root), address_bar, FALSE, FALSE, 0);
            state->browser_scroll = gtk_scrolled_window_new(NULL, NULL);
            gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(state->browser_scroll), GTK_POLICY_AUTOMATIC, GTK_POLICY_AUTOMATIC);
            gtk_scrolled_window_set_shadow_type(GTK_SCROLLED_WINDOW(state->browser_scroll), GTK_SHADOW_IN);
            gtk_container_add(GTK_CONTAINER(state->browser_scroll), native);
            gtk_box_pack_start(GTK_BOX(state->root), state->browser_scroll, TRUE, TRUE, 0);
            for (column = 0; column < 5; ++column) {
                GtkTreeViewColumn *view_column = gtk_tree_view_column_new();
                GtkCellRenderer *renderer = gtk_cell_renderer_text_new();
                gtk_tree_view_column_set_title(view_column, XXW_TR(widget->app, titles[column]));
                if (!column) {
                    GtkCellRenderer *icon = gtk_cell_renderer_pixbuf_new();
                    gtk_tree_view_column_pack_start(view_column, icon, FALSE);
                    gtk_tree_view_column_add_attribute(view_column, icon, "icon-name", 0);
                } else if (column == 1 || column == 2) g_object_set(renderer, "xalign", 1.0f, NULL);
                gtk_tree_view_column_pack_start(view_column, renderer, TRUE);
                gtk_tree_view_column_add_attribute(view_column, renderer, "text", column + 1);
                gtk_tree_view_column_set_resizable(view_column, TRUE);
                gtk_tree_view_column_set_clickable(view_column, TRUE);
                gtk_tree_view_column_set_min_width(view_column, column ? 80 : 180);
                g_object_set_data(G_OBJECT(view_column), "xxwidgets-column", GINT_TO_POINTER(column));
                g_signal_connect(view_column, "clicked", G_CALLBACK(browser_sort_clicked), widget);
                gtk_tree_view_append_column(GTK_TREE_VIEW(native), view_column);
            }
            g_signal_connect(gtk_tree_view_get_selection(GTK_TREE_VIEW(native)), "changed", G_CALLBACK(browser_selected), widget);
            g_signal_connect(native, "row-activated", G_CALLBACK(browser_activated), widget);
            g_signal_connect(native, "key-press-event", G_CALLBACK(browser_key), widget);
            g_signal_connect(native, "button-press-event", G_CALLBACK(browser_button_press), widget);
            g_signal_connect(native, "popup-menu", G_CALLBACK(browser_popup_menu), widget);
            g_signal_connect(state->browser_up, "clicked", G_CALLBACK(browser_up_clicked), widget);
            gtk_widget_show_all(state->root);
            break;
        }
        default:
            free(state);
            widget->platform = NULL;
            return XXWIDGETS_INVALID_ARGUMENT;
    }
    switch (widget->kind) {
        case XXWIDGETS_BUTTON:
        case XXWIDGETS_EDIT:
        case XXWIDGETS_VALUE:
        case XXWIDGETS_CHECKBOX:
        case XXWIDGETS_COMBOBOX:
        case XXWIDGETS_CHECKCOMBOBOX: cell_control(native); break;
        default: break;
    }
    g_object_ref_sink(native);
    widget->native = native;
    if (widget->kind == XXWIDGETS_WINDOW || widget->kind == XXWIDGETS_EDIT) {
        /* An entry normally consumes text offered alongside a URI. Prefer the
         * file drop there, while leaving ordinary text dragging to GtkEntry. */
        g_signal_connect(native, "drag-motion", G_CALLBACK(file_drag_motion), widget);
        g_signal_connect(native, "drag-drop", G_CALLBACK(file_drag_drop), widget);
        g_signal_connect(native, "drag-data-received", G_CALLBACK(file_drag_received), widget);
    }
    if (!state->root) state->root = native;
    if (widget->parent) {
        gtk_widget_state *parent_state = widget->parent->platform;
        gtk_layout_put(GTK_LAYOUT(parent_state->content), state->root, 0, 0);
    }
    status = gtk_sync_backend(widget);
    if (status == XXWIDGETS_OK) fonts_attach(widget);
    else gtk_destroy_backend(widget);
    return status;
}

static void gtk_destroy_backend(xxwidgets_widget *widget)
{
    GtkWidget *native = widget->native;
    gtk_widget_state *state = widget->platform;
    if (!state) return;
    if (native) {
        GtkWidget *popup = g_object_get_data(G_OBJECT(native), "hex-popup");
        if (popup) gtk_widget_destroy(popup);
        g_signal_handlers_disconnect_by_data(native, widget);
    }
    if (state->die_im) {
        g_signal_handlers_disconnect_by_data(state->die_im, widget);
        gtk_im_context_set_client_window(state->die_im, NULL);
        g_object_unref(state->die_im);
    }
    if (state->display_im) {
        g_signal_handlers_disconnect_by_data(state->display_im, widget);
        gtk_im_context_set_client_window(state->display_im, NULL);
        g_object_unref(state->display_im);
    }
    if (state->die_dragging && native) gtk_grab_remove(native);
    if (state->die_menu) {
        /* Detaches it from native, which must still exist. */
        gtk_widget_destroy(state->die_menu);
        g_object_unref(state->die_menu);
        state->die_menu = NULL;
    }
    if (state->die_vertical) g_signal_handlers_disconnect_by_data(state->die_vertical, widget);
    if (state->die_horizontal) g_signal_handlers_disconnect_by_data(state->die_horizontal, widget);
    if (state->hex_overview) {
        if (state->hex_overview_dragging) gtk_grab_remove(state->hex_overview);
        g_signal_handlers_disconnect_by_data(state->hex_overview, widget);
    }
    if ((xxwidgets_tabular_kind(widget) || widget->kind == XXWIDGETS_TREEVIEW) && native)
        g_signal_handlers_disconnect_by_data(gtk_tree_view_get_selection(GTK_TREE_VIEW(native)), widget);
    if (widget->kind == XXWIDGETS_ARCHIVEBROWSER && native) {
        g_signal_handlers_disconnect_by_data(gtk_tree_view_get_selection(GTK_TREE_VIEW(native)), widget);
        g_signal_handlers_disconnect_by_data(state->browser_up, widget);
    }
    if (widget->kind == XXWIDGETS_LISTBOX && state->root && GTK_IS_SCROLLED_WINDOW(state->root))
        g_signal_handlers_disconnect_by_data(gtk_scrolled_window_get_vadjustment(GTK_SCROLLED_WINDOW(state->root)), widget);
    if (state->content) g_object_remove_weak_pointer(G_OBJECT(state->content), (gpointer *)&state->content);
    if (state->root) {
        gtk_widget_destroy(state->root);
        if (state->root != native) g_object_unref(state->root);
    }
    if (native) g_object_unref(native);
    if (state->preview_font) pango_font_description_free(state->preview_font);
    if (state->preview_css) g_object_unref(state->preview_css);
    if (state->listing_font) pango_font_description_free(state->listing_font);
    if (state->listing_font_css) g_object_unref(state->listing_font_css);
    if (state->tree_load_source) g_source_remove(state->tree_load_source);
    free(state->tree_iters);
    free(state);
    widget->platform = NULL;
    widget->native = NULL;
}

/* Places a control, or sizes a window, from its cell rect. */
static void apply_geometry(xxwidgets_widget *widget, int x, int y, int width, int height)
{
    gtk_widget_state *state = widget->platform;
    if (widget->kind == XXWIDGETS_WINDOW) {
        int current_width = 0, current_height = 0;
        if (height > INT_MAX - state->menu_height) return;
        height += state->menu_height;
        window_fit_workarea(widget, &x, &y, &width, &height);
        gtk_window_get_size(GTK_WINDOW(widget->native), &current_width, &current_height);
        if (width != current_width || height != current_height) state->fit_position = 1;
        gtk_window_resize(GTK_WINDOW(widget->native), width, height);
        /* Only a position the program changed: a new size keeps the place the
         * user or the window manager gave the window (configure-event never
         * writes the position back into rect). */
        if (!state->has_rect || widget->rect.x != state->applied_rect.x || widget->rect.y != state->applied_rect.y) gtk_window_move(GTK_WINDOW(widget->native), x, y);
    } else {
        gtk_widget_state *parent_state = widget->parent->platform;
        int one_row = widget->kind == XXWIDGETS_BUTTON || widget->kind == XXWIDGETS_EDIT || widget->kind == XXWIDGETS_CHECKBOX || widget->kind == XXWIDGETS_COMBOBOX ||
                      widget->kind == XXWIDGETS_CHECKCOMBOBOX;
        if (one_row && widget->rect.height > 1) {
            /* A button given two rows stays button-sized, centred in them. */
            int minimum = 0, shown = gtk_widget_get_visible(state->root);
            /* A newly created control is still hidden, and GTK measures a
             * hidden widget as 0 x 0; sync shows it right after this. */
            if (!shown) gtk_widget_show(state->root);
            gtk_widget_set_size_request(state->root, width, -1);
            gtk_widget_get_preferred_height(state->root, &minimum, NULL);
            if (!shown) gtk_widget_hide(state->root);
            if (minimum > 0 && minimum < height) {
                y += (height - minimum) / 2;
                height = minimum;
            }
        }
        gtk_layout_move(GTK_LAYOUT(parent_state->content), state->root, x, y);
        gtk_widget_set_size_request(state->root, width, height);
        if (!widget->parent->has_minimum) window_update_minimum(widget->parent);
    }
    state->applied_rect = widget->rect;
    state->has_rect = 1;
}

/* A cell is as wide as the font's average character, but a button also needs
 * its theme's padding and border: with a wide font such as Cantarell,
 * "Browse..." no longer fits the ten cells a layout gives it. Before the first
 * window is drawn, widen the cells just enough for every button and check box
 * to show its whole label (at most 1.5x the font's cell) and re-place every
 * control. Windows created later keep that grid; a label that still cannot
 * fit is ellipsized, with the whole text as its tooltip. */
static gboolean grid_fit(gpointer data)
{
    xxwidgets_app *app = data;
    gtk_app_state *state = app->platform;
    xxwidgets_widget *widget;
    if (state->theme_changed) {
        state->theme_changed = FALSE;
        state->control_height = state->label_height = 0;
        int minimum = measure_control_height() + GRID_ROW_GAP;
        state->theme_cell_height = MAX(state->theme_line_height + 4, minimum);
        cells_follow_font(app);
    }
    int needed = state->cell_width, cap = state->base_cell_width * 3 / 2;
    /* A Controls font's cell stays within its work-area cap (gtk_cell_size). */
    if (state->cap_cell_width > 0 && cap > state->cap_cell_width) cap = state->cap_cell_width;
    state->fit_source = 0;
    state->fitted = 1;
    for (widget = app->widgets; widget; widget = widget->next) {
        gtk_widget_state *control = widget->platform;
        int natural = 0, cells = widget->rect.width, per_cell;
        /* Controls placed in pixels (gtk_place) are sized by their program. */
        if (!widget->parent || !control || !widget->visible || cells <= 0 || widget->has_frame ||
            (widget->kind != XXWIDGETS_BUTTON && widget->kind != XXWIDGETS_CHECKBOX))
            continue;
        gtk_widget_get_preferred_width(control->root, NULL, &natural);
        per_cell = (natural + cells - 1) / cells;
        if (per_cell > needed) needed = per_cell;
    }
    if (needed > cap) needed = cap;
    /* The proportion a later Controls font keeps (cells_follow_font). */
    state->fit_from = state->base_cell_width;
    state->fit_to = needed > state->cell_width ? needed : state->cell_width;
    if (needed > state->cell_width) {
        state->cell_width = needed;
        for (widget = app->widgets; widget; widget = widget->next) {
            int x, y, width, height;
            if (widget->platform && !widget->has_frame && pixel_rect(widget, &x, &y, &width, &height)) apply_geometry(widget, x, y, width, height);
        }
        for (widget = app->widgets; widget; widget = widget->next)
            if (widget->kind == XXWIDGETS_WINDOW && widget->platform) window_update_minimum(widget);
    }
    return G_SOURCE_REMOVE;
}

/* GTK collapses an entry selection when a modal window disables its
 * owner. Restore it only if the same field and text are still present. */
typedef struct gtk_entry_selection {
    GWeakRef entry;
    gint anchor, cursor;
    char *text;
} gtk_entry_selection;

static void free_entry_selection(gpointer data)
{
    gtk_entry_selection *saved = data;
    g_weak_ref_clear(&saved->entry);
    g_free(saved->text);
    g_free(saved);
}

static void remember_entry_selection(GtkWidget *window)
{
    GtkWidget *entry = gtk_window_get_focus(GTK_WINDOW(window));
    gint start, end;
    if (!GTK_IS_ENTRY(entry) || !gtk_entry_get_visibility(GTK_ENTRY(entry)) ||
        !gtk_editable_get_selection_bounds(GTK_EDITABLE(entry), &start, &end)) return;
    gtk_entry_selection *saved = g_new0(gtk_entry_selection, 1);
    g_weak_ref_init(&saved->entry, G_OBJECT(entry));
    saved->cursor = gtk_editable_get_position(GTK_EDITABLE(entry));
    saved->anchor = saved->cursor == start ? end : start;
    saved->text = g_strdup(gtk_entry_get_text(GTK_ENTRY(entry)));
    g_object_set_data_full(G_OBJECT(window), "xxwidgets-modal-selection", saved, free_entry_selection);
}

static void restore_entry_selection(GtkWidget *window)
{
    gtk_entry_selection *saved = g_object_steal_data(G_OBJECT(window), "xxwidgets-modal-selection");
    if (!saved) return;
    GtkWidget *entry = g_weak_ref_get(&saved->entry);
    if (entry) {
        if (gtk_widget_get_toplevel(entry) == window && gtk_widget_is_sensitive(entry) && gtk_widget_get_mapped(entry) &&
            !strcmp(saved->text, gtk_entry_get_text(GTK_ENTRY(entry))))
            gtk_editable_select_region(GTK_EDITABLE(entry), saved->anchor, saved->cursor);
        g_object_unref(entry);
    }
    free_entry_selection(saved);
}

static xxwidgets_status gtk_sync_backend(xxwidgets_widget *widget)
{
    GtkWidget *native = widget->native;
    gtk_widget_state *state = widget->platform;
    gtk_app_state *app_state = widget->app->platform;
    int x, y, width, height;
    /* A control placed in pixels keeps its frame (gtk_place); its cell rect
     * is no longer its geometry. A window keeps following set_rect. */
    int framed = widget->has_frame && widget->kind != XXWIDGETS_WINDOW;
    size_t i;
    if (!g_utf8_validate(widget->text, -1, NULL)) return XXWIDGETS_INVALID_ARGUMENT;
    if (framed) {
        x = widget->frame.x;
        y = widget->frame.y;
        width = widget->frame.width;
        height = widget->frame.height;
    } else if (!pixel_rect(widget, &x, &y, &width, &height)) return XXWIDGETS_INVALID_ARGUMENT;
    for (i = 0; i < widget->item_count; ++i)
        if (!g_utf8_validate(widget->items[i], -1, NULL)) return XXWIDGETS_INVALID_ARGUMENT;
    if (!framed && (!state->has_rect || !rect_equal(state->applied_rect, widget->rect))) apply_geometry(widget, x, y, width, height);
    switch (widget->kind) {
        case XXWIDGETS_DIE_SIGNATURE_EDIT:
        case XXWIDGETS_CODEVIEW: gtk_die_sync(widget); break;
        case XXWIDGETS_WINDOW:
            if (g_strcmp0(gtk_window_get_title(GTK_WINDOW(native)), widget->text)) gtk_window_set_title(GTK_WINDOW(native), widget->text);
            window_update_minimum(widget);
            /* Runs before GTK's resize and redraw idles, once the application
             * has created and placed the window's controls. */
            if (!app_state->fitted && !app_state->fit_source && widget->visible)
                app_state->fit_source = g_idle_add_full(G_PRIORITY_HIGH_IDLE, grid_fit, widget->app, NULL);
            break;
        case XXWIDGETS_LABEL: {
            PangoEllipsizeMode mode = widget->keep_end ? PANGO_ELLIPSIZE_MIDDLE : PANGO_ELLIPSIZE_END;
            /* A label more than one row tall wraps its text, as on Win32, one
             * line per row; only its last line is cut short. Text that needs
             * more than one line fills the rows from the top; one line stays
             * centred in them, level with the buttons beside it, which keep
             * their height centred in two rows (as on Cocoa). */
            gboolean wrap = !framed && widget->rect.height > 1; /* A framed caption is one line. */
            int lines = wrap ? (widget->rect.height < 1000 ? widget->rect.height : 1000) : -1;
            float yalign = 0.5f;
            if (gtk_label_get_ellipsize(GTK_LABEL(native)) != mode) gtk_label_set_ellipsize(GTK_LABEL(native), mode);
            if (!gtk_label_get_line_wrap(GTK_LABEL(native)) != !wrap) {
                gtk_label_set_line_wrap_mode(GTK_LABEL(native), PANGO_WRAP_WORD_CHAR);
                gtk_label_set_line_wrap(GTK_LABEL(native), wrap);
            }
            if (gtk_label_get_lines(GTK_LABEL(native)) != lines) gtk_label_set_lines(GTK_LABEL(native), lines);
            if (strcmp(gtk_label_get_text(GTK_LABEL(native)), widget->text)) gtk_label_set_text(GTK_LABEL(native), widget->text);
            if (wrap && widget->text[0]) {
                PangoLayout *one_line = gtk_widget_create_pango_layout(native, widget->text);
                int text_width = 0;
                pango_layout_get_pixel_size(one_line, &text_width, NULL);
                g_object_unref(one_line);
                if (text_width > width || strchr(widget->text, '\n')) yalign = 0.0f;
            }
            if (gtk_label_get_yalign(GTK_LABEL(native)) != yalign) gtk_label_set_yalign(GTK_LABEL(native), yalign);
            {
                float xalign = widget->alignment == XXWIDGETS_ALIGN_CENTER ? 0.5f : widget->alignment == XXWIDGETS_ALIGN_RIGHT ? 1.0f : 0.0f;
                if (gtk_label_get_xalign(GTK_LABEL(native)) != xalign) gtk_label_set_xalign(GTK_LABEL(native), xalign);
                if (gtk_label_get_justify(GTK_LABEL(native)) != (xalign == 0.5f ? GTK_JUSTIFY_CENTER : xalign == 1.0f ? GTK_JUSTIFY_RIGHT : GTK_JUSTIFY_LEFT))
                    gtk_label_set_justify(GTK_LABEL(native), xalign == 0.5f ? GTK_JUSTIFY_CENTER : xalign == 1.0f ? GTK_JUSTIFY_RIGHT : GTK_JUSTIFY_LEFT);
            }
            if (state->bold_applied != widget->bold) {
                PangoAttrList *attributes = widget->bold ? pango_attr_list_new() : NULL;
                if (attributes) pango_attr_list_insert(attributes, pango_attr_weight_new(PANGO_WEIGHT_BOLD));
                gtk_label_set_attributes(GTK_LABEL(native), attributes);
                if (attributes) pango_attr_list_unref(attributes);
                state->bold_applied = widget->bold;
            }
            break;
        }
        case XXWIDGETS_VALUE: {
            float xalign = widget->alignment == XXWIDGETS_ALIGN_LEFT ? 0.0f : widget->alignment == XXWIDGETS_ALIGN_RIGHT ? 1.0f : 0.5f;
            if (strcmp(gtk_entry_get_text(GTK_ENTRY(native)), widget->text)) {
                gtk_entry_set_text(GTK_ENTRY(native), widget->text);
                /* A long value shows its start, as Qt's line edit. */
                gtk_editable_set_position(GTK_EDITABLE(native), 0);
            }
            if (gtk_entry_get_alignment(GTK_ENTRY(native)) != xalign) gtk_entry_set_alignment(GTK_ENTRY(native), xalign);
            if (state->bold_applied != widget->bold) {
                PangoAttrList *attributes = pango_attr_list_new();
                if (attributes && widget->bold) pango_attr_list_insert(attributes, pango_attr_weight_new(PANGO_WEIGHT_BOLD));
                gtk_entry_set_attributes(GTK_ENTRY(native), attributes);
                if (attributes) pango_attr_list_unref(attributes);
                state->bold_applied = widget->bold;
            }
            break;
        }
        case XXWIDGETS_GROUP: {
            const char *title = widget->text[0] ? widget->text : NULL;
            if (g_strcmp0(gtk_frame_get_label(GTK_FRAME(native)), title)) gtk_frame_set_label(GTK_FRAME(native), title);
            break;
        }
        case XXWIDGETS_COMBOBOX:
            if (!state->combo_initialized || state->combo_revision != widget->combo_revision) {
                size_t index;
                gtk_combo_box_text_remove_all(GTK_COMBO_BOX_TEXT(native));
                for (index = 0; index < widget->item_count; ++index) gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(native), widget->items[index]);
                state->combo_initialized = 1;
                state->combo_revision = widget->combo_revision;
            }
            gtk_combo_box_set_active(GTK_COMBO_BOX(native), widget->value);
            break;
        case XXWIDGETS_CHECKCOMBOBOX: {
            GList *rows, *row;
            size_t index = 0;
            char *caption = g_strconcat(xxwidgets_combobox_caption(widget), " \xe2\x96\xbe", NULL);
            gtk_button_set_label(GTK_BUTTON(native), caption);
            g_free(caption);
            ellipsize_control_label(native);
            if (!state->combo_initialized || state->combo_revision != widget->combo_revision) {
                rows = gtk_container_get_children(GTK_CONTAINER(state->combo_box));
                for (row = rows; row; row = row->next) gtk_widget_destroy(GTK_WIDGET(row->data));
                g_list_free(rows);
                for (index = 0; index < widget->item_count; ++index) {
                    GtkWidget *check = gtk_check_button_new_with_label(widget->items[index]);
                    g_object_set_data(G_OBJECT(check), "xxwidgets-index", GUINT_TO_POINTER((guint)index));
                    g_signal_connect(check, "toggled", G_CALLBACK(combo_checked), widget);
                    gtk_box_pack_start(GTK_BOX(state->combo_box), check, FALSE, FALSE, 0);
                    gtk_widget_show(check);
                }
                state->combo_initialized = 1;
                state->combo_revision = widget->combo_revision;
            }
            rows = gtk_container_get_children(GTK_CONTAINER(state->combo_box));
            index = 0;
            for (row = rows; row; row = row->next, ++index) gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(row->data), xxwidgets_checkcombobox_checked(widget, index));
            g_list_free(rows);
            gtk_widget_set_size_request(state->combo_scroll, 24 * ((gtk_app_state *)widget->app->platform)->cell_width,
                                        (int)(widget->item_count < 10 ? widget->item_count : 10) * ((gtk_app_state *)widget->app->platform)->cell_height + 8);
            if (!widget->visible || !widget->enabled || !widget->parent->enabled || !widget->item_count)
                gtk_widget_hide(GTK_WIDGET(gtk_menu_button_get_popover(GTK_MENU_BUTTON(native))));
            break;
        }
        case XXWIDGETS_BUTTON:
            if (icon_only(widget)) {
                /* The image alone (gtk_set_icon); the text names it. */
                if (gtk_button_get_label(GTK_BUTTON(native))) gtk_button_set_label(GTK_BUTTON(native), NULL);
                atk_object_set_name(gtk_widget_get_accessible(native), widget->text);
            } else if (g_strcmp0(gtk_button_get_label(GTK_BUTTON(native)), widget->text)) {
                gtk_button_set_label(GTK_BUTTON(native), widget->text);
                ellipsize_control_label(native);
            }
            break;
        case XXWIDGETS_EDIT:
            /* Setting identical text still moves the caret in many native controls. */
            if (strcmp(gtk_entry_get_text(GTK_ENTRY(native)), widget->text)) {
                /* Show a long path's end, where the file name is. In the focused
                 * field the caret keeps its place around a small change, as when
                 * a '~' is expanded with the caret anywhere in the path. */
                int position = -1;
                if (gtk_widget_is_focus(native)) {
                    const char *old = gtk_entry_get_text(GTK_ENTRY(native));
                    const char *at = g_utf8_offset_to_pointer(old, gtk_editable_get_position(GTK_EDITABLE(native)));
                    size_t caret = xxwidgets_edit_caret(old, (size_t)(at - old), widget->text);
                    if (caret != SIZE_MAX) position = (int)g_utf8_pointer_to_offset(widget->text, widget->text + caret);
                }
                gtk_entry_set_text(GTK_ENTRY(native), widget->text);
                gtk_editable_set_position(GTK_EDITABLE(native), position);
            }
            break;
        case XXWIDGETS_CHECKBOX:
            if (g_strcmp0(gtk_button_get_label(GTK_BUTTON(native)), widget->text)) {
                gtk_button_set_label(GTK_BUTTON(native), widget->text);
                ellipsize_control_label(native);
            }
            if (gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(native)) != (widget->value != 0))
                gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(native), widget->value != 0);
            break;
        case XXWIDGETS_LISTBOX:
        case XXWIDGETS_ARCHIVEVIEW: {
            int rebuild_rows =
                state->rendered_items > widget->item_count || (xxwidgets_formatted_rows(widget) && state->rendered_hex_revision != xxwidgets_row_revision(widget));
            if (rebuild_rows) {
                GList *rows = gtk_container_get_children(GTK_CONTAINER(native));
                GList *row;
                for (row = rows; row; row = row->next) gtk_widget_destroy(GTK_WIDGET(row->data));
                g_list_free(rows);
                state->rendered_items = 0;
                state->scroll_selection = widget->value >= 0;
            }
            while (state->rendered_items < widget->item_count) {
                GtkWidget *label = gtk_label_new(widget->items[state->rendered_items]);
                gtk_label_set_xalign(GTK_LABEL(label), 0.0f);
                if (xxwidgets_formatted_rows(widget)) {
                    row_font_attributes(widget, label);
                    gtk_label_set_single_line_mode(GTK_LABEL(label), TRUE);
                } else {
                    gtk_label_set_ellipsize(GTK_LABEL(label), PANGO_ELLIPSIZE_END);
                    gtk_widget_set_has_tooltip(label, TRUE);
                    g_signal_connect(label, "query-tooltip", G_CALLBACK(ellipsis_tooltip), NULL);
                }
                gtk_widget_set_margin_start(label, 4);
                gtk_widget_set_margin_end(label, 4);
                gtk_container_add(GTK_CONTAINER(native), label);
                gtk_widget_show_all(label);
                /* The GtkListBox wraps the child in a row, which must also be shown. */
                gtk_widget_show(gtk_widget_get_parent(label));
                ++state->rendered_items;
            }
            if (rebuild_rows && xxwidgets_formatted_rows(widget)) {
                state->rendered_hex_revision = xxwidgets_row_revision(widget);
            }
            {
                GtkListBoxRow *row = gtk_list_box_get_selected_row(GTK_LIST_BOX(native));
                int selected = row ? gtk_list_box_row_get_index(row) : -1;
                if (selected != widget->value) {
                    gtk_list_box_select_row(GTK_LIST_BOX(native), widget->value < 0 ? NULL : gtk_list_box_get_row_at_index(GTK_LIST_BOX(native), widget->value));
                    state->scroll_selection = widget->value >= 0;
                    gtk_widget_queue_resize(native);
                }
            }
            atk_object_set_name(gtk_widget_get_accessible(native), widget->text);
            /* An empty list is no Tab stop either. */
            gtk_widget_set_can_focus(native, widget->item_count > 0);
            break;
        }
        case XXWIDGETS_CANVAS:
        case XXWIDGETS_SPLITTER:
        case XXWIDGETS_ENTROPY_PLOT: gtk_widget_queue_draw(native); break;
        case XXWIDGETS_PROGRESS: {
            /* An unchanged fraction still notifies, and each notify reaches
             * assistive technology as a value change: the progress dialog
             * re-syncs its bars on every pass of its loop. */
            GtkProgressBar *bar = GTK_PROGRESS_BAR(native);
            double fraction = CLAMP(widget->value / 100.0, 0.0, 1.0);
            gboolean show = widget->text[0] != '\0';
            if (gtk_progress_bar_get_fraction(bar) != fraction) gtk_progress_bar_set_fraction(bar, fraction);
            if (g_strcmp0(gtk_progress_bar_get_text(bar), widget->text)) gtk_progress_bar_set_text(bar, widget->text);
            if (gtk_progress_bar_get_show_text(bar) != show) gtk_progress_bar_set_show_text(bar, show);
            break;
        }
        case XXWIDGETS_ARCHIVEBROWSER: browser_sync(widget); break;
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
        case XXWIDGETS_DATA_STRUCT_TABLE: scanresults_sync(widget); break;
        case XXWIDGETS_TREEVIEW: {
            xxwidgets_status status = treeview_sync(widget);
            if (status != XXWIDGETS_OK) return status;
            break;
        }
    }
    if (state->die_dragging && (!widget->enabled || !widget->visible)) {
        state->die_dragging = 0;
        gtk_grab_remove(native);
    }
    if (state->hex_overview_dragging && (!widget->enabled || !widget->visible)) {
        state->hex_overview_dragging = 0;
        gtk_grab_remove(state->hex_overview);
    }
    if (widget->kind == XXWIDGETS_WINDOW && !widget->enabled && widget->app->modal_window && gtk_widget_get_sensitive(state->root))
        remember_entry_selection(native);
    gtk_widget_set_sensitive(state->root, widget->enabled != 0);
    if (widget->kind == XXWIDGETS_WINDOW && widget->enabled) restore_entry_selection(native);
    if (widget->kind == XXWIDGETS_WINDOW && (!widget->enabled || !widget->visible)) {
        xxwidgets_widget *child;
        for (child = widget->app->widgets; child; child = child->next)
            if (child->parent == widget && child->kind == XXWIDGETS_CHECKCOMBOBOX)
                gtk_widget_hide(GTK_WIDGET(gtk_menu_button_get_popover(GTK_MENU_BUTTON(child->native))));
    }
    if (gtk_widget_get_visible(state->root) != (widget->visible != 0)) {
        gtk_widget_set_visible(state->root, widget->visible != 0);
        /* A window without an explicit minimum is held to its visible controls. */
        if (widget->parent && !widget->parent->has_minimum) window_update_minimum(widget->parent);
    }
    return XXWIDGETS_OK;
}

static xxwidgets_status gtk_read_text_backend(xxwidgets_widget *widget)
{
    GtkWidget *native = widget->native;
    const char *text;
    switch (widget->kind) {
        case XXWIDGETS_WINDOW: text = gtk_window_get_title(GTK_WINDOW(native)); break;
        case XXWIDGETS_LABEL: text = gtk_label_get_text(GTK_LABEL(native)); break;
        case XXWIDGETS_BUTTON:
            if (icon_only(widget)) return XXWIDGETS_OK; /* The label is hidden; the text stays the name. */
            /* fall through */
        case XXWIDGETS_CHECKBOX: text = gtk_button_get_label(GTK_BUTTON(native)); break;
        case XXWIDGETS_DIE_SIGNATURE_EDIT:
        case XXWIDGETS_CODEVIEW: return XXWIDGETS_OK; /* Shared source is authoritative. */
        case XXWIDGETS_EDIT: text = gtk_entry_get_text(GTK_ENTRY(native)); break;
        case XXWIDGETS_PROGRESS: text = gtk_progress_bar_get_text(GTK_PROGRESS_BAR(native)); break;
        default: return XXWIDGETS_OK;
    }
    return xxwidgets_store_text(widget, text ? text : "");
}

static xxwidgets_status gtk_read_value_backend(xxwidgets_widget *widget)
{
    GtkWidget *native = widget->native;
    if (widget->kind == XXWIDGETS_COMBOBOX) widget->value = gtk_combo_box_get_active(GTK_COMBO_BOX(native));
    else if (widget->kind == XXWIDGETS_CHECKBOX) widget->value = gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(native)) ? 1 : 0;
    else if (widget->kind == XXWIDGETS_ARCHIVEBROWSER) {
        browser_selection_read(widget, 0);
    } else if (xxwidgets_tabular_kind(widget)) {
        scanresults_selection_read(widget);
    } else if (widget->kind == XXWIDGETS_TREEVIEW) {
        treeview_selection_read(widget);
    } else if (xxwidgets_list_kind(widget)) {
        GtkListBoxRow *row = gtk_list_box_get_selected_row(GTK_LIST_BOX(native));
        widget->value = row ? gtk_list_box_row_get_index(row) : -1;
    } else if (widget->kind == XXWIDGETS_PROGRESS) widget->value = (int)(gtk_progress_bar_get_fraction(GTK_PROGRESS_BAR(native)) * 100.0 + 0.5);
    return XXWIDGETS_OK;
}

static xxwidgets_status gtk_focus_backend(xxwidgets_widget *widget)
{
    GtkWidget *native = GTK_WIDGET(widget->native);
    if (widget->kind == XXWIDGETS_WINDOW) gtk_window_present(GTK_WINDOW(native));
    else if (GTK_IS_ENTRY(native)) {
        /* Selecting all would let the next keystroke replace the text. */
        gtk_entry_grab_focus_without_selecting(GTK_ENTRY(native));
    } else if (GTK_IS_LIST_BOX(native)) {
        /* A list box itself cannot hold focus; its selected (or first) row can. */
        GtkListBoxRow *row = gtk_list_box_get_selected_row(GTK_LIST_BOX(native));
        if (!row) row = gtk_list_box_get_row_at_index(GTK_LIST_BOX(native), 0);
        if (row) gtk_widget_grab_focus(GTK_WIDGET(row));
    } else gtk_widget_grab_focus(native);
    return XXWIDGETS_OK;
}

static int gtk_has_focus(const xxwidgets_widget *widget)
{
    gtk_widget_state *state = widget->platform;
    GtkWidget *toplevel, *focus;
    if (!state || !state->root) return 0;
    toplevel = gtk_widget_get_toplevel(state->root);
    focus = GTK_IS_WINDOW(toplevel) ? gtk_window_get_focus(GTK_WINDOW(toplevel)) : NULL;
    /* The window's focus widget, whether or not the window is active now. */
    return focus && (focus == state->root || gtk_widget_is_ancestor(focus, state->root));
}

static gboolean options_key(GtkWidget *native, GdkEventKey *key, gpointer user)
{
    xxwidgets_widget *dialog = user;
    if (dialog->app->modal_window != dialog || !dialog->visible || !dialog->enabled || dialog->app->syncing) return FALSE;
    if (key->keyval == GDK_KEY_Escape) {
        xxwidgets_emit(dialog, XXWIDGETS_EVENT_CLOSE, 0);
        return TRUE;
    }
    if ((key->keyval == GDK_KEY_Return || key->keyval == GDK_KEY_KP_Enter) && dialog->app->modal_default) {
        /* The window sees the key before its focus widget: a focused button
         * of the dialog (Cancel) takes Enter, as on Win32 and Cocoa; else the
         * default button does. */
        GtkWidget *focus = gtk_window_get_focus(GTK_WINDOW(native));
        xxwidgets_widget *button = dialog->app->modal_default, *candidate;
        for (candidate = dialog->app->widgets; focus && candidate; candidate = candidate->next)
            if (candidate->parent == dialog && candidate->kind == XXWIDGETS_BUTTON && candidate->native == (void *)focus && candidate->enabled && candidate->visible) {
                button = candidate;
                break;
            }
        xxwidgets_emit(button, XXWIDGETS_EVENT_CLICK, 0);
        return TRUE;
    }
    return FALSE;
}

static xxwidgets_status gtk_modal_owner(xxwidgets_widget *dialog, xxwidgets_widget *owner, int active)
{
    GtkWindow *window = GTK_WINDOW(dialog->native);
    gtk_widget_state *state = dialog->platform;
    xxwidgets_widget *widget, *default_button = NULL, *ok_button = NULL;
    gtk_window_set_transient_for(window, active ? GTK_WINDOW(owner->native) : NULL);
    /* GTK's modal flag blocks every application window. Shared enabled state
     * supplies owner-only blocking for WINDOW_MODAL; preserve legacy dialogs. */
    gtk_window_set_modal(window, active && dialog->modality != XXWIDGETS_WINDOW_MODAL);
    /* A dialog type keeps it out of the task list and lets the window manager
     * place and stack it as one. Every modal dialog gets it, also one created
     * visible: GTK passes the type on to an already mapped window (X11 window
     * managers follow the property). Only an unmapped one is set back, so a
     * closing dialog is not retyped. */
    if (active) gtk_window_set_type_hint(window, GDK_WINDOW_TYPE_HINT_DIALOG);
    else if (!gtk_widget_get_mapped(GTK_WIDGET(window))) gtk_window_set_type_hint(window, GDK_WINDOW_TYPE_HINT_NORMAL);
    if (state->options_key_handler) {
        if (g_signal_handler_is_connected(window, state->options_key_handler))
            g_signal_handler_disconnect(window, state->options_key_handler);
        state->options_key_handler = 0;
    }
    if (active) {
        gtk_window_set_position(window, GTK_WIN_POS_CENTER_ON_PARENT);
        /* Centring places only the client area: check the frame against the
         * screen again when it maps (an earlier hidden map used up the check). */
        state->fit_position = 1;
        state->frame_width = state->frame_height = 0;
        state->options_key_handler = g_signal_connect(window, "key-press-event", G_CALLBACK(options_key), dialog);
        /* The default button the dialog chose; else, for dialogs that set none,
         * the first one captioned "OK" (also when the caption is translated). */
        for (widget = dialog->app->widgets; dialog->app->modal_window == dialog && widget; widget = widget->next)
            if (widget->parent == dialog && widget->kind == XXWIDGETS_BUTTON && widget->native) {
                if (widget == dialog->app->modal_default) default_button = widget;
                else if (!ok_button && (!strcmp(widget->text, "OK") || !strcmp(widget->text, XXW_TR(dialog->app, "OK")))) ok_button = widget;
            }
        if (!default_button) default_button = ok_button;
        if (default_button) {
            gtk_widget_set_can_default(GTK_WIDGET(default_button->native), TRUE);
            gtk_widget_grab_default(GTK_WIDGET(default_button->native));
        }
        if (dialog->visible) gtk_window_present(window);
    }
    return XXWIDGETS_OK;
}

static xxwidgets_status gtk_about_content(xxwidgets_widget *window, const xxwidgets_about_dialog *about, const char *body)
{
    gtk_app_state *app = window->app->platform;
    gtk_widget_state *state = window->platform;
    int padding = 2 * app->cell_width, image_box = 12 * app->cell_width;
    int text_x = about->image ? image_box + 2 * padding : padding;
    GtkWidget *scroll = gtk_scrolled_window_new(NULL, NULL), *text = gtk_text_view_new();
    /* About keeps its size. The copyable text dialog (xxwidgets_text_dialog,
     * the only one without a program name) can be resized: its text follows
     * the window in about_text_layout, held to its own minimum. */
    int text_dialog = !about->image && !about->item_count && about->texts[XXWIDGETS_ABOUT_PROGRAM_NAME] && !about->texts[XXWIDGETS_ABOUT_PROGRAM_NAME][0];
    state->about_resizable = text_dialog;
    state->about_text_x = text_x;
    gtk_window_set_resizable(GTK_WINDOW(window->native), text_dialog);
    /* A fixed-size window takes its size from the content's request. */
    window_update_minimum(window);
    gtk_text_view_set_editable(GTK_TEXT_VIEW(text), FALSE);
    gtk_text_view_set_cursor_visible(GTK_TEXT_VIEW(text), FALSE);
    gtk_text_view_set_wrap_mode(GTK_TEXT_VIEW(text), GTK_WRAP_WORD_CHAR);
    gtk_text_buffer_set_text(gtk_text_view_get_buffer(GTK_TEXT_VIEW(text)), body, -1);
    gtk_widget_set_size_request(scroll, window->rect.width * app->cell_width - text_x - padding, 17 * app->cell_height);
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroll), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    gtk_container_add(GTK_CONTAINER(scroll), text);
    gtk_layout_put(GTK_LAYOUT(state->content), scroll, text_x, app->cell_height);
    state->about_text = text;
    font_attach(text, app->font_css[XXWIDGETS_FONT_TEXT_EDITS], GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
    gtk_widget_show_all(scroll);
    if (about->image) {
        GdkPixbuf *pixels = gdk_pixbuf_new(GDK_COLORSPACE_RGB, TRUE, 8, (int)about->image_width, (int)about->image_height);
        GdkPixbuf *scaled;
        GtkWidget *image;
        unsigned int row;
        int width = image_box, height = image_box;
        if (!pixels) return XXWIDGETS_OUT_OF_MEMORY;
        for (row = 0; row < about->image_height; ++row)
            memcpy(gdk_pixbuf_get_pixels(pixels) + (size_t)row * gdk_pixbuf_get_rowstride(pixels), about->image + (size_t)row * about->image_width * 4,
                   (size_t)about->image_width * 4);
        if (about->image_width > about->image_height) height = (int)((uint64_t)image_box * about->image_height / about->image_width);
        else width = (int)((uint64_t)image_box * about->image_width / about->image_height);
        scaled = gdk_pixbuf_scale_simple(pixels, width > 0 ? width : 1, height > 0 ? height : 1, GDK_INTERP_BILINEAR);
        g_object_unref(pixels);
        if (!scaled) return XXWIDGETS_OUT_OF_MEMORY;
        image = gtk_image_new_from_pixbuf(scaled);
        g_object_unref(scaled);
        gtk_widget_set_size_request(image, image_box, image_box);
        gtk_layout_put(GTK_LAYOUT(state->content), image, padding, app->cell_height);
        state->about_image = image;
        gtk_widget_show(image);
    }
    return XXWIDGETS_OK;
}

static xxwidgets_status gtk_paste_text(xxwidgets_widget *owner, char *text, size_t capacity, size_t *required)
{
    GtkClipboard *clipboard = gtk_widget_get_clipboard(GTK_WIDGET(owner->native), GDK_SELECTION_CLIPBOARD);
    gchar *value = clipboard ? gtk_clipboard_wait_for_text(clipboard) : NULL;
    const char *bytes = value ? value : "";
    *required = strlen(bytes) + 1;
    xxwidgets_status status = XXWIDGETS_OK;
    if (text || capacity) {
        if (capacity < *required) status = XXWIDGETS_BUFFER_TOO_SMALL;
        else memcpy(text, bytes, *required);
    }
    g_free(value);
    return status;
}

static xxwidgets_status gtk_copy_text(xxwidgets_widget *window, const char *text)
{
    GtkClipboard *clipboard = gtk_widget_get_clipboard(GTK_WIDGET(window->native), GDK_SELECTION_CLIPBOARD);
    if (!clipboard) return XXWIDGETS_PLATFORM_ERROR;
    gtk_clipboard_set_text(clipboard, text, -1);
    gtk_clipboard_store(clipboard);
    return XXWIDGETS_OK;
}

/* initial may be relative (a path typed into an entry); GtkFileChooser wants
 * absolute paths. Returns a g_malloc'd absolute path, or NULL for none. */
static gchar *absolute_path(const char *path)
{
    gchar *current, *joined;
    if (!path || !path[0]) return NULL;
    if (g_path_is_absolute(path)) return g_strdup(path);
    current = g_get_current_dir();
    joined = g_build_filename(current, path, NULL);
    g_free(current);
    return joined;
}

static void choose_file_start(GtkFileChooser *chooser, const char *initial, xxwidgets_file_dialog_mode mode)
{
    int save = mode == XXWIDGETS_FILE_DIALOG_SAVE;
    gchar *path = absolute_path(initial), *folder, *name;
    if (!path) {
        /* Nothing typed yet: start where relative paths resolve, not in Recent. */
        folder = g_get_current_dir();
        gtk_file_chooser_set_current_folder(chooser, folder);
        g_free(folder);
        return;
    }
    if (g_file_test(path, G_FILE_TEST_IS_DIR)) {
        /* FOLDER starts inside it: Select with nothing selected returns it. */
        gtk_file_chooser_set_current_folder(chooser, path);
    } else if (mode != XXWIDGETS_FILE_DIALOG_FOLDER && g_file_test(path, G_FILE_TEST_EXISTS)) {
        gtk_file_chooser_set_filename(chooser, path);
    } else {
        /* A path that does not exist yet still names the folder to start in,
         * and for Save the proposed file name; for FOLDER, so does a file. */
        folder = g_path_get_dirname(path);
        name = g_path_get_basename(path);
        if (!g_file_test(folder, G_FILE_TEST_IS_DIR)) {
            /* Neither the file nor its folder exists: the working directory,
             * not GTK's Recent view. */
            g_free(folder);
            folder = g_get_current_dir();
        }
        gtk_file_chooser_set_current_folder(chooser, folder);
        if (save && name[0] && strcmp(name, ".") && strcmp(name, G_DIR_SEPARATOR_S)) gtk_file_chooser_set_current_name(chooser, name);
        g_free(folder);
        g_free(name);
    }
    g_free(path);
}

/* GtkFileChooserDialog sizes itself from saved settings, or from its font when
 * there are none (about 60 x 45 characters), whatever the screen. Keep it, and
 * so its Open and Cancel buttons, inside the owner's work area. */
static void chooser_mapped(GtkWidget *dialog, gpointer data)
{
    xxwidgets_widget *owner = data;
    GdkRectangle area;
    int frame_width, frame_height, x = 0, y = 0, width = 0, height = 0, max_width, max_height;
    gtk_window_get_position(GTK_WINDOW(owner->native), &x, &y);
    if (!window_frame_area(owner, x, y, &area, &frame_width, &frame_height)) return;
    gtk_window_get_size(GTK_WINDOW(dialog), &width, &height);
    max_width = area.width - frame_width;
    max_height = area.height - frame_height;
    if (max_width <= 0 || max_height <= 0 || (width <= max_width && height <= max_height)) return;
    if (width > max_width) width = max_width;
    if (height > max_height) height = max_height;
    gtk_window_resize(GTK_WINDOW(dialog), width, height);
    gtk_window_move(GTK_WINDOW(dialog), area.x + (area.width - frame_width - width) / 2, area.y + (area.height - frame_height - height) / 2);
}

static xxwidgets_status gtk_choose_file(xxwidgets_widget *owner, xxwidgets_file_dialog_mode mode, const char *title, const char *initial, char **path, int *accepted)
{
    int save = mode == XXWIDGETS_FILE_DIALOG_SAVE, folder = mode == XXWIDGETS_FILE_DIALOG_FOLDER;
    GtkWidget *dialog;
    GtkFileChooser *chooser;
    xxwidgets_status status = XXWIDGETS_OK;
    /* The "_" marks each button's mnemonic; a translation places its own. */
    dialog = gtk_file_chooser_dialog_new(title && title[0] ? title
                                         : save            ? XXW_TR(owner->app, "Save File")
                                         : folder          ? XXW_TR(owner->app, "Select Folder")
                                                           : XXW_TR(owner->app, "Open File"),
                                         GTK_WINDOW(owner->native),
                                         save     ? GTK_FILE_CHOOSER_ACTION_SAVE
                                         : folder ? GTK_FILE_CHOOSER_ACTION_SELECT_FOLDER
                                                  : GTK_FILE_CHOOSER_ACTION_OPEN,
                                         XXW_TR(owner->app, "_Cancel"), GTK_RESPONSE_CANCEL,
                                         save     ? XXW_TR(owner->app, "_Save")
                                         : folder ? XXW_TR(owner->app, "_Select")
                                                  : XXW_TR(owner->app, "_Open"),
                                         GTK_RESPONSE_ACCEPT, NULL);
    if (!dialog) return XXWIDGETS_PLATFORM_ERROR;
    /* Destroying the window from outside during gtk_dialog_run must not free
     * the dialog under us. */
    g_object_ref(dialog);
    chooser = GTK_FILE_CHOOSER(dialog);
    g_signal_connect(dialog, "map", G_CALLBACK(chooser_mapped), owner);
    gtk_window_set_modal(GTK_WINDOW(dialog), TRUE);
    gtk_window_set_position(GTK_WINDOW(dialog), GTK_WIN_POS_CENTER_ON_PARENT);
    gtk_dialog_set_default_response(GTK_DIALOG(dialog), GTK_RESPONSE_ACCEPT);
    gtk_file_chooser_set_local_only(chooser, TRUE);
    gtk_file_chooser_set_do_overwrite_confirmation(chooser, save);
    choose_file_start(chooser, initial, mode);
    if (gtk_dialog_run(GTK_DIALOG(dialog)) == GTK_RESPONSE_ACCEPT) {
        gchar *selected = gtk_file_chooser_get_filename(chooser);
        if (selected) {
            size_t length = strlen(selected);
            *path = (char *)malloc(length + 1);
            if (*path) {
                memcpy(*path, selected, length + 1);
                *accepted = 1;
            } else status = XXWIDGETS_OUT_OF_MEMORY;
            g_free(selected);
        }
    }
    gtk_widget_destroy(dialog);
    g_object_unref(dialog);
    return status;
}

static size_t gtk_hexview_page_rows(const xxwidgets_widget *widget)
{
    size_t fallback = (size_t)(widget->rect.height > 1 ? widget->rect.height - 1 : 1);
    if (!widget->native || !widget->item_count) return fallback;
    GtkTreeView *tree = GTK_TREE_VIEW(widget->native);
    GdkRectangle visible, row;
    GtkTreePath *path = gtk_tree_path_new_from_indices(0, -1);
    gtk_tree_view_get_visible_rect(tree, &visible);
    gtk_tree_view_get_background_area(tree, path, NULL, &row);
    gtk_tree_path_free(path);
    if (visible.height <= 0 || row.height <= 0) return fallback;
    size_t rows = (size_t)(visible.height / row.height);
    return rows ? rows : 1;
}

static void gtk_popup_choose(GtkMenuItem *item, gpointer data)
{
    *(int *)data = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(item), "xxwidgets-popup-index"));
}

#if !GTK_CHECK_VERSION(3, 22, 0)
static void gtk_popup_position(GtkMenu *menu, gint *x, gint *y, gboolean *push, gpointer data)
{
    const GdkRectangle *anchor = data;
    (void)menu;
    *x = anchor->x;
    *y = anchor->y;
    *push = TRUE;
}
#endif

static xxwidgets_status gtk_popup_menu(xxwidgets_widget *widget, int x, int y, const char *const *items, size_t count, int *selected)
{
    gtk_widget_state *state = widget->platform;
    GtkWidget *root = state && state->root ? state->root : widget->native;
    GdkRectangle anchor = {0, 0, 1, 1};
    if (!root || !gtk_widget_get_mapped(root)) return XXWIDGETS_UNAVAILABLE;
    GtkWidget *top = gtk_widget_get_toplevel(root);
    GdkWindow *window = gtk_widget_get_window(top);
    if (!window || !gtk_widget_translate_coordinates(root, top, x, y, &anchor.x, &anchor.y)) return XXWIDGETS_UNAVAILABLE;

    GtkWidget *menu = gtk_menu_new();
    g_object_ref_sink(menu);
    gtk_menu_attach_to_widget(GTK_MENU(menu), root, NULL);
    g_signal_connect_object(root, "unmap", G_CALLBACK(gtk_menu_popdown), menu, G_CONNECT_SWAPPED);
    *selected = -1;
    for (size_t i = 0; i < count; ++i) {
        GtkWidget *entry;
        if (!strcmp(items[i], "-")) entry = gtk_separator_menu_item_new();
        else {
            int disabled = items[i][0] == '~';
            entry = gtk_menu_item_new_with_label(items[i] + disabled);
            gtk_widget_set_sensitive(entry, !disabled);
            g_object_set_data(G_OBJECT(entry), "xxwidgets-popup-index", GINT_TO_POINTER((int)i));
            g_signal_connect(entry, "activate", G_CALLBACK(gtk_popup_choose), selected);
        }
        gtk_menu_shell_append(GTK_MENU_SHELL(menu), entry);
    }
    gtk_widget_show_all(menu);
#if GTK_CHECK_VERSION(3, 22, 0)
    /* Applications usually open the menu after polling, when the original
     * click event is no longer current. GTK still needs a device for its grab. */
    GdkEvent *trigger = gtk_get_current_event();
    if (!trigger) {
        GdkSeat *seat = gdk_display_get_default_seat(gtk_widget_get_display(root));
        trigger = gdk_event_new(GDK_BUTTON_PRESS);
        trigger->button.window = g_object_ref(window);
        trigger->button.send_event = TRUE;
        trigger->button.time = GDK_CURRENT_TIME;
        if (seat) gdk_event_set_device(trigger, gdk_seat_get_pointer(seat));
    }
    gtk_menu_popup_at_rect(GTK_MENU(menu), window, &anchor, GDK_GRAVITY_NORTH_WEST, GDK_GRAVITY_NORTH_WEST, trigger);
    gdk_event_free(trigger);
#else
    gdk_window_get_root_coords(window, anchor.x, anchor.y, &anchor.x, &anchor.y);
    gtk_menu_popup(GTK_MENU(menu), NULL, NULL, gtk_popup_position, &anchor, 0, gtk_get_current_event_time());
#endif
    /* GTK unmaps the menu before emitting activate. Finish that dispatch
     * before destroying the item, including on dismissal or owner close. */
    while (gtk_widget_get_mapped(menu)) g_main_context_iteration(NULL, TRUE);
    gtk_widget_destroy(menu);
    g_object_unref(menu);
    return XXWIDGETS_OK;
}

static void gtk_menu_activate(GtkMenuItem *native, gpointer data)
{
    size_t index = GPOINTER_TO_SIZE(g_object_get_data(G_OBJECT(native), "xxwidgets-menu-index"));
    xxwidgets_menu_activate(data, index);
}

static xxwidgets_status gtk_window_menu(xxwidgets_widget *window)
{
    gtk_widget_state *state = window->platform;
    gtk_app_state *app = window->app->platform;
    GtkWidget *bar = NULL, *group = NULL;
    GtkWidget *parent = NULL;
    const char *last = NULL, *sub = NULL;
    int menu_height = 0;
    if (window->menu_count) {
        /* Debugger commands frequently change action availability. Keep the
         * existing menu and its keyboard selection while the layout matches. */
        if (window->menu_state_only && state->menu_bar) {
            GtkWidget **items = g_object_get_data(G_OBJECT(state->menu_bar), "xxwidgets-menu-items");
            if (items) {
                for (size_t i = 0; i < window->menu_count; ++i)
                    if (items[i]) gtk_widget_set_sensitive(items[i], window->menu_items[i].enabled);
                return XXWIDGETS_OK;
            }
        }
        bar = gtk_menu_bar_new();
        GtkWidget **items = g_new0(GtkWidget *, window->menu_count);
        g_object_set_data_full(G_OBJECT(bar), "xxwidgets-menu-items", items, g_free);
        for (size_t i = 0; i < window->menu_count; ++i) {
            const xxwidgets_menu_entry *entry = &window->menu_items[i];
            if (!last || strcmp(last, entry->menu)) {
                GtkWidget *heading = gtk_menu_item_new_with_label(entry->menu);
                group = gtk_menu_new();
                gtk_menu_item_set_submenu(GTK_MENU_ITEM(heading), group);
                gtk_menu_shell_append(GTK_MENU_SHELL(bar), heading);
                last = entry->menu;
                parent = group;
                sub = NULL;
            }
            if (!entry->submenu) group = parent;
            else if (!sub || strcmp(sub, entry->submenu)) {
                GtkWidget *heading = gtk_menu_item_new_with_label(entry->submenu);
                group = gtk_menu_new();
                gtk_menu_item_set_submenu(GTK_MENU_ITEM(heading), group);
                gtk_menu_shell_append(GTK_MENU_SHELL(parent), heading);
            }
            sub = entry->submenu;
            GtkWidget *item = *entry->label ? gtk_menu_item_new_with_label(entry->label) : gtk_separator_menu_item_new();
            if (*entry->label) {
                items[i] = item;
                gtk_widget_set_sensitive(item, entry->enabled);
                if (entry->tooltip) {
                    gtk_widget_set_tooltip_text(item, entry->tooltip);
                    atk_object_set_description(gtk_widget_get_accessible(item), entry->tooltip);
                }
                g_object_set_data(G_OBJECT(item), "xxwidgets-menu-index", GSIZE_TO_POINTER(i));
                g_signal_connect(item, "activate", G_CALLBACK(gtk_menu_activate), window);
            }
            gtk_menu_shell_append(GTK_MENU_SHELL(group), item);
        }
        gtk_widget_show_all(bar);
        gtk_widget_get_preferred_height(bar, &menu_height, NULL);
    }
    if (state->menu_bar) gtk_widget_destroy(state->menu_bar);
    state->menu_bar = bar;
    int old_height = state->menu_height;
    state->menu_height = menu_height;
    if (bar) gtk_box_pack_start(GTK_BOX(state->content_box), bar, FALSE, FALSE, 0);
    if (old_height != menu_height) {
        state->min_width = state->min_height = -1;
        window_update_minimum(window);
        apply_geometry(window, window->rect.x * app->cell_width, window->rect.y * app->cell_height, window->rect.width * app->cell_width,
                       window->rect.height * app->cell_height);
    }
    return XXWIDGETS_OK;
}

/* The program's hover tooltip. A button or label whose text its cells cut
 * short shows that text first (ellipsis_tooltip). */
static xxwidgets_status gtk_set_tooltip(xxwidgets_widget *widget, const char *text)
{
    GtkWidget *native = widget->native;
    if (!native) return XXWIDGETS_OK;
    if (text && !g_utf8_validate(text, -1, NULL)) return XXWIDGETS_INVALID_ARGUMENT;
    gtk_widget_set_tooltip_text(native, text);
    /* Removing the text also turns has-tooltip off, which the ellipsis
     * tooltip of labels and buttons (cell_control) still needs. */
    if (!text && (GTK_IS_LABEL(native) || GTK_IS_BUTTON(native) || widget->kind == XXWIDGETS_HEXVIEW)) gtk_widget_set_has_tooltip(native, TRUE);
    return XXWIDGETS_OK;
}

/* Measured placement (spec 3.1-3.2, B1): layout units are logical pixels.
 * M, S and the insets are Qt's; H and L are the theme's (measure_frame_metrics). */
static xxwidgets_status gtk_metrics(xxwidgets_app *app, xxwidgets_metrics *metrics)
{
    gtk_app_state *state = app->platform;
    if (!state) return XXWIDGETS_INVALID_ARGUMENT;
    if (state->control_height <= 0 || state->label_height <= 0) measure_frame_metrics(state);
    metrics->unit_is_cell = 0;
    metrics->cell_width = state->cell_width;
    metrics->cell_height = state->cell_height;
    metrics->control_height = state->control_height;
    metrics->label_height = state->label_height;
    metrics->spacing = 6;
    metrics->margin = 9;
    metrics->small_icon = 16;
    metrics->frame_inset = 5;
    metrics->panel_inset = 3;
    metrics->caption_gap = 3;
    return XXWIDGETS_OK;
}

/* Pixel size of text in native's font, bold when asked. */
static int text_pixel_width(GtkWidget *native, const char *text, int bold, int *height)
{
    PangoLayout *layout = gtk_widget_create_pango_layout(native, text);
    int width = 0, lines = 0;
    if (!layout) {
        if (height) *height = 0;
        return 0;
    }
    if (bold) {
        PangoAttrList *attributes = pango_attr_list_new();
        pango_attr_list_insert(attributes, pango_attr_weight_new(PANGO_WEIGHT_BOLD));
        pango_layout_set_attributes(layout, attributes);
        pango_attr_list_unref(attributes);
    }
    pango_layout_get_pixel_size(layout, &width, &lines);
    g_object_unref(layout);
    if (height) *height = lines;
    return width;
}

/* Natural size of a control as its theme draws it: shown (GTK measures a
 * hidden widget as 0 x 0) and without the size request placement gave it. */
static void natural_size(GtkWidget *root, int *width, int *height)
{
    int request_width = -1, request_height = -1, shown = gtk_widget_get_visible(root), minimum = 0;
    gtk_widget_get_size_request(root, &request_width, &request_height);
    if (request_width != -1 || request_height != -1) gtk_widget_set_size_request(root, -1, -1);
    if (!shown) gtk_widget_show(root);
    *width = *height = 0;
    gtk_widget_get_preferred_width(root, &minimum, width);
    if (*width < minimum) *width = minimum;
    gtk_widget_get_preferred_height_for_width(root, *width, &minimum, height);
    if (*height < minimum) *height = minimum;
    if (!shown) gtk_widget_hide(root);
    if (request_width != -1 || request_height != -1) gtk_widget_set_size_request(root, request_width, request_height);
}

static xxwidgets_status gtk_measure(xxwidgets_widget *widget, const char *text, int *width, int *height)
{
    gtk_app_state *app = widget->app->platform;
    gtk_widget_state *state = widget->platform;
    GtkWidget *native = widget->native;
    int natural_width = 0, natural_height = 0, text_height = 0, one_row;
    if (!app || !state || !state->root || !native) return XXWIDGETS_INVALID_ARGUMENT;
    if (text && !g_utf8_validate(text, -1, NULL)) return XXWIDGETS_INVALID_ARGUMENT;
    if (app->control_height <= 0 || app->label_height <= 0) measure_frame_metrics(app);
    one_row = widget->kind == XXWIDGETS_BUTTON || widget->kind == XXWIDGETS_EDIT || widget->kind == XXWIDGETS_VALUE || xxwidgets_combo_kind(widget);
    switch (widget->kind) {
        case XXWIDGETS_LABEL:
            *width = text_pixel_width(native, text ? text : widget->text, widget->bold, &text_height);
            *height = text_height > app->label_height ? text_height : app->label_height;
            return XXWIDGETS_OK;
        case XXWIDGETS_EDIT:
        case XXWIDGETS_VALUE: {
            /* An entry's natural width ignores its text: text plus the
             * theme's padding and border, and room for the caret. */
            GtkStyleContext *context = gtk_widget_get_style_context(native);
            GtkStateFlags flags = gtk_style_context_get_state(context);
            GtkBorder padding, border;
            gtk_style_context_get_padding(context, flags, &padding);
            gtk_style_context_get_border(context, flags, &border);
            *width = text_pixel_width(native, text ? text : widget->text, widget->kind == XXWIDGETS_VALUE && widget->bold, NULL) + padding.left + padding.right +
                     border.left + border.right + 2;
            natural_size(state->root, &natural_width, &natural_height);
            *height = natural_height > app->control_height ? natural_height : app->control_height;
            return XXWIDGETS_OK;
        }
        case XXWIDGETS_BUTTON:
        case XXWIDGETS_CHECKBOX: {
            GtkLabel *label = control_label(native);
            if (text && label) {
                /* The same button with that text. */
                gchar *saved = g_strdup(gtk_label_get_text(label));
                gtk_label_set_text(label, text);
                natural_size(state->root, &natural_width, &natural_height);
                gtk_label_set_text(label, saved);
                g_free(saved);
            } else natural_size(state->root, &natural_width, &natural_height);
            break;
        }
        case XXWIDGETS_COMBOBOX:
        case XXWIDGETS_CHECKCOMBOBOX: {
            /* As if the widest record (or the caption) were text. */
            GtkLabel *label = widget->kind == XXWIDGETS_CHECKCOMBOBOX ? control_label(native) : NULL;
            GtkWidget *font = label ? GTK_WIDGET(label) : native;
            const char *suffix = widget->kind == XXWIDGETS_CHECKCOMBOBOX ? " \xe2\x96\xbe" : "";
            int shown_width = 0, widest = 0, item;
            size_t index;
            natural_size(state->root, &natural_width, &natural_height);
            if (label) shown_width = text_pixel_width(font, gtk_label_get_text(label), 0, NULL);
            else
                for (index = 0; index < widget->item_count; ++index)
                    if ((item = text_pixel_width(font, widget->items[index], 0, NULL)) > shown_width) shown_width = item;
            if (text) {
                gchar *with = g_strconcat(text, suffix, NULL);
                widest = text_pixel_width(font, with, 0, NULL);
                g_free(with);
            } else {
                widest = shown_width;
                for (index = 0; index < widget->item_count; ++index) {
                    gchar *with = g_strconcat(widget->items[index], suffix, NULL);
                    if ((item = text_pixel_width(font, with, 0, NULL)) > widest) widest = item;
                    g_free(with);
                }
            }
            natural_width += widest - shown_width;
            break;
        }
        case XXWIDGETS_GROUP:
            natural_size(state->root, &natural_width, &natural_height);
            if (text) {
                int title = text_pixel_width(native, text, 0, NULL), shown = widget->text[0] ? text_pixel_width(native, widget->text, 0, NULL) : 0;
                natural_width += title - shown;
            }
            break;
        default: natural_size(state->root, &natural_width, &natural_height); break;
    }
    if (one_row && natural_height < app->control_height) natural_height = app->control_height;
    *width = natural_width > 0 ? natural_width : 1;
    *height = natural_height > 0 ? natural_height : 1;
    return XXWIDGETS_OK;
}

/* Applies widget->frame: no cell rounding, no "centre in two rows", the given
 * height also for buttons (B6). GRID_CSS dropped the themes' min-height, so
 * the allocation equals the frame. */
static xxwidgets_status gtk_place(xxwidgets_widget *widget)
{
    gtk_app_state *app = widget->app->platform;
    gtk_widget_state *state = widget->platform;
    if (!app || !state || !widget->native || !state->root) return XXWIDGETS_INVALID_ARGUMENT;
    if (widget->kind == XXWIDGETS_WINDOW) {
        int x = 0, y = 0, width = widget->frame.width, height = widget->frame.height, current_width = 0, current_height = 0;
        if (height > INT_MAX - state->menu_height) return XXWIDGETS_INVALID_ARGUMENT;
        height += state->menu_height;
        gtk_window_get_position(GTK_WINDOW(widget->native), &x, &y);
        window_fit_workarea(widget, &x, &y, &width, &height);
        gtk_window_get_size(GTK_WINDOW(widget->native), &current_width, &current_height);
        if (width != current_width || height != current_height) {
            state->fit_position = 1;
            gtk_window_resize(GTK_WINDOW(widget->native), width, height);
        }
        /* The cell rect follows, so a later sync does not size it back. */
        widget->rect.width = width / app->cell_width > 0 ? width / app->cell_width : 1;
        widget->rect.height = (height - state->menu_height) / app->cell_height > 0 ? (height - state->menu_height) / app->cell_height : 1;
        state->applied_rect = widget->rect;
        state->has_rect = 1;
        return XXWIDGETS_OK;
    }
    {
        gtk_widget_state *parent_state = widget->parent ? widget->parent->platform : NULL;
        if (!parent_state || !parent_state->content) return XXWIDGETS_INVALID_ARGUMENT;
        gtk_layout_move(GTK_LAYOUT(parent_state->content), state->root, widget->frame.x, widget->frame.y);
        gtk_widget_set_size_request(state->root, widget->frame.width, widget->frame.height);
        state->applied_rect = widget->rect;
        state->has_rect = 1;
        if (!widget->parent->has_minimum) window_update_minimum(widget->parent);
        /* A label leaves the cell wrapping rule (gtk_sync_backend). */
        if (widget->kind == XXWIDGETS_LABEL) return gtk_sync_backend(widget);
    }
    return XXWIDGETS_OK;
}

static xxwidgets_status gtk_native_frame(const xxwidgets_widget *widget, xxwidgets_rect *frame)
{
    gtk_widget_state *state = widget->platform;
    if (!state || !widget->native || !state->root) return XXWIDGETS_INVALID_ARGUMENT;
    if (widget->kind == XXWIDGETS_WINDOW) {
        int width = 0, height = 0;
        gtk_window_get_size(GTK_WINDOW(widget->native), &width, &height);
        height -= state->menu_height;
        frame->x = frame->y = 0;
        frame->width = width > 0 ? width : 1;
        frame->height = height > 0 ? height : 1;
        return XXWIDGETS_OK;
    }
    if (gtk_widget_get_mapped(state->root) && widget->parent && widget->parent->platform && ((gtk_widget_state *)widget->parent->platform)->content) {
        GtkAllocation allocation;
        int x = 0, y = 0;
        gtk_widget_get_allocation(state->root, &allocation);
        if (!gtk_widget_translate_coordinates(state->root, ((gtk_widget_state *)widget->parent->platform)->content, 0, 0, &x, &y)) {
            x = allocation.x;
            y = allocation.y;
        }
        frame->x = x;
        frame->y = y;
        frame->width = allocation.width;
        frame->height = allocation.height;
        return XXWIDGETS_OK;
    }
    /* Not on screen yet: what was asked for. */
    if (widget->has_frame) {
        *frame = widget->frame;
        return XXWIDGETS_OK;
    }
    return pixel_rect((xxwidgets_widget *)widget, &frame->x, &frame->y, &frame->width, &frame->height) ? XXWIDGETS_OK : XXWIDGETS_INVALID_ARGUMENT;
}

static xxwidgets_status gtk_minimum_frame(xxwidgets_widget *window)
{
    gtk_widget_state *state = window->platform;
    if (!state || !state->content) return XXWIDGETS_INVALID_ARGUMENT;
    /* The content's size request is the window's minimum; a larger one grows
     * the window, a smaller one never shrinks it. */
    state->min_width = state->min_height = -1;
    window_update_minimum(window);
    return XXWIDGETS_OK;
}

static int gtk_supports_kind(xxwidgets_kind kind)
{
    return kind == XXWIDGETS_VALUE || kind == XXWIDGETS_GROUP || kind == XXWIDGETS_CODEVIEW;
}

/* B2: the icon left of the text, always shown (GNOME hides button images by
 * default); icon-only buttons keep their text as accessible name and tooltip. */
static xxwidgets_status gtk_set_icon(xxwidgets_widget *button)
{
    GtkWidget *native = button->native;
    GdkPixbuf *pixbuf;
    guchar *pixels;
    int stride;
    unsigned int row;
    if (!native || !GTK_IS_BUTTON(native)) return XXWIDGETS_INVALID_ARGUMENT;
    if (!button->icon_rgba) {
        /* The label back first: a button with neither keeps its old child. */
        if (g_strcmp0(gtk_button_get_label(GTK_BUTTON(native)), button->text)) gtk_button_set_label(GTK_BUTTON(native), button->text);
        gtk_button_set_image(GTK_BUTTON(native), NULL);
        ellipsize_control_label(native);
        return XXWIDGETS_OK;
    }
    pixbuf = gdk_pixbuf_new(GDK_COLORSPACE_RGB, TRUE, 8, (int)button->icon_width, (int)button->icon_height);
    if (!pixbuf) return XXWIDGETS_OUT_OF_MEMORY;
    pixels = gdk_pixbuf_get_pixels(pixbuf);
    stride = gdk_pixbuf_get_rowstride(pixbuf);
    for (row = 0; row < button->icon_height; ++row)
        memcpy(pixels + (size_t)row * (size_t)stride, button->icon_rgba + (size_t)row * button->icon_width * 4u, (size_t)button->icon_width * 4u);
    gtk_button_set_always_show_image(GTK_BUTTON(native), TRUE);
    gtk_button_set_image_position(GTK_BUTTON(native), GTK_POS_LEFT);
    gtk_button_set_image(GTK_BUTTON(native), gtk_image_new_from_pixbuf(pixbuf));
    g_object_unref(pixbuf);
    if (icon_only(button)) {
        if (gtk_button_get_label(GTK_BUTTON(native))) gtk_button_set_label(GTK_BUTTON(native), NULL);
        atk_object_set_name(gtk_widget_get_accessible(native), button->text);
    } else if (g_strcmp0(gtk_button_get_label(GTK_BUTTON(native)), button->text)) gtk_button_set_label(GTK_BUTTON(native), button->text);
    ellipsize_control_label(native);
    return XXWIDGETS_OK;
}

static void gtk_translation_changed(xxwidgets_app *app)
{
    for (xxwidgets_widget *w = app->widgets; w; w = w->next) {
        if (!w->native || (w->kind != XXWIDGETS_DEBUGGER_DISASM && w->kind != XXWIDGETS_DEBUGGER_STACK &&
                           w->kind != XXWIDGETS_DEBUGGER_REGISTERS && w->kind != XXWIDGETS_HEXVIEW)) continue;
        GtkTreeView *tree = GTK_TREE_VIEW(w->native);
        for (guint i = 0; i < gtk_tree_view_get_n_columns(tree); ++i)
            gtk_tree_view_column_set_title(gtk_tree_view_get_column(tree, i), xxwidgets_tabular_column_title(w, (size_t)i));
    }
}

static xxwidgets_status gtk_set_topmost(xxwidgets_widget *window, int topmost)
{
    GtkWidget *native = (GtkWidget *)xxwidgets_widget_native_handle(window);
    if (!native || !GTK_IS_WINDOW(native)) return XXWIDGETS_UNAVAILABLE;
    gtk_window_set_keep_above(GTK_WINDOW(native), topmost);
    return XXWIDGETS_OK;
}

static xxwidgets_status gtk_set_color_scheme(xxwidgets_app *app, xxwidgets_color_scheme scheme)
{
    static int chosen;
    static gboolean system_dark;
    GtkSettings *settings = gtk_settings_get_default();
    (void)app;
    if (!settings) return scheme == XXWIDGETS_COLORS_SYSTEM ? XXWIDGETS_OK : XXWIDGETS_UNAVAILABLE;
    if (scheme == XXWIDGETS_COLORS_SYSTEM && !chosen) return XXWIDGETS_OK;
    /* What the system said before the first choice, to go back to. */
    if (!chosen) g_object_get(settings, "gtk-application-prefer-dark-theme", &system_dark, NULL);
    chosen = 1;
    g_object_set(settings, "gtk-application-prefer-dark-theme", scheme == XXWIDGETS_COLORS_SYSTEM ? system_dark : scheme == XXWIDGETS_COLORS_DARK, NULL);
    return XXWIDGETS_OK;
}

const xxwidgets_backend_ops xxwidgets_native_ops = {"GTK3",
                                                    gtk_init_backend,
                                                    gtk_shutdown_backend,
                                                    gtk_poll_backend,
                                                    gtk_create_backend,
                                                    gtk_destroy_backend,
                                                    gtk_sync_backend,
                                                    gtk_read_text_backend,
                                                    gtk_read_value_backend,
                                                    gtk_focus_backend,
                                                    gtk_modal_owner,
                                                    gtk_about_content,
                                                    gtk_copy_text,
                                                    gtk_apply_fonts,
                                                    gtk_choose_font,
                                                    gtk_preview_font,
                                                    NULL,
                                                    NULL,
                                                    gtk_choose_file,
                                                    gtk_has_focus,
                                                    gtk_accept_file_drops,
                                                    gtk_hexview_page_rows,
                                                    gtk_paste_text,
                                                    gtk_listing_font,
                                                    gtk_window_menu,
                                                    NULL /* about_rich_content */,
                                                    gtk_translation_changed,
                                                    gtk_set_tooltip,
                                                    gtk_metrics,
                                                    gtk_measure,
                                                    gtk_place,
                                                    gtk_native_frame,
                                                    gtk_minimum_frame,
                                                    gtk_supports_kind,
                                                    gtk_set_icon,
                                                    NULL /* begin_update: nothing to batch */,
                                                    NULL /* end_update */,
                                                    gtk_display_capture,
                                                    0,
                                                    gtk_popup_menu,
                                                    NULL /* set_fullscreen */,
                                                    gtk_set_topmost,
                                                    gtk_set_color_scheme};
