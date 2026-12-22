// Dos placas unidas por un cable que pierde y retrasa mensajes. Imagen de 64 KB para ir rapido.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <stdbool.h>
#define FLASH_PAGE_SIZE 256
#define FLASH_SECTOR_SIZE 4096
#define STAGING_IMAGE_SIZE 65536
#define XIP_BASE 0
#define ADDR_FW_RUNNING (cur->flash)
#define DISABLE_FW_UPGRADE 0
#define MAX(a, b) ((a) > (b) ? (a) : (b))
#define TU_U32_BYTE0(x) ((x) & 0xff)
#define PICO_DEFAULT_LED_PIN 0
#define PACKET_DATA_LENGTH 8
#define FW_COPY_RETRY_US 50000
#define FW_COPY_TIMEOUT_US 2000000
#define FW_COPY_ATTEMPTS 3
#define MAGIC_WORD_1 1
#define MAGIC_WORD_2 2
#define MAGIC_WORD_3 3
enum packet_type_e { HEARTBEAT_MSG = 1, REQUEST_BYTE_MSG = 24, RESPONSE_BYTE_MSG = 25, CONFIG_MODE_MSG = 31 };
typedef struct {
    uint8_t type;
    union {
        uint8_t data[8];
        uint16_t data16[4];
        uint32_t data32[2];
    };
} uart_packet_t;
typedef struct {
    uint32_t address, checksum;
    uint16_t version;
    bool byte_done;
    uint8_t failed_copies;
    uint32_t requested_at, answered_at;
    bool upgrade_in_progress;
} fw_upgrade_state_t;
typedef struct {
    uint16_t version;
    uint32_t checksum;
} meta_t;
typedef struct {
    int x;
} hid_keyboard_report_t;
typedef struct {
    fw_upgrade_state_t fw;
    uint32_t fw_served_at;
    bool reboot_requested, config_mode_active;
    uint64_t config_mode_timer;
    meta_t _running_fw;
    uint8_t page_buffer[256];
    int uart_tx_queue;
    uint32_t scratch[8];
    uint8_t flash[STAGING_IMAGE_SIZE];
    int off_until;
    bool dead;
    long copies;
    uint16_t other_version;
} device_t;
static device_t B[2], *cur;
static uint64_t now;
#define global_state (*cur)
#define watchdog_hw cur
#define _firmware_metadata (*(meta_t *)(cur->flash + STAGING_IMAGE_SIZE - FLASH_SECTOR_SIZE))
static uint32_t time_us_32(void) {
    return now;
}
static uint64_t time_us_64(void) {
    return now;
}
static struct {
    uart_packet_t p;
    int to;
    uint64_t at;
} net[4096];
static int nn;
static int loss, slow;
static bool tx(uart_packet_t *p) {
    if (rand() % 10000 < loss || nn > 4000)
        return true;
    net[nn].p = *p;
    net[nn].to = cur == B ? 1 : 0;
    net[nn++].at = now + 100 + (slow && rand() % 500 == 0 ? rand() % 200000 : 0);
    return true;
}
static bool queue_is_full(int *q) {
    return false;
}
static bool queue_try_add(int *q, uart_packet_t *p) {
    return tx(p);
}
static void queue_packet(const uint8_t *d, enum packet_type_e t, int l) {
    uart_packet_t p = {.type = t};
    memcpy(p.data, d, l);
    tx(&p);
}
static void send_value(uint8_t v, enum packet_type_e t) {
    queue_packet(&v, t, 1);
}
static void toggle_led(void) {}
static bool is_updating(device_t *s) {
    return false;
}
static void release_all_keys(device_t *s) {}
static void handle_host_state(device_t *s, uint16_t v) {} /* src/presence.c, not about copying */
static uint32_t crc32_iter(uint32_t c, uint8_t b) {
    c ^= b;
    for (int i = 0; i < 8; i++)
        c = c >> 1 ^ (0xEDB88320 & -(c & 1));
    return c;
}
static uint32_t calculate_firmware_crc32(void) {
    uint32_t c = ~0u;
    for (int i = 0; i < STAGING_IMAGE_SIZE - FLASH_SECTOR_SIZE; i++)
        c = crc32_iter(c, cur->flash[i]);
    return ~c;
}
static void write_flash_page(uint32_t a, uint8_t *b) {
    memcpy(cur->flash + (a - (uint32_t)(uintptr_t)cur->flash), b, 256);
}
static void flash_range_erase(uint32_t a, int n) {}
static void reset_usb_boot(int a, int b) {
    cur->dead = true;
}
#include "fw.inc"
static uint8_t img[4][STAGING_IMAGE_SIZE];
static void mk(int v) {
    for (int i = 0; i < STAGING_IMAGE_SIZE; i++)
        img[v][i] = rand();
    ((meta_t *)(img[v] + STAGING_IMAGE_SIZE - 4096))->version = v;
    uint32_t c = ~0u;
    for (int i = 0; i < STAGING_IMAGE_SIZE - 4096; i++)
        c = crc32_iter(c, img[v][i]);
    ((meta_t *)(img[v] + STAGING_IMAGE_SIZE - 4096))->checksum = ~c;
}
static bool whole(device_t *d) {
    for (int v = 0; v < 4; v++)
        if (!memcmp(d->flash, img[v], STAGING_IMAGE_SIZE))
            return true;
    return false;
}
static void boot(device_t *d, int off) {
    bool cfg = d->scratch[5] == 1;
    static uint8_t t[STAGING_IMAGE_SIZE];
    memcpy(t, d->flash, sizeof t);
    bool dead = !whole(d);
    memset(d, 0, sizeof *d);
    memcpy(d->flash, t, sizeof t);
    d->dead = dead;
    d->config_mode_active = cfg;
    d->config_mode_timer = ~0ull;
    d->_running_fw.version = ((meta_t *)(t + STAGING_IMAGE_SIZE - 4096))->version;
    d->off_until = off;
}
static int scen(int hot, int vanish, int swapfw) { // 0 bien
    now = 1000;
    nn = 0;
    memcpy(B[0].flash, img[2], STAGING_IMAGE_SIZE);
    memcpy(B[1].flash, img[1], STAGING_IMAGE_SIZE);
    B[0].scratch[5] = B[1].scratch[5] = 0;
    boot(&B[0], 0);
    boot(&B[1], 0);
    uint64_t t_hot = now + (uint64_t)(hot ? rand() % 7000000 : 0),
             t_van = now + (vanish ? rand() % 7000000 : 0);
    bool dh = !hot, dv = !vanish;
    for (long i = 0; i < 60 * 4000; i++) {
        now += 250;
        for (int k = 0; k < nn;) {
            if (net[k].at <= now) {
                uart_packet_t p = net[k].p;
                int to = net[k].to;
                net[k] = net[--nn];
                cur = &B[to];
                if (cur->dead || cur->off_until > (int)(now / 1000))
                    continue;
                if (p.type == HEARTBEAT_MSG)
                    handle_heartbeat_msg(&p, cur);
                else if (p.type == REQUEST_BYTE_MSG)
                    handle_request_byte_msg(&p, cur);
                else if (p.type == RESPONSE_BYTE_MSG)
                    handle_response_byte_msg(&p, cur);
                else
                    handle_config_mode_msg(&p, cur);
            } else
                k++;
        }
        if (!dh && now >= t_hot) {
            dh = true;
            cur = &B[0];
            if (!cur->dead && cur->off_until <= (int)(now / 1000))
                config_enable_hotkey_handler(cur, 0);
        }
        if (!dv && now >= t_van) {
            dv = true;
            if (swapfw)
                memcpy(B[0].flash, img[3], STAGING_IMAGE_SIZE);
            boot(&B[0], now / 1000 + 500 + rand() % 4000);
        }
        for (int b = 0; b < 2; b++) {
            cur = &B[b];
            if (cur->dead || cur->off_until > (int)(now / 1000))
                continue;
            firmware_upgrade_task(cur);
            if (!cur->fw.upgrade_in_progress && i % 4000 == b * 7) {
                uart_packet_t p = {.type = HEARTBEAT_MSG, .data16 = {cur->_running_fw.version}};
                tx(&p);
            }
            if (cur->reboot_requested) {
                int c = cur->scratch[5];
                boot(cur, now / 1000 + 600);
                if (cur->dead)
                    return 1;
                (void)c;
            }
            if (cur->dead)
                return 1;
        }
        if (dh && dv && i % 4000 == 0 && !memcmp(B[0].flash, B[1].flash, STAGING_IMAGE_SIZE) &&
            B[0].off_until <= (int)(now / 1000) && B[1].off_until <= (int)(now / 1000) &&
            B[1]._running_fw.version == B[0]._running_fw.version)
            return 0;
    }
    return 2;
}
int main(int c, char **v) {
    srand(7);
    for (int i = 1; i < 4; i++)
        mk(i);
    struct {
        const char *n;
        int l, s, h, va, sw;
    } T[] = {{"limpia", 0, 0, 0, 0, 0},
             {"cable que pierde mensajes", 20, 1, 0, 0, 0},
             {"atajo de configuracion en cualquier momento", 0, 0, 1, 0, 0},
             {"la del teclado se reinicia a mitad", 0, 0, 0, 1, 0},
             {"... y vuelve con otra version", 0, 0, 0, 1, 1},
             {"todo a la vez", 20, 1, 1, 1, 1}};
    int bad = 0;
    for (int t = 0; t < 6; t++) {
        int r[3] = {0};
        for (int k = 0; k < 40; k++) {
            loss = T[t].l;
            slow = T[t].s;
            r[scen(T[t].h, T[t].va, T[t].sw)]++;
        }
        bad += r[1] + r[2];
        printf("%s %-46s bien %d, placa inutilizada %d, sin acabar %d\n", r[1] + r[2] ? "FALLA" : "ok   ",
               T[t].n, r[0], r[1], r[2]);
    }
    printf("%d fallos\n", bad);
    return bad > 0;
}
