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

void task_scheduler(device_t *state, task_t *task) {
    uint64_t current_time = time_us_64();

    if (current_time < task->next_run)
        return;

    task->next_run = current_time + task->frequency;
    task->exec(state);
}

/* ================================================== *
 * ==============  Watchdog Functions  ============== *
 * ================================================== */

void kick_watchdog_task(device_t *state) {
    /* Read the timer AFTER duplicating the core1 timestamp,
       so it doesn't get updated in the meantime. */
    uint32_t core1_last_loop_pass = state->core1_last_loop_pass;
    uint32_t current_time         = time_us_32();

    /* If a reboot is requested, we'll stop updating watchdog */
    if (state->reboot_requested)
        return;

    /* If core1 stops updating the timestamp, we'll stop kicking the watchog and reboot */
    if ((uint32_t)(current_time - core1_last_loop_pass) < CORE1_HANG_TIMEOUT_US)
        watchdog_update();
}

/* ================================================== *
 * ===============  USB Device / Host  ============== *
 * ================================================== */

void usb_device_task(device_t *state) {
    tud_task();
}

void usb_host_task(device_t *state) {
    if (tuh_inited())
        tuh_task();
}

mouse_report_t *screensaver_pong(device_t *state) {
    static mouse_report_t report = {0};
    static int dx = 20, dy = 25;

    /* Check if we are bouncing off the walls and reverse direction in that case. */
    if (report.x + dx < MIN_SCREEN_COORD || report.x + dx > MAX_SCREEN_COORD)
        dx = -dx;

    if (report.y + dy < MIN_SCREEN_COORD || report.y + dy > MAX_SCREEN_COORD)
        dy = -dy;

    report.x += dx;
    report.y += dy;

    return &report;
}

mouse_report_t *screensaver_jitter(device_t *state) {
    static mouse_report_t report = {
        .y = JITTER_DISTANCE,
        .mode = RELATIVE,
    };
    report.y = -report.y;

    return &report;
}

/* Have something fun and entertaining when idle. */
void screensaver_task(device_t *state) {
    const uint32_t delays[] = {
        0,        /* DISABLED, unused index 0 */
        5000,     /* PONG, move mouse every 5 ms for a high framerate */
        10000000, /* JITTER, once every 10 sec is more than enough */
    };
    static uint32_t last_pointer_move = 0;
    screensaver_t *screensaver = &state->config.output[BOARD_ROLE].screensaver;
    uint64_t inactivity_period = time_us_64() - state->last_activity[BOARD_ROLE];

    /* If we're not enabled, nothing to do here. */
    if (screensaver->mode == DISABLED)
        return;

    /* System is still not idle for long enough to activate or screensaver mode is not supported */
    if (inactivity_period < screensaver->idle_time_us || screensaver->mode > MAX_SS_VAL)
        return;

    /* We exceeded the maximum permitted screensaver runtime */
    if (screensaver->max_time_us
        && inactivity_period > (screensaver->max_time_us + screensaver->idle_time_us))
        return;

    /* If we're the selected output and we can only run on inactive output, nothing to do here. */
    if (screensaver->only_if_inactive && CURRENT_BOARD_IS_ACTIVE_OUTPUT)
        return;

    /* We're active! Now check if it's time to move the cursor yet. */
    if (time_us_32() - last_pointer_move < delays[screensaver->mode])
        return;

    /* Return, if we're not connected or the host is suspended */
    if(!tud_ready()) {
        return;
    }

    mouse_report_t *report;
    switch (screensaver->mode) {
        case PONG:
            report = screensaver_pong(state);
            break;

        case JITTER:
            report = screensaver_jitter(state);
            break;

        default:
            return;
    }

    /* Move mouse pointer */
    queue_mouse_report(report, state);

    /* Update timer of the last pointer move */
    last_pointer_move = time_us_32();
}

/* The other board needs to know, so both leave config mode at the same time */
uint16_t config_mode_seconds_left(device_t *state) {
    const uint64_t now = time_us_64();

    if (!state->config_mode_active || now > state->config_mode_timer)
        return 0;

    return (state->config_mode_timer - now) / 1000000;
}

/* Periodically emit heartbeat packets */
void heartbeat_output_task(device_t *state) {
    /* If firmware upgrade is in progress, don't touch flash_cs */
    if (state->fw.upgrade_in_progress)
        return;

    if (state->config_mode_active) {
        /* Leave config mode if timeout expired and user didn't click exit */
        if (time_us_64() > state->config_mode_timer && !is_copying_firmware(state))
            reboot();

        /* Keep notifying the user we're still in config mode */
        blink_led(state);
    }

#ifdef DH_DEBUG
    /* Holding the button invokes bootsel firmware upgrade */
    if (is_bootsel_pressed())
        reset_usb_boot(1 << PICO_DEFAULT_LED_PIN, 0);
#endif

    send_heartbeat(state, false);
}


/* Process other outgoing hid report messages. */
void process_hid_queue_task(device_t *state) {
    static uint32_t vendor_ready_at;
    hid_generic_pkt_t packet;

    if (tud_hid_n_ready(ITF_NUM_HID_VENDOR))
        vendor_ready_at = time_us_32();

    if (!queue_try_peek(&state->hid_queue_out, &packet))
        return;

    if (!tud_hid_n_ready(packet.instance)) {
        /* Nobody reads our answers once the config page is closed. Drop them, media keys wait behind. */
        if (packet.instance == ITF_NUM_HID_VENDOR && time_us_32() - vendor_ready_at > _MS(200))
            queue_try_remove(&state->hid_queue_out, &packet);
        return;
    }

    /* Only the keyboard interface can be in boot protocol, so discard other reports. */
    if (tud_hid_n_get_protocol(packet.instance) == HID_PROTOCOL_BOOT) {
        queue_try_remove(&state->hid_queue_out, &packet);
        return;
    }

    /* ... try sending it to the host, if it's successful */
    bool succeeded = tud_hid_n_report(packet.instance, packet.report_id, packet.data, packet.len);

    /* ... then we can remove it from the queue. Race conditions shouldn't happen [tm] */
    if (succeeded)
        queue_try_remove(&state->hid_queue_out, &packet);
}

/* Task that handles copying firmware from the other device to ours */
void firmware_upgrade_task(device_t *state) {
    if (!state->fw.upgrade_in_progress)
        return;

    if (queue_is_full(&state->uart_tx_queue))
        return;

    if (!state->fw.byte_done) {
        const uint32_t now = time_us_32();

        if (now - state->fw.requested_at < FW_COPY_RETRY_US)
            return;

        /* The other board went away, it might come back with a different firmware. We can't stop
           here as ours is no longer complete, so keep asking for the first byte. */
        if (now - state->fw.answered_at > FW_COPY_TIMEOUT_US) {
            state->fw.address     = 0;
            state->fw.checksum    = 0xffffffff;
            state->fw.answered_at = now;
        }

        request_byte(state, state->fw.address);
        return;
    }

    /* If we're on the last element of the current page, page is done - write it.
       Address zero is not the end of a page: nothing has arrived yet */
    if (TU_U32_BYTE0(state->fw.address) == 0x00 && state->fw.address != 0) {

        uint32_t page_start_addr = (state->fw.address - 1) & 0xFFFFFF00;
        write_flash_page((uint32_t)ADDR_FW_RUNNING + page_start_addr - XIP_BASE, state->page_buffer);
    }

    /* End condition, when reached the process is completed. */
    if (state->fw.address >= STAGING_IMAGE_SIZE) {
        /* What we wrote has to be what we received, and also a whole firmware: if the other board
           went away for a moment, it could have come back with a different one. */
        const uint32_t checksum = calculate_firmware_crc32();
        const bool is_valid     = checksum == ~state->fw.checksum && checksum == _firmware_metadata.checksum;

        /* We run from RAM, so we can still copy it again */
        if (!is_valid && ++state->fw.failed_copies < FW_COPY_ATTEMPTS) {
            state->fw.address  = 0;
            state->fw.checksum = 0xffffffff;
            return;
        }

        state->fw.upgrade_in_progress = 0;

        /* Checksum mismatch, we wipe the stage 2 bootloader and rely on ROM recovery */
        if (!is_valid) {
            flash_range_erase((uint32_t)ADDR_FW_RUNNING - XIP_BASE, FLASH_SECTOR_SIZE);
            reset_usb_boot(1 << PICO_DEFAULT_LED_PIN, 0);
        }

        else {
            state->_running_fw = _firmware_metadata;
            global_state.reboot_requested = true;
        }

        return;
    }

    request_byte(state, state->fw.address);
}

void packet_receiver_task(device_t *state) {
    uint32_t current_pointer
        = (uint32_t)DMA_RX_BUFFER_SIZE - dma_channel_hw_addr(state->dma_rx_channel)->transfer_count;
    uint32_t delta = get_ptr_delta(current_pointer, state);

    /* If we don't have enough characters for a packet, skip loop and return immediately */
    while (delta >= RAW_PACKET_LENGTH) {
        if (is_start_of_packet(state)) {
            fetch_packet(state);
            process_packet(&state->in_packet, state);
            return;
        }

        /* No packet found, advance to next position and decrement delta */
        state->dma_ptr = NEXT_RING_IDX(state->dma_ptr);
        delta--;
    }
}

/* Where the cursor is, for the config page, see handle_cursor_msg */
void cursor_task(device_t *state) {
    /* Only the board whose mouse moves the cursor knows where it is. The other one may think it has
       a mouse too, many keyboards have a mouse interface, but its position would be an old one. */
    if (!state->cursor_watched || !state->mouse_connected || !state->mouse_moved_at)
        return;

    if (time_us_32() - state->cursor_watched_at > CAPTURE_TIMEOUT_US) {
        state->cursor_watched = false;
        return;
    }

    const uint8_t output = state->active_output;
    uart_packet_t packet = {.type = CURSOR_POS_MSG,
                            .data = {output, state->layout_active ? state->current_monitor[output] : 0xFF,
                                     state->pointer_x & 0xFF, state->pointer_x >> 8,
                                     state->pointer_y & 0xFF, state->pointer_y >> 8}};

    if (memcmp(packet.data, state->cursor_sent, sizeof(state->cursor_sent)) == 0)
        return;

    memcpy(state->cursor_sent, packet.data, sizeof(state->cursor_sent));
    queue_cfg_packet(&packet, state);
    queue_packet(packet.data, CURSOR_POS_MSG, sizeof(state->cursor_sent));
}
