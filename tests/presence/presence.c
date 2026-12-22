/* Two boards telling each other if their computers are there, with a cable between them */
#include "main.h"
#include "presence.h"
#include <stdio.h>
#include <string.h>
uint64_t now_us = 1000;
int board_role;
static device_t B[2];
static bool asleep[2], unplugged[2];
static uint16_t frames[2];
static int sent[2], wakes[2], fails;
static uart_packet_t last;
static bool cable = true;
bool tud_suspended(void) { return asleep[board_role]; }
bool tud_mounted(void) { return B[board_role].tud_connected; }
void tud_remote_wakeup(void) { wakes[board_role]++; if (!unplugged[board_role]) asleep[board_role] = false; }
uint16_t usb_frame_number(void) { return frames[board_role]; }
uint16_t config_mode_seconds_left(device_t *s) { return 0; }
void set_active_output(device_t *s, uint8_t o) { B[0].active_output = B[1].active_output = o; }
bool queue_try_add(queue_t *q, const void *p) {
    memcpy(&last, p, sizeof last);
    sent[board_role]++;
    if (cable) handle_host_state(&B[1 - board_role], last.data16[3]);
    return true;
}
/* ms milisegundos de las dos placas: latido cada segundo, presencia a 20 Hz */
static void run(int ms) {
    for (int t = 0; t < ms; t++) {
        now_us += 1000;
        for (int i = 0; i < 2; i++)
            if (!asleep[i] && !unplugged[i]) frames[i] = (frames[i] + 1) & 0x7ff;
        for (board_role = 0; board_role < 2; board_role++) {
            if (now_us / 1000 % 1000 == 0) send_heartbeat(&B[board_role], false);
            if (now_us / 1000 % 50 == 0) presence_task(&B[board_role]);
            if (now_us / 1000 % 50 == 25) wake_host_task(&B[board_role]);
        }
    }
}
static void ck(int ok, const char *t) {
    printf("%s %s\n", ok ? "ok   " : "FALLA", t);
    fails += !ok;
}
/* deja la placa 'from' ir al ordenador 'to'? */
static bool cross(int from, int to) {
    const int old = board_role;
    board_role = from;
    const bool ok = can_cross_to(&B[from], to);
    board_role = old;
    return ok;
}
int main(void) {
    B[0].tud_connected = B[1].tud_connected = true;
    /* arranque con el ordenador A apagado */
    B[0].tud_connected = false;
    run(4500);
    ck(B[0].active_output == 0, "recien arrancadas, nadie quita el cursor");
    run(1500);
    ck(B[0].active_output == 1, "... y a los pocos segundos pasa a B");
    B[0].tud_connected = true;
    B[0].active_output = B[1].active_output = 0;
    run(1200);
    board_role = 0;
    ck(other_host(&B[0]) == HOST_AWAKE && other_host(&B[1]) == HOST_AWAKE, "las dos se ven despiertas");
    ck(last.data16[3] >> 8 == 0xD5, "el aviso va en el latido");
    int n = sent[1];
    asleep[1] = true;
    run(300);
    ck(sent[1] == n + 1 && other_host(&B[0]) == HOST_ASLEEP, "se duerme B: A lo sabe al momento");
    B[0].wake_other = true;
    run(100);
    ck(wakes[1] == 1 && !asleep[1], "A pide despertarlo y B lo despierta");
    run(60);
    ck(other_host(&B[0]) == HOST_AWAKE, "y A lo sabe");
    wakes[1] = 0;
    for (int i = 0; i < 40; i++) { asleep[1] = true; B[0].wake_other = true; run(50); }
    ck(wakes[1] >= 1 && wakes[1] <= 3, "empujando sin parar, como mucho una vez por segundo");
    asleep[1] = false;
    run(100);
    ck(B[0].active_output == 0, "nada se mueve con todos despiertos");
    B[0].tud_connected = false;
    run(1000);
    ck(B[0].active_output == 0 && B[1].other_host_now == HOST_OFF, "se apaga A, el activo: B lo ve y espera un poco");
    run(1000);
    ck(B[0].active_output == 1, "... y pasa a B");
    B[0].active_output = B[1].active_output = 0;
    run(5000);
    ck(B[0].active_output == 0, "volver con el atajo a uno apagado: se respeta");
    B[0].active_output = B[1].active_output = 1;
    B[0].tud_connected = true;
    run(3000);
    ck(B[0].active_output == 1, "vuelve A: no le quita el cursor");
    B[1].switch_lock = 1;
    B[0].active_output = B[1].active_output = 0;
    B[0].tud_connected = false;
    run(3000);
    ck(B[0].active_output == 0, "con el cambio bloqueado, no");
    B[1].switch_lock = 0;
    B[0].tud_connected = true;
    run(1500);
    cable = false;
    run(2000);
    ck(B[0].active_output == 0, "placa A sin corriente (sin latidos): 2 s no basta");
    run(2500);
    ck(B[1].active_output == 1, "... a los 4,5 s el cursor ya esta en B");
    cable = true;
    asleep[0] = true;
    B[0].active_output = B[1].active_output = 0;
    run(5000);
    ck(B[1].active_output == 0, "A dormido y activo: se queda, moverlo lo despierta");
    asleep[0] = false;
    run(1500);
    /* cable fuera con la placa alimentada por otro lado: TinyUSB sigue diciendo que todo va bien */
    unplugged[1] = true;
    run(300);
    ck(!asleep[1] && B[1].tud_connected && !cross(0, 1) && !cross(1, 1) && cross(1, 0), "cable de B desconectado: ninguna placa deja ir a B, y a A si");
    unplugged[1] = false;
    run(100);
    ck(cross(0, 1) && cross(1, 1), "enchufado otra vez: cruza");
    unplugged[0] = true;
    run(8000);
    ck(B[1].active_output == 0, "cable del activo fuera, sin tocar nada: se queda");
    for (int i = 0; i < 80; i++) { B[0].last_activity[0] = now_us; run(50); }
    ck(B[1].active_output == 0, "moviendo el raton 4 s: aun podria despertar");
    for (int i = 0; i < 80; i++) { B[0].last_activity[0] = now_us; run(50); }
    ck(B[1].active_output == 1, "... a los 8 s ya esta en B");
    unplugged[0] = false;
    run(100);
    ck(B[1].other_host == HOST_AWAKE, "y al enchufarlo vuelve a contar");
    run(4100);
    ck(B[1].other_host == HOST_AWAKE && B[0].other_host == HOST_AWAKE, "la cuenta de pulsos da la vuelta sin confundirse");
    /* version antigua: latido sin aviso */
    board_role = 1;
    handle_host_state(&B[1], 0);
    ck(other_host(&B[1]) == HOST_UNKNOWN && cross(1, 0), "version antigua: cruza como siempre");
    return fails != 0;
}
