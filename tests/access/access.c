/* The config page outside config mode: nothing works until both Shift keys are held */
#include "main.h"
#include <stdio.h>
#define ARRAY_SIZE(a) (sizeof(a) / sizeof((a)[0]))
#include "validate.inc"

bool updating;
int update_cancels;
uint32_t now_us;
static device_t S;
static int fails, opened, closed, loads, told, captures_off;
static uint8_t packets[256];

bool verify_checksum(const uart_packet_t *p) {
    uint8_t c = 0;
    for (int i = 0; i < 8; i++)
        c ^= p->data[i];
    return c == p->checksum;
}
void queue_cfg_packet(uart_packet_t *p, device_t *s) {
    if (p->type == ACCESS_MSG)
        *(p->data[0] ? &opened : &closed) += 1;
}
void blink_led(device_t *s) {}
void load_config(device_t *s) { loads++; }
void remap_start_capture(device_t *s, bool on) { captures_off += !on; }
void reset_config_timer(device_t *s) {}
void send_value(uint8_t v, enum packet_type_e t) { told += t == ACCESS_MSG; }
void combine_kbd_states(device_t *s, hid_keyboard_report_t *r) {
    *r = s->local;
    r->modifier |= s->remote_kbd_state.modifier;
    for (int i = 0, j = 0; i < 6; i++)
        if (s->remote_kbd_state.keycode[i])
            r->keycode[j++] = s->remote_kbd_state.keycode[i];
}

static void check(bool ok, const char *what) {
    printf("%s %s\n", ok ? "ok   " : "FALLA", what);
    fails += !ok;
}
static bool send(uint8_t type, uint8_t first) {
    uart_packet_t p = {.type = type, .data = {first}, .checksum = first};
    return check_access(&S, &p);
}
static void run(uint32_t ms) {
    for (uint32_t i = 0; i < ms / 10; i++, now_us += 10000)
        access_task(&S);
}
static void start(uint32_t at) {
    memset(&S, 0, sizeof S);
    S.active_output = BOARD_ROLE;
    now_us          = at;
    opened = closed = loads = told = captures_off = 0;
}
static int allowed(void) {
    int n = 0;
    for (int t = 0; t < 256; t++)
        n += t != ACCESS_MSG && send(t, GET_VAL_MSG);
    return n;
}

int main(void) {
    start(5);
    check(allowed() == 0, "cerrado no pasa ningun mensaje");
    S.local.modifier = 0x22;
    run(5000);
    check(!S.access.open, "los dos Shift sin que la pagina lo pida no abren nada");
    send(ACCESS_MSG, 1);
    check(allowed() == 0, "pedirlo no basta");
    run(900);
    check(!S.access.open, "menos de un segundo no basta");
    run(200);
    check(S.access.open && opened == 1 && S.has_keyboard, "un segundo abre, y el teclado es de esta placa");
    check(allowed() == 16, "abierto pasan solo los 16 de la lista");
    check(!send(PROXY_PACKET_MSG, ACCESS_MSG) && !send(PROXY_PACKET_MSG, KEYBOARD_REPORT_MSG) && !send(PROXY_PACKET_MSG, FIRMWARE_UPGRADE_MSG),
          "ni permisos, ni teclas, ni firmware hacia la otra placa");

    start(5);
    send(ACCESS_MSG, 1);
    S.local.modifier = 0x22;
    run(800);
    S.local.modifier = 0x02;
    run(20);
    S.local.modifier = 0x22;
    run(800);
    check(!S.access.open, "soltar una tecla vuelve a empezar la cuenta");
    S.local.keycode[0] = 4;
    run(2000);
    check(!S.access.open, "con otra tecla pulsada no");
    S.local.keycode[0] = 0;
    S.local.modifier   = 0x23;
    run(2000);
    check(!S.access.open, "con Ctrl tampoco");
    S.local.modifier = 0x22;
    S.active_output  = !BOARD_ROLE;
    run(2000);
    check(!S.access.open, "escribiendo en el otro ordenador tampoco");
    run(30000);
    S.active_output = BOARD_ROLE;
    run(2000);
    check(!S.access.open, "si la pagina se fue, a los 30 s se olvida");

    start(5);
    send(ACCESS_MSG, 1);
    S.remote_kbd_state.modifier = 0x22;
    run(1100);
    check(S.access.open && !S.has_keyboard, "teclado en la otra placa: abre, y esta es la del raton");

    send(SET_VAL_MSG, 12);
    run(200000);
    send(ACCESS_MSG, 1);
    run(200000);
    check(S.access.open && closed == 0, "se mantiene mientras se usa");
    S.remote_kbd_state.modifier = 0;
    run(110000);
    check(!S.access.open && closed == 1, "a los 5 minutos sin uso se cierra y avisa");
    check(loads == 1 && told == 1 && captures_off == 1, "lo no guardado se descarta en las dos placas");
    check(allowed() == 0, "y no pasa nada mas");
    send(PROXY_PACKET_MSG, SET_VAL_MSG);
    check(!S.access.open, "ni se vuelve a abrir solo");

    start(5);
    send(ACCESS_MSG, 1);
    S.local.modifier = 0x22;
    run(1100);
    send(SET_VAL_MSG, 12);
    send(SAVE_CONFIG_MSG, 0);
    send(ACCESS_MSG, 0);
    check(!S.access.open && loads == 0 && told == 0, "lo guardado se queda al desconectar");

    start(UINT32_MAX - 500000);
    send(ACCESS_MSG, 1);
    S.local.modifier = 0x22;
    run(1100);
    check(S.access.open, "funciona cuando el reloj da la vuelta");
    run(290000);
    check(S.access.open, "... y no se cierra antes de tiempo");

    start(5);
    S.config_mode_active = true;
    check(send(GET_ALL_VALS_MSG, 0) && !send(ACCESS_MSG, 1) && opened == 1, "en modo configuracion no hace falta permiso");
    uart_packet_t bad = {.type = ACCESS_MSG, .data = {1}, .checksum = 9};
    start(5);
    check_access(&S, &bad);
    check(!S.access.waiting, "suma incorrecta: se ignora");

    printf("%d fallos\n", fails);
    return fails != 0;
}
