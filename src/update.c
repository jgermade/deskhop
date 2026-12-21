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

/* Firmware sent by the config page. It goes to a spare part of the flash, and only replaces ours once
   it's complete, newer, and somebody confirms it on the keyboard. The other board then copies it from
   us as usual, see firmware_upgrade_task. */

#include "main.h"

#define STAGED_METADATA ((const firmware_metadata_t *)(ADDR_FW_STAGING + STAGING_IMAGE_SIZE - FLASH_SECTOR_SIZE))

/* Not state->page_buffer, the other core uses it to save the settings */
static uint8_t page[FLASH_PAGE_SIZE];

/* Nobody else should touch the flash meanwhile */
bool is_updating(device_t *state) {
    return state->update.step != UPDATE_IDLE;
}

static void send_status(device_t *state, enum update_status_e status) {
    uart_packet_t packet = {.type = UPDATE_MSG, .data = {status}};
    packet.data32[1]     = state->update.address;
    queue_cfg_packet(&packet, state);
}

static void set_step(device_t *state, enum update_status_e step) {
    state->update.step  = step;
    state->update.since = time_us_32();
    send_status(state, step);
}

static void fail(device_t *state, enum update_status_e reason) {
    state->update.step = UPDATE_IDLE;
    send_status(state, reason);
}

void cancel_update(device_t *state) {
    if (is_updating(state) && state->update.step != UPDATE_INSTALLING)
        set_step(state, UPDATE_IDLE);
}

static void start(device_t *state) {
    if (state->update.step == UPDATE_INSTALLING)
        return;

    state->update.step    = UPDATE_IDLE;
    state->update.address = 0;

    if (DISABLE_FW_UPGRADE)
        fail(state, UPDATE_DISABLED);
    else if (is_copying_firmware(state))
        fail(state, UPDATE_BUSY);
    else
        set_step(state, UPDATE_RECEIVING);
}

static void store_page(device_t *state) {
    write_flash_page((uint32_t)ADDR_FW_STAGING - XIP_BASE + state->update.address - FLASH_PAGE_SIZE, page);

    /* Tell the page how far we are. It doesn't get too far ahead. */
    if (state->update.address % FLASH_SECTOR_SIZE == 0) {
        toggle_led();
        send_status(state, UPDATE_RECEIVING);
    }
}

static void receive(device_t *state, const uint8_t *data, uint32_t length) {
    if (state->update.step != UPDATE_RECEIVING || state->update.address + length > STAGING_IMAGE_SIZE)
        return;

    const uint32_t offset = state->update.address % FLASH_PAGE_SIZE;

    /* A blank page can't start in the middle of another one */
    if (offset + length > FLASH_PAGE_SIZE)
        return;

    if (data)
        memcpy(page + offset, data, length);
    else
        memset(page, 0, sizeof(page));

    state->update.address += length;
    state->update.since = time_us_32();

    if (offset + length == FLASH_PAGE_SIZE)
        store_page(state);
}

static void finish(device_t *state) {
    /* The page repeats it while it waits for an answer from the keyboard */
    if (state->update.step == UPDATE_READY)
        return set_step(state, UPDATE_READY);

    if (state->update.step != UPDATE_RECEIVING)
        return send_status(state, state->update.step);

    if (state->update.address != STAGING_IMAGE_SIZE || STAGED_METADATA->magic != FIRMWARE_METADATA_MAGIC
        || STAGED_METADATA->checksum != calc_crc32(ADDR_FW_STAGING, STAGING_IMAGE_SIZE - FLASH_SECTOR_SIZE))
        return fail(state, UPDATE_BAD_CONTENTS);

    /* The other board only copies newer ones, and we would copy the old one back from it */
    if (STAGED_METADATA->version <= state->_running_fw.version)
        return fail(state, UPDATE_NOT_NEWER);

    state->access.held = false;
    set_step(state, UPDATE_READY);
}

/* Returns true if the packet was about this */
bool handle_update_packet(const uart_packet_t *packet, device_t *state) {
    if (packet->type != UPDATE_MSG && packet->type != UPDATE_DATA_MSG)
        return false;

    if (!verify_checksum(packet))
        return true;

    reset_config_timer(state);

    if (packet->type == UPDATE_DATA_MSG) {
        receive(state, packet->data, PACKET_DATA_LENGTH);
        return true;
    }

    switch (packet->data[0]) {
        case UPDATE_CANCEL:
            cancel_update(state);
            break;

        case UPDATE_START:
            start(state);
            break;

        case UPDATE_BLANK_PAGE:
            receive(state, NULL, FLASH_PAGE_SIZE);
            break;

        case UPDATE_FINISH:
            finish(state);
            break;
    }
    return true;
}

static void load_page(uint32_t address) {
    memcpy(page, ADDR_FW_STAGING + address, sizeof(page));
    watchdog_update();
}

static void erase_first_sector(void) {
    uint32_t ints = save_and_disable_interrupts();
    flash_range_erase((uint32_t)ADDR_FW_RUNNING - XIP_BASE, FLASH_SECTOR_SIZE);
    restore_interrupts(ints);
}

/* We run from RAM. The first page, which starts everything else, is the first one to go and the last
   one to come back: without it the board starts as the RPI-RP2 drive, so losing power halfway leaves
   something that can be fixed by copying a file. */
static void install(device_t *state) {
    const uint32_t running = (uint32_t)ADDR_FW_RUNNING - XIP_BASE;

    for (int i = 0; i < UPDATE_ATTEMPTS; i++) {
        erase_first_sector();

        /* This erases the rest of the sectors when it gets to them */
        for (uint32_t address = FLASH_PAGE_SIZE; address < STAGING_IMAGE_SIZE; address += FLASH_PAGE_SIZE) {
            load_page(address);
            write_flash_page(running + address, page);

            if (address % FLASH_SECTOR_SIZE == 0)
                toggle_led();
        }

        if (!memcmp(ADDR_FW_RUNNING + FLASH_PAGE_SIZE, ADDR_FW_STAGING + FLASH_PAGE_SIZE, STAGING_IMAGE_SIZE - FLASH_PAGE_SIZE)) {
            load_page(0);
            uint32_t ints = save_and_disable_interrupts();
            flash_range_program(running, page, FLASH_PAGE_SIZE);
            restore_interrupts(ints);
        }

        if (!memcmp(ADDR_FW_RUNNING, ADDR_FW_STAGING, STAGING_IMAGE_SIZE)) {
            state->reboot_requested = true;
            return;
        }
    }

    erase_first_sector();
    reset_usb_boot(1 << PICO_DEFAULT_LED_PIN, 0);
}

void update_task(device_t *state) {
    const uint32_t elapsed = time_us_32() - state->update.since;

    switch (state->update.step) {
        case UPDATE_RECEIVING:
            if (elapsed > UPDATE_TIMEOUT_US)
                cancel_update(state);
            break;

        case UPDATE_READY:
            /* In config mode somebody already used a hotkey, and can also copy a file to its drive */
            if (state->config_mode_active || is_confirmed(state))
                set_step(state, UPDATE_INSTALLING);
            else if (elapsed > UPDATE_CONFIRM_US)
                cancel_update(state);
            break;

        case UPDATE_INSTALLING:
            if (elapsed > UPDATE_ANSWER_US && !state->reboot_requested)
                install(state);
            break;

        default:
            break;
    }
}
