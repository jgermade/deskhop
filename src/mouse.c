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

#include "main.h"
#include "presence.h"
#include <math.h>

#define MACOS_SWITCH_MOVE_X 10
#define MACOS_SWITCH_MOVE_COUNT 5
#define ACCEL_POINTS 7

uint16_t get_jump_threshold(output_t *output, enum screen_pos_e direction) {
    const uint16_t NO_JUMP_THRESHOLD = 0;

    /* If on non-main local screen, every possible switch is local */
    if (output->screen_index > 1)
        return NO_JUMP_THRESHOLD;

    /* If on main screen but going away from the border, switch is local */
    if (output->pos == direction && output->screen_index == 1)
        return NO_JUMP_THRESHOLD;

    /* ... in all other cases, switch is non-local (jump to another pc) */
    return global_state.config.jump_threshold;
}

/* Check if our upcoming mouse movement would result in having to switch outputs */
enum screen_pos_e is_screen_switch_needed(output_t *output, int position, int offset) {
    enum screen_pos_e direction = (offset < 0) ? LEFT : RIGHT;

    /* No position offset implies no switch needed. */
    if (offset == 0)
        return NONE;

    /* Local switches (virtual desktop changes) have no gap, only cross-output jumps use threshold */
    uint16_t threshold = get_jump_threshold(output, direction);

    if (position + offset < MIN_SCREEN_COORD - threshold)
        return LEFT;

    if (position + offset > MAX_SCREEN_COORD + threshold)
        return RIGHT;

    return NONE;
}

/* Move mouse coordinate 'position' by 'offset', but don't fall off the screen */
int32_t move_and_keep_on_screen(int position, int offset) {
    /* Lowest we can go is 0 */
    if (position + offset < MIN_SCREEN_COORD)
        return MIN_SCREEN_COORD;

    /* Highest we can go is MAX_SCREEN_COORD */
    else if (position + offset > MAX_SCREEN_COORD)
        return MAX_SCREEN_COORD;

    /* We're still on screen, all good */
    return position + offset;
}

/* Implement basic mouse acceleration based on actual 2D movement magnitude.
   Returns the acceleration factor to apply to both x and y components. */
float calculate_mouse_acceleration_factor(int32_t offset_x, int32_t offset_y) {
    const struct curve {
        int value;
        float factor;
    } acceleration[ACCEL_POINTS] = {
                   // 4 |                                        *
        {2, 1},    //   |                                  *
        {5, 1.1},  // 3 |
        {15, 1.4}, //   |                       *
        {30, 1.9}, // 2 |                *
        {45, 2.6}, //   |        *
        {60, 3.4}, // 1 |  *
        {70, 4.0}, //    -------------------------------------------
    };             //        10    20    30    40    50    60    70

    if (offset_x == 0 && offset_y == 0)
        return 1.0;

    if (!global_state.config.enable_acceleration)
        return 1.0;

    // Calculate the 2D movement magnitude
    const float movement_magnitude = sqrtf((float)(offset_x * offset_x) + (float)(offset_y * offset_y));

    if (movement_magnitude <= acceleration[0].value)
        return acceleration[0].factor;

    if (movement_magnitude >= acceleration[ACCEL_POINTS-1].value)
        return acceleration[ACCEL_POINTS-1].factor;

    const struct curve *lower = NULL;
    const struct curve *upper = NULL;

    for (int i = 0; i < ACCEL_POINTS-1; i++) {
        if (movement_magnitude < acceleration[i + 1].value) {
            lower = &acceleration[i];
            upper = &acceleration[i + 1];
            break;
        }
    }

    // Should never happen, but just in case
    if (lower == NULL || upper == NULL)
        return 1.0;

    const float interpolation_pos = (movement_magnitude - lower->value) /
                                  (upper->value - lower->value);

    return lower->factor + interpolation_pos * (upper->factor - lower->factor);
}

/* Convert mouse movement to screen coordinates, applying speed and acceleration */
static void calculate_offsets(device_t *state, mouse_values_t *values, int *offset_x, int *offset_y) {
    output_t *current    = &state->config.output[state->active_output];
    uint8_t reduce_speed = 0;

    /* Check if we are configured to move slowly */
    if (state->mouse_zoom)
        reduce_speed = MOUSE_ZOOM_SCALING_FACTOR;

    /* Calculate movement */
    float acceleration_factor = calculate_mouse_acceleration_factor(values->move_x, values->move_y);
    *offset_x = round(values->move_x * acceleration_factor * (current->speed_x >> reduce_speed));
    *offset_y = round(values->move_y * acceleration_factor * (current->speed_y >> reduce_speed));
}

/* Returns LEFT if need to jump left, RIGHT if right, NONE otherwise */
enum screen_pos_e update_mouse_position(device_t *state, mouse_values_t *values) {
    output_t *current = &state->config.output[state->active_output];
    int offset_x, offset_y;

    calculate_offsets(state, values, &offset_x, &offset_y);

    /* Determine if our upcoming movement would stay within the screen */
    enum screen_pos_e switch_direction = is_screen_switch_needed(current, state->pointer_x, offset_x);

    /* Update movement */
    state->pointer_x = move_and_keep_on_screen(state->pointer_x, offset_x);
    state->pointer_y = move_and_keep_on_screen(state->pointer_y, offset_y);

    /* Update buttons state */
    state->mouse_buttons = values->buttons;

    return switch_direction;
}

/* If we are active output, queue packet to mouse queue, else send them through UART */
void output_mouse_report(mouse_report_t *report, device_t *state) {
    if (CURRENT_BOARD_IS_ACTIVE_OUTPUT) {
        send_mouse_to_host(state, report);
        state->last_activity[BOARD_ROLE] = time_us_64();
    } else {
        queue_packet((uint8_t *)report, MOUSE_REPORT_MSG, MOUSE_REPORT_LENGTH);
    }
}

/* Calculate and return Y coordinate when moving from screen out_from to screen out_to */
int16_t scale_y_coordinate(int screen_from, int screen_to, device_t *state) {
    output_t *from = &state->config.output[screen_from];
    output_t *to   = &state->config.output[screen_to];

    int size_to   = to->border.bottom - to->border.top;
    int size_from = from->border.bottom - from->border.top;

    /* If sizes match, there is nothing to do */
    if (size_from == size_to)
        return state->pointer_y;

    /* Moving from smaller ==> bigger screen
       y_a = top + (((bottom - top) * y_b) / HEIGHT) */

    if (size_from > size_to) {
        return to->border.top + ((size_to * state->pointer_y) / MAX_SCREEN_COORD);
    }

    /* Moving from bigger ==> smaller screen
       y_b = ((y_a - top) * HEIGHT) / (bottom - top) */

    if (state->pointer_y < from->border.top)
        return MIN_SCREEN_COORD;

    if (state->pointer_y > from->border.bottom)
        return MAX_SCREEN_COORD;

    return ((state->pointer_y - from->border.top) * MAX_SCREEN_COORD) / size_from;
}

static void park_pointer(device_t *state) {
    uint8_t *mouse_park_pos = &state->config.output[state->active_output].mouse_park_pos;

    int16_t mouse_y = (*mouse_park_pos == 0) ? MIN_SCREEN_COORD : /* Top */
                      (*mouse_park_pos == 1) ? MAX_SCREEN_COORD : /* Bottom */
                                               state->pointer_y;  /* Previous */

    mouse_report_t hidden_pointer = {.y = mouse_y, .x = MAX_SCREEN_COORD};

    output_mouse_report(&hidden_pointer, state);
}

void switch_to_another_pc(
    device_t *state, output_t *output, int output_to, int direction) {
    park_pointer(state);
    set_active_output(state, output_to);
    state->pointer_x = (direction == LEFT) ? MAX_SCREEN_COORD : MIN_SCREEN_COORD;
    state->pointer_y = scale_y_coordinate(output->number, 1 - output->number, state);
}

void switch_virtual_desktop_macos(device_t *state, int direction) {
    /*
     * Fix for MACOS: Before sending new absolute report setting X to 0:
     * 1. Move the cursor to the edge of the screen directly in the middle to handle screens
     *    of different heights
     * 2. Send relative mouse movement one or two pixels in the direction of movement to get
     *    the cursor onto the next screen
     */
    mouse_report_t edge_position = {
        .x = (direction == LEFT) ? MIN_SCREEN_COORD : MAX_SCREEN_COORD,
        .y = MAX_SCREEN_COORD / 2,
        .mode = ABSOLUTE,
        .buttons = state->mouse_buttons,
    };

    uint16_t move = (direction == LEFT) ? -MACOS_SWITCH_MOVE_X : MACOS_SWITCH_MOVE_X;
    mouse_report_t move_relative_one = {
        .x = move,
        .mode = RELATIVE,
        /* Force buttons to 0 for relative movement to avoid duplicating the button 
           press state, which would leave the relative HID mouse permanently stuck 
           down if the user is dragging an item while switching desktops. */
        .buttons = 0,
    };

    output_mouse_report(&edge_position, state);

    /* Once doesn't seem reliable enough, do it a few times */
    for (int i = 0; i < MACOS_SWITCH_MOVE_COUNT; i++)
        output_mouse_report(&move_relative_one, state);
}

void switch_virtual_desktop(device_t *state, output_t *output, int new_index, int direction) {
    switch (output->os) {
        case MACOS:
            switch_virtual_desktop_macos(state, direction);
            break;

        case WINDOWS:
            /* TODO: Switch to relative-only if index > 1, but keep tabs to switch back */
            state->relative_mouse = (new_index > 1);
            break;

        case LINUX:
        case ANDROID:
        case OTHER:
            /* Linux should treat all desktops as a single virtual screen, so you should leave
            screen_count at 1 and it should just work */
            break;
    }

    state->pointer_x       = (direction == RIGHT) ? MIN_SCREEN_COORD : MAX_SCREEN_COORD;
    output->screen_index = new_index;
}

/*                               BORDER
                                   |
       .---------.    .---------.  |  .---------.    .---------.    .---------.
      ||    B2   ||  ||    B1   || | ||    A1   ||  ||    A2   ||  ||    A3   ||   (output, index)
      ||  extra  ||  ||   main  || | ||   main  ||  ||  extra  ||  ||  extra  ||   (main or extra)
       '---------'    '---------'  |  '---------'    '---------'    '---------'
          )___(          )___(     |     )___(          )___(          )___(
*/
void do_screen_switch(device_t *state, int direction) {
    output_t *output = &state->config.output[state->active_output];

    /* No switching allowed if explicitly disabled or in gaming mode */
    if (state->switch_lock || state->gaming_mode)
        return;

    /* We want to jump in the direction of the other computer */
    if (output->pos != direction) {
        if (output->screen_index == 1) { /* We are at the border -> switch outputs */
            /* No switching allowed if mouse button is held. Should only apply to the border! */
            if (state->mouse_buttons)
                return;

            /* Asleep or off, it would be lost there */
            if (!can_cross_to(state, 1 - state->active_output))
                return;

            switch_to_another_pc(state, output, 1 - state->active_output, direction);
        }
        /* If here, this output has multiple desktops and we are not on the main one */
        else
            switch_virtual_desktop(state, output, output->screen_index - 1, direction);
    }

    /* We want to jump away from the other computer, only possible if there is another screen to jump to */
    else if (output->screen_index < output->screen_count)
        switch_virtual_desktop(state, output, output->screen_index + 1, direction);
}

/* ==================================================== *
 * Display layout: any number of monitors, in any position
 *
 * MacOS spreads the absolute range over the monitor the cursor is on. To get to another one
 * we go to the border they share, push the cursor over it using relative movement, and then
 * continue with absolute coordinates, which now refer to the new monitor.
 * ==================================================== */

#define LAYOUT_NUDGE       10   /* Relative movement used to push the cursor over a border */
#define LAYOUT_NUDGE_COUNT 3
#define LAYOUT_SETTLE_US   5000 /* See process_mouse_queue_task */

/* Mouse speed settings refer to a monitor of this size, others are adjusted to feel the same */
#define LAYOUT_REFERENCE_W 1920
#define LAYOUT_REFERENCE_H 1080

mouse_report_t create_mouse_report(device_t *, mouse_values_t *);

static inline bool is_vertical(enum layout_side_e side) {
    return side == SIDE_LEFT || side == SIDE_RIGHT;
}

static inline enum layout_side_e opposite_side(enum layout_side_e side) {
    return side ^ 1;
}

/* Put the pointer on one of the sides of the current monitor */
static void set_pointer_on_side(device_t *state, enum layout_side_e side, int16_t pos) {
    const int16_t edge = (side == SIDE_LEFT || side == SIDE_TOP) ? MIN_SCREEN_COORD : MAX_SCREEN_COORD;

    state->pointer_x = is_vertical(side) ? edge : pos;
    state->pointer_y = is_vertical(side) ? pos : edge;
}

static void send_pointer(device_t *state) {
    mouse_report_t report = {
        .x       = state->pointer_x,
        .y       = state->pointer_y,
        .mode    = ABSOLUTE,
        .buttons = state->mouse_buttons,
    };
    output_mouse_report(&report, state);
}

static void send_nudge(device_t *state, enum layout_side_e side) {
    const int16_t move = (side == SIDE_LEFT || side == SIDE_TOP) ? -LAYOUT_NUDGE : LAYOUT_NUDGE;

    /* Buttons stay at 0, same as in switch_virtual_desktop_macos */
    mouse_report_t nudge = {
        .x    = is_vertical(side) ? move : 0,
        .y    = is_vertical(side) ? 0 : move,
        .mode = RELATIVE,
    };

    for (int i = 0; i < LAYOUT_NUDGE_COUNT; i++)
        output_mouse_report(&nudge, state);
}

/* Go to another monitor of the same computer */
static void cross_local(device_t *state, enum layout_side_e side, layout_target_t *target) {
    set_pointer_on_side(state, side, target->exit_pos);
    send_pointer(state);
    send_nudge(state, side);

    state->current_monitor[state->active_output] = target->monitor;
    set_pointer_on_side(state, opposite_side(side), target->pos);
}

/* The cursor of the active output has to end up on this monitor, wherever it is now */
static void bring_cursor_to(device_t *state, int monitor) {
    const layout_t *layout = &state->layout;
    uint8_t *current       = &state->current_monitor[state->active_output];
    const uint8_t output   = 1 << state->active_output;
    const bool known       = state->monitor_known & output;
    enum layout_side_e side;
    layout_target_t hop;

    state->monitor_known |= output;

    if (*current != monitor) {
        for (int i = 0; i < LAYOUT_MAX_MONITORS && *current != monitor; i++) {
            if (!layout_next_hop(layout, *current, monitor, &side, &hop))
                break;

            cross_local(state, side, &hop);
        }

        *current = monitor;
        return;
    }

    /* We left it there. A trackpad might have moved it since, but making sure takes the cursor to
       the borders and that can be seen, so don't do it every time. If it's somewhere else, pushing
       it against an outer border brings it back, see leave_monitor. */
    if (known)
        return;

    /* It's only a guess, so push it from every neighbor towards us, unless that could push it out
       the other side. */
    for (int i = 0; i < layout->count; i++) {
        if (i == monitor || layout->monitors[i].output != state->active_output)
            continue;

        if (!layout_next_hop(layout, i, monitor, &side, &hop) || hop.monitor != monitor)
            continue;

        if (!layout_has_local_neighbor(layout, monitor, side))
            cross_local(state, side, &hop);
    }
}

/* Go to a monitor of the other computer */
static void cross_remote(device_t *state, enum layout_side_e side, layout_target_t *target) {
    park_pointer(state);
    set_active_output(state, state->layout.monitors[target->monitor].output);

    bring_cursor_to(state, target->monitor);
    set_pointer_on_side(state, opposite_side(side), target->pos);
}

/* We are trying to leave the current monitor. Returns true if we did. */
static bool leave_monitor(device_t *state, enum layout_side_e side, int overshoot, bool was_on_border) {
    const layout_t *layout = &state->layout;
    const int current      = state->current_monitor[state->active_output];
    const int16_t pos      = is_vertical(side) ? state->pointer_y : state->pointer_x;
    layout_target_t target;

    if (!layout_find_target(layout, current, side, pos, &target)) {
        /* Nothing there. If something else moved the cursor to a different monitor, this brings
           it back to where we think it is. Once per contact, repeating it would only add lag. */
        if (!was_on_border && !layout_has_local_neighbor(layout, current, side))
            send_nudge(state, side);

        return false;
    }

    if (target.direct)
        cross_local(state, side, &target);

    /* The OS has it somewhere else, so go around */
    else if (target.local) {
        bring_cursor_to(state, target.monitor);
        set_pointer_on_side(state, opposite_side(side), target.pos);
    }

    /* Same rules as in do_screen_switch: not while dragging, only if you mean it, and only if that
       computer is there */
    else if (!state->mouse_buttons && overshoot > state->config.jump_threshold
             && can_cross_to(state, layout->monitors[target.monitor].output))
        cross_remote(state, side, &target);

    else
        return false;

    send_pointer(state);
    return true;
}

static void process_mouse_with_layout(device_t *state, mouse_values_t *values) {
    const monitor_t *monitor = &state->layout.monitors[state->current_monitor[state->active_output]];
    int offset_x, offset_y;

    calculate_offsets(state, values, &offset_x, &offset_y);

    const int old_x = state->pointer_x, new_x = old_x + offset_x * LAYOUT_REFERENCE_W / monitor->os_w;
    const int old_y = state->pointer_y, new_y = old_y + offset_y * LAYOUT_REFERENCE_H / monitor->os_h;

    state->pointer_x     = move_and_keep_on_screen(new_x, 0);
    state->pointer_y     = move_and_keep_on_screen(new_y, 0);
    state->mouse_buttons = values->buttons;

    mouse_report_t report = create_mouse_report(state, values);
    output_mouse_report(&report, state);

    if (state->switch_lock)
        return;

    if (new_x < MIN_SCREEN_COORD || new_x > MAX_SCREEN_COORD) {
        const enum layout_side_e side = new_x < MIN_SCREEN_COORD ? SIDE_LEFT : SIDE_RIGHT;

        if (leave_monitor(state, side, abs(new_x - state->pointer_x), old_x == state->pointer_x))
            return;
    }

    if (new_y < MIN_SCREEN_COORD || new_y > MAX_SCREEN_COORD) {
        const enum layout_side_e side = new_y < MIN_SCREEN_COORD ? SIDE_TOP : SIDE_BOTTOM;

        leave_monitor(state, side, abs(new_y - state->pointer_y), old_y == state->pointer_y);
    }
}

static inline bool extract_value(bool uses_id, int32_t *dst, report_val_t *src, uint8_t *raw_report, int len) {
    /* The report must contain at least one payload byte. */
    if (len <= uses_id)
        return false;

    /* If the report uses an ID, the first byte must match the expected report ID */
    if (uses_id && *raw_report != src->report_id)
        return false;

    /* Extract the value, adjust pointer and length if report ID is used */
    *dst = get_report_value(raw_report + uses_id, len - uses_id, src);
    return true;
}

void extract_report_values(uint8_t *raw_report, int len, device_t *state, mouse_values_t *values, hid_interface_t *iface) {
    /* Interpret values depending on the current protocol used. */
    if (iface->protocol == HID_PROTOCOL_BOOT) {
        hid_mouse_report_t *mouse_report = (hid_mouse_report_t *)raw_report;

        values->move_x  = mouse_report->x;
        values->move_y  = mouse_report->y;
        values->wheel   = mouse_report->wheel;
        values->pan     = mouse_report->pan;
        values->buttons = mouse_report->buttons;
        return;
    }
    mouse_t *mouse = &iface->mouse;
    bool uses_id = iface->uses_report_id;

    extract_value(uses_id, &values->move_x, &mouse->move_x, raw_report, len);
    extract_value(uses_id, &values->move_y, &mouse->move_y, raw_report, len);
    extract_value(uses_id, &values->wheel, &mouse->wheel, raw_report, len);
    extract_value(uses_id, &values->pan, &mouse->pan, raw_report, len);

    if (!extract_value(uses_id, &values->buttons, &mouse->buttons, raw_report, len)) {
        values->buttons = state->mouse_buttons;
    }
}

mouse_report_t create_mouse_report(device_t *state, mouse_values_t *values) {
    mouse_report_t mouse_report = {
        .buttons = values->buttons,
        .x       = state->pointer_x,
        .y       = state->pointer_y,
        .wheel   = values->wheel,
        .pan     = values->pan,
        .mode    = ABSOLUTE,
    };

    /* Workaround for Windows multiple desktops */
    if (state->relative_mouse || state->gaming_mode) {
        mouse_report.x = values->move_x;
        mouse_report.y = values->move_y;
        mouse_report.mode = RELATIVE;
    }

    return mouse_report;
}

void process_mouse_report(uint8_t *raw_report, int len, uint8_t itf, hid_interface_t *iface) {
    mouse_values_t values = {0};
    device_t *state = &global_state;

    /* Interpret the mouse HID report, extract and save values we need. */
    extract_report_values(raw_report, len, state, &values, iface);

    /* If nothing changed, don't send a report. This prevents composite keyboards
       (e.g. QMK) that expose a mouse HID interface from generating spurious
       absolute position reports when they send zero-movement mouse reports during
       keyboard events. */
    if (values.move_x == 0 && values.move_y == 0 &&
        values.wheel == 0 && values.pan == 0 &&
        values.buttons == state->mouse_buttons) {
        return;
    }

    if (values.move_x || values.move_y)
        state->mouse_moved_at = time_us_32() | 1;

    if (state->layout_active && !state->gaming_mode) {
        process_mouse_with_layout(state, &values);
        return;
    }

    /* Calculate and update mouse pointer movement. */
    enum screen_pos_e switch_direction = update_mouse_position(state, &values);

    /* Create the report for the output PC based on the updated values */
    mouse_report_t report = create_mouse_report(state, &values);

    /* Move the mouse, depending where the output is supposed to go */
    output_mouse_report(&report, state);

    /* We use the mouse to switch outputs, if switch_direction is LEFT or RIGHT */
    if (switch_direction != NONE)
        do_screen_switch(state, switch_direction);
}

/* ==================================================== *
 * Mouse Queue Section
 * ==================================================== */

void process_mouse_queue_task(device_t *state) {
    mouse_report_t report = {0};

    /* We need to be connected to the host to send messages */
    if (!state->tud_connected)
        return;

    /* Peek first, if there is anything there... */
    if (!queue_try_peek(&state->mouse_queue, &report))
        return;

    /* If we are suspended, let's wake the host up */
    if (tud_suspended())
        tud_remote_wakeup();

    /* If it's not ready, we'll try on the next pass */
    if (!tud_hid_n_ready(ITF_NUM_HID))
        return;

    /* Keys which have to be there before a button is pressed, e.g. a button remapped to Cmd+click */
    if (state->keymap_active && !queue_is_empty(&state->kbd_queue))
        return;

    /* Relative and absolute reports use different endpoints, so the host might process them in a
       different order. Crossing between monitors depends on it: before changing modes, wait for
       the host to take the previous report and let it settle. */
    static uint8_t last_mode  = ABSOLUTE;
    static uint32_t last_sent = 0;

    if (state->layout_active && report.mode != last_mode
        && (!tud_hid_n_ready(ITF_NUM_HID_REL_M) || time_us_32() - last_sent < LAYOUT_SETTLE_US))
        return;

    /* If the interface is configured as a keyboard in boot protocol, discard mouse data. */
    if (report.mode == ABSOLUTE && tud_hid_n_get_protocol(ITF_NUM_HID) == HID_PROTOCOL_BOOT) {
        queue_try_remove(&state->mouse_queue, &report);
        return;
    }

    /* Try sending it to the host, if it's successful */
    bool succeeded
        = tud_mouse_report(report.mode, report.buttons, report.x, report.y, report.wheel, report.pan);

    /* ... then we can remove it from the queue */
    if (succeeded) {
        queue_try_remove(&state->mouse_queue, &report);
        last_mode = report.mode;
        last_sent = time_us_32();
    }
}

void queue_mouse_report(mouse_report_t *report, device_t *state) {
    /* It wouldn't be fun to queue up a bunch of messages and then dump them all on host */
    if (!state->tud_connected)
        return;

    queue_try_add(&state->mouse_queue, report);
}
