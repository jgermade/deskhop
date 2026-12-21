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

#define UPDATE_TIMEOUT_US (5 * 1000 * 1000)  /* The page is gone */
#define UPDATE_CONFIRM_US (30 * 1000 * 1000) /* It has everything, and somebody has to say yes */
#define UPDATE_ANSWER_US  (200 * 1000)       /* Let the last answer out, installing takes a few seconds */
#define UPDATE_ATTEMPTS   3

bool is_updating(device_t *);
bool handle_update_packet(const uart_packet_t *, device_t *);
void cancel_update(device_t *);
void update_task(device_t *);
