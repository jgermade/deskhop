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

#include <stdint.h>
#include "flash.h"
#include "keymap.h"
#include "inertia.h"
#include "layout.h"
#include "packet.h"
#include "screen.h"

typedef void (*action_handler_t)();

typedef struct { // Maps message type -> message handler function
    enum packet_type_e type;
    action_handler_t handler;
} uart_handler_t;

typedef struct {
    uint8_t modifier;                 // Which modifier is pressed
    uint8_t keys[KEYS_IN_USB_REPORT]; // Which keys need to be pressed
    uint8_t key_count;                // How many keys are pressed
    action_handler_t action_handler;  // What to execute when the key combination is detected
    bool pass_to_os;                  // True if we are to pass the key to the OS too
    bool acknowledge;                 // True if we are to notify the user about registering keypress
    bool exact;                       // True if no other modifiers can be pressed
} hotkey_combo_t;

typedef struct TU_ATTR_PACKED {
    uint8_t buttons;
    int16_t x;
    int16_t y;
    int8_t wheel;
    int8_t pan;
    uint8_t mode;
} mouse_report_t;

typedef struct {
    uint8_t tip_pressure;
    uint8_t buttons; // Digitizer buttons
    uint16_t x;      // X coordinate (0-32767)
    uint16_t y;      // Y coordinate (0-32767)
} touch_report_t;

typedef struct {
    uint8_t instance;
    uint8_t report_id;
    uint8_t type;
    uint8_t len;
    uint8_t data[RAW_PACKET_LENGTH];
} hid_generic_pkt_t;

typedef enum { IDLE, READING_PACKET, PROCESSING_PACKET } receiver_state_t;

typedef struct {
    uint32_t address;         // Address we're sending to the other box
    uint32_t checksum;
    uint16_t version;
    bool byte_done;           // Has the byte been successfully transferred
    uint8_t failed_copies;    // How many times did we end up with a wrong checksum
    uint32_t requested_at;    // When did we last ask for it
    uint32_t answered_at;     // When did we last receive one
    bool upgrade_in_progress; // True if firmware transfer from the other box is in progress
} fw_upgrade_state_t;

typedef struct {
    volatile uint8_t step; // One of update_status_e
    uint32_t address;      // How much we have
    uint32_t since;        // When did we start the step, or last hear from the page
} update_state_t;

typedef struct {
    uint32_t magic_header;
    uint32_t version;

    uint8_t force_mouse_boot_mode;
    uint8_t force_kbd_boot_protocol;

    uint8_t kbd_led_as_indicator;
    uint8_t hotkey_toggle;
    uint8_t enable_acceleration;

    uint8_t enforce_ports;
    uint16_t jump_threshold;

    output_t output[NUM_SCREENS];

    /* If not set to zero (previously reserved), gaming mode should be active by default */
    uint8_t gaming_mode_default;
    uint8_t led_mode;
    uint8_t profile; /* Layout profile in use */
    uint8_t _reserved;

    // Don't move it, or the saved settings would be lost
    uint32_t checksum;

    // Added later. The rest of the page was saved as zeros, see load_config
    inertia_settings_t inertia;
} config_t;

_Static_assert(offsetof(config_t, checksum) == 132, "The settings saved by other versions have to stay where they are");


typedef struct {
    input_state_t held; // Held right now, before remapping
    input_state_t sent; // What our computer thinks is held
    keymap_state_t engine;
    volatile bool keymap_changed; // The engine has to start over before using it

    int16_t x, y;       // Last position sent to our computer
    bool position_known;

    uint8_t wheel_held;      // Bitmask of WHEEL_* directions in use, they are released on their own
    uint32_t wheel_until[2]; // ... at this time, vertical and horizontal
    uint8_t wheel_sent;      // Directions we are scrolling to because of a remap
    uint32_t wheel_next;     // ... and when to do it again
    inertia_t inertia;
    int16_t wheel_x, wheel_y; // Where was the cursor the last time the wheel moved

    input_state_t seen;      // Last state, to know if there is something new to capture
    volatile bool capturing; // The config page is waiting for a combination
    volatile bool monitoring; // The config page shows what goes in and out, see protocol.h
    bool captured;           // ... and there is something held already
    volatile uint32_t capture_start;
} remap_state_t;

/* Permission for the config page when we are not in config mode, see access.c */
typedef struct {
    volatile bool open;    // Somebody agreed
    bool waiting;          // The page asked, waiting for the keys
    bool held;             // They are held...
    bool unsaved;          // The page changed something and didn't save it
    uint32_t held_since;   // ... since then
    uint32_t requested_at;
    uint32_t last_used;
} access_state_t;

/*==============================================================================
 *  Device State
 *==============================================================================*/
typedef struct {
    uint8_t kbd_dev_addr; // Address of the Keyboard device
    uint8_t kbd_instance; // Keyboard instance (d'uh - isn't this a useless comment)

    uint8_t keyboard_leds_desired[NUM_SCREENS];  // Desired state of keyboard LEDs (index 0 = A, index 1 = B)
    uint8_t keyboard_leds_actual[NUM_SCREENS];   // Actual state of keyboard LEDs
    uint64_t last_activity[NUM_SCREENS]; // Timestamp of the last input activity (-||-)
    uint32_t core1_last_loop_pass;       // Timestamp of last core1 loop execution
    uint8_t active_output;               // Currently selected output (0 = A, 1 = B)
    uint8_t board_role;                  // Which board are we running on? (0 = A, 1 = B, etc.)

    hid_keyboard_report_t local_kbd_states[MAX_DEVICES]; // Store keyboard states
    hid_keyboard_report_t remote_kbd_state;              // Store combined remote keyboard state
    uint8_t max_kbd_idx;                                 // Store largest kbd_idx seen

    int16_t pointer_x; // Store and update the location of our mouse pointer
    int16_t pointer_y;
    int16_t mouse_buttons; // Store and update the state of mouse buttons

    config_t config;       // Device configuration, loaded from flash or defaults used

    uint8_t block_staging[CONFIG_BLOCK_SIZE];    // Block being received, not validated yet
    layout_t profiles[LAYOUT_PROFILES];   // All of them, see profiles.c
    uint8_t profiles_stored;              // Bitmask, which ones have something
    layout_t layout;                      // Copy of the one in use, if layout_active is set
    uint8_t current_monitor[NUM_SCREENS]; // Monitor the cursor is on, for each output
    uint8_t monitor_known;                // Bitmask, outputs where that's not just a guess

    volatile uint8_t other_host;     // One of host_state_e, see presence.h
    volatile uint64_t other_seen_at; // ... last heartbeat from the other board
    uint8_t host_now;                // Ours
    uint8_t host_sent;               // ... and what we said about it
    uint16_t usb_frame;              // Last USB frame from our computer
    uint64_t frame_at;               // ... when did it change
    uint64_t wake_try_at;            // Somebody is using it and it's still asleep
    uint8_t other_host_now;          // What we think of the other one, for the config page
    uint16_t other_version;          // Firmware of the other board, from its heartbeat
    volatile bool wake_other;        // The cursor pushed against the border of a computer that is asleep
    volatile bool wake_ours;         // The other board asks to wake ours up
    uint64_t woken_at;               // ... last time we tried
    uint32_t wake_sent_at;           // When did we ask for the other one
    bool took_cursor;                // We already took it from a computer that is still off
    uint32_t other_off_since;        // When we found out that the computer we are using is off
    volatile bool layout_active;          // True if we have a valid layout

    keymap_t keymap;                      // Key remaps, used if keymap_active is set
    volatile bool keymap_active;          // True if we have a valid keymap
    remap_state_t remap;
    access_state_t access;

    bool cursor_watched;         // The config page shows where the cursor is, see cursor_task
    uint32_t cursor_watched_at;  // ... it asked this long ago
    uint32_t mouse_moved_at;     // ... our mouse last moved the cursor, 0 = never. A keyboard can look like a mouse too
    uint8_t cursor_sent[6];      // ... and this is what we told it last time

    queue_t hid_queue_out; // Queue that stores outgoing hid messages
    queue_t kbd_queue;     // Queue that stores keyboard reports
    queue_t mouse_queue;   // Queue that stores mouse reports
    queue_t uart_tx_queue; // Queue that stores outgoing packets

    hid_interface_t iface[MAX_DEVICES][MAX_INTERFACES]; // Store info about HID interfaces
    uart_packet_t in_packet;

    /* DMA */
    uint32_t dma_ptr;             // Stores info about DMA ring buffer last checked position
    uint32_t dma_rx_channel;      // DMA RX channel we're using to receive
    uint32_t dma_control_channel; // DMA channel that controls the RX transfer channel
    uint32_t dma_tx_channel;      // DMA TX channel we're using to send

    /* Firmware */
    fw_upgrade_state_t fw;           // State of the firmware upgrader
    update_state_t update;           // Firmware from the config page
    firmware_metadata_t _running_fw; // RAM copy of running fw metadata
    uint32_t fw_served_at;           // When did the other board last ask for our firmware, 0 = never
    bool reboot_requested;           // If set, stop updating watchdog
    uint64_t config_mode_timer;      // Counts how long are we to remain in config mode

    uint8_t page_buffer[FLASH_PAGE_SIZE]; // For firmware-over-serial upgrades

    /* Connection status flags */
    bool tud_connected;      // True when TinyUSB device successfully connects
    bool keyboard_connected; // True when our keyboard is connected locally
    bool mouse_connected;    // True when our mouse is connected locally

    /* Feature flags */
    bool mouse_zoom;         // True when "mouse zoom" is enabled
    bool switch_lock;        // True when device is prevented from switching
    bool onboard_led_state;  // True when LED is ON
    bool relative_mouse;     // True when relative mouse mode is used
    bool gaming_mode;        // True when gaming mode is on (relative passthru + lock)
    bool config_mode_active; // True when config mode is active
    bool has_keyboard;       // While the config page is in use, true if the keyboard is on this board
    bool config_page_seen;   // True once the config page has sent us something
    bool digitizer_active;   // True when digitizer Win/Mac workaround is active

    /* Onboard LED blinky (provide feedback when e.g. mouse connected) */
    int32_t  blinks_left;     // How many blink transitions are left
    uint32_t last_led_change; // Timestamp of the last time led state transitioned
} device_t;
/*==============================================================================*/


typedef struct {
    void (*exec)(device_t *state);
    uint64_t frequency;
    uint64_t next_run;
    bool *enabled;
} task_t;

enum os_type_e {
    LINUX   = 1,
    MACOS   = 2,
    WINDOWS = 3,
    ANDROID = 4,
    OTHER   = 255,
};

enum screen_pos_e {
    NONE   = 0,
    LEFT   = 1,
    RIGHT  = 2,
    MIDDLE = 3,
};

enum screensaver_mode_e {
    DISABLED   = 0,
    PONG       = 1,
    JITTER     = 2,
    MAX_SS_VAL = JITTER,
};

enum led_mode_e {
    LED_ACTIVE_OUTPUT = 0,
    LED_SHORT_IDLE    = 1,
    LED_LONG_IDLE     = 2,
    LED_STATUS_ONLY   = 3,
    LED_DISABLED      = 4,
};

extern const config_t default_config;
extern const config_t ADDR_CONFIG[];
extern const uint8_t ADDR_FW_METADATA[];
extern const uint8_t ADDR_FW_RUNNING[];
extern const uint8_t ADDR_FW_STAGING[];
extern const uint8_t ADDR_DISK_IMAGE[];
