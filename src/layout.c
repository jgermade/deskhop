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

/* Geometry of the display layout. No hardware access here, so it can be tested on a PC. */

#include <stddef.h>
#include "main.h"

#define DESK_TOLERANCE 6  /* mm, monitors closer than this are touching */
#define OS_TOLERANCE   1  /* OS units */
#define OS_CLEARANCE   64 /* OS units, more than what a nudge can jump over */
#define MIN_SHARED     8  /* Shortest shared border (mm or OS units) worth crossing */

typedef struct {
    int32_t x, y, w, h;
} rect_t;

static rect_t get_rect(const monitor_t *m, bool os) {
    if (os)
        return (rect_t){m->os_x, m->os_y, m->os_w, m->os_h};

    return (rect_t){m->x, m->y, m->w, m->h};
}

enum block_status_e layout_validate(const layout_t *layout) {
    if (layout->magic != LAYOUT_MAGIC || layout->version != LAYOUT_VERSION)
        return BLOCK_BAD_HEADER;

    if (layout->checksum != calc_crc32((const uint8_t *)layout, offsetof(layout_t, checksum)))
        return BLOCK_BAD_CHECKSUM;

    /* A valid layout without monitors is how it gets disabled */
    if (layout->count == 0)
        return BLOCK_EMPTY;

    if (layout->count > LAYOUT_MAX_MONITORS)
        return BLOCK_BAD_CONTENTS;

    int per_output[NUM_SCREENS] = {0};

    for (int i = 0; i < layout->count; i++) {
        const monitor_t *m = &layout->monitors[i];

        if (m->output >= NUM_SCREENS || !m->w || !m->h || !m->os_w || !m->os_h)
            return BLOCK_BAD_CONTENTS;

        per_output[m->output]++;
    }

    /* Both outputs need a place for the cursor to be */
    for (int i = 0; i < NUM_SCREENS; i++)
        if (per_output[i] == 0 || per_output[i] > LAYOUT_MAX_PER_OUTPUT)
            return BLOCK_BAD_CONTENTS;

    return BLOCK_OK;
}

/* Finds the part of the side of 'a' which touches 'b', along that side */
static bool shared_border(rect_t a, rect_t b, enum layout_side_e side, int32_t tolerance, int32_t *lo, int32_t *hi) {
    int32_t gap;

    switch (side) {
        case SIDE_LEFT:   gap = a.x - (b.x + b.w); break;
        case SIDE_RIGHT:  gap = b.x - (a.x + a.w); break;
        case SIDE_TOP:    gap = a.y - (b.y + b.h); break;
        case SIDE_BOTTOM: gap = b.y - (a.y + a.h); break;
        default: return false;
    }

    if (gap < -tolerance || gap > tolerance)
        return false;

    if (side == SIDE_LEFT || side == SIDE_RIGHT) {
        *lo = MAX(a.y, b.y);
        *hi = MIN(a.y + a.h, b.y + b.h);
    } else {
        *lo = MAX(a.x, b.x);
        *hi = MIN(a.x + a.w, b.x + b.w);
    }

    return *hi - *lo >= MIN_SHARED;
}

static int16_t to_screen_coord(int64_t value, int32_t start, int32_t length) {
    int64_t result = ((value - (int64_t)start * MAX_SCREEN_COORD) + length / 2) / length;

    if (result < MIN_SCREEN_COORD)
        return MIN_SCREEN_COORD;

    if (result > MAX_SCREEN_COORD)
        return MAX_SCREEN_COORD;

    return result;
}

/* Where to push the cursor over the border both monitors share in the OS arrangement, as close
   as possible to where it is now. Returns false if they don't touch on that side. */
static bool find_exit(const monitor_t *from, const monitor_t *to, enum layout_side_e side, int16_t pos, int16_t *exit_pos) {
    const rect_t a = get_rect(from, true), b = get_rect(to, true);
    const bool vertical_side = side == SIDE_LEFT || side == SIDE_RIGHT;
    const int32_t start = vertical_side ? a.y : a.x, length = vertical_side ? a.h : a.w;
    int32_t lo, hi;

    if (!shared_border(a, b, side, OS_TOLERANCE, &lo, &hi))
        return false;

    /* Stay away from the ends of the shared border, in case the arrangement in the OS is
       slightly different from what we were told */
    const int32_t margin = MIN((hi - lo) / 4, 24);
    int64_t point        = (int64_t)start * MAX_SCREEN_COORD + (int64_t)pos * length;

    point = MAX(point, (int64_t)(lo + margin) * MAX_SCREEN_COORD);
    point = MIN(point, (int64_t)(hi - margin) * MAX_SCREEN_COORD);

    *exit_pos = to_screen_coord(point, start, length);
    return true;
}

/* Which monitor is next to 'from', on that side and at that position? The desk decides, also
   between monitors of the same computer. */
bool layout_find_target(const layout_t *layout, int from, enum layout_side_e side, int16_t pos, layout_target_t *target) {
    const monitor_t *current = &layout->monitors[from];
    const bool vertical_side = side == SIDE_LEFT || side == SIDE_RIGHT;
    const rect_t a           = get_rect(current, false);

    /* Position along the side, multiplied by MAX_SCREEN_COORD to keep the precision */
    const int64_t point = (int64_t)(vertical_side ? a.y : a.x) * MAX_SCREEN_COORD
                        + (int64_t)pos * (vertical_side ? a.h : a.w);

    for (int i = 0; i < layout->count; i++) {
        const monitor_t *other = &layout->monitors[i];
        const rect_t b         = get_rect(other, false);
        enum layout_side_e unused_side;
        layout_target_t unused_target;
        int32_t lo, hi;

        if (i == from || !shared_border(a, b, side, DESK_TOLERANCE, &lo, &hi))
            continue;

        if (point < (int64_t)lo * MAX_SCREEN_COORD || point > (int64_t)hi * MAX_SCREEN_COORD)
            continue;

        target->monitor = i;
        target->local   = other->output == current->output;
        target->direct  = target->local && find_exit(current, other, side, pos, &target->exit_pos);
        target->pos     = to_screen_coord(point, vertical_side ? b.y : b.x, vertical_side ? b.h : b.w);

        /* Same computer, but there is no way to get there */
        if (target->local && !target->direct && !layout_next_hop(layout, from, i, &unused_side, &unused_target))
            continue;

        return true;
    }

    return false;
}

/* Find a monitor in another layout, or -1 if that computer doesn't have it there */
int layout_same_monitor(const layout_t *layout, int monitor, const layout_t *other) {
    const monitor_t *wanted = &layout->monitors[monitor];

    for (int i = 0; i < other->count; i++)
        if (other->monitors[i].output == wanted->output
            && !memcmp(other->monitors[i].name, wanted->name, LAYOUT_NAME_LEN))
            return i;

    return -1;
}

/* The monitor we assume the cursor is on until we know better */
int layout_main_monitor(const layout_t *layout, int output) {
    int first = -1;

    for (int i = 0; i < layout->count; i++) {
        if (layout->monitors[i].output != output)
            continue;

        if (layout->monitors[i].flags & MONITOR_FLAG_MAIN)
            return i;

        if (first < 0)
            first = i;
    }

    return first < 0 ? 0 : first;
}

/* Side of 'from' which touches 'to' in the OS arrangement, and where to cross it */
static bool local_border(const layout_t *layout, int from, int to, enum layout_side_e *side, layout_target_t *target) {
    const rect_t a = get_rect(&layout->monitors[from], true), b = get_rect(&layout->monitors[to], true);
    int32_t lo, hi;

    if (from == to || layout->monitors[from].output != layout->monitors[to].output)
        return false;

    for (int s = SIDE_LEFT; s <= SIDE_BOTTOM; s++) {
        if (!shared_border(a, b, s, OS_TOLERANCE, &lo, &hi))
            continue;

        const bool vertical_side = s == SIDE_LEFT || s == SIDE_RIGHT;
        const int64_t middle     = (int64_t)(lo + hi) * MAX_SCREEN_COORD / 2;

        *side            = s;
        target->monitor  = to;
        target->local    = true;
        target->direct   = true;
        target->exit_pos = to_screen_coord(middle, vertical_side ? a.y : a.x, vertical_side ? a.h : a.w);
        target->pos      = to_screen_coord(middle, vertical_side ? b.y : b.x, vertical_side ? b.h : b.w);
        return true;
    }

    return false;
}

/* Is it safe to push the cursor against this side? Not if it could end up somewhere else. */
bool layout_has_local_neighbor(const layout_t *layout, int monitor, enum layout_side_e side) {
    const rect_t a = get_rect(&layout->monitors[monitor], true);
    int32_t lo, hi;

    for (int i = 0; i < layout->count; i++) {
        if (i == monitor || layout->monitors[i].output != layout->monitors[monitor].output)
            continue;

        if (shared_border(a, get_rect(&layout->monitors[i], true), side, OS_CLEARANCE, &lo, &hi))
            return true;
    }

    return false;
}

/* First step of the shortest way between two monitors of the same computer */
bool layout_next_hop(const layout_t *layout, int from, int to, enum layout_side_e *side, layout_target_t *target) {
    int queue[LAYOUT_MAX_MONITORS], head = 0, tail = 0;
    bool seen[LAYOUT_MAX_MONITORS] = {false};

    /* Search backwards from the destination, whoever reaches 'from' first is the next step */
    queue[tail++] = to;
    seen[to]      = true;

    while (head < tail) {
        const int current = queue[head++];

        if (local_border(layout, from, current, side, target))
            return true;

        for (int i = 0; i < layout->count; i++) {
            enum layout_side_e unused_side;
            layout_target_t unused_target;

            if (!seen[i] && i != from && local_border(layout, i, current, &unused_side, &unused_target)) {
                seen[i]       = true;
                queue[tail++] = i;
            }
        }
    }

    return false;
}
