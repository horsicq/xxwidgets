/* SPDX-License-Identifier: MIT */
#include "xxwidgets_internal.h"

#include <stdlib.h>

enum { RIGHT_CTRL = 0xe4, FIRST_MODIFIER = 0xe0, LAST_MODIFIER = 0xe7, USAGES = 256 };

typedef struct xxwidgets_display_state {
    xxwidgets_display_config config;
    unsigned char keys[USAGES];
    unsigned modifiers, buttons;
    int x, y;
    int captured, dispatching, resetting, host_key_held;
} xxwidgets_display_state;

unsigned xxwidgets_display_pc_usage(unsigned scan, int extended)
{
    static const unsigned char keys[128] = {
        [0x01] = 0x29, 0x1e, 0x1f, 0x20, 0x21, 0x22, 0x23, 0x24, 0x25, 0x26, 0x27, 0x2d, 0x2e, 0x2a, 0x2b,
        [0x10] = 0x14, 0x1a, 0x08, 0x15, 0x17, 0x1c, 0x18, 0x0c, 0x12, 0x13, 0x2f, 0x30, 0x28, 0xe0, 0x04, 0x16,
        [0x20] = 0x07, 0x09, 0x0a, 0x0b, 0x0d, 0x0e, 0x0f, 0x33, 0x34, 0x35, 0xe1, 0x31, 0x1d, 0x1b, 0x06, 0x19,
        [0x30] = 0x05, 0x11, 0x10, 0x36, 0x37, 0x38, 0xe5, 0x55, 0xe2, 0x2c, 0x39, 0x3a, 0x3b, 0x3c, 0x3d, 0x3e,
        [0x40] = 0x3f, 0x40, 0x41, 0x42, 0x43, 0x53, 0x47, 0x5f, 0x60, 0x61, 0x56, 0x5c, 0x5d, 0x5e, 0x57, 0x59,
        [0x50] = 0x5a, 0x5b, 0x62, 0x63, [0x56] = 0x64, 0x44, 0x45
    };
    static const unsigned char e0[128] = {
        [0x1c] = 0x58, [0x1d] = 0xe4, [0x35] = 0x54, [0x38] = 0xe6,
        [0x47] = 0x4a, 0x52, 0x4b, [0x4b] = 0x50, [0x4d] = 0x4f,
        [0x4f] = 0x4d, 0x51, 0x4e, 0x49, 0x4c, [0x5b] = 0xe3, 0xe7, 0x65
    };
    return scan < sizeof(keys) ? (extended ? e0[scan] : keys[scan]) : 0;
}

void xxwidgets_display_locks(xxwidgets_widget *widget, unsigned locks)
{
    if (widget && widget->display) {
        unsigned mask = XXWIDGETS_DISPLAY_MOD_CAPS_LOCK | XXWIDGETS_DISPLAY_MOD_NUM_LOCK | XXWIDGETS_DISPLAY_MOD_SCROLL_LOCK;
        widget->display->modifiers = (widget->display->modifiers & ~mask) | (locks & mask);
    }
}

static int display_available(const xxwidgets_widget *widget)
{
    for (; widget; widget = widget->parent)
        if (!widget->visible || !widget->enabled) return 0;
    return 1;
}

static void display_emit(xxwidgets_widget *widget, xxwidgets_display_input *event)
{
    xxwidgets_display_state *state = widget->display;
    event->captured = state->captured;
    event->modifiers = state->modifiers;
    event->x = state->x;
    event->y = state->y;
    ++state->dispatching;
    ++widget->app->dispatch_depth;
    state->config.on_input(widget, event, state->config.user_data);
    --widget->app->dispatch_depth;
    --state->dispatching;
}

static void display_key_event(xxwidgets_widget *widget, unsigned usage, int pressed, int repeat)
{
    xxwidgets_display_state *state = widget->display;
    if (usage >= FIRST_MODIFIER && usage <= LAST_MODIFIER) {
        unsigned mask = 1u << (usage - FIRST_MODIFIER);
        if (pressed) state->modifiers |= mask;
        else state->modifiers &= ~mask;
    }
    state->keys[usage] = (unsigned char)pressed;
    xxwidgets_display_input event = {0};
    event.type = XXWIDGETS_DISPLAY_KEY;
    event.usage = usage;
    event.pressed = pressed;
    event.repeat = repeat;
    display_emit(widget, &event);
}

static void display_button_event(xxwidgets_widget *widget, unsigned button, int pressed)
{
    xxwidgets_display_state *state = widget->display;
    unsigned mask = 1u << (button - 1);
    if (pressed) state->buttons |= mask;
    else state->buttons &= ~mask;
    xxwidgets_display_input event = {0};
    event.type = XXWIDGETS_DISPLAY_BUTTON;
    event.button = button;
    event.pressed = pressed;
    event.relative = state->config.mode == XXWIDGETS_DISPLAY_RELATIVE;
    display_emit(widget, &event);
}

static void display_capture_event(xxwidgets_widget *widget)
{
    xxwidgets_display_input event = {0};
    event.type = XXWIDGETS_DISPLAY_CAPTURE;
    display_emit(widget, &event);
}

void xxwidgets_display_reset(xxwidgets_widget *widget)
{
    xxwidgets_display_state *state = widget->display;
    if (!state || state->resetting) return;
    state->resetting = 1;
    state->host_key_held = 0;
    int captured = state->captured;
    if (captured) {
        state->captured = 0;
        widget->app->display_capture_widget = NULL;
    }
    widget->app->ops->display_capture(widget, 0);
    /* Release ordinary keys before modifiers. This preserves a complete
     * make/break sequence even if native focus disappears during a chord. */
    for (unsigned usage = 1; usage < USAGES; ++usage)
        if ((usage < FIRST_MODIFIER || usage > LAST_MODIFIER) && state->keys[usage]) display_key_event(widget, usage, 0, 0);
    for (unsigned usage = FIRST_MODIFIER; usage <= LAST_MODIFIER; ++usage)
        if (state->keys[usage]) display_key_event(widget, usage, 0, 0);
    for (unsigned button = 1; button <= 5; ++button)
        if (state->buttons & (1u << (button - 1))) display_button_event(widget, button, 0);
    if (captured) display_capture_event(widget);
    state->resetting = 0;
}

void xxwidgets_display_reset_unavailable(xxwidgets_app *app)
{
    for (xxwidgets_widget *widget = app->widgets; widget; widget = widget->next)
        if (widget->display && !display_available(widget)) xxwidgets_display_reset(widget);
}

void xxwidgets_display_dispose(xxwidgets_widget *widget)
{
    xxwidgets_display_reset(widget);
    free(widget->display);
    widget->display = NULL;
}

int xxwidgets_display_supports_mode(const xxwidgets_widget *widget, xxwidgets_display_mode mode)
{
    if (!widget || widget->kind != XXWIDGETS_CANVAS || widget->imageview || mode < XXWIDGETS_DISPLAY_DISABLED ||
        mode > XXWIDGETS_DISPLAY_KEYBOARD) return 0;
    if (mode == XXWIDGETS_DISPLAY_DISABLED) return 1;
    return widget->app->ops->display_capture != NULL &&
           (mode != XXWIDGETS_DISPLAY_RELATIVE || widget->app->ops->display_relative);
}

xxwidgets_status xxwidgets_display_configure(xxwidgets_widget *widget, const xxwidgets_display_config *config)
{
    if (!widget || widget->kind != XXWIDGETS_CANVAS || widget->imageview) return XXWIDGETS_INVALID_ARGUMENT;
    if (widget->display && (widget->display->dispatching || widget->display->resetting)) return XXWIDGETS_BUSY;
    if (!config || config->mode == XXWIDGETS_DISPLAY_DISABLED) {
        xxwidgets_display_dispose(widget);
        return XXWIDGETS_OK;
    }
    if (!config->on_input || config->mode < XXWIDGETS_DISPLAY_ABSOLUTE || config->mode > XXWIDGETS_DISPLAY_KEYBOARD ||
        config->host_key >= USAGES) return XXWIDGETS_INVALID_ARGUMENT;
    if (!xxwidgets_display_supports_mode(widget, config->mode)) return XXWIDGETS_UNAVAILABLE;
    xxwidgets_display_state *state = calloc(1, sizeof(*state));
    if (!state) return XXWIDGETS_OUT_OF_MEMORY;
    state->config = *config;
    if (!state->config.host_key) state->config.host_key = RIGHT_CTRL;
    xxwidgets_display_dispose(widget);
    widget->display = state;
    return XXWIDGETS_OK;
}

xxwidgets_status xxwidgets_display_capture(xxwidgets_widget *widget, int captured)
{
    if (!widget || !widget->display) return XXWIDGETS_INVALID_ARGUMENT;
    xxwidgets_display_state *state = widget->display;
    if (state->dispatching || state->resetting) return XXWIDGETS_BUSY;
    if (!captured) {
        xxwidgets_display_reset(widget);
        return XXWIDGETS_OK;
    }
    if (state->captured) return XXWIDGETS_OK;
    if (!display_available(widget) || xxwidgets_widget_has_focus(widget) != 1 || !widget->app->ops->display_capture)
        return XXWIDGETS_UNAVAILABLE;
    if (widget->app->display_capture_widget) xxwidgets_display_reset(widget->app->display_capture_widget);
    xxwidgets_status status = widget->app->ops->display_capture(widget, 1);
    if (status != XXWIDGETS_OK) return status;
    state->captured = 1;
    widget->app->display_capture_widget = widget;
    display_capture_event(widget);
    return XXWIDGETS_OK;
}

int xxwidgets_display_is_captured(const xxwidgets_widget *widget)
{
    return widget && widget->display && widget->display->captured;
}

xxwidgets_display_mode xxwidgets_display_input_mode(const xxwidgets_widget *widget)
{
    return widget && widget->display ? widget->display->config.mode : XXWIDGETS_DISPLAY_DISABLED;
}

int xxwidgets_display_keyboard_ready(const xxwidgets_widget *widget)
{
    if (!widget) return 0;
    const xxwidgets_display_state *state = widget->display;
    return state && !state->resetting && !widget->app->syncing && !widget->app->quit && display_available(widget) &&
           (state->captured || (!state->config.capture_on_click && state->config.mode != XXWIDGETS_DISPLAY_RELATIVE)) &&
           xxwidgets_widget_has_focus(widget) == 1;
}

int xxwidgets_display_key(xxwidgets_widget *widget, unsigned usage, int pressed, int repeat)
{
    if (!widget || !widget->display) return 0;
    xxwidgets_display_state *state = widget->display;
    if (usage == state->config.host_key && (state->captured || state->host_key_held)) {
        if (pressed && state->captured) xxwidgets_display_reset(widget);
        state->host_key_held = pressed;
        return 2; /* Consumed host key. Suppress translated text too. */
    }
    if (!xxwidgets_display_keyboard_ready(widget)) return 0;
    if (usage > 0 && usage < USAGES && (pressed || state->keys[usage]))
        display_key_event(widget, usage, pressed, pressed && (repeat || state->keys[usage]));
    return 1;
}

void xxwidgets_display_text(xxwidgets_widget *widget, const char *text)
{
    if (!text || !*text || !xxwidgets_valid_utf8(text) || !xxwidgets_display_keyboard_ready(widget)) return;
    for (const unsigned char *p = (const unsigned char *)text; *p; ++p)
        if (*p < 0x20 || *p == 0x7f || (*p == 0xc2 && p[1] >= 0x80 && p[1] <= 0x9f)) return;
    xxwidgets_display_input event = {0};
    event.type = XXWIDGETS_DISPLAY_TEXT;
    event.text = text;
    display_emit(widget, &event);
}

int xxwidgets_display_position(xxwidgets_widget *widget, double x, double y, double width, double height)
{
    if (!widget->display || !widget->canvas_width || !widget->canvas_height) return 0;
    double left, top, fitted_width, fitted_height;
    xxwidgets_canvas_fit(widget, width, height, &left, &top, &fitted_width, &fitted_height);
    if (fitted_width <= 0 || fitted_height <= 0 || x < left || x >= left + fitted_width || y < top || y >= top + fitted_height)
        return 0;
    widget->display->x = (int)((x - left) * widget->canvas_width / fitted_width);
    widget->display->y = (int)((y - top) * widget->canvas_height / fitted_height);
    return 1;
}

static int pointer_ready(xxwidgets_widget *widget)
{
    return xxwidgets_display_input_mode(widget) != XXWIDGETS_DISPLAY_KEYBOARD && xxwidgets_display_keyboard_ready(widget);
}

void xxwidgets_display_motion(xxwidgets_widget *widget, int relative, int dx, int dy)
{
    if (!pointer_ready(widget) || relative != (widget->display->config.mode == XXWIDGETS_DISPLAY_RELATIVE)) return;
    xxwidgets_display_input event = {0};
    event.type = XXWIDGETS_DISPLAY_MOTION;
    event.dx = dx;
    event.dy = dy;
    event.relative = relative;
    display_emit(widget, &event);
}

void xxwidgets_display_button(xxwidgets_widget *widget, unsigned button, int pressed, int inside)
{
    xxwidgets_display_state *state = widget->display;
    if (!state || button < 1 || button > 5) return;
    if (!state->captured && state->config.capture_on_click && inside && pressed && button == 1) {
        xxwidgets_display_capture(widget, 1);
        return;
    }
    int down = !!(state->buttons & (1u << (button - 1)));
    if (!pointer_ready(widget) || !!pressed == down || (pressed && !inside)) return;
    display_button_event(widget, button, !!pressed);
}

void xxwidgets_display_wheel(xxwidgets_widget *widget, int dx, int dy)
{
    if (!pointer_ready(widget) || (!dx && !dy)) return;
    xxwidgets_display_input event = {0};
    event.type = XXWIDGETS_DISPLAY_WHEEL;
    event.dx = dx;
    event.dy = dy;
    event.relative = widget->display->config.mode == XXWIDGETS_DISPLAY_RELATIVE;
    display_emit(widget, &event);
}
