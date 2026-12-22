/*
 * This file is part of DeskHopper, based on DeskHop (https://github.com/hrvach/deskhop).
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, version 3.
 *
 * See the file LICENSE for the full license text.
 */

#include "inertia.h"

#define SECOND_US   1000000.0f
#define WINDOW_US   100000.0f /* The speed of the wheel is an average of about this long */
#define NOTCH_RATE  (SECOND_US / WINDOW_US)
#define MAX_SPEED   60.0f     /* Turning the wheel faster than this makes no difference */
#define MIN_SPEED   8.0f      /* Any slower and it looks like single notches */
#define FORGET_US   500000
#define DURATION_US 80000.0f  /* For each step of the setting */

/* How fast the wheel has to turn to start it: 51 with the setting at 1, 35 at 5 and 20 at 10 */
static float flick_rate(uint8_t detection) {
    return 35.0f + (INERTIA_DEFAULT - detection) * (detection < INERTIA_DEFAULT ? 4.0f : 3.0f);
}

/* As fast as the wheel at 5, from 0.4 to 1.75 times */
static float speed_factor(uint8_t speed) {
    return 0.25f + 0.15f * speed;
}

void inertia_check_settings(inertia_settings_t *settings) {
    if (settings->detection == 0 || settings->detection > INERTIA_MAX)
        settings->detection = INERTIA_DEFAULT;

    if (settings->speed == 0 || settings->speed > INERTIA_MAX)
        settings->speed = INERTIA_DEFAULT;

    if (settings->duration > INERTIA_MAX)
        settings->duration = 0;
}

void inertia_stop(inertia_t *inertia) {
    inertia->is_coasting = false;
    inertia->rate        = 0;
}

/* The wheel moved. Reports might come in bunches, so a single gap says little about the speed. */
void inertia_wheel(inertia_t *inertia, int8_t wheel, const inertia_settings_t *settings, uint32_t now) {
    const int8_t direction = wheel > 0 ? 1 : -1;
    const uint32_t gap     = now - inertia->last;

    if (direction != inertia->direction || gap > FORGET_US)
        inertia->rate = 0;

    inertia->rate *= WINDOW_US / (WINDOW_US + gap);
    inertia->rate += wheel * direction * NOTCH_RATE;
    inertia->direction   = direction;
    inertia->last        = now;
    inertia->is_coasting = settings->duration && inertia->rate >= flick_rate(settings->detection);

    if (inertia->is_coasting) {
        float speed = inertia->rate - NOTCH_RATE;

        if (speed > MAX_SPEED)
            speed = MAX_SPEED;

        inertia->speed = speed * speed_factor(settings->speed);

        /* Give the next notch time to come from the wheel */
        inertia->next = now + (uint32_t)(2 * SECOND_US / speed);
    }
}

int8_t inertia_step(inertia_t *inertia, const inertia_settings_t *settings, uint32_t now) {
    if (!inertia->is_coasting || (int32_t)(now - inertia->next) < 0)
        return 0;

    /* Only now, as a click right after the last notch was still meant to stop it */
    if (inertia->speed < MIN_SPEED || !settings->duration) {
        inertia_stop(inertia);
        return 0;
    }

    const float gap      = SECOND_US / inertia->speed;
    const float slowdown = settings->duration * DURATION_US;

    inertia->speed *= slowdown / (slowdown + gap);
    inertia->next = now + (uint32_t)gap;

    return inertia->direction;
}

uint8_t inertia_buttons(inertia_t *inertia, uint8_t buttons, const inertia_settings_t *settings) {
    if (buttons && inertia->is_coasting) {
        inertia_stop(inertia);

        if (settings->click)
            inertia->stopped_by = buttons;
    }

    inertia->stopped_by &= buttons;
    return buttons & ~inertia->stopped_by;
}
