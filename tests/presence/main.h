/* Just enough of the firmware to run src/presence.c on a computer */
#pragma once
#include <stdbool.h>
#include <stdint.h>
enum packet_type_e { HEARTBEAT_MSG = 12 };
typedef struct {
    uint8_t type;
    union {
        uint8_t data[8];
        uint16_t data16[4];
    };
} uart_packet_t;
typedef struct {
    int dummy;
} queue_t;
typedef struct {
    bool upgrade_in_progress;
} fw_upgrade_state_t;
typedef struct {
    uint16_t version;
} fw_info_t;
typedef struct {
    bool tud_connected, switch_lock, gaming_mode;
    uint8_t active_output;
    fw_info_t _running_fw;
    fw_upgrade_state_t fw;
    queue_t uart_tx_queue;
    volatile uint8_t other_host;
    volatile uint64_t other_seen_at;
    uint8_t host_now, host_sent, other_host_now;
    uint16_t usb_frame;
    uint64_t frame_at, wake_try_at, last_activity[2];
    volatile bool wake_other, wake_ours;
    bool took_cursor;
    uint16_t other_version;
    uint64_t woken_at;
    uint32_t wake_sent_at, other_off_since;
} device_t;
extern uint64_t now_us;
extern int board_role;
#define BOARD_ROLE board_role
static inline uint64_t time_us_64(void) { return now_us; }
static inline uint32_t time_us_32(void) { return now_us; }
bool tud_suspended(void);
bool tud_mounted(void);
uint16_t usb_frame_number(void);
void tud_remote_wakeup(void);
bool queue_try_add(queue_t *, const void *);
void set_active_output(device_t *, uint8_t);
uint16_t config_mode_seconds_left(device_t *);
void send_heartbeat(device_t *, bool);
void handle_host_state(device_t *, uint16_t);
void presence_task(device_t *);
void wake_host_task(device_t *);
