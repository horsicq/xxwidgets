/* SPDX-License-Identifier: MIT */
#ifndef XXWIDGETS_DISPLAY_H
#define XXWIDGETS_DISPLAY_H

#include "xxwidgets.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum xxwidgets_display_mode {
    XXWIDGETS_DISPLAY_DISABLED = 0,
    XXWIDGETS_DISPLAY_ABSOLUTE,
    XXWIDGETS_DISPLAY_RELATIVE,
    XXWIDGETS_DISPLAY_KEYBOARD
} xxwidgets_display_mode;

typedef enum xxwidgets_display_input_type {
    XXWIDGETS_DISPLAY_KEY,
    XXWIDGETS_DISPLAY_TEXT,
    XXWIDGETS_DISPLAY_MOTION,
    XXWIDGETS_DISPLAY_BUTTON,
    XXWIDGETS_DISPLAY_WHEEL,
    XXWIDGETS_DISPLAY_CAPTURE
} xxwidgets_display_input_type;

enum {
    XXWIDGETS_DISPLAY_MOD_CAPS_LOCK = 1u << 8,
    XXWIDGETS_DISPLAY_MOD_NUM_LOCK = 1u << 9,
    XXWIDGETS_DISPLAY_MOD_SCROLL_LOCK = 1u << 10
};

typedef struct xxwidgets_display_input {
    xxwidgets_display_input_type type;
    unsigned int usage;       /* KEY: USB HID Keyboard/Keypad usage. */
    unsigned int modifiers;   /* Low eight bits: left Ctrl, Shift, Alt, GUI, then right counterparts. */
    int pressed, repeat;      /* KEY or BUTTON transitions and repeated KEY presses. */
    const char *text;         /* TEXT: printable UTF-8, borrowed until the callback returns. */
    int x, y;                 /* Pointer position in source pixels (last known in relative mode). */
    int dx, dy;               /* Relative MOTION, or WHEEL deltas (120 per detent, right/up positive). */
    unsigned int button;     /* BUTTON: left, right, middle, and side buttons are 1 through 5. */
    int relative;             /* Pointer event in relative displacement mode. */
    int captured;             /* CAPTURE: whether input has been captured. */
} xxwidgets_display_input;

typedef void (*xxwidgets_display_input_fn)(xxwidgets_widget *, const xxwidgets_display_input *, void *);

/* A KEY input as the key and modifiers of xxwidgets_shortcut_parse. A display
 * takes its keys before the window's shortcuts, so a host that keeps shortcuts
 * during capture looks them up from its input callback. Returns 0 for other
 * inputs, modifier keys and keys without a shortcut name. */
XXWIDGETS_API int xxwidgets_display_shortcut_key(const xxwidgets_display_input *input, unsigned int *key, unsigned int *modifiers);

typedef struct xxwidgets_display_config {
    xxwidgets_display_input_fn on_input;
    void *user_data;
    xxwidgets_display_mode mode;
    int capture_on_click;
    unsigned int host_key;    /* USB HID Keyboard usage. Zero selects Right Ctrl (0xe4). */
} xxwidgets_display_config;

/* Add display input to a Canvas. NULL or DISABLED detaches it. Input callbacks
 * run on the UI thread, and capture/configure calls from them return BUSY.
 * Without click-to-capture, ABSOLUTE and KEYBOARD accept input while focused.
 * RELATIVE always requires capture and hides the host cursor while captured.
 * Keys such as Enter, Tab, and Ctrl+A emit KEY, without control-character TEXT. */
XXWIDGETS_API xxwidgets_status xxwidgets_display_configure(xxwidgets_widget *, const xxwidgets_display_config *);
/* A supported mode can still fail capture if the window is inactive or the
 * native pointer is already captured elsewhere. */
XXWIDGETS_API int xxwidgets_display_supports_mode(const xxwidgets_widget *, xxwidgets_display_mode);

/* Copy top-down 0xRRGGBBAA pixels and fit them to the given display aspect ratio.
 * An aspect of 0,0 uses the source dimensions. Width and height may be zero
 * together with NULL pixels to clear the display. Maximum size is 4096x4096. */
XXWIDGETS_API xxwidgets_status xxwidgets_display_set_frame(xxwidgets_widget *, unsigned int width, unsigned int height,
                                                          unsigned int aspect_num, unsigned int aspect_den, const uint32_t *rgba);

/* Capture requires focus and backend support. Release also clears held input
 * and emits its releases before CAPTURE(0). Relative capture can return UNAVAILABLE. */
XXWIDGETS_API xxwidgets_status xxwidgets_display_capture(xxwidgets_widget *, int captured);
XXWIDGETS_API int xxwidgets_display_is_captured(const xxwidgets_widget *);

#ifdef __cplusplus
}
#endif
#endif
