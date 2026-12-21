/* Two boards which have to agree on the profile, with a display that moves to the other computer */
#include "main.h"
#include <stdio.h>
#include <stdlib.h>
layout_t flash[LAYOUT_PROFILES];
static uint8_t flash_profile;
static device_t B[2];
static int fails, saves, blinks, told;

uint32_t calc_crc32(const uint8_t *p, size_t n) {
    uint32_t c = ~0u;
    while (n--) {
        c ^= *p++;
        for (int i = 0; i < 8; i++)
            c = c >> 1 ^ (0xEDB88320 & -(c & 1));
    }
    return ~c;
}
bool is_config_open(device_t *s) { return true; }
bool key_in_report(uint8_t k, const hid_keyboard_report_t *r) { return memchr(r->keycode, k, 6) != NULL; }
void queue_cfg_packet(uart_packet_t *p, device_t *s) { told = p->data[0]; }
void blink_led(device_t *s) { blinks++; }
void save_config(device_t *s) {
    saves++;
    if (s != &B[0])
        return;
    memset(flash, 0xff, sizeof flash);
    for (int i = 0; i < LAYOUT_PROFILES; i++)
        if (s->profiles_stored >> i & 1)
            flash[i] = s->profiles[i];
    flash_profile = s->config.profile;
}
void send_value(uint8_t v, enum packet_type_e t) {
    uart_packet_t p = {.type = t, .data = {v}};
    handle_profile_msg(&p, &B[1]);
}
static void check(bool ok, const char *what) {
    printf("%s %s\n", ok ? "ok   " : "FALLA", what);
    fails += !ok;
}
static layout_t seal(layout_t l) {
    l.magic    = LAYOUT_MAGIC;
    l.version  = LAYOUT_VERSION;
    l.checksum = calc_crc32((void *)&l, offsetof(layout_t, checksum));
    return l;
}
static int save(int profile, layout_t l) {
    int a = apply_layout(&B[0], profile, &l), b = apply_layout(&B[1], profile, &l);
    if (a < 2)
        save_config(&B[0]);
    return a == b ? a : -1;
}
static void press(int n) {
    hid_keyboard_report_t r = {.modifier = 0x03, .keycode = {HID_KEY_1 + n - 1}};
    profile_hotkey_handler(&B[0], &r);
}
static bool agree(void) {
    return B[0].config.profile == B[1].config.profile && B[0].profiles_stored == B[1].profiles_stored
           && B[0].layout_active == B[1].layout_active && !memcmp(&B[0].layout, &B[1].layout, sizeof(layout_t));
}
static const char *on(int output) {
    static char name[2][13];
    memcpy(name[output], B[0].layout.monitors[B[0].current_monitor[output]].name, 12);
    return name[output];
}
#define IS(o, n) (!strcmp(on(o), n))

int main(void) {
    const layout_t at_keyboard = seal((layout_t){.count = 4, .monitors = {
        {0, 0, 527, 296, 0, 0, 1920, 1080, 0, MONITOR_FLAG_MAIN, "DELL"},
        {172, 296, 296, 197, 448, 1080, 1440, 960, 0, 0, "Arzopa"},
        {527, -53, 620, 349, -2048, -98, 2048, 1152, 1, 0, "Samsung"},
        {1147, 100, 302, 196, 0, 0, 1512, 982, 1, MONITOR_FLAG_MAIN, "MacBook"}}});
    const layout_t at_mouse = seal((layout_t){.count = 4, .monitors = {
        {172, 296, 296, 197, 0, 0, 1440, 960, 0, MONITOR_FLAG_MAIN, "Arzopa"},
        {0, 0, 527, 296, -3968, -98, 1920, 1080, 1, 0, "DELL"},
        {527, -53, 620, 349, -2048, -98, 2048, 1152, 1, 0, "Samsung"},
        {1147, 100, 302, 196, 0, 0, 1512, 982, 1, MONITOR_FLAG_MAIN, "MacBook"}}});
    const layout_t empty = seal((layout_t){0});

    memset(flash, 0xff, sizeof flash);
    load_layouts(&B[0]), load_layouts(&B[1]);
    check(!B[0].layout_active && !B[0].profiles_stored, "memoria vacia: sin disposicion");

    flash[0] = at_keyboard; /* lo que hay hoy en las placas */
    load_layouts(&B[0]), load_layouts(&B[1]);
    check(B[0].layout_active && B[0].config.profile == 0 && B[0].profiles_stored == 1, "la disposicion actual pasa a ser el perfil 1");

    saves = 0;
    press(2);
    check(B[0].config.profile == 0 && B[0].layout_active && !blinks && !saves, "un perfil vacio no hace nada");

    B[0].current_monitor[0] = B[1].current_monitor[0] = 1;
    B[0].current_monitor[1] = B[1].current_monitor[1] = 2;
    B[0].monitor_known = B[1].monitor_known = 3;
    check(IS(0, "Arzopa") && IS(1, "Samsung"), "cursor en Arzopa y en Samsung");
    check(save(1, at_mouse) == BLOCK_OK && B[0].config.profile == 0 && IS(1, "Samsung"), "guardar el 2 no cambia el que se usa");
    press(2);
    check(!B[0].monitor_known && !B[1].monitor_known, "al cambiar de perfil, el monitor de cada cursor es una suposicion");
    check(agree() && B[0].config.profile == 1 && blinks == 1 && told == 1, "el atajo cambia las dos placas y avisa a la pagina");
    check(IS(0, "Arzopa") && IS(1, "Samsung"), "el cursor sigue en el mismo monitor, aunque cambie de sitio en la lista");
    B[0].current_monitor[1] = 1;
    check(IS(1, "DELL"), "cursor en el DELL");
    press(1);
    check(IS(1, "MacBook") && IS(0, "Arzopa"), "si su monitor se va, el principal");
    press(1);
    check(IS(0, "DELL") && IS(1, "MacBook"), "repetir el atajo vuelve a empezar desde los principales");

    press(2);
    memset(&B[0], 0, sizeof B[0]);
    B[0].config.profile = flash_profile;
    load_layouts(&B[0]);
    check(agree() && B[0].config.profile == 1, "al reiniciar sigue el mismo perfil");

    layout_t bad = at_keyboard;
    bad.count    = 3;
    check(save(1, bad) == BLOCK_BAD_CHECKSUM && B[0].layout_active && B[0].config.profile == 1, "uno estropeado no toca nada");
    check(save(4, at_mouse) == BLOCK_BAD_CONTENTS && agree(), "no hay perfil 5");
    check(save(1, empty) == BLOCK_EMPTY && agree() && B[0].config.profile == 0 && B[0].layout_active, "borrar el que se usa pasa al que queda");
    check(save(0, empty) == BLOCK_EMPTY && agree() && !B[0].layout_active, "borrar el ultimo deja sin disposicion");
    check(save(2, at_mouse) == BLOCK_OK && agree() && B[0].config.profile == 2 && B[0].layout_active, "el primero que se guarda se usa, sea cual sea");
    B[0].config.profile = 200;
    load_layouts(&B[0]);
    check(B[0].config.profile == 2 && B[0].layout_active, "un numero imposible en la memoria se corrige");

    /* al azar: las dos placas siempre de acuerdo */
    srand(1);
    int bads = 0;
    for (int i = 0; i < 200000; i++) {
        int n = rand() % 4;
        switch (rand() % 3) {
            case 0: press(n + 1); break;
            case 1: save(n, rand() % 2 ? at_mouse : at_keyboard); break;
            case 2: save(n, rand() % 2 ? empty : bad); break;
        }
        bads += !agree() || B[0].layout_active != (B[0].profiles_stored != 0)
                || (B[0].layout_active && (B[0].layout.monitors[B[0].current_monitor[0]].output != 0 || B[0].layout.monitors[B[0].current_monitor[1]].output != 1));
        if (B[0].layout_active)
            B[0].current_monitor[1] = B[1].current_monitor[1] = 2 + rand() % 2;
    }
    check(!bads, "200000 cambios al azar");
    printf("%d fallos\n", fails);
    return fails != 0;
}
