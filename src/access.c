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

/* Who may use the config page. In config mode, whoever is at this computer. Otherwise the page has
   to ask, and somebody holds both Shift keys to say yes. No program can do that: only the keyboard
   plugged into the boards counts, and only while it is typing on this computer. */

#include "main.h"

bool is_config_open(device_t *state) {
    return state->config_mode_active || state->access.open;
}

static void send_access(device_t *state, bool open) {
    uart_packet_t packet = {.type = ACCESS_MSG, .data = {open}};
    queue_cfg_packet(&packet, state);
}

static void open_access(device_t *state) {
    hid_keyboard_report_t *remote = &state->remote_kbd_state;

    state->access.waiting   = false;
    state->access.unsaved   = false;
    state->access.last_used = time_us_32();

    /* The page calls each output after what is plugged into its board */
    state->has_keyboard = (remote->modifier & ACCESS_KEYS) != ACCESS_KEYS;
    state->access.open  = true;

    send_access(state, true);
    blink_led(state);
}

void close_access(device_t *state) {
    state->access.waiting = false;
    cancel_update(state);

    if (!state->access.open)
        return;

    send_access(state, false);
    state->access.open = false;
    remap_start_capture(state, false);

    /* Same as when leaving config mode: what wasn't saved is lost, on both boards */
    if (state->access.unsaved) {
        load_config(state);
        send_value(0, ACCESS_MSG);
    }
}

/* The page on the other computer was closed without saving */
void handle_access_msg(uart_packet_t *packet, device_t *state) {
    if (!is_updating(state))
        load_config(state);
}

/* Everything our computer sends goes through here first. Returns true if it can be processed. */
bool check_access(device_t *state, const uart_packet_t *packet) {
    if (packet->type == ACCESS_MSG) {
        if (!verify_checksum(packet))
            return false;

        state->config_page_seen = true;

        if (!packet->data[0]) {
            close_access(state);
        } else if (is_config_open(state)) {
            state->access.last_used = time_us_32();
            reset_config_timer(state);
            send_access(state, true);
        } else {
            state->access.requested_at = time_us_32();

            if (!state->access.waiting)
                state->access.held = false;
            state->access.waiting = true;
        }
        return false;
    }

    /* Only certain packet types are accepted */
    if (!is_config_open(state) || !validate_packet(packet))
        return false;

    if (packet->type == SET_VAL_MSG)
        state->access.unsaved = true;
    else if (packet->type == SAVE_CONFIG_MSG || packet->type == SAVE_BLOCK_MSG || packet->type == WIPE_CONFIG_MSG)
        state->access.unsaved = false;

    state->config_page_seen = true;
    state->access.last_used = time_us_32();
    return true;
}

/* Both Shift keys and nothing else, typing on this computer. These are the actual keys, before
   remapping them. */
static bool is_confirming(device_t *state) {
    hid_keyboard_report_t report;

    if (state->active_output != BOARD_ROLE)
        return false;

    combine_kbd_states(state, &report);

    for (int i = 0; i < KEYS_IN_USB_REPORT; i++)
        if (report.keycode[i])
            return false;

    return report.modifier == ACCESS_KEYS;
}

/* Have they been held for long enough? */
bool is_confirmed(device_t *state) {
    if (!is_confirming(state)) {
        state->access.held = false;
        return false;
    }

    if (!state->access.held) {
        state->access.held       = true;
        state->access.held_since = time_us_32();
    }

    return time_us_32() - state->access.held_since >= ACCESS_HOLD_US;
}

void access_task(device_t *state) {
    const uint32_t now = time_us_32();

    if (state->access.open && now - state->access.last_used > CONFIG_MODE_TIMEOUT)
        close_access(state);

    if (!state->access.waiting)
        return;

    if (now - state->access.requested_at > ACCESS_REQUEST_US) {
        state->access.waiting = false;
        return;
    }

    if (is_confirmed(state))
        open_access(state);
}
