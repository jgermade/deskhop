/*
 * This file is part of DeskHop (https://github.com/hrvach/deskhop).
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, version 3.
 *
 * See the file LICENSE for the full license text.
 */
#pragma once

/*
 * PROVISIONAL: two monitors stacked vertically on a single MacOS output, with a
 * hardcoded layout. To be replaced by the configurable layout (see ROADMAP.md).
 *
 * MacOS maps the absolute range 0-32767 to whichever monitor the cursor is on, so
 * crossing to another monitor means: go to the shared border, push the cursor over it
 * with relative movement, then carry on with absolute coordinates of the new monitor.
 *
 * Enabled with: cmake -DDH_STACKED_MONITORS=ON
 */

#include <stdbool.h>
#include <stdint.h>
#include "screen.h"

/* Output with the stacked monitors (0 = A, 1 = B) */
#ifndef STACKED_OUTPUT
#define STACKED_OUTPUT 0
#endif

/* Relative movement used to push the cursor over the border */
#define STACKED_NUDGE_Y     10
#define STACKED_NUDGE_COUNT 3

/* Do not cross closer than this to the end of the shared border, in OS points */
#define STACKED_BORDER_MARGIN 2

/* Relative and absolute reports use different USB endpoints, so their order is not
   guaranteed. Let one kind settle for this long before sending the other. */
#define STACKED_SETTLE_US 5000

enum stacked_monitor_e { STACKED_TOP = 0, STACKED_BOTTOM = 1, STACKED_COUNT };

typedef struct {
    int32_t x, y, w, h;
} stacked_rect_t;

/* Monitor layout in OS points, as reported by MacOS */
static const stacked_rect_t stacked_layout[STACKED_COUNT] = {
    [STACKED_TOP]    = {.x = 0, .y = 0, .w = 1920, .h = 1080},      /* DELL P2421D (main) */
    [STACKED_BOTTOM] = {.x = 448, .y = 1080, .w = 1440, .h = 960},  /* Arzopa 14" */
};

/* Convert X from one monitor to the other. Returns false if there is no monitor there. */
static inline bool stacked_map_x(int from, int to, int32_t x, int16_t *result) {
    const stacked_rect_t *a = &stacked_layout[from], *b = &stacked_layout[to];

    int32_t offset = a->x + (x * a->w + MAX_SCREEN_COORD / 2) / MAX_SCREEN_COORD - b->x;

    if (offset < STACKED_BORDER_MARGIN || offset > b->w - STACKED_BORDER_MARGIN)
        return false;

    *result = (offset * MAX_SCREEN_COORD + b->w / 2) / b->w;
    return true;
}
