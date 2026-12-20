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

/*==============================================================================
 *  Display layout
 *
 *  Describes the physical desk (displays as rectangles in millimetres) and, per
 *  profile, which computer owns each display and its resolution in the units of
 *  that computer's OS (points on macOS, pixels on Windows, logical size on Linux).
 *  The web page edits it; crossings between computers follow from which displays
 *  share an edge.
 *
 *  Stored in flash right after config_t, in the same 4 KB sector, with its own
 *  magic, version and checksum. When it is missing or invalid it is derived from
 *  the legacy screen_count / pos settings, so older configs keep working.
 *
 *  The web page reads and writes this structure byte for byte: keep it free of
 *  padding (only fixed-size fields, aligned) and little endian. Any change to the
 *  layout of these structures needs LAYOUT_VERSION bumped.
 *
 *  This file and layout.c must not depend on the Pico SDK, so they can be built
 *  and tested on a computer (see test/).
 *==============================================================================*/

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "screen.h"

#define LAYOUT_MAGIC              0x4C41594FU /* "LAYO" */
#define LAYOUT_VERSION            1

#define LAYOUT_MAX_DISPLAYS       8
#define LAYOUT_MAX_PER_OUTPUT     4
#define LAYOUT_MAX_PROFILES       4
#define LAYOUT_NUM_OUTPUTS        2
#define LAYOUT_NAME_LEN           16 /* UTF-8, NUL padded, last byte always NUL */

#define LAYOUT_NO_DISPLAY         0xFF /* primary[] when the output has no display */
#define LAYOUT_OWNER_NONE         0xFF /* owner[] when the display is off / unplugged */

/* Sanity limits, checked by layout_validate() */
#define LAYOUT_MIN_SIZE_MM        50
#define LAYOUT_MAX_SIZE_MM        3000
#define LAYOUT_MAX_COORD_MM       10000 /* |x|, |y| and far edges stay within this */
#define LAYOUT_MIN_RES            200
#define LAYOUT_MAX_RES            16384

/* Display as legacy configs imply it: 24" 16:9 */
#define LAYOUT_LEGACY_W_MM        531
#define LAYOUT_LEGACY_H_MM        299
#define LAYOUT_LEGACY_RES_W       1920
#define LAYOUT_LEGACY_RES_H       1080

typedef struct {
    int16_t x_mm;  // Top-left corner on the desk, y grows downwards
    int16_t y_mm;
    uint16_t w_mm; // Visible area
    uint16_t h_mm;
} display_t;

typedef struct {
    uint16_t w;    // Resolution in OS units (0 when the display is not used)
    uint16_t h;
} resolution_t;

typedef struct {
    resolution_t res[LAYOUT_MAX_DISPLAYS]; // Per display, in the owner's OS units
    uint8_t owner[LAYOUT_MAX_DISPLAYS];    // OUTPUT_A / OUTPUT_B / LAYOUT_OWNER_NONE
    uint8_t primary[LAYOUT_NUM_OUTPUTS];   // Main display (menu bar / taskbar) per output
    uint8_t hotkey;                        // 1..4 = Left Ctrl + Right Shift + N, 0 = none
    uint8_t _reserved;
    char name[LAYOUT_NAME_LEN];
} profile_t;

typedef struct {
    uint32_t magic;
    uint16_t version;
    uint8_t display_count;
    uint8_t profile_count;
    uint8_t active_profile;
    uint8_t _reserved[3];

    display_t displays[LAYOUT_MAX_DISPLAYS];
    profile_t profiles[LAYOUT_MAX_PROFILES];

    char display_name[LAYOUT_MAX_DISPLAYS][LAYOUT_NAME_LEN];
    char output_name[LAYOUT_NUM_OUTPUTS][LAYOUT_NAME_LEN];

    // Keep checksum at the end of the struct
    uint32_t checksum;
} layout_t;

/* Fixed sizes the web page relies on */
_Static_assert(sizeof(display_t) == 8, "display_t size");
_Static_assert(sizeof(profile_t) == 60, "profile_t size");
_Static_assert(sizeof(layout_t) == 480, "layout_t size");
_Static_assert(offsetof(layout_t, displays) == 12, "layout_t displays offset");
_Static_assert(offsetof(layout_t, profiles) == 76, "layout_t profiles offset");
_Static_assert(offsetof(layout_t, display_name) == 316, "layout_t display_name offset");
_Static_assert(offsetof(layout_t, checksum) == sizeof(layout_t) - 4, "layout_t checksum last");
_Static_assert(sizeof(layout_t) % 4 == 0, "layout_t is sent in 4-byte words");

/*==============================================================================
 *  Validation results
 *==============================================================================*/

enum layout_error_e {
    LAYOUT_OK              = 0,
    LAYOUT_ERR_HEADER      = 1, // Magic or version
    LAYOUT_ERR_CHECKSUM    = 2,
    LAYOUT_ERR_COUNTS      = 3, // display_count, profile_count or active_profile
    LAYOUT_ERR_DISPLAY     = 4, // detail = display index: size or position out of range
    LAYOUT_ERR_OVERLAP     = 5, // detail = display index (overlaps an earlier one)
    LAYOUT_ERR_OWNER       = 6, // detail = profile index
    LAYOUT_ERR_TOO_MANY    = 7, // detail = profile index: more than LAYOUT_MAX_PER_OUTPUT
    LAYOUT_ERR_RESOLUTION  = 8, // detail = profile index
    LAYOUT_ERR_PRIMARY     = 9, // detail = profile index
    LAYOUT_ERR_HOTKEY      = 10, // detail = profile index: out of range or repeated
    LAYOUT_ERR_NAME        = 11, // detail = 0..7 display, 8..11 profile, 12..13 output
};

typedef struct {
    uint8_t code;   // enum layout_error_e
    uint8_t detail; // Index of the offending element
} layout_result_t;

/*==============================================================================
 *  API
 *==============================================================================*/

/* CRC32 as used for config_t (provided by utils.c, or by the test). */
uint32_t calc_crc32(const uint8_t *, size_t);

uint32_t layout_checksum(const layout_t *);
void layout_seal(layout_t *); // Sets magic, version and checksum

/* Checks a layout as received from the web page or read from flash. */
layout_result_t layout_validate(const layout_t *);

/* Builds the layout that the legacy screen_count / pos settings describe. Sealed. */
void layout_from_legacy(layout_t *, const output_t outputs[LAYOUT_NUM_OUTPUTS]);

/* Loads from flash contents, falling back to the legacy settings. Returns true when
   the stored layout was used. */
bool layout_load(layout_t *, const layout_t *stored, const output_t outputs[LAYOUT_NUM_OUTPUTS]);
