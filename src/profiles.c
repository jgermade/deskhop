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

/* Several display layouts, to change all at once when a display moves to the other computer (HDMI
   switches, displays with two inputs). Both boards have all of them, and use the same one. */

#include "main.h"

static bool is_stored(device_t *state, uint8_t profile) {
    return state->profiles_stored >> profile & 1;
}

/* Changing profiles doesn't move the cursor, so it's still on the same monitor if there is one with
   the same name. Otherwise, or if we were asked to start over, the main one is the best guess. */
static void use_profile(device_t *state, bool start_over) {
    const layout_t *layout = &state->profiles[state->config.profile];
    uint8_t monitors[NUM_SCREENS];

    for (int i = 0; i < NUM_SCREENS; i++) {
        int same = -1;

        if (state->layout_active && !start_over)
            same = layout_same_monitor(&state->layout, state->current_monitor[i], layout);

        monitors[i] = same >= 0 ? same : layout_main_monitor(layout, i);
    }

    /* The mouse might be processed on the other core, don't let it see half a layout */
    state->layout_active = false;
    __dmb();
    memcpy(&state->layout, layout, sizeof(layout_t));
    memcpy(state->current_monitor, monitors, sizeof(monitors));
    state->monitor_known = 0;
    __dmb();
    state->layout_active = is_stored(state, state->config.profile);
}

/* If the one in use is not there, use the first one there is */
static void find_profile(device_t *state) {
    if (state->config.profile >= LAYOUT_PROFILES)
        state->config.profile = 0;

    if (is_stored(state, state->config.profile))
        return;

    for (int i = LAYOUT_PROFILES - 1; i >= 0; i--)
        if (is_stored(state, i))
            state->config.profile = i;
}

static enum block_status_e keep_layout(device_t *state, uint8_t profile, const layout_t *layout) {
    enum block_status_e status = layout_validate(layout);

    if (status != BLOCK_OK && status != BLOCK_EMPTY)
        return status;

    if (state->config.profile == profile)
        state->layout_active = false;

    memcpy(&state->profiles[profile], layout, sizeof(layout_t));

    if (status == BLOCK_OK)
        state->profiles_stored |= 1 << profile;
    else
        state->profiles_stored &= ~(1 << profile);

    return status;
}

void load_layouts(device_t *state) {
    state->profiles_stored = 0;

    for (int i = 0; i < LAYOUT_PROFILES; i++)
        keep_layout(state, i, ADDR_PROFILE(i));

    find_profile(state);
    use_profile(state, true);
}

/* Store a layout if it's valid, and use it if that's the profile in use. Otherwise leave
   everything as it was. */
enum block_status_e apply_layout(device_t *state, uint8_t profile, const layout_t *layout) {
    const uint8_t previous = state->config.profile;
    const bool was_active  = state->layout_active;

    if (profile >= LAYOUT_PROFILES)
        return BLOCK_BAD_CONTENTS;

    enum block_status_e status = keep_layout(state, profile, layout);

    if (status != BLOCK_OK && status != BLOCK_EMPTY)
        return status;

    find_profile(state);

    if (profile == previous || state->config.profile != previous) {
        state->layout_active = was_active; /* So it can tell which monitor the cursor is on */
        use_profile(state, false);
    }

    return status;
}

void forget_layouts(device_t *state) {
    state->layout_active   = false;
    state->profiles_stored = 0;
}

/* Tell the config page, if there is one, which profile is in use */
static void send_profile(device_t *state) {
    uart_packet_t packet = {.type = PROFILE_MSG, .data = {state->config.profile, state->profiles_stored}};

    if (is_config_open(state))
        queue_cfg_packet(&packet, state);
}

/* Returns false if there is nothing in it. Choosing the one in use again starts over with the
   cursor on the main monitor, in case we lost track of it. */
static bool select_profile(device_t *state, uint8_t profile) {
    if (profile >= LAYOUT_PROFILES || !is_stored(state, profile))
        return false;

    const bool start_over = profile == state->config.profile;
    state->config.profile = profile;
    use_profile(state, start_over);

    if (!start_over)
        save_config(state);

    send_profile(state);
    return true;
}

/* Left Ctrl + Left Shift + 1, 2, 3 or 4 */
void profile_hotkey_handler(device_t *state, hid_keyboard_report_t *report) {
    for (int i = 0; i < LAYOUT_PROFILES; i++) {
        if (!key_in_report(HID_KEY_1 + i, report))
            continue;

        send_value(i, PROFILE_MSG);

        if (select_profile(state, i))
            blink_led(state);
        return;
    }
}

/* Chosen on the other board, or on the config page */
void handle_profile_msg(uart_packet_t *packet, device_t *state) {
    select_profile(state, packet->data[0]);
}
