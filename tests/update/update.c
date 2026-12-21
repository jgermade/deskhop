/* The page sends a firmware, with a flash which may lose power at any moment */
#include <stdio.h>
#include <stdlib.h>
#include "main.h"
uint8_t flash[2 * STAGING_IMAGE_SIZE];
bool disabled;
static uint8_t old[STAGING_IMAGE_SIZE], new[STAGING_IMAGE_SIZE];
static device_t S;
static uint32_t now;
static bool copying, keys, usb_boot;
static uint8_t status;
static uint32_t received;
static int answers, writes, cut, broken, fails;
static jmp_buf power;
/* src/update.c resta punteros convertidos a 32 bits: se recupera la posicion */
static uint8_t *at(uint32_t a) {
    uint32_t i = a - (uint32_t)(uintptr_t)flash;
    if (i >= sizeof flash) {
        printf("FALLA escribe fuera: %u\n", i);
        exit(1);
    }
    return flash + i;
}
static void tick(void) {
    if (cut && ++writes == cut)
        longjmp(power, 1);
}
void flash_range_erase(uint32_t a, int n) {
    tick();
    memset(at(a), 0xff, n);
}
void flash_range_program(uint32_t a, const uint8_t *p, int n) {
    tick();
    uint8_t *d = at(a);
    for (int i = 0; i < 256; i++)
        d[i] &= p[i];
    if (broken && d < ADDR_FW_STAGING && d >= flash + 8192)
        broken--, d[5] ^= 1;
}
void write_flash_page(uint32_t a, uint8_t *p) {
    if (!(a - (uint32_t)(uintptr_t)flash & 0xfff))
        flash_range_erase(a, 4096);
    flash_range_program(a, p, 256);
}
uint32_t time_us_32(void) {
    return now;
}
uint32_t calc_crc32(const uint8_t *p, size_t n) {
    uint32_t c = ~0u;
    while (n--) {
        c ^= *p++;
        for (int i = 0; i < 8; i++)
            c = c >> 1 ^ (0xEDB88320 & -(c & 1));
    }
    return ~c;
}
static uint8_t sum(const uint8_t *d) {
    uint8_t x = 0;
    for (int i = 0; i < 8; i++)
        x ^= d[i];
    return x;
}
bool verify_checksum(const uart_packet_t *p) {
    return sum(p->data) == p->checksum;
}
void queue_cfg_packet(uart_packet_t *p, device_t *s) {
    status = p->data[0];
    received = p->data32[1];
    answers++;
}
bool is_copying_firmware(device_t *s) {
    return copying || is_updating(s);
}
bool is_confirmed(device_t *s) {
    return keys;
}
void reset_config_timer(device_t *s) {}
void reset_usb_boot(int a, int b) {
    usb_boot = true;
    longjmp(power, 2);
}
static void ck(bool ok, const char *w) {
    printf("%s %s\n", ok ? "ok   " : "FALLA", w);
    fails += !ok;
}
static void send(uint8_t type, const uint8_t *d) {
    uart_packet_t p = {.type = type};
    memcpy(p.data, d, 8);
    p.checksum = sum(p.data);
    if (!handle_update_packet(&p, &S))
        fails++, puts("FALLA no lo reconoce");
}
static void command(uint8_t c) {
    send(UPDATE_MSG, (uint8_t[8]){c});
}
static void run(int ms) {
    for (; ms > 0; ms -= 10) {
        now += 10000;
        update_task(&S);
    }
}
static void make(uint8_t *f, int version, int seed) {
    srand(seed);
    for (int i = 0; i < STAGING_IMAGE_SIZE; i++)
        f[i] = i / 256 % 3 && i < STAGING_IMAGE_SIZE - 4096 ? rand() : 0;
    firmware_metadata_t m = {FIRMWARE_METADATA_MAGIC, version, calc_crc32(f, STAGING_IMAGE_SIZE - 4096)};
    memcpy(f + STAGING_IMAGE_SIZE - 4096, &m, sizeof m);
}
static void reset(void) {
    memset(&S, 0, sizeof S);
    S._running_fw.version = 8500;
    memcpy(flash, old, sizeof old);
    memset(ADDR_FW_STAGING, 0x5a, STAGING_IMAGE_SIZE);
    keys = copying = usb_boot = disabled = false;
    writes = cut = broken = 0;
}
static void upload(const uint8_t *f, int bytes) {
    static const uint8_t blank[256];
    for (int i = 0; i < bytes; i += 256) {
        if (!memcmp(f + i, blank, 256))
            command(UPDATE_BLANK_PAGE);
        else
            for (int j = 0; j < 256; j += 8)
                send(UPDATE_DATA_MSG, f + i + j);
        if (i % 4096 == 0)
            run(10);
    }
}
static bool intact(void) {
    return !memcmp(flash, old, sizeof old) && !S.reboot_requested;
}
int main(void) {
    make(old, 8500, 1);
    make(new, 8501, 2);

    reset();
    command(UPDATE_START);
    ck(status == UPDATE_RECEIVING && received == 0, "empieza");
    answers = 0;
    upload(new, STAGING_IMAGE_SIZE);
    ck(answers == 64 && received == STAGING_IMAGE_SIZE, "contesta cada 4 kB");
    command(UPDATE_FINISH);
    run(1000);
    ck(status == UPDATE_READY && intact(), "completo, pero sin los dos Shift no instala");
    for (int i = 0; i < 6; i++) {
        run(10000);
        command(UPDATE_FINISH);
    }
    ck(status == UPDATE_READY && intact(), "espera mientras la pagina siga preguntando");
    keys = true;
    run(20);
    ck(status == UPDATE_INSTALLING && intact(), "avisa antes de instalar");
    run(500);
    ck(S.reboot_requested && !memcmp(flash, new, sizeof new), "instala y se reinicia");

    reset();
    S.config_mode_active = true;
    command(UPDATE_START);
    upload(new, STAGING_IMAGE_SIZE);
    command(UPDATE_FINISH);
    run(500);
    ck(S.reboot_requested && !memcmp(flash, new, sizeof new), "en modo configuracion no hacen falta los Shift");

    reset();
    keys = true;
    command(UPDATE_START);
    upload(new, STAGING_IMAGE_SIZE / 2);
    command(UPDATE_FINISH);
    run(1000);
    ck(status == UPDATE_BAD_CONTENTS && intact(), "a medias, no");

    reset();
    keys = true;
    new[5000] ^= 1;
    command(UPDATE_START);
    upload(new, STAGING_IMAGE_SIZE);
    new[5000] ^= 1;
    command(UPDATE_FINISH);
    run(1000);
    ck(status == UPDATE_BAD_CONTENTS && intact(), "con un bit cambiado, no");

    reset();
    keys = true;
    command(UPDATE_START);
    upload(old, STAGING_IMAGE_SIZE);
    command(UPDATE_FINISH);
    run(1000);
    ck(status == UPDATE_NOT_NEWER && intact(), "la misma version, no");

    reset();
    keys = true;
    command(UPDATE_START);
    upload(new, 4096 * 3);
    run(6000);
    ck(status == UPDATE_IDLE && !is_updating(&S), "si la pagina desaparece, lo deja");
    upload(new, STAGING_IMAGE_SIZE);
    command(UPDATE_FINISH);
    run(1000);
    ck(status == UPDATE_IDLE && intact(), "y lo que llegue despues no cuenta");
    command(UPDATE_START);
    upload(new, STAGING_IMAGE_SIZE);
    command(UPDATE_FINISH);
    run(500);
    ck(S.reboot_requested && !memcmp(flash, new, sizeof new), "empezar otra vez funciona");

    reset();
    command(UPDATE_START);
    upload(new, STAGING_IMAGE_SIZE);
    command(UPDATE_FINISH);
    run(31000);
    keys = true;
    run(1000);
    ck(status == UPDATE_IDLE && intact(), "sin respuesta en 30 s, se olvida");

    reset();
    command(UPDATE_START);
    upload(new, STAGING_IMAGE_SIZE);
    command(UPDATE_FINISH);
    command(UPDATE_CANCEL);
    keys = true;
    run(1000);
    ck(status == UPDATE_IDLE && intact(), "cancelar");

    reset();
    copying = true;
    command(UPDATE_START);
    ck(status == UPDATE_BUSY && !is_updating(&S), "si la otra placa esta copiando, no");
    copying = false;
    disabled = true;
    command(UPDATE_START);
    ck(status == UPDATE_DISABLED && !is_updating(&S), "si esta desactivado al compilar, no");

    reset();
    srand(5);
    command(UPDATE_START);
    for (int i = 0; i < 300000; i++) {
        uint8_t d[8];
        for (int j = 0; j < 8; j++)
            d[j] = rand();
        d[0] = rand() % 4;
        send(rand() % 9 ? UPDATE_DATA_MSG : UPDATE_MSG, d);
    }
    ck(intact(), "300000 mensajes al azar no tocan el firmware");

    reset();
    broken = 1;
    S.config_mode_active = true;
    command(UPDATE_START);
    upload(new, STAGING_IMAGE_SIZE);
    command(UPDATE_FINISH);
    run(500);
    ck(S.reboot_requested && !memcmp(flash, new, sizeof new), "si una escritura sale mal, repite");

    /* Sin luz en cada escritura: o arranca entero, o arranca como RPI-RP2 (sin la primera pagina) */
    int whole = 0, drive = 0, brick = 0;
    for (int n = 1; n < 1200; n++) {
        static uint8_t staged[STAGING_IMAGE_SIZE];
        reset();
        memcpy(ADDR_FW_STAGING, new, sizeof new);
        S.update.step = UPDATE_INSTALLING;
        S.update.since = now;
        cut = n;
        if (!setjmp(power))
            run(500);
        bool sector_blank = true;
        for (int i = 0; i < 256; i++)
            sector_blank &= flash[i] == 0xff;
        if (!memcmp(flash, new, sizeof new) || !memcmp(flash, old, sizeof old))
            whole++;
        else if (sector_blank)
            drive++;
        else
            brick++;
    }
    printf("%s cortes de luz: %d arranca entero, %d como RPI-RP2, %d a medias\n", brick ? "FALLA" : "ok   ", whole, drive, brick);
    fails += brick > 0;

    reset();
    memcpy(ADDR_FW_STAGING, new, sizeof new);
    S.update.step = UPDATE_INSTALLING;
    S.update.since = now;
    broken = 100000;
    if (!setjmp(power))
        run(500);
    ck(usb_boot && flash[0] == 0xff && !S.reboot_requested, "si no hay manera, arranca como RPI-RP2");
    printf("%d fallos\n", fails);
    return fails > 0;
}
