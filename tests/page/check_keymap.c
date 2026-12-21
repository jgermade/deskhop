/* Does the firmware accept the remaps encoded by the page? */
#include "main.h"
#include <stdio.h>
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
int main(int c, char **v) {
    keymap_t l;
    FILE *f = fopen(v[1], "rb");
    if (!f || fread(&l, 1, sizeof l, f) != sizeof l)
        return 1;
    int status = keymap_validate(&l);
    printf("%s la placa acepta los remapeos de la pagina: %d, %d reglas\n", status ? "FALLA" : "ok   ", status, l.count);
    for (int i = 0; i < l.count; i++) {
        keymap_rule_t *r = &l.rules[i];
        printf("  %02x b%d %d,%d,%d -> %02x b%d %d,%d,%d @%d\n", r->from.modifiers, r->from.buttons,
               r->from.keys[0], r->from.keys[1], r->from.keys[2], r->to.modifiers, r->to.buttons,
               r->to.keys[0], r->to.keys[1], r->to.keys[2], r->outputs);
    }
    return status != 0;
}
