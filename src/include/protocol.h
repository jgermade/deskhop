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
#pragma once

#include <stdint.h>

enum packet_type_e {
    KEYBOARD_REPORT_MSG  = 1,
    MOUSE_REPORT_MSG     = 2,
    OUTPUT_SELECT_MSG    = 3,
    FIRMWARE_UPGRADE_MSG = 4,
    MOUSE_ZOOM_MSG       = 5,
    KBD_SET_REPORT_MSG   = 6,
    SWITCH_LOCK_MSG      = 7,
    SYNC_BORDERS_MSG     = 8,
    FLASH_LED_MSG        = 9,
    WIPE_CONFIG_MSG      = 10,
    SCREENSAVER_MSG      = 11,
    HEARTBEAT_MSG        = 12,
    GAMING_MODE_MSG      = 13,
    CONSUMER_CONTROL_MSG = 14,
    SYSTEM_CONTROL_MSG   = 15,
    SAVE_CONFIG_MSG      = 18,
    REBOOT_MSG           = 19,
    GET_VAL_MSG          = 20,
    SET_VAL_MSG          = 21,
    GET_ALL_VALS_MSG     = 22,
    PROXY_PACKET_MSG     = 23,
    REQUEST_BYTE_MSG     = 24,
    RESPONSE_BYTE_MSG    = 25,
    SET_BLOCK_MSG        = 26,
    GET_BLOCK_MSG        = 27,
    SAVE_BLOCK_MSG       = 28,
    BLOCK_STATUS_MSG     = 29,
    CAPTURE_MSG          = 30,
    CONFIG_MODE_MSG      = 31,
    ACCESS_MSG           = 32, // Config page: 1 = asks for permission, 0 = leaves. We answer the same way
    PROFILE_MSG          = 33, // Use that layout profile. The config page gets it back, and a bitmask of all
    UPDATE_MSG           = 34, // Firmware from the config page, see below
    UPDATE_DATA_MSG      = 35, // The next 8 bytes of it
    MONITOR_MSG          = 36, // What was sent to our computer, while the config page watches the keys
    CURSOR_MSG           = 37, // Config page: data[0] = 1 to watch the cursor, 0 to stop. Times out like a capture
    CURSOR_POS_MSG       = 38, // Where it is: [0] output, [1] monitor (0xFF without a layout), [2..5] x, y
};

typedef enum {
    UINT8 = 0,
    UINT16 = 1,
    UINT32 = 2,
    UINT64 = 3,
    INT8 = 4,
    INT16 = 5,
    INT32 = 6,
    INT64 = 7,
    BOOL  = 8
} type_e;

/*==============================================================================
 *  Blocks: settings too big for GET_VAL/SET_VAL, transferred in small chunks
 *
 *  SET / GET: data[0] = block (2 bits) | chunk (6 bits), data[1..6] = contents
 *             GET: data[1] = profile (only layouts have several)
 *  SAVE:      data[0] = block, [1] = profile. Validates what was received, then stores it.
 *  STATUS:    data[0] = block | profile << 4, [1] = status, [2] = board, [3..6] = checksum in use
 *             Sent after SAVE, or after GET with chunk = BLOCK_CHUNK_STATUS.
 *
 *  CAPTURE:   data[0] = 1 to start, 0 to stop. The answers have an input_state_t each time
 *             something is pressed or released, until there is nothing left held.
 *             data[0] = 2 watches instead: nothing is kept from the computer and it doesn't end
 *             when everything is released. Each change is a CAPTURE answer with what is held,
 *             then a MONITOR one with what our computer got. Both time out like a capture, the
 *             page asks again to keep going.
 *==============================================================================*/

#define BLOCK_LAYOUT       0
#define BLOCK_KEYMAP       1
#define BLOCK_COUNT        2
#define CONFIG_BLOCK_SIZE         252 /* All of them, fits in a flash page */
#define BLOCK_CHUNK_SIZE   6
#define BLOCK_CHUNK_MASK   0x3F
#define BLOCK_CHUNK_STATUS 0x3F
#define BLOCK_ID(x)        ((x) >> 6)

enum block_status_e {
    BLOCK_OK           = 0,
    BLOCK_EMPTY        = 1, // Nothing stored, or nothing in it
    BLOCK_BAD_HEADER   = 2,
    BLOCK_BAD_CHECKSUM = 3,
    BLOCK_BAD_CONTENTS = 4,
    BLOCK_BUSY         = 5, // Copying firmware, the flash can't be used for anything else
};

/*==============================================================================
 *  Firmware updates from the config page, only to the board it's connected to
 *
 *  UPDATE:       data[0] = command. The answer has a status there, and the bytes received in data[4..7].
 *  UPDATE_DATA:  data[0..7] = contents, in order. Answered every 4 kB.
 *==============================================================================*/

enum update_command_e {
    UPDATE_CANCEL     = 0,
    UPDATE_START      = 1,
    UPDATE_BLANK_PAGE = 2, // The next 256 bytes are zeros
    UPDATE_FINISH     = 3,
};

enum update_status_e {
    UPDATE_IDLE         = 0,
    UPDATE_RECEIVING    = 1,
    UPDATE_READY        = 2, // Waiting for both Shift keys
    UPDATE_INSTALLING   = 3, // It will restart
    UPDATE_BUSY         = 4, // Copying from or to the other board
    UPDATE_BAD_CONTENTS = 5,
    UPDATE_NOT_NEWER    = 6,
    UPDATE_DISABLED     = 7, // See DISABLE_FW_UPGRADE
};

/*==============================================================================
 *  API Request Data Structure, defines offset within struct, length, type,
    write permissions and packet ID type (index)
 *==============================================================================*/

typedef struct {
    uint32_t idx;
    bool readonly;
    type_e type;
    uint32_t len;
    size_t offset;
} field_map_t;
