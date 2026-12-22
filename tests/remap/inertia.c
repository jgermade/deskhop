/* What does the computer get after different ways of turning the wheel? */
#include "main.h"
#include <stdio.h>
uint32_t now_us;
static device_t S;
static int fails, notches, longest, last_ms, buttons_seen, bad;
static int gaps[4096], detection = 5, speed = 5, click, buttons_now, clicks;
uint32_t calc_crc32(const uint8_t *p, size_t n) { return 0; }
void queue_kbd_report(hid_keyboard_report_t *r, device_t *s) {}
void queue_cfg_packet(uart_packet_t *p, device_t *s) {}
void queue_mouse_report(mouse_report_t *r, device_t *s) {
    clicks += r->buttons & ~buttons_now ? 1 : 0;
    buttons_now = r->buttons;
    if (!r->wheel) return;
    const int ms = now_us / 1000;
    gaps[notches++ & 4095] = ms - last_ms;
    last_ms = ms;
    buttons_seen |= r->buttons;
    bad += r->x != S.remap.x || r->y != S.remap.y || r->mode != ABSOLUTE;
}
static void ck(int ok, const char *t, int n) {
    printf("%s %-58s %d\n", ok ? "ok   " : "FALLA", t, n);
    fails += !ok;
}
static void run(int ms) {
    while (ms--) {
        now_us += 1000;
        if (now_us / 1000 % 2 == 0) remap_task(&S);
    }
}
static void mouse(int wheel, int buttons, int x) {
    mouse_report_t r = {.buttons = buttons, .x = x, .y = 200, .wheel = wheel};
    send_mouse_to_host(&S, &r);
}
static void start(int strength, uint32_t at) {
    now_us = at;
    memset(&S, 0, sizeof S);
    S.config.output[1].os = MACOS;
    S.config.inertia = (inertia_settings_t){detection, speed, strength, click};
    inertia_check_settings(&S.config.inertia);
    S.layout_active = 1;
    mouse(0, 0, 100);
    notches = bad = 0;
}
/* n muescas cada gap ms; devuelve las que anade la placa */
static int flick(int strength, int n, int gap, int direction) {
    start(strength, 5000000);
    for (int i = 0; i < n; i++) {
        mouse(direction, 0, 100);
        if (i < n - 1) run(gap);
    }
    const int real = notches;
    run(4000);
    return notches - real;
}
int main(void) {
    int n;
    ck((n = flick(0, 10, 15, -1)) == 0, "apagada, nada", n);
    for (int gap = 60; gap <= 400; gap += 20) {
        n = flick(10, 20, gap, -1);
        if (n) ck(0, "girando despacio, nada", gap);
    }
    ck(1, "girando despacio (hasta 16 muescas/s), nada", 0);
    ck((n = flick(10, 2, 15, -1)) == 0, "dos muescas sueltas, nada", n);
    int before = 0;
    for (int s = 1; s <= 10; s++) {
        n = flick(s, 7, 20, -1);
        ck(n > before && n < 70 && !bad, "impulso normal: mas fuerza, mas recorrido", n);
        before = n;
        int slower = 1;
        for (int i = 9; i < notches; i++) slower &= gaps[i] + 3 >= gaps[i - 1];
        ck(slower && gaps[notches - 1] < 200, "  ... y cada vez mas despacio, ultima espera", gaps[notches - 1]);
    }
    n = flick(5, 7, 30, -1);
    const int quick = flick(5, 7, 12, -1);
    ck(quick > n, "impulso mas rapido, mas recorrido", quick);
    ck(flick(5, 7, 20, 1) == flick(5, 7, 20, -1), "igual hacia arriba", 0);
    /* los informes de un raton inalambrico llegan a saltos */
    start(5, 5000000);
    for (int i = 0; i < 4; i++) { mouse(-2, 0, 100); run(i % 2 ? 52 : 30); }
    n = notches; run(4000);
    ck(notches > n, "a saltos, dos muescas por informe", notches - n);
    /* frena poco a poco con el dedo */
    start(10, 5000000);
    for (int i = 0; i < 9; i++) { mouse(-1, 0, 100); if (i < 8) run(15 + i * i * 3); }
    n = notches; run(4000);
    ck(notches == n, "frenando con el dedo, nada", notches - n);
    /* girar sin parar no mete muescas de mas */
    start(10, 5000000);
    for (int i = 0; i < 200; i++) { mouse(-1, 0, 100); run(i % 3 ? 20 : 26); }
    ck(notches <= 201, "girando rapido sin parar, ninguna de mas", notches);
    /* lo que la frena */
    const char *what[] = {"clic", "girar al reves", "mover el cursor lejos", "tecla", "cambiar de ordenador",
                          "pasar de monitor", "modo juego", "apagar la opcion"};
    for (int k = 0; k < 8; k++) {
        start(10, 0xFFFFFFFF - 150000); /* y de paso, el reloj da la vuelta */
        for (int i = 0; i < 7; i++) { mouse(-1, 0, 100); run(20); }
        run(100);
        const int coasting = notches > 7;
        hid_keyboard_report_t kb = {.modifier = 8};
        mouse_report_t push = {.x = 10, .mode = RELATIVE};
        if (k == 0) mouse(0, 1, 100);
        if (k == 1) mouse(1, 0, 100);
        if (k == 2) mouse(0, 0, 9000);
        if (k == 3) send_keyboard_to_host(&S, &kb);
        if (k == 4) remap_release(&S);
        if (k == 5) send_mouse_to_host(&S, &push);
        if (k == 6) { S.gaming_mode = 1; mouse_report_t g = {.x = 1, .mode = RELATIVE}; send_mouse_to_host(&S, &g); }
        if (k == 7) S.config.inertia.duration = 0;
        n = notches; run(4000);
        ck(coasting && notches - n <= (k == 7), what[k], notches - n);
    }
    start(10, 5000000);
    for (int i = 0; i < 7; i++) { mouse(-1, 0, 100); run(20); }
    n = notches;
    for (int i = 0; i < 20; i++) { mouse(0, 0, 100 + i * 20); run(10); }
    ck(notches > n + 3 && !bad, "un temblor del cursor no la frena, y va donde esta", notches - n);
    start(200, 5000000);
    for (int i = 0; i < 7; i++) { mouse(-1, 0, 100); run(20); }
    n = notches; run(4000);
    ck(notches == n, "un valor imposible es apagada", notches - n);
    /* deteccion y velocidad */
    before = -1;
    for (detection = 1; detection <= 10; detection++) {
        int slowest = 0;
        for (int gap = 10; gap <= 300; gap += 2) if (flick(5, 7, gap, -1)) slowest = gap;
        ck(slowest >= before && flick(5, 1, 10, -1) == 0, "deteccion: salta hasta con una muesca cada tantos ms", slowest);
        before = slowest;
    }
    detection = 5;
    before = 0;
    for (speed = 1; speed <= 10; speed++) {
        n = flick(5, 7, 20, -1);
        ck(n > before, "velocidad: mas rapido, mas recorrido", n);
        before = n;
    }
    ck(gaps[8] <= 25, "  ... a 10, el primer paso", gaps[8]);
    speed = 10;
    start(10, 5000000);
    for (int i = 0; i < 200; i++) { mouse(-1, 0, 100); run(i % 3 ? 20 : 26); }
    ck(notches <= 201, "  ... y girando sin parar tampoco mete ninguna", notches);
    speed = 0; detection = 0;
    n = flick(5, 7, 20, -1);
    speed = detection = 5;
    ck(n == flick(5, 7, 20, -1), "a cero, los valores de serie", n);
    /* el clic que la para */
    for (click = 0; click < 2; click++) {
        start(10, 5000000);
        for (int i = 0; i < 7; i++) { mouse(-1, 0, 100); run(20); }
        run(100);
        n = notches; clicks = 0;
        mouse(0, 1, 100); run(30); mouse(0, 1, 102); run(30); mouse(0, 0, 102); run(500);
        ck(clicks == !click && notches == n, click ? "clic: solo la para" : "clic: la para y pulsa", clicks);
        clicks = 0;
        mouse(0, 1, 102); run(30); mouse(0, 0, 102);
        ck(clicks == 1, "  ... y el siguiente ya pulsa", clicks);
    }
    click = 1;
    start(3, 5000000);
    for (int i = 0; i < 7; i++) { mouse(-1, 0, 100); run(20); }
    for (n = -1; n != notches;) { n = notches; run(130); }
    run(100); clicks = 0;
    mouse(0, 1, 100); mouse(0, 0, 100);
    ck(clicks == 1, "parada del todo, el clic pulsa", clicks);
    start(10, 5000000);
    for (int i = 0; i < 7; i++) { mouse(-1, 0, 100); run(20); }
    run(100); clicks = 0;
    mouse(0, 1, 100); mouse(0, 3, 100);
    ck(clicks == 1 && buttons_now == 2, "con el de parar pulsado, otro boton funciona", buttons_now);
    mouse(0, 0, 100);
    click = 0;
    for (int s = 2; s <= 10; s += 4)
        for (int g = 12; g <= 30; g += 9) printf("      fuerza %2d, 7 muescas cada %d ms: +%d\n", s, g, flick(s, 7, g, -1));
    return fails != 0;
}
