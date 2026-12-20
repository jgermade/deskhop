/*
 * Host tests for src/layout.c (no Pico SDK needed).
 *   make -C test
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "layout.h"

/* Same CRC32 as utils.c + crc32_lookup_table (zlib / IEEE, reflected 0xEDB88320) */
uint32_t calc_crc32(const uint8_t *s, size_t n) {
    uint32_t crc = 0xffffffff;
    for (size_t i = 0; i < n; i++) {
        crc ^= s[i];
        for (int k = 0; k < 8; k++)
            crc = (crc >> 1) ^ (0xEDB88320U & -(crc & 1));
    }
    return ~crc;
}

static int failures = 0, checks = 0;

#define CHECK(cond) do { checks++; if (!(cond)) { failures++; \
    printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); } } while (0)

#define EXPECT(layout, c, d) do { layout_result_t r_ = layout_validate(layout); checks++; \
    if (r_.code != (c) || r_.detail != (d)) { failures++; \
    printf("FAIL %s:%d: got %d/%d, expected %d/%d\n", __FILE__, __LINE__, r_.code, r_.detail, c, d); } } while (0)

static output_t outputs(uint32_t a_count, uint8_t a_pos, uint32_t b_count, uint8_t b_pos, output_t out[2]) {
    memset(out, 0, 2 * sizeof(output_t));
    out[0].screen_count = a_count; out[0].pos = a_pos;
    out[1].screen_count = b_count; out[1].pos = b_pos;
    return out[0];
}

enum { LEFT = 1, RIGHT = 2 };

static void test_crc(void) {
    CHECK(calc_crc32((const uint8_t *)"123456789", 9) == 0xCBF43926U);
}

static void test_legacy_default(void) {
    output_t out[2];
    layout_t l;
    outputs(1, RIGHT, 1, LEFT, out);
    layout_from_legacy(&l, out);

    EXPECT(&l, LAYOUT_OK, 0);
    CHECK(l.display_count == 2 && l.profile_count == 1 && l.active_profile == 0);
    CHECK(l.displays[0].x_mm == 0 && l.displays[0].w_mm == LAYOUT_LEGACY_W_MM);       /* A1 */
    CHECK(l.displays[1].x_mm == -LAYOUT_LEGACY_W_MM);                                  /* B1 */
    CHECK(l.profiles[0].owner[0] == 0 && l.profiles[0].owner[1] == 1);
    CHECK(l.profiles[0].owner[2] == LAYOUT_OWNER_NONE);
    CHECK(l.profiles[0].primary[0] == 0 && l.profiles[0].primary[1] == 1);
    CHECK(l.profiles[0].hotkey == 1);
    CHECK(!strcmp(l.display_name[0], "A1") && !strcmp(l.display_name[1], "B1"));
    CHECK(!strcmp(l.output_name[1], "Computer B") && !strcmp(l.profiles[0].name, "Default"));
}

static void test_legacy_rows(void) {
    output_t out[2];
    layout_t l;

    /* B on the right with 3 screens going outwards, A on the left with 2 */
    outputs(2, LEFT, 3, RIGHT, out);
    layout_from_legacy(&l, out);
    EXPECT(&l, LAYOUT_OK, 0);
    CHECK(l.display_count == 5);
    CHECK(l.displays[0].x_mm == -LAYOUT_LEGACY_W_MM && l.displays[1].x_mm == -2 * LAYOUT_LEGACY_W_MM);
    CHECK(l.displays[2].x_mm == 0 && l.displays[4].x_mm == 2 * LAYOUT_LEGACY_W_MM);
    CHECK(l.profiles[0].primary[0] == 0 && l.profiles[0].primary[1] == 2);
    CHECK(!strcmp(l.display_name[4], "B3"));

    /* Same side for both, out-of-range counts: still a valid layout */
    outputs(0, RIGHT, 9, RIGHT, out);
    layout_from_legacy(&l, out);
    EXPECT(&l, LAYOUT_OK, 0);
    CHECK(l.display_count == 1 + LAYOUT_MAX_PER_OUTPUT);
    CHECK(l.displays[0].x_mm == 0 && l.displays[1].x_mm == -LAYOUT_LEGACY_W_MM);
}

static void set_name(char *dst, const char *src) {
    memset(dst, 0, LAYOUT_NAME_LEN);
    strncpy(dst, src, LAYOUT_NAME_LEN - 1);
}

/* The reference desk from RECORD.md: two Macs, the DELL moves with an HDMI switch. */
static void reference_desk(layout_t *l) {
    memset(l, 0, sizeof(*l));
    enum { DELL, ARZOPA, SAMSUNG, MBP };
    l->display_count = 4;
    l->profile_count = 2;
    l->displays[DELL]    = (display_t){.x_mm = 0,    .y_mm = 0,   .w_mm = 527, .h_mm = 296};
    l->displays[ARZOPA]  = (display_t){.x_mm = 115,  .y_mm = 296, .w_mm = 296, .h_mm = 197};
    l->displays[SAMSUNG] = (display_t){.x_mm = 527,  .y_mm = -53, .w_mm = 620, .h_mm = 349};
    l->displays[MBP]     = (display_t){.x_mm = 1147, .y_mm = 102, .w_mm = 302, .h_mm = 194};
    set_name(l->display_name[DELL], "DELL P2421D");
    set_name(l->display_name[ARZOPA], "Arzopa 14\"");
    set_name(l->display_name[SAMSUNG], "Samsung LS28AG7");
    set_name(l->display_name[MBP], "MacBook Pro 14\"");
    set_name(l->output_name[0], "Mac 1");
    set_name(l->output_name[1], "Mac 2");

    for (int i = 0; i < 2; i++) {
        profile_t *p = &l->profiles[i];
        memset(p->owner, LAYOUT_OWNER_NONE, sizeof(p->owner));
        p->res[DELL]    = (resolution_t){1920, 1080};
        p->res[ARZOPA]  = (resolution_t){1440, 960};
        p->res[SAMSUNG] = (resolution_t){1920, 1080};
        p->res[MBP]     = (resolution_t){1512, 982};
        p->owner[ARZOPA] = 1; p->owner[SAMSUNG] = 0; p->owner[MBP] = 0;
        p->primary[0] = SAMSUNG;
        p->primary[1] = ARZOPA;
        p->hotkey = (uint8_t)(i + 1);
    }
    l->profiles[0].owner[DELL] = 1; set_name(l->profiles[0].name, "Normal");
    l->profiles[1].owner[DELL] = 0; set_name(l->profiles[1].name, "HDMI switch");
    layout_seal(l);
}

static void test_reference_desk(void) {
    layout_t l;
    reference_desk(&l);
    EXPECT(&l, LAYOUT_OK, 0);
}

#define MUTATE(stmt, code, detail) do { layout_t m; reference_desk(&m); stmt; layout_seal(&m); \
    EXPECT(&m, code, detail); } while (0)

static void test_validation(void) {
    layout_t l;
    reference_desk(&l);

    /* Header and checksum */
    l.checksum ^= 1;           EXPECT(&l, LAYOUT_ERR_CHECKSUM, 0);
    reference_desk(&l);
    l.magic = 0;               EXPECT(&l, LAYOUT_ERR_HEADER, 0);
    reference_desk(&l);
    l.version = 99;            EXPECT(&l, LAYOUT_ERR_HEADER, 0);

    /* Erased flash */
    memset(&l, 0xFF, sizeof(l)); EXPECT(&l, LAYOUT_ERR_HEADER, 0);

    MUTATE(m.display_count = 0, LAYOUT_ERR_COUNTS, 0);
    MUTATE(m.display_count = 9, LAYOUT_ERR_COUNTS, 0);
    MUTATE(m.profile_count = 5, LAYOUT_ERR_COUNTS, 0);
    MUTATE(m.active_profile = 2, LAYOUT_ERR_COUNTS, 0);

    MUTATE(m.displays[2].w_mm = 10, LAYOUT_ERR_DISPLAY, 2);
    MUTATE(m.displays[3].x_mm = 9800, LAYOUT_ERR_DISPLAY, 3);  /* far edge beyond the limit */
    MUTATE(m.displays[1].y_mm = 200, LAYOUT_ERR_OVERLAP, 1);   /* Arzopa under the DELL */
    MUTATE(m.displays[3].x_mm = 1146, LAYOUT_ERR_OVERLAP, 3);  /* 1 mm into the Samsung */

    MUTATE(m.profiles[1].owner[0] = 2, LAYOUT_ERR_OWNER, 1);
    /* Mac 1 has 3 displays in "HDMI switch": a 4th is fine, a 5th is not */
    MUTATE((m.display_count = 5, m.displays[4] = (display_t){-600, 0, 500, 300},
            m.profiles[1].owner[4] = 0, m.profiles[1].res[4] = (resolution_t){1920, 1080}),
           LAYOUT_OK, 0);
    MUTATE((m.display_count = 6, m.displays[4] = (display_t){-600, 0, 500, 300},
            m.displays[5] = (display_t){-600, 300, 500, 300},
            m.profiles[1].owner[4] = 0, m.profiles[1].res[4] = (resolution_t){1920, 1080},
            m.profiles[1].owner[5] = 0, m.profiles[1].res[5] = (resolution_t){1920, 1080}),
           LAYOUT_ERR_TOO_MANY, 1);
    MUTATE(m.profiles[0].res[2].w = 0, LAYOUT_ERR_RESOLUTION, 0);
    MUTATE(m.profiles[0].res[2].h = 20000, LAYOUT_ERR_RESOLUTION, 0);
    MUTATE(m.profiles[0].primary[0] = 1, LAYOUT_ERR_PRIMARY, 0);     /* Arzopa is Mac 2's */
    MUTATE(m.profiles[0].primary[1] = 7, LAYOUT_ERR_PRIMARY, 0);
    MUTATE(m.profiles[1].hotkey = 1, LAYOUT_ERR_HOTKEY, 1);
    MUTATE(m.profiles[1].hotkey = 5, LAYOUT_ERR_HOTKEY, 1);
    MUTATE(memset(m.display_name[2], 'x', LAYOUT_NAME_LEN), LAYOUT_ERR_NAME, 2);
    MUTATE(memset(m.profiles[1].name, 'x', LAYOUT_NAME_LEN), LAYOUT_ERR_NAME, 9);
    MUTATE(memset(m.output_name[1], 'x', LAYOUT_NAME_LEN), LAYOUT_ERR_NAME, 13);

    /* Allowed: no hotkey, display off in a profile, output without displays */
    MUTATE((m.profiles[0].hotkey = 0, m.profiles[1].hotkey = 0), LAYOUT_OK, 0);
    MUTATE(m.profiles[0].owner[3] = LAYOUT_OWNER_NONE, LAYOUT_OK, 0);
    MUTATE((m.profiles[0].owner[0] = 0, m.profiles[0].owner[1] = LAYOUT_OWNER_NONE,
            m.profiles[0].primary[1] = LAYOUT_NO_DISPLAY), LAYOUT_OK, 0);
    MUTATE((m.profiles[0].owner[0] = 0, m.profiles[0].owner[1] = LAYOUT_OWNER_NONE), LAYOUT_ERR_PRIMARY, 0);
    /* Resolutions of displays that are off are not checked */
    MUTATE((m.profiles[0].owner[3] = LAYOUT_OWNER_NONE, m.profiles[0].res[3] = (resolution_t){0, 0}), LAYOUT_OK, 0);
}

static void test_load(void) {
    output_t out[2];
    layout_t stored, l;
    outputs(2, RIGHT, 1, LEFT, out);

    reference_desk(&stored);
    CHECK(layout_load(&l, &stored, out) == true);
    CHECK(!memcmp(&l, &stored, sizeof(l)));

    memset(&stored, 0xFF, sizeof(stored)); /* erased flash, e.g. after "wipe config" */
    CHECK(layout_load(&l, &stored, out) == false);
    CHECK(l.display_count == 3);
    EXPECT(&l, LAYOUT_OK, 0);
}

/* What the web page does: send 4-byte words into a staging copy, then commit. */
static void test_word_transfer(void) {
    layout_t src, staging;
    reference_desk(&src);
    memset(&staging, 0, sizeof(staging));

    const uint8_t *words = (const uint8_t *)&src;
    for (size_t idx = 0; idx < sizeof(layout_t) / 4; idx++)
        memcpy((uint8_t *)&staging + idx * 4, words + idx * 4, 4);
    EXPECT(&staging, LAYOUT_OK, 0);

    /* A lost packet shows up as a checksum error */
    memset((uint8_t *)&staging + 40, 0, 4);
    EXPECT(&staging, LAYOUT_ERR_CHECKSUM, 0);
    CHECK(sizeof(layout_t) / 4 <= 255); /* word index fits in one byte */
}

int main(void) {
    test_crc();
    test_legacy_default();
    test_legacy_rows();
    test_reference_desk();
    test_validation();
    test_load();
    test_word_transfer();

    printf("%d checks, %d failed\n", checks, failures);
    return failures ? EXIT_FAILURE : EXIT_SUCCESS;
}
