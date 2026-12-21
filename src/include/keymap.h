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
#include "protocol.h"

/*==============================================================================
 *  Key and mouse button remapping
 *
 *  Any combination of keys and mouse buttons can become any other combination. It's
 *  applied by the board connected to the active output, the only one that knows about
 *  every key and button no matter which board they are connected to.
 *
 *  Hotkeys are checked before this, so they can't be remapped (or lost).
 *==============================================================================*/

#define KEYMAP_MAGIC          0x50414D4B /* "KMAP" */
#define KEYMAP_VERSION        1
#define KEYMAP_MAX_RULES      20
#define KEYMAP_KEYS_PER_COMBO 3
#define KEYMAP_REPORT_KEYS    6

/* The wheel, as if it had a key for each direction. Usages reserved in the HID tables, after the
   ones we take for the mouse buttons. */
#define WHEEL_UP     0xF0
#define WHEEL_DOWN   0xF1
#define WHEEL_LEFT   0xF2
#define WHEEL_RIGHT  0xF3
#define WHEEL_COUNT  4

typedef struct __attribute__((packed)) {
    uint8_t modifiers; // Same bits as in the HID keyboard report
    uint8_t buttons;   // Same bits as in the HID mouse report
    uint8_t keys[KEYMAP_KEYS_PER_COMBO]; // HID usages or WHEEL_*, 0 = unused
} combo_t;

typedef struct __attribute__((packed)) {
    combo_t from;
    combo_t to;       // Might be empty, to disable something
    uint8_t outputs;  // Bitmask, bit 0 = output A, bit 1 = output B
    uint8_t _reserved;
} keymap_rule_t;

typedef struct __attribute__((packed)) {
    uint32_t magic;
    uint8_t version;
    uint8_t count;
    uint16_t _reserved;
    keymap_rule_t rules[KEYMAP_MAX_RULES];
    uint32_t checksum; // CRC32 of everything above
} keymap_t;

_Static_assert(sizeof(keymap_t) == CONFIG_BLOCK_SIZE, "The config page depends on this size");

/* Everything that is held down. The config page gets it like this when capturing. */
typedef struct __attribute__((packed)) {
    uint8_t modifiers;
    uint8_t buttons;
    uint8_t keys[KEYMAP_REPORT_KEYS];
} input_state_t;

/* One bit for each HID usage. Modifiers are 0xE0 - 0xE7, as in the HID tables, and mouse
   buttons take the reserved usages after them. */
typedef struct {
    uint32_t bits[8];
} key_set_t;

typedef struct {
    /* Worked out by keymap_reset, there might be a thousand mouse reports per second */
    key_set_t triggers[KEYMAP_MAX_RULES];
    uint8_t order[KEYMAP_MAX_RULES]; // Bigger combinations first
    uint8_t count;
    uint32_t skipped;                // Bitmask of rules not to be used
    bool uses_wheel;                 // There are rules triggered by the wheel

    input_state_t last_in, last_out;
    key_set_t held;   // What was held the last time
    key_set_t muted;  // Used by a rule, not to be passed on until released
    key_set_t dead;   // Same, and it can't trigger other rules either
    uint32_t active;  // Bitmask of rules in use
    uint8_t trigger[KEYMAP_MAX_RULES]; // Last key pressed for each of them
} keymap_state_t;

enum block_status_e keymap_validate(const keymap_t *);
void keymap_reset(const keymap_t *, keymap_state_t *, bool keep_left_click);
void keymap_apply(const keymap_t *, keymap_state_t *, uint8_t output, const input_state_t *in, input_state_t *out);
