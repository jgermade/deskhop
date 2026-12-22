/*
 * This file is part of DeskHopper, based on DeskHop (https://github.com/hrvach/deskhop).
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, version 3.
 *
 * See the file LICENSE for the full license text.
 */

#include "main.h"
#include "presence.h"

#define OFF_FOR_US  1500000 /* Before taking the cursor away from a computer that is off */
#define WAKE_REPEAT 1000000
#define NO_FRAMES_US   200000
#define WAKE_FAILED_US 5000000
#define SETTLE_US   5000000 /* After starting, both computers need time to find their boards */

/* A computer that is on sends a frame every millisecond. TinyUSB can't tell when it's gone if the
   board gets its power from somewhere else: VBUS detection is forced, see dcd_rp2040.c. Without
   frames it's asleep or gone, which looks the same until somebody tries to wake it up. */
static void update_our_host(device_t *state) {
    const uint64_t now   = time_us_64();
    const uint16_t frame = usb_frame_number();

    if (frame != state->usb_frame) {
        state->usb_frame   = frame;
        state->frame_at    = now;
        state->wake_try_at = 0;
    }

    if (!tud_mounted()) {
        state->host_now = HOST_OFF;
    } else if (now - state->frame_at < NO_FRAMES_US) {
        state->host_now = HOST_AWAKE;
    } else {
        /* Using the mouse or the keyboard should wake it up, see process_mouse_queue_task */
        if (!state->wake_try_at && state->active_output == BOARD_ROLE
            && state->last_activity[BOARD_ROLE] > state->frame_at + NO_FRAMES_US)
            state->wake_try_at = now;

        state->host_now = state->wake_try_at && now - state->wake_try_at > WAKE_FAILED_US ? HOST_OFF : HOST_ASLEEP;
    }
}

/* Every second, see heartbeat_output_task, and right away when something changes */
void send_heartbeat(device_t *state, bool wake) {
    state->host_sent = state->host_now;

    uart_packet_t packet = {
        .type = HEARTBEAT_MSG,
        .data16 = {
            [0] = state->_running_fw.version,
            [1] = config_mode_seconds_left(state),
            [2] = state->active_output,
            [3] = HOST_MAGIC | state->host_sent | (wake ? HOST_WAKE : 0),
        },
    };

    queue_try_add(&state->uart_tx_queue, &packet);
}

void handle_host_state(device_t *state, uint16_t value) {
    state->other_host   = (value & 0xFF00) == HOST_MAGIC ? value & 0x0F : HOST_UNKNOWN;
    state->other_seen_at = time_us_64();

    if ((value & 0xFF00) == HOST_MAGIC && (value & HOST_WAKE))
        state->wake_ours = true;
}

/* On core1, with the mouse */
void presence_task(device_t *state) {
    const uint32_t now = time_us_32();

    update_our_host(state);

    /* For the config page */
    state->other_host_now = other_host(state);

    if (other_board_silent(state))
        state->other_version = 0;

    if (state->fw.upgrade_in_progress)
        return;

    /* The cursor pushed against the border of a computer that is asleep */
    const bool wake = state->wake_other && now - state->wake_sent_at > WAKE_REPEAT;
    state->wake_other = false;

    if (wake)
        state->wake_sent_at = now;

    if (wake || state->host_now != state->host_sent)
        send_heartbeat(state, wake);

    /* The computer we are using is gone, for example it was shut down: go to ours. The other
       board does the same, so each one only looks after its own. */
    if (other_host(state) != HOST_OFF)
        state->took_cursor = false;

    if (state->active_output == BOARD_ROLE || other_host(state) != HOST_OFF || state->host_now != HOST_AWAKE) {
        state->other_off_since = now;
        return;
    }

    /* Only once: going back there with the hotkey is up to the user */
    if (now - state->other_off_since > OFF_FOR_US && time_us_64() > SETTLE_US && !state->took_cursor
        && !state->switch_lock && !state->gaming_mode) {
        state->took_cursor = true;
        set_active_output(state, BOARD_ROLE);
    }
}

/* On core0, with the USB device */
void wake_host_task(device_t *state) {
    if (!state->wake_ours || time_us_64() - state->woken_at < WAKE_REPEAT)
        return;

    state->wake_ours = false;
    state->woken_at  = time_us_64();

    if (tud_suspended())
        tud_remote_wakeup();
}
