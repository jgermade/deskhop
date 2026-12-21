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

#include <stdbool.h>
#include <stdint.h>
#include "screen.h"

/*==============================================================================
 *  Display layout
 *
 *  Describes every monitor twice: where it stands on the desk (mm, decides where the
 *  cursor can cross and where it shows up) and where its computer thinks it is (OS units,
 *  only used to know where to push the cursor to get it to another monitor of the same
 *  computer).
 *
 *  Kept in its own flash page, so it doesn't change the layout of config_t. If there
 *  is no valid layout stored, screen_count/pos are used as before.
 *==============================================================================*/

#define LAYOUT_MAGIC        0x54554F4C /* "LOUT" */
#define LAYOUT_VERSION      1
#define LAYOUT_MAX_MONITORS 8
#define LAYOUT_MAX_PER_OUTPUT 4
#define LAYOUT_NAME_LEN     12

#define MONITOR_FLAG_MAIN   (1 << 0)
#define MONITOR_FLAG_FIXED  (1 << 1) /* Only for the config page: os_x/os_y were set by hand */

typedef struct __attribute__((packed)) {
    int16_t x, y;       // Position on the desk, mm
    uint16_t w, h;      // Size on the desk, mm
    int16_t os_x, os_y; // Position in the computer's own arrangement, OS units
    uint16_t os_w, os_h;// Size in OS units ("Use as" points on MacOS)
    uint8_t output;     // Which output owns it (0 = A, 1 = B)
    uint8_t flags;
    char name[LAYOUT_NAME_LEN]; // Only for the config page, not necessarily terminated
} monitor_t;

typedef struct __attribute__((packed)) {
    uint32_t magic;
    uint8_t version;
    uint8_t count;
    uint16_t _reserved;
    monitor_t monitors[LAYOUT_MAX_MONITORS];
    uint32_t checksum;  // CRC32 of everything above
} layout_t;

_Static_assert(sizeof(layout_t) == 252, "The config page depends on this size");

enum layout_status_e {
    LAYOUT_OK           = 0,
    LAYOUT_EMPTY        = 1, // Nothing stored, using screen_count/pos
    LAYOUT_BAD_HEADER   = 2,
    LAYOUT_BAD_CHECKSUM = 3,
    LAYOUT_BAD_MONITOR  = 4,
};

enum layout_side_e { SIDE_LEFT = 0, SIDE_RIGHT, SIDE_TOP, SIDE_BOTTOM };

/* Where the cursor ends up when leaving a monitor through one of its sides */
typedef struct {
    uint8_t monitor;
    bool local;       // True if it belongs to the same computer
    bool direct;      // Local, and they also touch on that side in the OS arrangement
    int16_t exit_pos; // Position along the side to push the cursor over (direct only)
    int16_t pos;      // Position along the side of the new monitor
} layout_target_t;

enum layout_status_e layout_validate(const layout_t *);
bool layout_find_target(const layout_t *, int from, enum layout_side_e, int16_t pos, layout_target_t *);
int  layout_main_monitor(const layout_t *, int output);
bool layout_next_hop(const layout_t *, int from, int to, enum layout_side_e *, layout_target_t *);
bool layout_has_local_neighbor(const layout_t *, int monitor, enum layout_side_e);
