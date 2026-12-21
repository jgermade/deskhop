/* Just enough of the firmware to run src/access.c on a computer */
#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <string.h>
#include "protocol.h"
#define KEYS_IN_USB_REPORT 6
#define CONFIG_MODE_TIMEOUT 300000000
#define BOARD_ROLE 1
typedef struct {
    uint8_t modifier, reserved, keycode[6];
} hid_keyboard_report_t;
typedef struct {
    uint8_t type, data[8], checksum;
} uart_packet_t;
#include "access_state.inc"
typedef struct {
    hid_keyboard_report_t local, remote_kbd_state;
    access_state_t access;
    uint8_t active_output;
    bool config_mode_active, config_page_seen, has_keyboard;
} device_t;
extern uint32_t now_us;
static inline uint32_t time_us_32(void) {
    return now_us;
}
bool verify_checksum(const uart_packet_t *);
bool validate_packet(const uart_packet_t *);
void queue_cfg_packet(uart_packet_t *, device_t *);
void blink_led(device_t *);
void load_config(device_t *);
void remap_start_capture(device_t *, bool);
void reset_config_timer(device_t *);
void send_value(uint8_t, enum packet_type_e);
void combine_kbd_states(device_t *, hid_keyboard_report_t *);
#include "access.h"
extern bool updating;
extern int update_cancels;
static inline bool is_updating(device_t *s) {
    return updating;
}
static inline void cancel_update(device_t *s) {
    update_cancels++;
}
