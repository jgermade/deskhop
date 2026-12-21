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

#define ACCESS_KEYS       0x22               /* Left and right Shift */
#define ACCESS_HOLD_US    (1000 * 1000)      /* For how long they have to be held */
#define ACCESS_REQUEST_US (30 * 1000 * 1000) /* The page keeps on asking, forget about it if it's gone */

bool is_config_open(device_t *);
bool check_access(device_t *, const uart_packet_t *);
void close_access(device_t *);
bool is_confirmed(device_t *);
void access_task(device_t *);
void handle_access_msg(uart_packet_t *, device_t *);
