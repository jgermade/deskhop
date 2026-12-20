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

/* Display layout: validation, legacy conversion and loading. No Pico SDK here,
   so test/ can build it on a computer. See layout.h. */

#include <string.h>

#include "layout.h"

#define POS_RIGHT 2 /* enum screen_pos_e: RIGHT */

uint32_t layout_checksum(const layout_t *layout) {
    return calc_crc32((const uint8_t *)layout, offsetof(layout_t, checksum));
}

void layout_seal(layout_t *layout) {
    layout->magic    = LAYOUT_MAGIC;
    layout->version  = LAYOUT_VERSION;
    layout->checksum = layout_checksum(layout);
}

static layout_result_t result(uint8_t code, uint8_t detail) {
    return (layout_result_t){.code = code, .detail = detail};
}

static bool name_ok(const char *name) {
    return name[LAYOUT_NAME_LEN - 1] == '\0';
}

static bool display_ok(const display_t *d) {
    int32_t x = d->x_mm, y = d->y_mm;

    return d->w_mm >= LAYOUT_MIN_SIZE_MM && d->w_mm <= LAYOUT_MAX_SIZE_MM
        && d->h_mm >= LAYOUT_MIN_SIZE_MM && d->h_mm <= LAYOUT_MAX_SIZE_MM
        && x >= -LAYOUT_MAX_COORD_MM && x + d->w_mm <= LAYOUT_MAX_COORD_MM
        && y >= -LAYOUT_MAX_COORD_MM && y + d->h_mm <= LAYOUT_MAX_COORD_MM;
}

/* Touching edges are fine (that is how crossings are described), sharing area is not. */
static bool overlap(const display_t *a, const display_t *b) {
    int32_t left   = a->x_mm > b->x_mm ? a->x_mm : b->x_mm;
    int32_t right  = (a->x_mm + a->w_mm) < (b->x_mm + b->w_mm) ? (a->x_mm + a->w_mm) : (b->x_mm + b->w_mm);
    int32_t top    = a->y_mm > b->y_mm ? a->y_mm : b->y_mm;
    int32_t bottom = (a->y_mm + a->h_mm) < (b->y_mm + b->h_mm) ? (a->y_mm + a->h_mm) : (b->y_mm + b->h_mm);

    return right > left && bottom > top;
}

static layout_result_t validate_profile(const layout_t *layout, uint8_t idx) {
    const profile_t *p = &layout->profiles[idx];
    uint8_t count[LAYOUT_NUM_OUTPUTS] = {0};

    for (uint8_t i = 0; i < layout->display_count; i++) {
        uint8_t owner = p->owner[i];

        if (owner == LAYOUT_OWNER_NONE)
            continue;

        if (owner >= LAYOUT_NUM_OUTPUTS)
            return result(LAYOUT_ERR_OWNER, idx);

        if (++count[owner] > LAYOUT_MAX_PER_OUTPUT)
            return result(LAYOUT_ERR_TOO_MANY, idx);

        const resolution_t *r = &p->res[i];
        if (r->w < LAYOUT_MIN_RES || r->w > LAYOUT_MAX_RES || r->h < LAYOUT_MIN_RES || r->h > LAYOUT_MAX_RES)
            return result(LAYOUT_ERR_RESOLUTION, idx);
    }

    for (uint8_t out = 0; out < LAYOUT_NUM_OUTPUTS; out++) {
        uint8_t primary = p->primary[out];

        /* An output may have no display in a profile (e.g. a switch took it away) */
        if (count[out] == 0) {
            if (primary != LAYOUT_NO_DISPLAY)
                return result(LAYOUT_ERR_PRIMARY, idx);
            continue;
        }

        if (primary >= layout->display_count || p->owner[primary] != out)
            return result(LAYOUT_ERR_PRIMARY, idx);
    }

    if (p->hotkey > LAYOUT_MAX_PROFILES)
        return result(LAYOUT_ERR_HOTKEY, idx);

    for (uint8_t j = 0; j < idx; j++)
        if (p->hotkey && layout->profiles[j].hotkey == p->hotkey)
            return result(LAYOUT_ERR_HOTKEY, idx);

    if (!name_ok(p->name))
        return result(LAYOUT_ERR_NAME, LAYOUT_MAX_DISPLAYS + idx);

    return result(LAYOUT_OK, 0);
}

layout_result_t layout_validate(const layout_t *layout) {
    if (layout->magic != LAYOUT_MAGIC || layout->version != LAYOUT_VERSION)
        return result(LAYOUT_ERR_HEADER, 0);

    if (layout->checksum != layout_checksum(layout))
        return result(LAYOUT_ERR_CHECKSUM, 0);

    if (layout->display_count < 1 || layout->display_count > LAYOUT_MAX_DISPLAYS
        || layout->profile_count < 1 || layout->profile_count > LAYOUT_MAX_PROFILES
        || layout->active_profile >= layout->profile_count)
        return result(LAYOUT_ERR_COUNTS, 0);

    for (uint8_t i = 0; i < layout->display_count; i++) {
        if (!display_ok(&layout->displays[i]))
            return result(LAYOUT_ERR_DISPLAY, i);

        for (uint8_t j = 0; j < i; j++)
            if (overlap(&layout->displays[i], &layout->displays[j]))
                return result(LAYOUT_ERR_OVERLAP, i);

        if (!name_ok(layout->display_name[i]))
            return result(LAYOUT_ERR_NAME, i);
    }

    for (uint8_t i = 0; i < layout->profile_count; i++) {
        layout_result_t res = validate_profile(layout, i);
        if (res.code != LAYOUT_OK)
            return res;
    }

    for (uint8_t out = 0; out < LAYOUT_NUM_OUTPUTS; out++)
        if (!name_ok(layout->output_name[out]))
            return result(LAYOUT_ERR_NAME, LAYOUT_MAX_DISPLAYS + LAYOUT_MAX_PROFILES + out);

    return result(LAYOUT_OK, 0);
}

/* Legacy model: one row of identical displays per output, the first one next to the
   other computer and the rest going outwards ("B2 B1 | A1 A2 A3" in mouse.c). Same
   conversion as fromLegacy() in the web page. */
void layout_from_legacy(layout_t *layout, const output_t outputs[LAYOUT_NUM_OUTPUTS]) {
    memset(layout, 0, sizeof(layout_t));

    /* +1 = this output is on the right, -1 = on the left */
    int dir[LAYOUT_NUM_OUTPUTS];
    for (int out = 0; out < LAYOUT_NUM_OUTPUTS; out++)
        dir[out] = outputs[out].pos == POS_RIGHT ? 1 : -1;

    /* Both on the same side can't be drawn: fall back to the defaults, A right of B */
    if (dir[0] == dir[1]) {
        dir[0] = 1;
        dir[1] = -1;
    }

    profile_t *p = &layout->profiles[0];
    uint8_t n    = 0;

    for (int out = 0; out < LAYOUT_NUM_OUTPUTS; out++) {
        uint32_t screens = outputs[out].screen_count;

        if (screens < 1)
            screens = 1;
        if (screens > LAYOUT_MAX_PER_OUTPUT)
            screens = LAYOUT_MAX_PER_OUTPUT;

        p->primary[out] = n;

        for (uint32_t i = 0; i < screens; i++, n++) {
            int32_t x = dir[out] > 0 ? (int32_t)i * LAYOUT_LEGACY_W_MM : -(int32_t)(i + 1) * LAYOUT_LEGACY_W_MM;

            layout->displays[n] = (display_t){
                .x_mm = (int16_t)x,
                .y_mm = 0,
                .w_mm = LAYOUT_LEGACY_W_MM,
                .h_mm = LAYOUT_LEGACY_H_MM,
            };

            p->owner[n] = (uint8_t)out;
            p->res[n]   = (resolution_t){.w = LAYOUT_LEGACY_RES_W, .h = LAYOUT_LEGACY_RES_H};

            char *name = layout->display_name[n];
            name[0]    = (char)('A' + out);
            name[1]    = (char)('1' + i);
        }

        memcpy(layout->output_name[out], out ? "Computer B" : "Computer A", sizeof("Computer A"));
    }

    for (uint8_t i = n; i < LAYOUT_MAX_DISPLAYS; i++)
        p->owner[i] = LAYOUT_OWNER_NONE;

    memcpy(p->name, "Default", sizeof("Default"));
    p->hotkey = 1;

    layout->display_count  = n;
    layout->profile_count  = 1;
    layout->active_profile = 0;

    layout_seal(layout);
}

bool layout_load(layout_t *layout, const layout_t *stored, const output_t outputs[LAYOUT_NUM_OUTPUTS]) {
    if (layout_validate(stored).code == LAYOUT_OK) {
        memcpy(layout, stored, sizeof(layout_t));
        return true;
    }

    layout_from_legacy(layout, outputs);
    return false;
}
