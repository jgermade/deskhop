/*
 * This file is part of DeskHopper, based on DeskHop (https://github.com/hrvach/deskhop).
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, version 3.
 *
 * See the file LICENSE for the full license text.
 */

/* Keeps on scrolling after a quick flick of the wheel, slower and slower. Turning it slowly, or
   slowing down before letting go, does nothing. */
#pragma once

#include <stdbool.h>
#include <stdint.h>

#define INERTIA_MAX     10
#define INERTIA_DEFAULT 5

/* Every one from 1 to INERTIA_MAX */
typedef struct {
    uint8_t detection; // How easily it starts
    uint8_t speed;     // How fast it starts
    uint8_t duration;  // How long it takes to slow down, 0 turns it off
    uint8_t click;     // Not zero if the click that stops it does nothing else
} inertia_settings_t;

typedef struct {
    float rate;       // How fast the wheel turns, in notches per second
    float speed;      // How fast we scroll on our own, same units
    uint32_t last;    // Last time the wheel moved
    uint32_t next;    // When is our next notch
    int8_t direction; // 1 up, -1 down
    bool is_coasting;
    uint8_t stopped_by; // Buttons pressed to stop it, until they are released
} inertia_t;

void inertia_wheel(inertia_t *, int8_t wheel, const inertia_settings_t *, uint32_t now);
void inertia_stop(inertia_t *);

/* Returns the notch to send now, or zero */
int8_t inertia_step(inertia_t *, const inertia_settings_t *, uint32_t now);

/* Returns the buttons without the ones that were only pressed to stop it */
uint8_t inertia_buttons(inertia_t *, uint8_t buttons, const inertia_settings_t *);

/* Zero is what older versions left there */
void inertia_check_settings(inertia_settings_t *);
