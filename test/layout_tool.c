/*
 * Command-line access to src/layout.c, for the web page's tests (webconfig/test/).
 *   layout_tool legacy <A count> <A pos> <B count> <B pos>   prints a layout as hex
 *   layout_tool check                                        reads hex, prints "<code> <detail>"
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "layout.h"

uint32_t calc_crc32(const uint8_t *s, size_t n) {
    uint32_t crc = 0xffffffff;
    for (size_t i = 0; i < n; i++) {
        crc ^= s[i];
        for (int k = 0; k < 8; k++)
            crc = (crc >> 1) ^ (0xEDB88320U & -(crc & 1));
    }
    return ~crc;
}

int main(int argc, char **argv) {
    layout_t l;

    if (argc == 6 && !strcmp(argv[1], "legacy")) {
        output_t out[2] = {0};
        out[0].screen_count = atoi(argv[2]); out[0].pos = atoi(argv[3]);
        out[1].screen_count = atoi(argv[4]); out[1].pos = atoi(argv[5]);
        layout_from_legacy(&l, out);
        for (size_t i = 0; i < sizeof(l); i++) printf("%02x", ((uint8_t *)&l)[i]);
        printf("\n");
        return 0;
    }

    if (argc == 2 && !strcmp(argv[1], "check")) {
        for (size_t i = 0; i < sizeof(l); i++) {
            unsigned b;
            if (scanf("%2x", &b) != 1) { printf("short\n"); return 1; }
            ((uint8_t *)&l)[i] = (uint8_t)b;
        }
        layout_result_t r = layout_validate(&l);
        printf("%d %d\n", r.code, r.detail);
        return 0;
    }

    fprintf(stderr, "usage: layout_tool legacy <A count> <A pos> <B count> <B pos> | check\n");
    return 2;
}
