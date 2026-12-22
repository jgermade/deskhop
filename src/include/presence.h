/*
 * This file is part of DeskHopper, based on DeskHop (https://github.com/hrvach/deskhop).
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, version 3.
 *
 * See the file LICENSE for the full license text.
 */

/* Is the other computer there? The boards tell each other with every heartbeat, see presence.c.
   The cursor doesn't cross to one that is asleep or off: pushing against the border wakes it up. */
#pragma once

enum host_state_e {
    HOST_UNKNOWN = 0, // Older versions don't say
    HOST_AWAKE   = 1,
    HOST_ASLEEP  = 2, // Or off, with power on its USB ports: it looks the same
    HOST_OFF     = 3, // Or unplugged
};

#define HOST_MAGIC     0xD500 // Older versions send zero
#define HOST_WAKE      0x0010 // Please wake your computer up
#define HOST_SILENT_US 2500000 // Without a heartbeat for this long, the other board has no power

static inline bool other_board_silent(const device_t *state) {
    return state->other_seen_at && time_us_64() - state->other_seen_at > HOST_SILENT_US;
}

static inline enum host_state_e other_host(const device_t *state) {
    return other_board_silent(state) ? HOST_OFF : (enum host_state_e)state->other_host;
}

/* Can the cursor go to that computer? The board with the mouse decides, and it might be its own
   computer the one that is gone. If it can't, we'll try to wake it up. */
static inline bool can_cross_to(device_t *state, uint8_t output) {
    const bool is_ours           = output == BOARD_ROLE;
    const enum host_state_e host = is_ours ? (enum host_state_e)state->host_now : other_host(state);

    if (host != HOST_ASLEEP && host != HOST_OFF)
        return true;

    if (is_ours)
        state->wake_ours = true;
    else
        state->wake_other = true;

    return false;
}
