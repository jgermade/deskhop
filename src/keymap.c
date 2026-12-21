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

/* Decides what to send for what is being held. No hardware access here, so it can be tested on a PC. */

#include <stddef.h>
#include "main.h"

#define FIRST_KEY      0x04 /* Lower ones are errors reported by the keyboard */
#define FIRST_MODIFIER 0xE0
#define FIRST_BUTTON   0xE8
#define LEFT_BUTTON    0x01
#define MODIFIERS_WORD (FIRST_MODIFIER / 32) /* They have the last word of the set, along with the buttons */

/* ==================================================== *
 * Sets of keys
 * ==================================================== */

static inline void set_add(key_set_t *set, uint8_t key) {
    set->bits[key / 32] |= 1u << (key % 32);
}

static inline bool set_has(const key_set_t *set, uint8_t key) {
    return set->bits[key / 32] & (1u << (key % 32));
}

/* True if everything in 'a' is also in 'b' */
static bool set_contains(const key_set_t *b, const key_set_t *a) {
    for (int i = 0; i < 8; i++)
        if (a->bits[i] & ~b->bits[i])
            return false;

    return true;
}

static bool set_overlaps(const key_set_t *a, const key_set_t *b) {
    for (int i = 0; i < 8; i++)
        if (a->bits[i] & b->bits[i])
            return true;

    return false;
}

static void set_union(key_set_t *dst, const key_set_t *src) {
    for (int i = 0; i < 8; i++)
        dst->bits[i] |= src->bits[i];
}

static void set_intersect(key_set_t *dst, const key_set_t *src) {
    for (int i = 0; i < 8; i++)
        dst->bits[i] &= src->bits[i];
}

static int set_size(const key_set_t *set) {
    int size = 0;

    for (int i = 0; i < 8; i++)
        size += __builtin_popcount(set->bits[i]);

    return size;
}

static key_set_t make_set(uint8_t modifiers, uint8_t buttons, const uint8_t *keys, int count) {
    key_set_t set = {0};

    for (int i = 0; i < count; i++)
        if (keys[i] >= FIRST_KEY)
            set_add(&set, keys[i]);

    set.bits[MODIFIERS_WORD] |= modifiers | (uint32_t)buttons << (FIRST_BUTTON - FIRST_MODIFIER);
    return set;
}

static key_set_t without_modifiers(key_set_t set) {
    set.bits[MODIFIERS_WORD] &= ~0xFFu;
    return set;
}

static key_set_t trigger_set(const keymap_rule_t *rule) {
    return make_set(rule->from.modifiers, rule->from.buttons, rule->from.keys, KEYMAP_KEYS_PER_COMBO);
}

/* ==================================================== *
 * Validation
 * ==================================================== */

static bool is_wheel(uint8_t key) {
    return key >= WHEEL_UP && key < WHEEL_UP + WHEEL_COUNT;
}

static bool valid_combo(const combo_t *combo) {
    for (int i = 0; i < KEYMAP_KEYS_PER_COMBO; i++)
        if (combo->keys[i] && (combo->keys[i] < FIRST_KEY || combo->keys[i] >= FIRST_MODIFIER) && !is_wheel(combo->keys[i]))
            return false;

    return true;
}

enum block_status_e keymap_validate(const keymap_t *keymap) {
    if (keymap->magic != KEYMAP_MAGIC || keymap->version != KEYMAP_VERSION)
        return BLOCK_BAD_HEADER;

    if (keymap->checksum != calc_crc32((const uint8_t *)keymap, offsetof(keymap_t, checksum)))
        return BLOCK_BAD_CHECKSUM;

    if (keymap->count == 0)
        return BLOCK_EMPTY;

    if (keymap->count > KEYMAP_MAX_RULES)
        return BLOCK_BAD_CONTENTS;

    for (int i = 0; i < keymap->count; i++) {
        const keymap_rule_t *rule = &keymap->rules[i];
        const key_set_t trigger   = trigger_set(rule);

        if (!valid_combo(&rule->from) || !valid_combo(&rule->to) || set_size(&trigger) == 0)
            return BLOCK_BAD_CONTENTS;
    }

    return BLOCK_OK;
}

/* ==================================================== *
 * Remapping
 * ==================================================== */

/* Is there anything in this rule that a bigger one isn't using already? Sharing is fine as long
   as they have a different key, e.g. holding Ctrl for Ctrl+H and Ctrl+L. */
static bool has_something_left(const key_set_t *trigger, const key_set_t *used) {
    const key_set_t keys = without_modifiers(*trigger);

    return !set_contains(used, set_size(&keys) ? &keys : trigger);
}

static void add_key(input_state_t *out, uint8_t key) {
    for (int i = 0; i < KEYMAP_REPORT_KEYS; i++) {
        if (out->keys[i] == key)
            return;

        if (out->keys[i] == 0) {
            out->keys[i] = key;
            return;
        }
    }
}

/* Start over, with nothing held. Has to be called before using a new keymap. With keep_left_click,
   the left button is always a left click unless it's combined with something else. */
void keymap_reset(const keymap_t *keymap, keymap_state_t *state, bool keep_left_click) {
    memset(state, 0, sizeof(*state));
    state->count = MIN(keymap->count, KEYMAP_MAX_RULES);

    for (int i = 0; i < state->count; i++) {
        int position = i;
        state->triggers[i] = trigger_set(&keymap->rules[i]);

        if (keep_left_click && keymap->rules[i].from.buttons == LEFT_BUTTON && set_size(&state->triggers[i]) == 1)
            state->skipped |= 1u << i;

        for (int j = 0; j < KEYMAP_KEYS_PER_COMBO; j++)
            state->uses_wheel |= is_wheel(keymap->rules[i].from.keys[j]);

        for (; position > 0; position--) {
            const uint8_t previous = state->order[position - 1];
            if (set_size(&state->triggers[previous]) >= set_size(&state->triggers[i]))
                break;

            state->order[position] = previous;
        }

        state->order[position] = i;
    }
}

void keymap_apply(const keymap_t *keymap, keymap_state_t *state, uint8_t output, const input_state_t *in, input_state_t *out) {
    /* Nothing new, the mouse has just moved */
    if (memcmp(in, &state->last_in, sizeof(*in)) == 0) {
        *out = state->last_out;
        return;
    }

    const key_set_t held = make_set(in->modifiers, in->buttons, in->keys, KEYMAP_REPORT_KEYS);
    key_set_t used       = {0};
    uint32_t active      = 0;

    /* Whatever has been released starts over */
    set_intersect(&state->muted, &held);
    set_intersect(&state->dead, &held);

    /* Letting go of Ctrl before C in Ctrl+C must not type a C */
    for (int i = 0; i < state->count; i++)
        if ((state->active & (1u << i)) && !set_contains(&held, &state->triggers[i]) && set_has(&held, state->trigger[i]))
            set_add(&state->dead, state->trigger[i]);

    /* Bigger combinations go first, so Ctrl+C wins over C */
    for (int n = 0; n < state->count; n++) {
        const int i              = state->order[n];
        const key_set_t *trigger = &state->triggers[i];
        const key_set_t keys     = without_modifiers(*trigger);

        if ((state->skipped & (1u << i)) || !(keymap->rules[i].outputs & output) || !set_contains(&held, trigger))
            continue;

        if (set_overlaps(trigger, &state->dead) || !has_something_left(trigger, &used))
            continue;

        active |= 1u << i;
        set_union(&used, trigger);
        set_union(&state->muted, &keys);

        if (state->active & (1u << i))
            continue;

        /* It has just started, remember which key did it */
        state->trigger[i] = 0;
        for (int key = FIRST_KEY; key < 256; key++)
            if (set_has(&keys, key) && !set_has(&state->held, key))
                state->trigger[i] = key;
    }

    /* Modifiers go on as soon as no rule is using them, the rest has to be released first */
    const uint32_t blocked = used.bits[MODIFIERS_WORD] | state->muted.bits[MODIFIERS_WORD] | state->dead.bits[MODIFIERS_WORD];

    memset(out, 0, sizeof(*out));
    out->modifiers = in->modifiers & ~blocked;
    out->buttons   = in->buttons & ~(blocked >> (FIRST_BUTTON - FIRST_MODIFIER));

    for (int i = 0; i < KEYMAP_REPORT_KEYS; i++)
        if (in->keys[i] && !set_has(&state->muted, in->keys[i]) && !set_has(&state->dead, in->keys[i]))
            add_key(out, in->keys[i]);

    for (int i = 0; i < state->count; i++) {
        if (!(active & (1u << i)))
            continue;

        const combo_t *to = &keymap->rules[i].to;
        out->modifiers |= to->modifiers;
        out->buttons |= to->buttons;

        for (int j = 0; j < KEYMAP_KEYS_PER_COMBO; j++)
            if (to->keys[j])
                add_key(out, to->keys[j]);
    }

    state->held     = held;
    state->active   = active;
    state->last_in  = *in;
    state->last_out = *out;
}
