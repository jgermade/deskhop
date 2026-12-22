/*
 * This file is part of DeskHop (https://github.com/hrvach/deskhop).
 * Copyright (c) 2025 Hrvoje Cavrak
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, version 3.
 *
 * See the file LICENSE for the full license text.
 */

/* Last step before the reports are sent to our computer, see keymap.h */

#include "main.h"

/* In config mode the left button always clicks, that's enough to undo any remap on the config
   page. The config hotkey can't be remapped either, so there is always a way out. */
static void reset_engine(device_t *state) {
    state->remap.keymap_changed = false;
    __dmb();
    keymap_reset(&state->keymap, &state->remap.engine, state->config_mode_active);
}

/* ==================================================== *
 * Capture: the config page wants to know what is pressed
 * ==================================================== */

bool remap_capturing(device_t *state) {
    if (state->remap.capturing && time_us_32() - state->remap.capture_start > CAPTURE_TIMEOUT_US)
        state->remap.capturing = false;

    return state->remap.capturing;
}

/* Starting one stops the other, and stopping either stops both */
void remap_start_capture(device_t *state, bool enable) {
    state->remap.capturing     = false;
    state->remap.monitoring    = false;
    state->remap.capture_start = time_us_32();
    state->remap.captured      = false;
    __dmb();
    state->remap.capturing = enable;
}

/* Asking again just keeps it going, without sending what is held once more */
void remap_start_monitor(device_t *state, bool enable) {
    state->remap.capturing     = false;
    state->remap.capture_start = time_us_32();
    __dmb();
    state->remap.monitoring = enable;
}

static bool remap_monitoring(device_t *state) {
    if (state->remap.monitoring && time_us_32() - state->remap.capture_start > CAPTURE_TIMEOUT_US)
        state->remap.monitoring = false;

    return state->remap.monitoring;
}

/* Both sides of a change: what is held, then what our computer got */
static void monitor(device_t *state, const input_state_t *in, const input_state_t *out) {
    uart_packet_t packet = {.type = CAPTURE_MSG};

    if (memcmp(in, &state->remap.seen, sizeof(*in)) == 0)
        return;

    memcpy(packet.data, in, sizeof(*in));
    queue_cfg_packet(&packet, state);

    packet.type = MONITOR_MSG;
    memcpy(packet.data, out, sizeof(*out));
    queue_cfg_packet(&packet, state);
}

static void capture(device_t *state, const input_state_t *in) {
    static const input_state_t nothing = {0};
    const bool is_empty                = memcmp(in, &nothing, sizeof(nothing)) == 0;
    uart_packet_t packet               = {.type = CAPTURE_MSG};

    /* Just mouse movement, or something held since before we started */
    if (memcmp(in, &state->remap.seen, sizeof(*in)) == 0 || (is_empty && !state->remap.captured))
        return;

    memcpy(packet.data, in, sizeof(*in));
    queue_cfg_packet(&packet, state);

    /* Everything released, we are done */
    state->remap.captured  = !is_empty;
    state->remap.capturing = !is_empty;
}

/* ==================================================== *
 * Wheel. Each direction is a key, which nobody releases:
 * a notch is just a tap, and tilting it to the sides is
 * held while the mouse keeps on repeating it.
 * ==================================================== */

#define WHEEL_NOTCH_US  (12 * 1000)
#define WHEEL_TILT_US   (150 * 1000)
#define WHEEL_DELAY_US  (300 * 1000) /* Holding something remapped to the wheel keeps on scrolling */
#define WHEEL_REPEAT_US (80 * 1000)

#define INERTIA_DISTANCE 3000 /* Moving the cursor this far stops it, 32767 is the whole display */

#define WHEEL_BIT(key)   (1 << ((key) - WHEEL_UP))
#define WHEEL_VERTICAL   (WHEEL_BIT(WHEEL_UP) | WHEEL_BIT(WHEEL_DOWN))
#define WHEEL_HORIZONTAL (WHEEL_BIT(WHEEL_LEFT) | WHEEL_BIT(WHEEL_RIGHT))

static bool is_time(uint32_t when) {
    return (int32_t)(time_us_32() - when) >= 0;
}

static uint8_t get_wheel(const mouse_report_t *report) {
    uint8_t wheel = 0;

    if (report->wheel)
        wheel |= report->wheel > 0 ? WHEEL_BIT(WHEEL_UP) : WHEEL_BIT(WHEEL_DOWN);

    if (report->pan)
        wheel |= report->pan < 0 ? WHEEL_BIT(WHEEL_LEFT) : WHEEL_BIT(WHEEL_RIGHT);

    return wheel;
}

/* Take the wheel out of the keys, a keyboard report can't have it */
static uint8_t extract_wheel(input_state_t *out) {
    uint8_t keys[KEYMAP_REPORT_KEYS] = {0}, wheel = 0;

    for (int i = 0, count = 0; i < KEYMAP_REPORT_KEYS; i++) {
        if (out->keys[i] >= WHEEL_UP)
            wheel |= WHEEL_BIT(out->keys[i]);
        else if (out->keys[i])
            keys[count++] = out->keys[i];
    }

    if (wheel)
        memcpy(out->keys, keys, sizeof(keys));

    return wheel;
}

/* ==================================================== *
 * Remapping
 * ==================================================== */

/* Everything held right now, including the wheel */
static input_state_t get_input(device_t *state) {
    input_state_t in = state->remap.held;

    for (int i = 0; i < WHEEL_COUNT; i++) {
        uint8_t *slot = memchr(in.keys, 0, sizeof(in.keys));

        if (slot && (state->remap.wheel_held & (1 << i)))
            *slot = WHEEL_UP + i;
    }

    return in;
}

/* What should our computer think is held down? */
static input_state_t get_output(device_t *state) {
    const input_state_t in = get_input(state);
    input_state_t out      = in;

    /* The keymap might have been saved on the other core */
    if (state->remap.keymap_changed)
        reset_engine(state);

    if (remap_capturing(state)) {
        capture(state, &in);

        /* Keep it from the computer, e.g. capturing Cmd+Q shouldn't close the browser */
        memset(&out, 0, sizeof(out));
    } else if (state->keymap_active)
        keymap_apply(&state->keymap, &state->remap.engine, 1 << BOARD_ROLE, &in, &out);

    if (remap_monitoring(state))
        monitor(state, &in, &out);

    state->remap.seen = in;
    return out;
}

static void send_keys(device_t *state, const input_state_t *out) {
    hid_keyboard_report_t report = {.modifier = out->modifiers};

    memcpy(report.keycode, out->keys, sizeof(report.keycode));
    memcpy(state->remap.sent.keys, out->keys, sizeof(out->keys));
    state->remap.sent.modifiers = out->modifiers;

    queue_kbd_report(&report, state);
}

/* Change the mouse buttons or scroll, without moving the cursor */
static void send_mouse(device_t *state, uint8_t buttons, uint8_t wheel) {
    mouse_report_t report = {
        .buttons = buttons,
        .mode    = RELATIVE,
        .wheel   = !!(wheel & WHEEL_BIT(WHEEL_UP)) - !!(wheel & WHEEL_BIT(WHEEL_DOWN)),
        .pan     = !!(wheel & WHEEL_BIT(WHEEL_RIGHT)) - !!(wheel & WHEEL_BIT(WHEEL_LEFT)),
    };

    if (!state->gaming_mode) {
        /* It has to be the same kind of report the mouse uses, but it needs the position of the
           cursor. Without it, the button waits until the mouse moves. */
        if (!state->remap.position_known)
            return;

        report.x    = state->remap.x;
        report.y    = state->remap.y;
        report.mode = ABSOLUTE;
    }

    state->remap.sent.buttons = buttons;
    queue_mouse_report(&report, state);
}

/* Something changed, tell our computer. If it was the mouse, we have a report to send as well. */
static void update_host(device_t *state, bool from_keyboard, mouse_report_t *report) {
    input_state_t out   = get_output(state);
    const uint8_t wheel = extract_wheel(&out);

    /* Keys go first, so they are already there when the button is pressed */
    if (from_keyboard || out.modifiers != state->remap.sent.modifiers
        || memcmp(out.keys, state->remap.sent.keys, sizeof(out.keys)) != 0)
        send_keys(state, &out);

    if (report) {
        /* Only if nobody else is using it */
        if (state->remap.wheel_held & ~wheel & WHEEL_VERTICAL)
            report->wheel = 0;

        if (state->remap.wheel_held & ~wheel & WHEEL_HORIZONTAL)
            report->pan = 0;

        report->buttons           = out.buttons;
        state->remap.sent.buttons = out.buttons;
        queue_mouse_report(report, state);
    } else if (out.buttons != state->remap.sent.buttons)
        send_mouse(state, out.buttons, 0);

    /* The rest of the directions come from a remap */
    const uint8_t remapped = wheel & ~state->remap.wheel_held;

    if (remapped & ~state->remap.wheel_sent) {
        send_mouse(state, out.buttons, remapped);
        state->remap.wheel_next = time_us_32() + WHEEL_DELAY_US;
    }

    state->remap.wheel_sent = remapped;
}

/* Keys held on all keyboards, on their way to our computer */
void send_keyboard_to_host(device_t *state, const hid_keyboard_report_t *report) {
    /* E.g. holding Ctrl or Cmd while scrolling zooms on many programs */
    if (report->modifier != state->remap.held.modifiers
        || memcmp(report->keycode, state->remap.held.keys, sizeof(report->keycode)) != 0)
        inertia_stop(&state->remap.inertia);

    state->remap.held.modifiers = report->modifier;
    memcpy(state->remap.held.keys, report->keycode, sizeof(report->keycode));

    update_host(state, true, NULL);
}

static void release_wheel(device_t *state, uint8_t directions) {
    if (!(state->remap.wheel_held & directions))
        return;

    state->remap.wheel_held &= ~directions;
    update_host(state, false, NULL);
}

/* Only what our computer gets as scrolling counts, not what a remap turned into something else */
static void update_inertia(device_t *state, const mouse_report_t *report) {
    remap_state_t *remap = &state->remap;

    if (state->gaming_mode || remap_capturing(state)) {
        inertia_stop(&remap->inertia);
    } else if (report->wheel) {
        inertia_wheel(&remap->inertia, report->wheel, &state->config.inertia, time_us_32());
        remap->wheel_x = report->x;
        remap->wheel_y = report->y;
    } else if (abs(report->x - remap->wheel_x) > INERTIA_DISTANCE
               || abs(report->y - remap->wheel_y) > INERTIA_DISTANCE)
        inertia_stop(&remap->inertia);
}

/* Mouse report on its way to our computer */
void send_mouse_to_host(device_t *state, const mouse_report_t *original) {
    mouse_report_t report = *original;
    const uint8_t wheel   = get_wheel(&report);
    const bool is_mac     = state->config.output[BOARD_ROLE].os == MACOS;

    /* These only push the cursor to another display and say nothing about the buttons */
    if (report.mode == RELATIVE && !state->gaming_mode && (state->layout_active || is_mac)) {
        inertia_stop(&state->remap.inertia);
        queue_mouse_report(&report, state);
        return;
    }

    report.buttons = inertia_buttons(&state->remap.inertia, report.buttons, &state->config.inertia);

    if (report.mode == ABSOLUTE) {
        state->remap.x              = report.x;
        state->remap.y              = report.y;
        state->remap.position_known = true;
    }

    if (state->remap.keymap_changed)
        reset_engine(state);

    if (wheel && (remap_capturing(state) || (state->keymap_active && state->remap.engine.uses_wheel))) {
        /* Another notch is another tap, and it can't go both ways */
        if (wheel & WHEEL_VERTICAL)
            release_wheel(state, WHEEL_VERTICAL);

        if (wheel & WHEEL_HORIZONTAL)
            release_wheel(state, WHEEL_HORIZONTAL & ~wheel);

        state->remap.wheel_held |= wheel;

        if (wheel & WHEEL_VERTICAL)
            state->remap.wheel_until[0] = time_us_32() + WHEEL_NOTCH_US;

        if (wheel & WHEEL_HORIZONTAL)
            state->remap.wheel_until[1] = time_us_32() + WHEEL_TILT_US;
    }

    state->remap.held.buttons = report.buttons;
    update_host(state, false, &report);
    update_inertia(state, &report);
}

/* Nobody tells us when the wheel stops */
void remap_task(device_t *state) {
    const int8_t notch = inertia_step(&state->remap.inertia, &state->config.inertia, time_us_32());

    if (notch)
        send_mouse(state, state->remap.sent.buttons, WHEEL_BIT(notch > 0 ? WHEEL_UP : WHEEL_DOWN));

    if ((state->remap.wheel_held & WHEEL_VERTICAL) && is_time(state->remap.wheel_until[0]))
        release_wheel(state, WHEEL_VERTICAL);

    if ((state->remap.wheel_held & WHEEL_HORIZONTAL) && is_time(state->remap.wheel_until[1]))
        release_wheel(state, WHEEL_HORIZONTAL);

    if (state->remap.wheel_sent && is_time(state->remap.wheel_next)) {
        send_mouse(state, state->remap.sent.buttons, state->remap.wheel_sent);
        state->remap.wheel_next = time_us_32() + WHEEL_REPEAT_US;
    }
}

/* All keys have been released, probably because we are switching outputs. Buttons too, or
   they would remain pressed on this computer. */
void remap_release(device_t *state) {
    if (state->remap.sent.buttons)
        send_mouse(state, 0, 0);

    state->remap.wheel_held = 0;
    state->remap.wheel_sent = 0;
    inertia_stop(&state->remap.inertia);
    memset(&state->remap.held, 0, sizeof(state->remap.held));
    memset(&state->remap.sent, 0, sizeof(state->remap.sent));
    reset_engine(state);
}
