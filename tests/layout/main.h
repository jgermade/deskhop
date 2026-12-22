/* Just enough of the firmware to run src/mouse.c and src/layout.c on a computer */
#pragma once
#include <stdarg.h>
#include <stddef.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
typedef struct {
    int dummy;
} queue_t;
#include "constants.h"
#include "screen.h"
#include "layout.h"
enum os_type_e { LINUX = 1, MACOS = 2, WINDOWS = 3, ANDROID = 4, OTHER = 255 };
enum screen_pos_e { NONE = 0, LEFT = 1, RIGHT = 2, MIDDLE = 3 };
#define MOUSE_REPORT_LENGTH 8
#define HID_PROTOCOL_BOOT 0
typedef struct __attribute__((packed)) {
    uint8_t buttons;
    int16_t x, y;
    int8_t wheel, pan;
    uint8_t mode;
} mouse_report_t;
typedef struct {
    int32_t move_x, move_y, wheel, pan, buttons;
} mouse_values_t;
typedef struct {
    uint8_t buttons;
    int8_t x, y, wheel, pan;
} hid_mouse_report_t;
typedef struct {
    uint8_t report_id;
} report_val_t;
typedef struct {
    report_val_t move_x, move_y, wheel, pan, buttons;
} mouse_t;
typedef struct {
    int protocol;
    bool uses_report_id;
    mouse_t mouse;
} hid_interface_t;
typedef struct {
    bool enable_acceleration;
    uint16_t jump_threshold;
    output_t output[2];
} config_t;
typedef struct {
    config_t config;
    int16_t pointer_x, pointer_y, mouse_buttons;
    uint32_t mouse_moved_at;
    uint8_t active_output;
    bool mouse_zoom, switch_lock, relative_mouse, gaming_mode, tud_connected;
    uint64_t last_activity[2];
    uint8_t board_role;
    queue_t mouse_queue;
    layout_t layout;
    uint8_t current_monitor[2]; uint8_t monitor_known;
    volatile uint8_t other_host;
    volatile uint64_t other_seen_at;
    volatile bool wake_other, wake_ours;
    uint8_t host_now;
    volatile bool layout_active, keymap_active;
    queue_t kbd_queue;
} device_t;
extern device_t global_state;
extern uint32_t now_us;
#define BOARD_ROLE 1
#define MAX(a, b) ((a) > (b) ? (a) : (b))
#define MIN(a, b) ((a) < (b) ? (a) : (b))
uint32_t calc_crc32(const uint8_t *, size_t);
static inline uint64_t time_us_64(void) {
    return now_us;
}
static inline uint32_t time_us_32(void) {
    return now_us;
}
int32_t get_report_value(uint8_t *, int, report_val_t *);
void queue_mouse_report(mouse_report_t *, device_t *);
void output_mouse_report(mouse_report_t *, device_t *);
void queue_packet(const uint8_t *, int, int);
void set_active_output(device_t *, uint8_t);
bool tud_mouse_report(uint8_t, uint8_t, int16_t, int16_t, int8_t, int8_t);
bool tud_suspended(void);
void tud_remote_wakeup(void);
bool tud_hid_n_ready(uint8_t);
int tud_hid_n_get_protocol(uint8_t);
bool queue_try_peek(queue_t *, void *);
bool queue_try_remove(queue_t *, void *);
bool queue_try_add(queue_t *, const void *);
#define LAYOUT_OK BLOCK_OK
static inline bool queue_is_empty(queue_t *q) {
    return true;
}
#define send_mouse_to_host(s, r) queue_mouse_report((mouse_report_t *)(r), s)
