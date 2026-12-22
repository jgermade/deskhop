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

/* =================================================== *
 * ============  Hotkey Handler Routines  ============ *
 * =================================================== */

/* This is the main hotkey for switching outputs */
void output_toggle_hotkey_handler(device_t *state, hid_keyboard_report_t *report) {
    /* If switching explicitly disabled, return immediately */
    if (state->switch_lock)
        return;

    state->active_output ^= 1;
    set_active_output(state, state->active_output);
};

void _get_border_position(device_t *state, border_size_t *border) {
    /* To avoid having 2 different keys, if we're above half, it's the top coord */
    if (state->pointer_y > (MAX_SCREEN_COORD / 2))
        border->bottom = state->pointer_y;
    else
        border->top = state->pointer_y;
}

void _screensaver_set(device_t *state, uint8_t value) {
    if (CURRENT_BOARD_IS_ACTIVE_OUTPUT)
        state->config.output[BOARD_ROLE].screensaver.mode = value;
    else
        send_value(value, SCREENSAVER_MSG);
};

/* This key combo records switch y top coordinate for different-size monitors  */
void screen_border_hotkey_handler(device_t *state, hid_keyboard_report_t *report) {
    border_size_t *border = &state->config.output[state->active_output].border;
    if (CURRENT_BOARD_IS_ACTIVE_OUTPUT) {
        _get_border_position(state, border);
        save_config(state);
    }

    queue_packet((uint8_t *)border, SYNC_BORDERS_MSG, sizeof(border_size_t));
};

/* This key combo puts board A in firmware upgrade mode */
void fw_upgrade_hotkey_handler_A(device_t *state, hid_keyboard_report_t *report) {
    if (is_copying_firmware(state))
        return;

    reset_usb_boot(1 << PICO_DEFAULT_LED_PIN, 0);
};

/* This key combo puts board B in firmware upgrade mode */
void fw_upgrade_hotkey_handler_B(device_t *state, hid_keyboard_report_t *report) {
    send_value(ENABLE, FIRMWARE_UPGRADE_MSG);
};

/* This key combo prevents mouse from switching outputs */
void switchlock_hotkey_handler(device_t *state, hid_keyboard_report_t *report) {
    state->switch_lock ^= 1;
    send_value(state->switch_lock, SWITCH_LOCK_MSG);
}

/* This key combo toggles gaming mode */
void toggle_gaming_mode_handler(device_t *state, hid_keyboard_report_t *report) {
    state->gaming_mode ^= 1;
    send_value(state->gaming_mode, GAMING_MODE_MSG);
};

/* This key combo locks both outputs simultaneously */
void screenlock_hotkey_handler(device_t *state, hid_keyboard_report_t *report) {
    hid_keyboard_report_t lock_report = {0}, release_keys = {0};

    for (int out = 0; out < NUM_SCREENS; out++) {
        switch (state->config.output[out].os) {
            case WINDOWS:
            case LINUX:
                lock_report.modifier   = KEYBOARD_MODIFIER_LEFTGUI;
                lock_report.keycode[0] = HID_KEY_L;
                break;
            case MACOS:
                lock_report.modifier   = KEYBOARD_MODIFIER_LEFTCTRL | KEYBOARD_MODIFIER_LEFTGUI;
                lock_report.keycode[0] = HID_KEY_Q;
                break;
            default:
                break;
        }

        if (BOARD_ROLE == out) {
            queue_kbd_report(&lock_report, state);
            release_all_keys(state);
        } else {
            queue_packet((uint8_t *)&lock_report, KEYBOARD_REPORT_MSG, KBD_REPORT_LENGTH);
            queue_packet((uint8_t *)&release_keys, KEYBOARD_REPORT_MSG, KBD_REPORT_LENGTH);
        }
    }
}

/* When pressed, erases stored config in flash and loads defaults on both boards */
void wipe_config_hotkey_handler(device_t *state, hid_keyboard_report_t *report) {
    if (is_flash_busy(state))
        return;

    wipe_config();
    load_config(state);
    forget_layouts(state);
    state->keymap_active = false;
    send_value(ENABLE, WIPE_CONFIG_MSG);
}

/* When pressed, toggles the current mouse zoom mode state */
void mouse_zoom_hotkey_handler(device_t *state, hid_keyboard_report_t *report) {
    state->mouse_zoom ^= 1;
    send_value(state->mouse_zoom, MOUSE_ZOOM_MSG);
};

/* When pressed, enables the pong screensaver on active output */
void enable_screensaver_pong_hotkey_handler(device_t *state, hid_keyboard_report_t *report) {
    uint8_t desired_mode = state->config.output[BOARD_ROLE].screensaver.mode;

    /* If the user explicitly asks for pong screensaver to be active, ignore config and turn it on */
    if (desired_mode == DISABLED || desired_mode == JITTER)
        desired_mode = PONG;

    _screensaver_set(state, desired_mode);
}

/* When pressed, enables the jitter screensaver on active output */
void enable_screensaver_jitter_hotkey_handler(device_t *state, hid_keyboard_report_t *report) {
    uint8_t desired_mode = state->config.output[BOARD_ROLE].screensaver.mode;

    /* If the user explicitly asks for jitter screensaver to be active, ignore config and turn it on */
    if (desired_mode == DISABLED || desired_mode == PONG)
        desired_mode = JITTER;

    _screensaver_set(state, desired_mode);
}

/* When pressed, disables the screensaver on active output */
void disable_screensaver_hotkey_handler(device_t *state, hid_keyboard_report_t *report) {
    _screensaver_set(state, DISABLED);
}

/* Reboot, to configuration mode or back to normal */
static void set_config_mode(device_t *state, bool enable, bool has_keyboard) {
    if (is_copying_firmware(state))
        return;

    if (enable) {
        watchdog_hw->scratch[5] = MAGIC_WORD_1;
        watchdog_hw->scratch[6] = has_keyboard ? MAGIC_WORD_2 : MAGIC_WORD_3;
    }

    release_all_keys(state);
    state->reboot_requested = true;
}

/* Put both boards into a special configuration mode, so the config page is available on
   either computer. If it's already active, go back to normal. */
void config_enable_hotkey_handler(device_t *state, hid_keyboard_report_t *report) {
    const bool enable = !state->config_mode_active;

    if (is_copying_firmware(state))
        return;

    send_value(enable, CONFIG_MODE_MSG);
    set_config_mode(state, enable, true);
};


/* ==================================================== *
 * ==========  UART Message Handling Routines  ======== *
 * ==================================================== */

/* Function handles received keypresses from the other board */
void handle_keyboard_uart_msg(uart_packet_t *packet, device_t *state) {
    hid_keyboard_report_t *report = (hid_keyboard_report_t *)packet->data;
    hid_keyboard_report_t combined_report;

    /* Update the keyboard state for the remote device  */
    update_remote_kbd_state(state, report);

    /* Create a combined report from all device states */
    combine_kbd_states(state, &combined_report);

    /* Queue the combined report */
    send_keyboard_to_host(state, &combined_report);
    state->last_activity[BOARD_ROLE] = time_us_64();
}

/* Function handles received mouse moves from the other board */
void handle_mouse_abs_uart_msg(uart_packet_t *packet, device_t *state) {
    mouse_report_t *mouse_report = (mouse_report_t *)packet->data;
    send_mouse_to_host(state, mouse_report);

    state->pointer_x       = mouse_report->x;
    state->pointer_y       = mouse_report->y;
    state->mouse_buttons   = mouse_report->buttons;

    state->last_activity[BOARD_ROLE] = time_us_64();
}

/* Function handles request to switch output  */
void handle_output_select_msg(uart_packet_t *packet, device_t *state) {
    state->active_output = packet->data[0];
    if (state->tud_connected)
        release_all_keys(state);

    restore_leds(state);
}

/* On firmware upgrade message, reboot into the BOOTSEL fw upgrade mode */
void handle_fw_upgrade_msg(uart_packet_t *packet, device_t *state) {
    /* Compile-time kill-switch: if cross-device firmware upgrade is disabled,
       refuse to enter BOOTSEL. Cannot be changed at runtime. */
    if (DISABLE_FW_UPGRADE || is_copying_firmware(state))
        return;

    reset_usb_boot(1 << PICO_DEFAULT_LED_PIN, 0);
}

/* Comply with request to turn mouse zoom mode on/off  */
void handle_mouse_zoom_msg(uart_packet_t *packet, device_t *state) {
    state->mouse_zoom = packet->data[0];
}

/* Process request to update keyboard LEDs */
void handle_set_report_msg(uart_packet_t *packet, device_t *state) {
    /* We got this via serial, so it's stored to the opposite of our board role */
    state->keyboard_leds_desired[OTHER_ROLE] = packet->data[0];

    /* If we have a keyboard we can control leds on, restore state if active */
    if (global_state.keyboard_connected && !CURRENT_BOARD_IS_ACTIVE_OUTPUT)
        restore_leds(state);
}

/* Process request to block mouse from switching, update internal state */
void handle_switch_lock_msg(uart_packet_t *packet, device_t *state) {
    state->switch_lock = packet->data[0];
}

/* Handle border syncing message that lets the other device know about monitor height offset */
void handle_sync_borders_msg(uart_packet_t *packet, device_t *state) {
    border_size_t *border = &state->config.output[state->active_output].border;

    if (CURRENT_BOARD_IS_ACTIVE_OUTPUT) {
        _get_border_position(state, border);
        queue_packet((uint8_t *)border, SYNC_BORDERS_MSG, sizeof(border_size_t));
    } else
        memcpy(border, packet->data, sizeof(border_size_t));

    save_config(state);
}

/* When this message is received, flash the locally attached LED to verify serial comms */
void handle_flash_led_msg(uart_packet_t *packet, device_t *state) {
    blink_led(state);
}

/* When this message is received, wipe the local flash config */
void handle_wipe_config_msg(uart_packet_t *packet, device_t *state) {
    if (is_flash_busy(state))
        return;

    wipe_config();
    load_config(state);
    forget_layouts(state);
    state->keymap_active = false;
}

/* Update screensaver state after received message */
void handle_screensaver_msg(uart_packet_t *packet, device_t *state) {
    state->config.output[BOARD_ROLE].screensaver.mode = packet->data[0];
}

/* Process consumer control message */
void handle_consumer_control_msg(uart_packet_t *packet, device_t *state) {
    queue_cc_packet(packet->data, state);
}

/* Process request to store config to flash */
void handle_save_config_msg(uart_packet_t *packet, device_t *state) {
    save_config(state);
}

/* Process request to reboot the board */
void handle_reboot_msg(uart_packet_t *packet, device_t *state) {
    if (is_copying_firmware(state))
        return;

    reboot();
}

/* Decapsulate and send to the other box */
void handle_proxy_msg(uart_packet_t *packet, device_t *state) {
    /* Block packets from being proxied unless the config page is allowed to. */
    if (!is_config_open(state))
        return;

    queue_packet(&packet->data[1], (enum packet_type_e)packet->data[0], PACKET_DATA_LENGTH - 1);
}

/* Process relative mouse command */
void handle_toggle_gaming_msg(uart_packet_t *packet, device_t *state) {
    state->gaming_mode = packet->data[0];
}

/* Process api communication messages */
void handle_api_msgs(uart_packet_t *packet, device_t *state) {
    uint8_t value_idx = packet->data[0];
    const field_map_t *map = get_field_map_entry(value_idx);

    /* If we don't have a valid map entry, return immediately */
    if (map == NULL)
        return;

    /* Create a pointer to the offset into the structure we need to access */
    uint8_t *ptr = (((uint8_t *)&global_state) + map->offset);

    if (packet->type == SET_VAL_MSG) {
        /* Not allowing writes to objects defined as read-only */
        if (map->readonly)
            return;

        memcpy(ptr, &packet->data[1], map->len);
    }
    else if (packet->type == GET_VAL_MSG) {
        uart_packet_t response = {.type=GET_VAL_MSG, .data={[0] = value_idx}};
        memcpy(&response.data[1], ptr, map->len);
        queue_cfg_packet(&response, state);
    }

    /* With each GET/SET message, we reset the configuration mode timeout */
    reset_config_timer(state);
}

/* Handle the "read all" message by calling our "read one" handler for each type */
void handle_api_read_all_msg(uart_packet_t *packet, device_t *state) {
    uart_packet_t result = {.type=GET_VAL_MSG};

    for (int i = 0; i < get_field_map_length(); i++) {
        result.data[0] = get_field_map_index(i)->idx;
        handle_api_msgs(&result, state);
    }
}

/* What we have in a block, or NULL if there is nothing */
static const uint8_t *get_block(device_t *state, uint8_t block, uint8_t profile) {
    if (block == BLOCK_LAYOUT && profile < LAYOUT_PROFILES && state->profiles_stored >> profile & 1)
        return (const uint8_t *)&state->profiles[profile];

    if (block == BLOCK_KEYMAP && state->keymap_active)
        return (const uint8_t *)&state->keymap;

    return NULL;
}

/* Tell the config page how it went. It may be connected to any of the boards. */
static void send_block_status(device_t *state, uint8_t block, uint8_t profile, uint8_t status) {
    uart_packet_t packet  = {.type = BLOCK_STATUS_MSG, .data = {block | profile << 4, status, BOARD_ROLE}};
    const uint8_t *in_use = get_block(state, block, profile);

    /* All blocks have their checksum at the end */
    if (in_use)
        memcpy(&packet.data[3], in_use + CONFIG_BLOCK_SIZE - sizeof(uint32_t), sizeof(uint32_t));

    if (is_config_open(state))
        queue_cfg_packet(&packet, state);

    queue_packet(packet.data, BLOCK_STATUS_MSG, PACKET_DATA_LENGTH);
}

/* Status of the other board, pass it to the config page if we have one */
void handle_block_status_msg(uart_packet_t *packet, device_t *state) {
    if (is_config_open(state))
        queue_cfg_packet(packet, state);
}

/* Receive a chunk, nothing is used until it's complete and validated */
void handle_set_block_msg(uart_packet_t *packet, device_t *state) {
    const uint32_t offset = (packet->data[0] & BLOCK_CHUNK_MASK) * BLOCK_CHUNK_SIZE;

    if (BLOCK_ID(packet->data[0]) >= BLOCK_COUNT || offset + BLOCK_CHUNK_SIZE > CONFIG_BLOCK_SIZE)
        return;

    memcpy(&state->block_staging[offset], &packet->data[1], BLOCK_CHUNK_SIZE);
    reset_config_timer(state);
}

void handle_get_block_msg(uart_packet_t *packet, device_t *state) {
    const uint8_t block   = BLOCK_ID(packet->data[0]);
    const uint32_t chunk  = packet->data[0] & BLOCK_CHUNK_MASK;
    const uint32_t offset = chunk * BLOCK_CHUNK_SIZE;
    const uint8_t profile = packet->data[1];
    const uint8_t *in_use = get_block(state, block, profile);

    if (block >= BLOCK_COUNT)
        return;

    if (chunk == BLOCK_CHUNK_STATUS) {
        send_block_status(state, block, profile, in_use ? BLOCK_OK : BLOCK_EMPTY);
        return;
    }

    if (!is_config_open(state) || offset + BLOCK_CHUNK_SIZE > CONFIG_BLOCK_SIZE)
        return;

    uart_packet_t response = {.type = GET_BLOCK_MSG, .data = {packet->data[0]}};
    if (in_use)
        memcpy(&response.data[1], in_use + offset, BLOCK_CHUNK_SIZE);

    queue_cfg_packet(&response, state);
    reset_config_timer(state);
}

void handle_save_block_msg(uart_packet_t *packet, device_t *state) {
    const uint8_t block   = packet->data[0];
    const uint8_t profile = packet->data[1];
    enum block_status_e status;

    if (is_flash_busy(state))
        status = BLOCK_BUSY;
    else if (block == BLOCK_LAYOUT)
        status = apply_layout(state, profile, (const layout_t *)state->block_staging);
    else if (block == BLOCK_KEYMAP)
        status = apply_keymap(state, (const keymap_t *)state->block_staging);
    else
        return;

    if (status == BLOCK_OK || status == BLOCK_EMPTY)
        save_config(state);

    send_block_status(state, block, profile, status);
    reset_config_timer(state);
}

/* The config page wants the next combination of keys and buttons */
void handle_capture_msg(uart_packet_t *packet, device_t *state) {
    if (!is_config_open(state))
        return;

    if (packet->data[0] == 2)
        remap_start_monitor(state, true);
    else
        remap_start_capture(state, packet->data[0] == 1);
    reset_config_timer(state);
}

/* The config page wants to see the cursor move. It asks both of us, only the board with the mouse
   knows where it is. */
void handle_cursor_msg(uart_packet_t *packet, device_t *state) {
    const bool was_watched = state->cursor_watched;

    state->cursor_watched_at = time_us_32();
    state->cursor_watched    = packet->data[0];

    /* A new page doesn't know where it is, send it even if it hasn't moved. Not when it's renewed:
       if both boards have a mouse, the one that isn't moving would take the cursor back. */
    if (!was_watched)
        memset(state->cursor_sent, 0xFF, sizeof(state->cursor_sent));
}

/* The other board has the mouse, pass it on to our config page */
void handle_cursor_pos_msg(uart_packet_t *packet, device_t *state) {
    if (state->cursor_watched)
        queue_cfg_packet(packet, state);
}

/* The hotkey was pressed on the other board, follow it */
void handle_config_mode_msg(uart_packet_t *packet, device_t *state) {
    if (packet->data[0] != state->config_mode_active)
        set_config_mode(state, packet->data[0], false);
}

/* Process request packet and create a response */
void handle_request_byte_msg(uart_packet_t *packet, device_t *state) {
    uint32_t address = packet->data32[0];

    if (address >= STAGING_IMAGE_SIZE)
        return;

    state->fw_served_at = time_us_32() | 1;

    /* Add requested data to bytes 4-7 in the packet and return it with a different type */
    uint32_t data = *(uint32_t *)&ADDR_FW_RUNNING[address];
    packet->data32[1] = data;

    queue_packet(packet->data, RESPONSE_BYTE_MSG, PACKET_DATA_LENGTH);
}

/* Process response message following a request we sent to read a byte */
/* state->page_offset and state->page_number are kept locally and compared to returned values */
void handle_response_byte_msg(uart_packet_t *packet, device_t *state) {
    uint16_t offset = packet->data[0];
    uint32_t address = packet->data32[0];

    /* Not what we are waiting for, e.g. a late answer to something we asked for twice */
    if (!state->fw.upgrade_in_progress || state->fw.byte_done || address != state->fw.address)
        return;

    /* Provide visual feedback of the ongoing copy by toggling LED for every sector */
    if ((address & 0xfff) == 0x000)
        toggle_led();

    /* Update checksum as we receive each byte */
    if (address < STAGING_IMAGE_SIZE - FLASH_SECTOR_SIZE)
        for (int i=0; i<4; i++)
            state->fw.checksum = crc32_iter(state->fw.checksum, packet->data[4 + i]);

    memcpy(state->page_buffer + offset, &packet->data32[1], sizeof(uint32_t));

    /* Neeeeeeext byte, please! */
    state->fw.address += sizeof(uint32_t);
    state->fw.answered_at = time_us_32();
    state->fw.byte_done = true;
}

/* Process a request to read a firmware package from flash */
void handle_heartbeat_msg(uart_packet_t *packet, device_t *state) {
    uint16_t other_running_version = packet->data16[0];
    uint16_t other_config_seconds  = packet->data16[1];

    handle_host_state(state, packet->data16[3]);
    state->other_version = other_running_version;

    /* Someone is using the config page on the other computer. If we left config mode now, that
       would switch the active output. */
    if (state->config_mode_active && other_config_seconds)
        state->config_mode_timer = MAX(state->config_mode_timer, time_us_64() + other_config_seconds * 1000000ull);

    /* Compile-time kill-switch: never kick off a cross-device firmware copy */
    if (DISABLE_FW_UPGRADE)
        return;

    if (is_flash_busy(state))
        return;

    /* If the other board isn't running a newer version, we are done */
    if (other_running_version <= state->_running_fw.version)
        return;

    /* It is? Ok, kick off the firmware upgrade */
    state->fw = (fw_upgrade_state_t) {
        .upgrade_in_progress = true,
        .byte_done = true,
        .address = 0,
        .checksum = 0xffffffff,
        .answered_at = time_us_32(),
    };
}


/* ==================================================== *
 * ==============  Output Switch Routines  ============ *
 * ==================================================== */

/* Update output variable, set LED on/off and notify the other board so they are in sync. */
void set_active_output(device_t *state, uint8_t new_output) {
    state->active_output = new_output;
    restore_leds(state);
    send_value(new_output, OUTPUT_SELECT_MSG);

    /* If we were holding a key down and drag the mouse to another screen, the key gets stuck.
       Changing outputs = no more keypresses on the previous system. */
    release_all_keys(state);
}
