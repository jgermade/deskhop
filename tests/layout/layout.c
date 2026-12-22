/* The real mouse code against a model of two computers with MacOS */
#include "main.h"
#include "presence.h"
#include <stdio.h>
#include <math.h>
#include <stddef.h>
device_t global_state;
static device_t *S = &global_state;
uint32_t now_us;
uint32_t calc_crc32(const uint8_t *p, size_t n) {
    uint32_t c = ~0u;
    while (n--) {
        c ^= *p++;
        for (int i = 0; i < 8; i++)
            c = c >> 1 ^ (0xEDB88320 & -(c & 1));
    }
    return ~c;
}
/* Modelo de macOS: dos ordenadores, cada uno con su cursor y su disposicion REAL (puede diferir de la
 * declarada) */
static monitor_t real[8];
static int rn;
static double cx[2], cy[2];
static int sent;
/* Donde ha estado el cursor de cada ordenador, para ver los saltos */
static double trail[2][64][2];
static int trails[2];
static int at(int o, double x, double y) {
    for (int i = 0; i < rn; i++) {
        monitor_t *m = &real[i];
        if (m->output == o && x >= m->os_x && x < m->os_x + m->os_w && y >= m->os_y && y < m->os_y + m->os_h)
            return i;
    }
    return -1;
}
static void host(int o, const mouse_report_t *r) {
    sent++;
    int k = at(o, cx[o], cy[o]);
    if (k < 0) {
        printf("cursor fuera\n");
        abort();
    }
    monitor_t *m = &real[k];
    if (r->mode == ABSOLUTE) {
        cx[o] = m->os_x + r->x / 32767.0 * (m->os_w - .02);
        cy[o] = m->os_y + r->y / 32767.0 * (m->os_h - .02);
    } else {
        double nx = cx[o] + r->x * .5, ny = cy[o] + r->y * .5;
        if (at(o, nx, ny) < 0) {
            nx = fmin(fmax(nx, m->os_x), m->os_x + m->os_w - .02);
            ny = fmin(fmax(ny, m->os_y), m->os_y + m->os_h - .02);
        }
        cx[o] = nx;
        cy[o] = ny;
    }
    if (trails[o] < 64) {
        trail[o][trails[o]][0] = cx[o];
        trail[o][trails[o]++][1] = cy[o];
    }
}
void queue_packet(const uint8_t *d, int t, int n) {
    mouse_report_t r;
    memcpy(&r, d, 8);
    host(S->active_output, &r);
}
void set_active_output(device_t *s, uint8_t o) {
    s->active_output = o;
}
int32_t get_report_value(uint8_t *a, int b, report_val_t *c) {
    return 0;
}
static mouse_report_t Q[64];
static int qh, qt;
bool queue_try_peek(queue_t *q, void *o) {
    if (qh == qt)
        return false;
    memcpy(o, &Q[qh % 64], 8);
    return true;
}
bool queue_try_remove(queue_t *q, void *o) {
    if (qh == qt)
        return false;
    memcpy(o, &Q[qh++ % 64], 8);
    return true;
}
bool queue_try_add(queue_t *q, const void *i) {
    memcpy(&Q[qt++ % 64], i, 8);
    return true;
}
bool tud_suspended(void) {
    return 0;
}
void tud_remote_wakeup(void) {}
int tud_hid_n_get_protocol(uint8_t i) {
    return 1;
}
static uint32_t busy[2];
static int om[64];
static uint32_t ot[64];
static int on;
bool tud_hid_n_ready(uint8_t i) {
    return now_us >= busy[i];
}
bool tud_mouse_report(uint8_t m, uint8_t b, int16_t x, int16_t y, int8_t w, int8_t p) {
    int i = m == RELATIVE;
    if (!tud_hid_n_ready(i))
        return 0;
    busy[i] = now_us + 1000;
    om[on] = m;
    ot[on++] = now_us;
    if (!qt)
        return 1;
    mouse_report_t r = {.mode = m, .x = x, .y = y};
    host(BOARD_ROLE, &r);
    return 1;
}
void process_mouse_report(uint8_t *, int, uint8_t, hid_interface_t *);
void process_mouse_queue_task(device_t *);
static hid_interface_t boot = {.protocol = HID_PROTOCOL_BOOT};
static void drain(void) {
    while (qh != qt) {
        process_mouse_queue_task(S);
        now_us += 500;
        if (on > 40)
            on = 0;
    }
}
static void step(int x, int y, int b) {
    hid_mouse_report_t r = {.buttons = b, .x = x, .y = y};
    process_mouse_report((uint8_t *)&r, 5, 0, &boot);
    drain();
}
static void mv(int dx, int dy, int b) {
    while (dx || dy) {
        int x = dx > 40 ? 40 : dx < -40 ? -40 : dx, y = dy > 40 ? 40 : dy < -40 ? -40 : dy;
        step(x, y, b);
        dx -= x;
        dy -= y;
    }
}
static void seal(layout_t *l) {
    l->magic = LAYOUT_MAGIC;
    l->version = 1;
    l->checksum = calc_crc32((void *)l, offsetof(layout_t, checksum));
}
static void start(layout_t *l) {
    memset(S, 0, sizeof *S);
    S->tud_connected = 1;
    S->board_role = 1;
    for (int i = 0; i < 2; i++)
        S->config.output[i] = (output_t){.number = i,
                                         .screen_count = 1,
                                         .screen_index = 1,
                                         .speed_x = 16,
                                         .speed_y = 28,
                                         .border = {0, 32767},
                                         .os = MACOS,
                                         .pos = i ? RIGHT : LEFT};
    S->layout = *l;
    S->layout_active = layout_validate(l) == LAYOUT_OK;
    memcpy(real, l->monitors, sizeof real);
    rn = l->count;
    for (int o = 0; o < 2; o++) {
        int k = S->current_monitor[o] = layout_main_monitor(l, o);
        cx[o] = real[k].os_x + real[k].os_w / 2.;
        cy[o] = real[k].os_y + real[k].os_h / 2.;
    }
    S->pointer_x = S->pointer_y = 16384;
}
/* El mismo escritorio con el DELL en el otro ordenador, que solo se toca con el Arzopa */
static layout_t switched(void) {
    layout_t l = {
        .count = 4,
        .monitors = {
            {0, 0, 527, 296, -3968, -98, 1920, 1080, 1, MONITOR_FLAG_FIXED, "DELL"},
            {172, 296, 296, 197, 0, 0, 1440, 960, 0, MONITOR_FLAG_MAIN, "Arzopa"},
            {527, -53, 620, 349, -2048, -98, 2048, 1152, 1, MONITOR_FLAG_FIXED, "Samsung"},
            {1147, 100, 302, 196, 0, 0, 1512, 982, 1, MONITOR_FLAG_MAIN, "MacBook"},
        },
    };
    seal(&l);
    return l;
}
/* cursor real == lo que cree el firmware, en la salida activa */
static int synced(double tol) {
    int o = S->active_output, k = S->current_monitor[o];
    monitor_t *m = &real[k];
    double ex = m->os_x + S->pointer_x / 32767. * m->os_w, ey = m->os_y + S->pointer_y / 32767. * m->os_h;
    return at(o, cx[o], cy[o]) == k && fabs(ex - cx[o]) < tol && fabs(ey - cy[o]) < tol;
}
static int fails;
static const char *nm(void) {
    int o = S->active_output, k = at(o, cx[o], cy[o]);
    return k < 0 ? "?" : real[k].name;
}
#define CK(w, ...)                                                                                           \
    do {                                                                                                     \
        int k = !strncmp(nm(), w, 11) && synced(1);                                                          \
        printf("%s ", k ? "ok   " : "FALLA");                                                                \
        printf(__VA_ARGS__);                                                                                 \
        printf(" -> %s (%.0f,%.0f)\n", nm(), cx[S->active_output], cy[S->active_output]);                    \
        fails += !k;                                                                                         \
    } while (0)
/* A real desk: two displays of one computer stacked, next to two of the other one, all with their bottoms
   aligned. The arrangement in MacOS is different. */
static layout_t user(void) {
    layout_t l = {
        .count = 4,
        .monitors = {
            {0, 0, 527, 296, 0, 0, 1920, 1080, 0, MONITOR_FLAG_MAIN, "DELL"},
            {172, 296, 296, 197, 448, 1080, 1440, 960, 0, MONITOR_FLAG_FIXED, "Arzopa"},
            {527, -53, 620, 349, -2048, -98, 2048, 1152, 1, MONITOR_FLAG_FIXED, "Samsung"},
            {1147, 100, 302, 196, 0, 0, 1512, 982, 1, MONITOR_FLAG_MAIN, "MacBook"},
        },
    };
    seal(&l);
    return l;
}
static double maxj;
static long desk_bad;
static void deskpos(int o, double *x, double *y) {
    int k = at(o, cx[o], cy[o]);
    monitor_t *r = &real[k], *m = &S->layout.monitors[k];
    *x = m->x + (cx[o] - r->os_x) / r->os_w * m->w;
    *y = m->y + (cy[o] - r->os_y) / r->os_h * m->h;
}
static int R(int a, int b) {
    return a + rand() % (b - a + 1);
}
static int clash(monitor_t *v, int n, monitor_t *m, int os) {
    for (int i = 0; i < n; i++) {
        monitor_t *a = &v[i];
        if (os) {
            if (a->output == m->output && a->os_x < m->os_x + m->os_w && m->os_x < a->os_x + a->os_w &&
                a->os_y < m->os_y + m->os_h && m->os_y < a->os_y + a->os_h)
                return 1;
        } else if (a->x < m->x + m->w && m->x < a->x + a->w && a->y < m->y + m->h && m->y < a->y + a->h)
            return 1;
    }
    return 0;
}
static layout_t rnd(void) {
    layout_t l;
    for (;;) {
        memset(&l, 0, sizeof l);
        int na = R(1, 4), nb = R(1, 4);
        l.count = na + nb;
        int bad = 0;
        for (int i = 0; i < l.count && !bad; i++) {
            monitor_t *m = &l.monitors[i];
            m->output = i >= na;
            m->os_w = R(1000, 2600);
            m->os_h = R(700, 1500);
            double d = .2 + R(0, 20) / 100.;
            m->w = m->os_w * d;
            m->h = m->os_h * d;
            snprintf(m->name, 12, "m%d", i);
            int first = m->output ? na : 0;
            int t = 0;
            if (i > first)
                do {
                    monitor_t *a = &l.monitors[R(first, i - 1)];
                    int s = R(0, 3);
                    if (s < 2) {
                        m->os_x = s ? a->os_x + a->os_w : a->os_x - m->os_w;
                        m->os_y = a->os_y + R(-m->os_h + 100, a->os_h - 100);
                    } else {
                        m->os_y = s == 3 ? a->os_y + a->os_h : a->os_y - m->os_h;
                        m->os_x = a->os_x + R(-m->os_w + 100, a->os_w - 100);
                    }
                } while (clash(l.monitors, i, m, 1) && ++t < 50);
            bad |= t >= 50;
            t = 0;
            if (i)
                do {
                    monitor_t *a = &l.monitors[R(0, i - 1)];
                    int s = R(0, 3);
                    if (s < 2) {
                        m->x = s ? a->x + a->w : a->x - m->w;
                        m->y = a->y + R(-m->h + 30, a->h - 30);
                    } else {
                        m->y = s == 3 ? a->y + a->h : a->y - m->h;
                        m->x = a->x + R(-m->w + 30, a->w - 30);
                    }
                } while (clash(l.monitors, i, m, 0) && ++t < 50);
            bad |= t >= 50;
        }
        if (!bad) {
            seal(&l);
            return l;
        }
    }
}
void do_screen_switch(device_t *, int);
int main(void) {
    layout_t u = user();
    printf("validate=%d\n", layout_validate(&u));
    start(&u);
    step(0, 0, 1);
    step(0, 0, 0);
    {
        int ok = S->mouse_moved_at == 0;
        printf("%s  hacer clic no cuenta como mover el cursor\n", ok ? "ok" : "FALLO");
        fails += !ok;
    }
    mv(0, 1000, 0);
    {
        int ok = S->mouse_moved_at != 0;
        printf("%s  moverlo si, el cursor del Layouts sale de esta placa\n", ok ? "ok" : "FALLO");
        fails += !ok;
    }
    CK("Arzopa", "bajar del DELL");
    mv(0, -1200, 0);
    CK("DELL", "subir");
    mv(1500, 0, 0);
    CK("Samsung", "DELL derecha");
    mv(2000, 0, 0);
    CK("MacBook", "Samsung derecha");
    mv(-700, 0, 0);
    CK("Samsung", "MacBook izquierda");
    mv(-2000, 0, 0);
    CK("DELL", "Samsung izquierda");
    mv(-2500, 0, 0);
    mv(0, 3000, 0);
    CK("DELL", "x<448 no baja");
    mv(900, 0, 0);
    mv(0, 300, 0);
    CK("Arzopa", "bajar por el borde");
    mv(3000, 0, 0);
    CK("Arzopa", "Arzopa derecha: sin salida");
    mv(0, -3000, 0);
    mv(0, 500, 0);
    mv(3000, 0, 0);
    mv(3000, 0, 0);
    CK("MacBook", "hasta el MacBook");
    /* salir por atajo estando en MacBook/Arzopa y volver con el raton */
    S->active_output = 0;
    S->current_monitor[0] = 1;
    cx[0] = 1000;
    cy[0] = 1500;
    S->pointer_x = 16000;
    S->pointer_y = 16000;
    mv(1, 1, 0);
    mv(0, -2000, 0);
    mv(0, 500, 0);
    mv(2500, 0, 0);
    CK("Samsung", "Mac 1 estaba en el MacBook: entra por el Samsung");
    /* trackpad: el cursor del otro Mac se movio sin que lo sepamos */
    cx[0] = 1000;
    cy[0] = 1600;
    mv(-3000, 0, 0);
    mv(0, -3000, 0);
    mv(0, 20, 0);
    CK("DELL", "volver con el cursor del Mac 2 movido al Arzopa, se corrige empujando arriba");
    cx[0] = 1000;
    cy[0] = 1600;
    mv(0, -3000, 0);
    mv(0, 20, 0);
    CK("DELL", "trackpad al Arzopa, se corrige empujando arriba");
    mv(0, 300, 0);
    mv(4000, 0, 1);
    CK("DELL", "arrastrando no salta de ordenador");
    mv(-500, 0, 1);
    mv(0, 2000, 1);
    CK("Arzopa", "arrastrando si cruza en el mismo Mac");
    mv(0, -3000, 0);
    S->switch_lock = 1;
    mv(0, 4000, 0);
    CK("DELL", "switch_lock");
    S->switch_lock = 0;
    /* Un ordenador no esta. El raton va en la placa 1, la del Samsung: decide ella para los dos */
    S->other_host = HOST_AWAKE;
    S->other_seen_at = now_us;
    S->host_now = HOST_OFF;
    mv(4000, 0, 0);
    CK("DELL", "el de la placa del raton, apagado: no cruza a el");
    S->host_now = HOST_ASLEEP;
    S->wake_ours = 0;
    mv(4000, 0, 0);
    CK("DELL", "dormido: tampoco");
    printf("%s ... pero lo despierta\n", S->wake_ours && !S->wake_other ? "ok   " : "FALLA");
    fails += !S->wake_ours || S->wake_other;
    S->host_now = HOST_AWAKE;
    mv(600, 0, 0);
    CK("Samsung", "despierto: cruza");
    S->other_host = HOST_OFF;
    S->other_seen_at = now_us;
    mv(-4000, 0, 0);
    CK("Samsung", "el otro, apagado: no vuelve");
    S->other_host = HOST_AWAKE;
    S->other_seen_at = now_us;
    now_us += 3000000;
    mv(-4000, 0, 0);
    CK("Samsung", "la otra placa callada: tampoco");
    S->other_host = HOST_UNKNOWN;
    S->other_seen_at = 0;
    S->wake_other = S->wake_ours = 0;
    mv(-4000, 0, 0);
    CK("DELL", "version antigua, que no dice nada: cruza como siempre");
    S->host_now = HOST_UNKNOWN;
    /* y sin disposicion, con el cruce de toda la vida */
    {
        device_t w = *S;
        S->layout_active = 0;
        for (int target = 0; target < 2; target++)
            for (int gone = 0; gone < 2; gone++) {
                S->active_output = 1 - target;
                S->mouse_buttons = 0;
                S->other_seen_at = now_us;
                S->host_now = target == 1 && gone ? HOST_OFF : HOST_AWAKE;
                S->other_host = target == 0 && gone ? HOST_OFF : HOST_AWAKE;
                do_screen_switch(S, S->config.output[1 - target].pos == LEFT ? RIGHT : LEFT);
                const int ok = (S->active_output == target) == !gone;
                printf("%s sin disposicion, hacia %d %s\n", ok ? "ok   " : "FALLA", target, gone ? "apagado: se queda" : "encendido: cruza");
                fails += !ok;
            }
        qh = qt = 0;
        *S = w;
    }
    mv(0, -4000, 0);
    int n = sent;
    mv(0, -400, 0);
    printf("%s empujar arriba: %d informes en 10 movimientos\n", sent - n == 10 ? "ok   " : "FALLA",
           sent - n);
    fails += sent - n != 10;
    mv(0, 400, 0);
    S->config.jump_threshold = 3000;
    mv(4000, 0, 0);
    CK("DELL", "jump_threshold alto, despacio no salta");
    /* Subir del Arzopa al DELL, que es del otro ordenador: sin pasar por ningun otro sitio */
    layout_t w = switched();
    printf("validate=%d\n", layout_validate(&w));
    start(&w);
    S->active_output = 0;
    mv(0, -1500, 0);
    CK("DELL", "perfil 2: subir del Arzopa, la primera vez");
    for (int i = 0; i < 3; i++) {
        mv(0, 2500, 0);
        CK("Arzopa", "perfil 2: bajar del DELL");
        trails[1] = 0;
        while (!S->active_output)
            step(0, -20, 0);
        int stray = 0;
        for (int j = 0; j < trails[1]; j++)
            stray += fabs(trail[1][j][0] - cx[1]) > 1 || fabs(trail[1][j][1] - cy[1]) > 1;
        printf("%s perfil 2: al entrar en el DELL va directo, %d posiciones de mas\n", stray ? "FALLA" : "ok   ", stray);
        fails += stray > 0;
        CK("DELL", "perfil 2: entra por abajo");
    }
    /* Si el trackpad lo ha llevado al monitor de al lado, se corrige empujando hacia fuera */
    mv(0, 2500, 0);
    cx[1] = -1000;
    cy[1] = 300;
    mv(0, -1500, 0);
    mv(-4000, 0, 0);
    mv(20, 0, 0);
    CK("DELL", "perfil 2: trackpad al Samsung, se corrige empujando a la izquierda");
    /* disposicion real distinta de la declarada: Arzopa 20 pt desplazado */
    start(&u);
    real[1].os_x += 20;
    int miss = 0;
    for (int i = 0; i < 4000; i++) {
        step(R(-40, 40) + (i / 50 % 2 ? 12 : -12), R(-40, 40) + (i / 30 % 2 ? 14 : -14), 0);
        miss += !synced(25);
    }
    printf("%s Arzopa declarado con 20 pt de error: %d/4000 pasos desincronizados\n",
           miss ? "FALLA" : "ok   ", miss);
    fails += miss > 0;
    /* aleatorio */
    srand(7);
    long steps = 0, loc = 0, rem = 0, bad = 0;
    for (int k = 0; k < 4000; k++) {
        layout_t l = rnd();
        if (layout_validate(&l)) {
            puts("invalida");
            fails++;
            continue;
        }
        start(&l);
        int bx = 0, by = 0;
        for (int i = 0; i < 600; i++) {
            if (!(i % 25)) {
                bx = R(-30, 30);
                by = R(-30, 30);
            }
            int o = S->active_output, m = S->current_monitor[o];
            double x0, y0, x1, y1;
            deskpos(o, &x0, &y0);
            step(bx + R(-9, 9), by + R(-9, 9), 0);
            steps++;
            if (o != S->active_output || m != S->current_monitor[o]) {
                deskpos(S->active_output, &x1, &y1);
                double j = hypot(x1 - x0, y1 - y0);
                if (j > maxj)
                    maxj = j;
                monitor_t *q = &l.monitors[m];
                if (x1 < q->x - 7 || x1 > q->x + q->w + 7 || y1 < q->y - 7 || y1 > q->y + q->h + 7)
                    desk_bad++;
            }
            if (o != S->active_output)
                rem++;
            else if (m != S->current_monitor[o])
                loc++;
            if (!synced(1)) {
                bad++;
                if (bad < 4)
                    printf("  desinc. k=%d i=%d monitor %d real %s\n", k, i,
                           S->current_monitor[S->active_output], nm());
                if (bad < 4) {
                    printf("   salida %d->%d monitor %d->%d puntero %d,%d real %.1f,%.1f\n", o,
                           S->active_output, m, S->current_monitor[S->active_output], S->pointer_x,
                           S->pointer_y, cx[S->active_output], cy[S->active_output]);
                    for (int j = 0; j < l.count; j++) {
                        monitor_t *q = &l.monitors[j];
                        if (q->output == S->active_output)
                            printf("    m%d os %d,%d %dx%d -> %d,%d desk %d,%d %dx%d\n", j, q->os_x, q->os_y,
                                   q->os_w, q->os_h, q->os_x + q->os_w, q->os_y + q->os_h, q->x, q->y, q->w,
                                   q->h);
                    }
                }
                break;
            }
        }
    }
    printf("%s aleatorio: %ld pasos, %ld cruces locales, %ld entre ordenadores, %ld disposiciones con "
           "desincronizacion\n",
           bad ? "FALLA" : "ok   ", steps, loc, rem, bad);
    fails += bad > 0;
    printf("%s continuidad en la mesa: salto maximo %.1f mm, %ld cruces fuera del borde\n",
           desk_bad || maxj > 60 ? "FALLA" : "ok   ", maxj, desk_bad);
    fails += desk_bad || maxj > 60;
    for (int dir = 0; dir < 2; dir++)
        for (int y = dir ? 0 : 32767; dir ? y <= 32767 : y >= 0; y += dir ? 16383 : -6553) {
            start(&u);
            int k = dir ? 3 : 2;
            S->active_output = 1;
            S->current_monitor[1] = k;
            S->pointer_x = dir ? 0 : 32767;
            S->pointer_y = y;
            monitor_t *m = &real[k];
            cx[1] = dir ? m->os_x : m->os_x + m->os_w - .02;
            cy[1] = m->os_y + y / 32767. * (m->os_h - .02);
            double a, b, c;
            deskpos(1, &a, &b);
            mv(dir ? -3 : 3, 0, 0);
            deskpos(1, &a, &c);
            printf("  %s a %.0f mm del borde inferior -> %s a %.0f mm (sinc %d)\n",
                   dir ? "MacBook" : "Samsung", 296 - b, nm(), 296 - c, synced(1));
            if (fabs(b - c) > 1 || !synced(1)) {
                fails++;
                puts("FALLA altura");
            }
        }
    /* cola */
    on = 0;
    busy[0] = busy[1] = 0;
    now_us += 100000;
    for (int i = 0; i < 7; i++) {
        mouse_report_t r = {.mode = i >= 2 && i < 5};
        queue_try_add(0, &r);
    }
    while (qh != qt) {
        process_mouse_queue_task(S);
        now_us += 500;
    }
    int g = on == 7;
    for (int i = 1; i < on; i++)
        if (om[i] != om[i - 1] && ot[i] - ot[i - 1] < 5000)
            g = 0;
    printf("%s cola: %d informes\n", g ? "ok   " : "FALLA", on);
    fails += !g;
    /* validacion */
    layout_t v = u;
    v.monitors[2].os_w = 0;
    seal(&v);
    int a = layout_validate(&v);
    v = u;
    v.monitors[0].x++;
    int b = layout_validate(&v);
    v = u;
    v.count = 2;
    seal(&v);
    int c = layout_validate(&v);
    v = u;
    v.count = 9;
    seal(&v);
    int d = layout_validate(&v);
    v = u;
    v.count = 0;
    seal(&v);
    int e = layout_validate(&v);
    g = a == 4 && b == 3 && c == 4 && d == 4 && e == 1;
    printf("%s validacion %d %d %d %d %d\n", g ? "ok   " : "FALLA", a, b, c, d, e);
    fails += !g;
    printf("%d fallos\n", fails);
    return fails != 0;
}
