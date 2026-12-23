/* SPDX-License-Identifier: MIT */
#ifndef XXWIDGETS_GTK_SHORTCUT_H
#define XXWIDGETS_GTK_SHORTCUT_H
#include <gtk/gtk.h>

/* For Ctrl shortcuts only. Prefer the current layout. If its letter is
 * non-Latin, look for a Latin binding on the same physical key. */
static inline guint xxwidgets_gtk_shortcut_key(const GdkEventKey *event)
{
    guint key = gdk_keyval_to_lower(event->keyval);
    if ((key >= GDK_KEY_a && key <= GDK_KEY_z) || !event->hardware_keycode || !event->window ||
        !g_unichar_isalpha(gdk_keyval_to_unicode(key))) return key;

    GdkKeymap *map = gdk_keymap_get_for_display(gdk_window_get_display(event->window));
    GdkKeymapKey *entries = NULL;
    guint *values = NULL;
    gint count = 0;
    if (gdk_keymap_get_entries_for_keycode(map, event->hardware_keycode, &entries, &values, &count)) {
        for (int i = 0; i < count; ++i) {
            guint candidate = gdk_keyval_to_lower(values[i]);
            if (entries[i].level == 0 && candidate >= GDK_KEY_a && candidate <= GDK_KEY_z) {
                key = candidate;
                break;
            }
        }
        g_free(entries);
        g_free(values);
    }
    return key;
}
#endif
