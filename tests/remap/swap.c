/* Two keys swapped with each other */
#include "main.h"
#include <stdio.h>
#include <stdlib.h>
uint32_t now_us = 5;
static device_t S;
static int fails;
uint32_t calc_crc32(const uint8_t *p, size_t n) {
    uint32_t c = ~0u;
    while (n--) {
        c ^= *p++;
        for (int i = 0; i < 8; i++)
            c = c >> 1 ^ (0xEDB88320 & -(c & 1));
    }
    return ~c;
}
/* registro de lo que recibe el ordenador */
static char L[4096];
static hid_keyboard_report_t HK;
static uint8_t HB;
static int hx, hy, ncfg;
static uint8_t lastcfg[8];
static void fmt(char *o, int m, const uint8_t *k) {
    *o = 0;
    static const char *M[] = {"Ctrl", "Shift", "Alt", "Cmd", "RCtrl", "RShift", "RAlt", "RCmd"};
    for (int i = 0; i < 8; i++)
        if (m >> i & 1) {
            strcat(o, M[i]);
            strcat(o, "+");
        }
    for (int i = 0; i < 6; i++)
        if (k[i]) {
            char c[8];
            if (k[i] >= 4 && k[i] < 30)
                sprintf(c, "%c+", 'a' + k[i] - 4);
            else
                sprintf(c, "%02x+", k[i]);
            strcat(o, c);
        }
    int n = strlen(o);
    if (n)
        o[n - 1] = 0;
    else
        strcpy(o, "-");
}
void queue_kbd_report(hid_keyboard_report_t *r, device_t *s) {
    char b[128];
    fmt(b, r->modifier, r->keycode);
    HK = *r;
    strcat(L, b);
    strcat(L, " ");
}
void queue_mouse_report(mouse_report_t *r, device_t *s) {
    char b[64];
    if (r->mode == ABSOLUTE) {
        HB = r->buttons;
        hx = r->x;
        hy = r->y;
    }
    sprintf(b, r->mode ? "rel%d,%d:%d " : "M%d ", r->mode ? r->x : r->buttons, r->y, r->buttons);
    strcat(L, b);
}
void queue_cfg_packet(uart_packet_t *p, device_t *s) {
    ncfg++;
    memcpy(lastcfg, p->data, 8);
    char b[64];
    sprintf(b, "cfg(%02x,%d,%02x,%02x) ", p->data[0], p->data[1], p->data[2], p->data[3]);
    strcat(L, b);
}
static hid_keyboard_report_t kb;
static uint8_t mb;
#define MOD(k) ((k) >= 0xE0)
static void kd(int k) {
    if (MOD(k))
        kb.modifier |= 1 << (k - 0xE0);
    else
        for (int i = 0; i < 6; i++)
            if (!kb.keycode[i]) {
                kb.keycode[i] = k;
                break;
            }
    send_keyboard_to_host(&S, &kb);
}
static void ku(int k) {
    if (MOD(k))
        kb.modifier &= ~(1 << (k - 0xE0));
    else
        for (int i = 0; i < 6; i++)
            if (kb.keycode[i] == k)
                kb.keycode[i] = 0;
    send_keyboard_to_host(&S, &kb);
}
static void ms(int b) {
    mb = b;
    mouse_report_t r = {.buttons = b, .x = 100, .y = 200};
    send_mouse_to_host(&S, &r);
}
static keymap_t km;
static void rule(int fm, int fb, int k1, int k2, int tm, int tb, int o1, int o2, int out) {
    keymap_rule_t *r = &km.rules[km.count++];
    *r = (keymap_rule_t){{fm, fb, {k1, k2}}, {tm, tb, {o1, o2}}, out};
}
static void go(void) {
    km.magic = KEYMAP_MAGIC;
    km.version = 1;
    km.checksum = calc_crc32((void *)&km, offsetof(keymap_t, checksum));
    memset(&S, 0, sizeof S);
    memset(&kb, 0, sizeof kb);
    mb = 0;
    S.config.output[1].os = MACOS;
    S.layout_active = 1;
    S.keymap = km;
    S.remap.keymap_changed = 1;
    S.keymap_active = keymap_validate(&km) == BLOCK_OK;
    *L = 0;
    HB = 0;
}
static void ck(const char *w, const char *t) {
    int n = strlen(L);
    while (n && L[n - 1] == ' ')
        L[--n] = 0;
    int ok = !strcmp(L, w);
    printf("%s %-46s %s\n", ok ? "ok   " : "FALLA", t, L);
    if (!ok)
        printf("      esperaba: %s\n", w);
    fails += !ok;
    *L = 0;
}
enum {
    a = 4,
    b,
    c,
    d,
    h = 11,
    j = 13,
    k,
    l,
    m,
    v = 25,
    x = 27,
    CTRL = 0xE0,
    SH = 0xE1,
    ALT = 0xE2,
    CMD = 0xE3,
    CAPS = 0x39,
    F13 = 0x68,
    LEFT = 0x50,
    DOWN = 0x51,
    RIGHT = 0x4f
};
static int R(int n) {
    return rand() % n;
}
int main(void) {
    rule(8, 0, 0, 0, 4, 0, 0, 0, 3);
    rule(4, 0, 0, 0, 8, 0, 0, 0, 3);
    go();
    kd(CMD);
    kd(c);
    ku(c);
    ku(CMD);
    ck("Alt Alt+c Alt -", "Cmd fisica + C");
    kd(ALT);
    kd(c);
    ku(c);
    ku(ALT);
    ck("Cmd Cmd+c Cmd -", "Alt fisica + C");
    kd(ALT);
    kd(SH);
    kd(c);
    ku(c);
    ku(ALT);
    ku(SH);
    ck("Cmd Shift+Cmd Shift+Cmd+c Shift+Cmd Shift -", "Alt+Shift+C");
    kd(ALT);
    kd(CMD);
    ku(ALT);
    ku(CMD);
    ck("Cmd Alt+Cmd Alt -", "las dos");
    S.config_mode_active = 1;
    S.remap.keymap_changed = 1;
    kd(CMD);
    kd(c);
    ku(c);
    ku(CMD);
    ck("Alt Alt+c Alt -", "en modo configuracion: tambien");
    return fails;
}
