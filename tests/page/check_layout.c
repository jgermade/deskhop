/* Does the firmware accept the layout encoded by the page? */
#include "main.h"
#include <stdio.h>
#include <stddef.h>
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
    layout_t l;
    FILE *f = fopen(v[1], "rb");
    if (!f || fread(&l, 1, sizeof l, f) != sizeof l)
        return 1;
    int r = layout_validate(&l);
    printf("%s la placa acepta la disposicion de la pagina: %d, %d monitores\n", r ? "FALLA" : "ok   ", r,
           l.count);
    for (int i = 0; i < l.count; i++) {
        monitor_t *m = &l.monitors[i];
        printf("  %.12s out %d flags %d mesa %d,%d %dx%d so %d,%d %dx%d\n", m->name, m->output, m->flags,
               m->x, m->y, m->w, m->h, m->os_x, m->os_y, m->os_w, m->os_h);
    }
    return r != 0;
}
