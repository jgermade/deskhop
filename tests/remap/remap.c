/* What does the computer receive for every key, button and wheel movement? Then, random rules and input. */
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
    if (r->wheel || r->pan)
        sprintf(b + strlen(b) - 1, "w%d,%d ", r->wheel, r->pan);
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
static void wh(int w, int p) {
    mouse_report_t r = {.buttons = mb, .x = 100, .y = 200, .wheel = w, .pan = p};
    send_mouse_to_host(&S, &r);
}
static void run(int ms_) {
    while (ms_-- > 0) {
        now_us += 1000;
        if (!(ms_ & 1))
            remap_task(&S);
    }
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
    rule(0, 0, a, 0, 0, 0, b, 0, 3);
    rule(1, 0, c, 0, 8, 0, c, 0, 2);
    rule(0, 0, CAPS, 0, 1, 0, 0, 0, 2);
    rule(0, 0, CAPS, j, 0, 0, DOWN, 0, 2);
    rule(0, 0, CAPS, k, 0, 0, LEFT, 0, 2);
    rule(0, 8, 0, 0, 8, 0, x, 0, 2);
    rule(0, 0, F13, 0, 0, 1, 0, 0, 2);
    rule(1, 1, 0, 0, 0, 2, 0, 0, 2);
    rule(0, 2, d, 0, 4, 0, l, 0, 2);
    rule(0, 0, m, 0, 0, 0, 0, 0, 2);
    rule(0, 0, v, 0, 0, 0, x, 0, 1);
    rule(0, 16, 0, 0, 8, 1, 0, 0, 2);
    {
        keymap_t w = km;
        memset(&km, 0, sizeof km);
        rule(1, 0, c, 0, 8, 0, c, 0, 2);
        rule(0, 0, c, 0, 0, 0, x, 0, 2);
        go();
        kd(CTRL);
        kd(c);
        ku(CTRL);
        ku(c);
        kd(c);
        ku(c);
        ck("Ctrl Cmd+c - - x -", "soltar Ctrl no dispara el remapeo de la c");
        km = w;
    }
    go();
    printf("validar=%d, %zu bytes por estado\n", keymap_validate(&km), sizeof(keymap_state_t));
    kd(a);
    kd(h);
    ku(a);
    ku(h);
    ck("b h+b h -", "tecla por tecla, con otra a la vez");
    kd(SH);
    kd(a);
    ku(a);
    ku(SH);
    ck("Shift Shift+b Shift -", "mantiene Shift");
    kd(CTRL);
    kd(c);
    ku(c);
    kd(l);
    ku(l);
    ku(CTRL);
    ck("Ctrl Cmd+c Ctrl Ctrl+l Ctrl -", "Ctrl+C -> Cmd+C y sigue Ctrl+L");
    kd(CTRL);
    kd(c);
    ku(CTRL);
    ku(c);
    ck("Ctrl Cmd+c - -", "soltar antes Ctrl no escribe una c");
    kd(CAPS);
    kd(l);
    ku(l);
    kd(j);
    ku(j);
    kd(k);
    kd(j);
    ku(k);
    ku(j);
    ku(CAPS);
    ck("Ctrl Ctrl+l Ctrl 51 Ctrl 50 51+50 51 Ctrl -", "Bloq Mayus: Ctrl, y flechas con J y K");
    kd(CAPS);
    kd(j);
    ku(CAPS);
    ku(j);
    ck("Ctrl 51 - -", "soltar antes Bloq Mayus no escribe una j");
    kd(v);
    ku(v);
    ck("v -", "regla solo de la otra salida");
    kd(m);
    ku(m);
    ck("- -", "tecla desactivada");
    ms(8);
    ms(8);
    ms(0);
    ck("Cmd+x M0 M0 - M0", "boton lateral -> Cmd+X");
    ms(0);
    *L = 0;
    kd(F13);
    ku(F13);
    ck("- M1 - M0", "tecla -> clic izquierdo, sin mover el cursor");
    fails += hx != 100 || hy != 200;
    kd(F13);
    ms(0);
    ms(0);
    ku(F13);
    ck("- M1 M1 M1 - M0", "arrastrar con esa tecla");
    S.remap.position_known = 0;
    kd(F13);
    ku(F13);
    ck("- -", "clic antes de mover el raton: espera");
    kd(F13);
    ms(0);
    ku(F13);
    ck("- M1 - M0", "... y sale al moverlo");
    kd(CTRL);
    ms(1);
    ms(0);
    ku(CTRL);
    ck("Ctrl - M2 Ctrl M0 -", "Ctrl + clic -> clic derecho");
    ms(2);
    kd(d);
    ku(d);
    ms(0);
    ck("M2 Alt+l M0 - M0", "clic derecho + D -> Alt+L");
    ms(16);
    ms(0);
    ck("Cmd M1 - M0", "boton -> Cmd + clic");
    mouse_report_t n = {.x = 10, .mode = RELATIVE};
    ms(8);
    *L = 0;
    send_mouse_to_host(&S, &n);
    ck("rel10,0:0", "el empujon entre monitores no suelta nada");
    ms(0);
    *L = 0;
    kd(F13);
    *L = 0;
    memset(&kb, 0, sizeof kb);
    remap_release(&S);
    ck("M0", "cambiar de ordenador suelta el clic");
    fails += S.remap.sent.buttons;
    S.config_mode_active = 1;
    S.remap.keymap_changed = 1;
    kd(a);
    ms(8);
    ms(0);
    ku(a);
    ck("b Cmd+b+x M0 b M0 -", "en modo configuracion tambien se remapea");
    {
        device_t w = S;
        memset(&km, 0, sizeof km);
        rule(0, 1, 0, 0, 0, 0, 0, 0, 3);
        rule(1, 1, 0, 0, 0, 2, 0, 0, 3);
        for (int cfg = 0; cfg < 2; cfg++) {
            go();
            S.config_mode_active = cfg;
            ms(1);
            ms(0);
            kd(CTRL);
            ms(1);
            ms(0);
            ku(CTRL);
            ck(cfg ? "M1 M0 Ctrl - M2 Ctrl M0 -" : "M0 M0 Ctrl - M2 Ctrl M0 -",
               cfg ? "en configuracion el clic izquierdo siempre va" : "clic izquierdo desactivado");
        }
        S = w;
    }
    { /* captura con remapeos activos: teclas fisicas */
        remap_start_capture(&S, 1);
        kd(a);
        ku(a);
        ck("cfg(00,0,04,00) - cfg(00,0,00,00) -", "la captura ignora los remapeos");
    }
    remap_start_capture(&S, 1);
    ms(0);
    ms(0);
    kd(CMD);
    kd(20);
    ms(1);
    ms(0);
    ku(20);
    ku(CMD);
    ck("M0 M0 cfg(08,0,00,00) - cfg(08,0,14,00) - cfg(08,1,14,00) M0 cfg(08,0,14,00) M0 cfg(08,0,00,00) - "
       "cfg(00,0,00,00) -",
       "captura: nada llega al Mac");
    kd(a);
    ku(a);
    ck("b -", "tras capturar vuelve a la normalidad");
    remap_start_capture(&S, 1);
    now_us += 10000001;
    kd(a);
    ku(a);
    ck("b -", "la captura caduca");
    remap_start_monitor(&S, 1);
    kd(a);
    ku(a);
    ck("cfg(00,0,04,00) cfg(00,0,05,00) b cfg(00,0,00,00) cfg(00,0,00,00) -",
       "monitor: lo que entra, lo que sale, y llega al Mac");
    now_us += 6000000;
    remap_start_monitor(&S, 1);
    now_us += 6000000;
    ms(0);
    ms(0);
    kd(a);
    ku(a);
    ck("M0 M0 cfg(00,0,04,00) cfg(00,0,05,00) b cfg(00,0,00,00) cfg(00,0,00,00) -",
       "monitor: pedirlo otra vez lo alarga, y el raton solo no cuenta");
    remap_start_capture(&S, 0);
    kd(a);
    ku(a);
    ck("b -", "parar la captura para el monitor");
    remap_start_monitor(&S, 1);
    now_us += 10000001;
    kd(a);
    ku(a);
    ck("b -", "el monitor caduca");
    S.config_mode_active = 0;
    S.keymap_active = 0;
    kd(a);
    ms(9);
    ms(0);
    ku(a);
    ck("a M9 M0 -", "sin remapeos, todo igual");
    {
        keymap_t w = km;
        memset(&km, 0, sizeof km);
        rule(0, 0, WHEEL_LEFT, 0, 8, 0, h, 0, 3);
        rule(0, 0, WHEEL_UP, 0, 0, 0, a, 0, 3);
        rule(2, 0, WHEEL_DOWN, 0, 0, 0, WHEEL_RIGHT, 0, 3);
        rule(0, 8, 0, 0, 0, 0, WHEEL_DOWN, 0, 3);
        go();
        wh(0, -1);
        run(60);
        wh(0, -1);
        run(60);
        wh(0, -1);
        run(200);
        ck("Cmd+h M0 M0 M0 -", "inclinar a la izquierda: una sola pulsacion");
        wh(0, -1);
        run(200);
        wh(0, -1);
        run(200);
        ck("Cmd+h M0 - Cmd+h M0 -", "dos inclinaciones: dos pulsaciones");
        wh(0, 1);
        run(200);
        wh(-2, 0);
        run(20);
        ck("M0w0,1 M0w-2,0", "lo que no esta remapeado pasa igual");
        wh(1, 0);
        wh(1, 0);
        run(20);
        ck("a M0 - a M0 -", "cada muesca es una pulsacion");
        wh(0, -1);
        wh(0, 1);
        run(200);
        ck("Cmd+h M0 - M0w0,1", "cambiar de lado suelta");
        kd(SH);
        wh(-1, 0);
        run(20);
        ku(SH);
        ck("Shift - M0 M0w0,1 Shift -", "Shift + rueda abajo -> derecha");
        ms(8);
        run(450);
        ms(0);
        run(200);
        ck("M0 M0w-1,0 M0w-1,0 M0w-1,0 M0", "boton mantenido -> sigue bajando");
        S.config_mode_active = 1;
        remap_start_capture(&S, 1);
        wh(0, -1);
        wh(0, -1);
        run(200);
        ck("cfg(00,0,f2,00) M0 M0 cfg(00,0,00,00)", "captura la inclinacion");
        run(50);
        wh(0, -1);
        *L = 0;
        remap_release(&S);
        run(300);
        ck("", "cambiar de ordenador olvida la rueda");
        memset(&km, 0, sizeof km);
        rule(0, 0, a, 0, 0, 0, b, 0, 3);
        go();
        wh(1, 0);
        wh(1, 0);
        wh(-3, 2);
        run(300);
        ck("M0w1,0 M0w1,0 M0w-3,2", "sin remapeos de rueda, intacta");
        km = w;
    }
    /* validacion */
    keymap_t g = km;
    int e[6];
#define V(i, ...)                                                                                            \
    g = km;                                                                                                  \
    __VA_ARGS__;                                                                                             \
    g.checksum = calc_crc32((void *)&g, offsetof(keymap_t, checksum));                                       \
    e[i] = keymap_validate(&g)
    V(0, g.count = 0);
    V(1, g.count = 21);
    V(2, memset(&g.rules[0].from, 0, 5));
    V(3, g.rules[1].to.keys[0] = 0xE1);
    V(4, g.version = 2);
    g = km;
    g.rules[0].outputs ^= 1;
    e[5] = keymap_validate(&g);
    int ok = e[0] == 1 && e[1] == 4 && e[2] == 4 && e[3] == 4 && e[4] == 2 && e[5] == 3;
    printf("%s validacion %d %d %d %d %d %d\n", ok ? "ok   " : "FALLA", e[0], e[1], e[2], e[3], e[4], e[5]);
    fails += !ok;
    /* aleatorio: reglas y pulsaciones al azar */
    srand(3);
    long steps = 0, stuck = 0, ghost = 0, fired = 0, idem = 0, order = 0;
    static const uint8_t P[] = {a, b, c, d, h, CTRL, SH, CMD, ALT, CAPS};
    for (int t = 0; t < 20000; t++) {
        memset(&km, 0, sizeof km);
        int n = R(12) + 1;
        for (int i = 0; i < n; i++) {
            keymap_rule_t *r = &km.rules[i];
            int z = 1 + R(3);
            while (z--) {
                int q = R(13);
                if (q > 9)
                    r->from.buttons |= 1 << (q - 10);
                else if (MOD(P[q]))
                    r->from.modifiers |= 1 << (P[q] - 0xE0);
                else {
                    int u = 0;
                    while (r->from.keys[u] && r->from.keys[u] != P[q])
                        u++;
                    r->from.keys[u] = P[q];
                }
            }
            if (R(8)) {
                r->to.keys[0] = 40 + i;
                r->to.modifiers = R(4) ? 0 : 1 << (4 + R(4));
                r->to.buttons = R(6) ? 0 : 16;
            }
            r->outputs = 1 + R(3);
        }
        km.count = n;
        go();
        if (!S.keymap_active) {
            puts("regla invalida");
            fails++;
            break;
        }
        uint8_t prev[6] = {0};
        for (int i = 0; i < 60; i++) {
            int q = R(13);
            uint8_t pk[6];
            memcpy(pk, kb.keycode, 6);
            if (q > 9)
                ms(mb ^ 1 << (q - 10));
            else {
                int y = P[q], down = MOD(y) ? kb.modifier >> (y - 0xE0) & 1 : memchr(kb.keycode, y, 6) != 0;
                down ? ku(y) : kd(y);
            }
            steps++;
            *L = 0;
            if (S.remap.engine.active)
                fired++;
            for (int u = 0; u < 6; u++) {
                uint8_t y = HK.keycode[u];
                if (y && y < 40 && !memchr(prev, y, 6) && memchr(pk, y, 6))
                    ghost++;
                if (y && y < 40 && !memchr(kb.keycode, y, 6))
                    stuck++;
            }
            memcpy(prev, HK.keycode, 6);
            input_state_t o1, o2;
            keymap_state_t w = S.remap.engine;
            keymap_apply(&S.keymap, &w, 2, &S.remap.held, &o1);
            memset(&w.last_in, 255, 8);
            keymap_apply(&S.keymap, &w, 2, &S.remap.held, &o2);
            if (memcmp(&o1, &o2, 8))
                idem++;
            if (memcmp(o1.keys, HK.keycode, 6) || o1.modifiers != HK.modifier ||
                (S.remap.position_known && o1.buttons != HB))
                order++;
        }
        while (kb.modifier || kb.keycode[0] || kb.keycode[1] || kb.keycode[2] || kb.keycode[3] ||
               kb.keycode[4] || kb.keycode[5] || mb) {
            for (int u = 0; u < 6; u++)
                if (kb.keycode[u])
                    ku(kb.keycode[u]);
            for (int u = 0; u < 8; u++)
                if (kb.modifier >> u & 1)
                    ku(0xE0 + u);
            if (mb)
                ms(0);
            *L = 0;
        }
        static const uint8_t z[6];
        if (HK.modifier || memcmp(HK.keycode, z, 6) || HB || S.remap.engine.active)
            stuck++;
    }
    ok = !stuck && !ghost && !idem && !order;
    printf("%s aleatorio: %ld pulsaciones, %ld con remapeos activos; atascadas %ld, fantasma %ld, distintas "
           "al repetir %ld, desfases %ld\n",
           ok ? "ok   " : "FALLA", steps, fired, stuck, ghost, idem, order);
    fails += !ok;
    printf("%d fallos\n", fails);
    return fails != 0;
}
