/* Just enough of the firmware to run src/keymap.c and src/remap.c on a computer */
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#define MIN(a, b) ((a) < (b) ? (a) : (b))
#include "protocol.h"
#include "keymap.h"
#include "inertia.h"
#include <stdlib.h>
typedef struct {
    input_state_t held; // Held right now, before remapping
    input_state_t sent; // What our computer thinks is held
    keymap_state_t engine;
    volatile bool keymap_changed; // The engine has to start over before using it

    int16_t x, y; // Last position sent to our computer
    bool position_known;

    uint8_t wheel_held;      // Bitmask of WHEEL_* directions in use, they are released on their own
    uint32_t wheel_until[2]; // ... at this time, vertical and horizontal
    uint8_t wheel_sent;      // Directions we are scrolling to because of a remap
    uint32_t wheel_next;     // ... and when to do it again
    inertia_t inertia;
    int16_t wheel_x, wheel_y;

    input_state_t seen;      // Last state, to know if there is something new to capture
    volatile bool capturing; // The config page is waiting for a combination
    volatile bool monitoring; // The config page shows what goes in and out, see protocol.h
    bool captured;           // ... and there is something held already
    volatile uint32_t capture_start;
} remap_state_t;
enum { ABSOLUTE = 0, RELATIVE = 1, MACOS = 2 };
#define BOARD_ROLE 1
#define __dmb()
#define CAPTURE_TIMEOUT_US 10000000
typedef struct {
    uint8_t modifier, reserved, keycode[6];
} hid_keyboard_report_t;
typedef struct __attribute__((packed)) {
    uint8_t buttons;
    int16_t x, y;
    int8_t wheel, pan;
    uint8_t mode;
} mouse_report_t;
typedef struct {
    uint8_t type, data[8], checksum;
} uart_packet_t;
typedef struct {
    struct {
        struct {
            int os;
        } output[2];
        inertia_settings_t inertia;
    } config;
    keymap_t keymap;
    volatile bool keymap_active;
    remap_state_t remap;
    bool config_mode_active, gaming_mode, layout_active;
} device_t;
extern uint32_t now_us;
static inline uint32_t time_us_32(void) {
    return now_us;
}
uint32_t calc_crc32(const uint8_t *, size_t);
void queue_kbd_report(hid_keyboard_report_t *, device_t *);
void queue_mouse_report(mouse_report_t *, device_t *);
void queue_cfg_packet(uart_packet_t *, device_t *);
void send_keyboard_to_host(device_t *, const hid_keyboard_report_t *);
void send_mouse_to_host(device_t *, const mouse_report_t *);
bool remap_capturing(device_t *);
void remap_release(device_t *);
void remap_start_capture(device_t *, bool);
void remap_start_monitor(device_t *, bool);
void remap_task(device_t *);
