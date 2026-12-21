/* Just enough of the firmware to run src/profiles.c and src/layout.c on a computer */
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include "constants.h"
#include "layout.h"
#define MAX(a, b) ((a) > (b) ? (a) : (b))
#define MIN(a, b) ((a) < (b) ? (a) : (b))
#define HID_KEY_1 0x1E
#define __dmb()
typedef struct {
    uint8_t modifier, reserved, keycode[6];
} hid_keyboard_report_t;
typedef struct {
    uint8_t type, data[8], checksum;
} uart_packet_t;
typedef struct {
    struct {
        uint8_t profile;
    } config;
    layout_t profiles[LAYOUT_PROFILES], layout;
    uint8_t profiles_stored, current_monitor[NUM_SCREENS], monitor_known;
    volatile bool layout_active;
} device_t;
extern layout_t flash[LAYOUT_PROFILES];
#define ADDR_PROFILE(n) (&flash[n])
uint32_t calc_crc32(const uint8_t *, size_t);
bool is_config_open(device_t *);
bool key_in_report(uint8_t, const hid_keyboard_report_t *);
void queue_cfg_packet(uart_packet_t *, device_t *);
void save_config(device_t *);
void blink_led(device_t *);
void send_value(uint8_t, enum packet_type_e);
void load_layouts(device_t *);
void forget_layouts(device_t *);
enum block_status_e apply_layout(device_t *, uint8_t, const layout_t *);
void profile_hotkey_handler(device_t *, hid_keyboard_report_t *);
void handle_profile_msg(uart_packet_t *, device_t *);
