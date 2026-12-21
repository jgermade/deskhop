/* Just enough of the firmware to run src/update.c on a computer */
#pragma once
#include <setjmp.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>
#include "protocol.h"
#define FLASH_PAGE_SIZE 256
#define FLASH_SECTOR_SIZE 4096
#define STAGING_IMAGE_SIZE (256 * 1024)
#define XIP_BASE 0
#define PACKET_DATA_LENGTH 8
#define FIRMWARE_METADATA_MAGIC 0xf00d
#define DISABLE_FW_UPGRADE disabled
#define PICO_DEFAULT_LED_PIN 0
typedef struct __attribute__((packed)) {
    uint32_t magic;
    uint16_t version;
    uint32_t checksum;
} firmware_metadata_t;
typedef struct {
    uint8_t type;
    union {
        uint8_t data[8];
        uint32_t data32[2];
    };
    uint8_t checksum;
} __attribute__((packed)) uart_packet_t;
typedef struct {
    struct {
        volatile uint8_t step;
        uint32_t address, since;
    } update;
    struct {
        bool held;
    } access;
    firmware_metadata_t _running_fw;
    bool config_mode_active, reboot_requested;
} device_t;
/* En la placa son direcciones de 32 bits: aqui, posiciones de esta memoria */
extern uint8_t flash[2 * STAGING_IMAGE_SIZE];
#define ADDR_FW_RUNNING flash
#define ADDR_FW_STAGING (flash + STAGING_IMAGE_SIZE)
extern bool disabled;
uint32_t time_us_32(void);
uint32_t calc_crc32(const uint8_t *, size_t);
void write_at(const uint8_t *, uint8_t *);
void erase_at(const uint8_t *, int);
bool verify_checksum(const uart_packet_t *);
void queue_cfg_packet(uart_packet_t *, device_t *);
bool is_copying_firmware(device_t *);
bool is_confirmed(device_t *);
void reset_config_timer(device_t *);
void reset_usb_boot(int, int);
static inline void toggle_led(void) {}
static inline void watchdog_update(void) {}
static inline uint32_t save_and_disable_interrupts(void) {
    return 0;
}
static inline void restore_interrupts(uint32_t i) {}
void write_flash_page(uint32_t, uint8_t *);
void flash_range_erase(uint32_t, int);
void flash_range_program(uint32_t, const uint8_t *, int);
#include "update.h"
