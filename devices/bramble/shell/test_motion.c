// Standalone compositor checks. No DRM device, input or WebKit required.
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
struct frame {
    uint32_t *pixels, stride, id;
};
#include "motion.h"

enum { STRIDE = WIDTH + 4 };
static uint32_t output[HEIGHT][STRIDE];
static uint8_t old[FRAME_BYTES], next[FRAME_BYTES], wall[FRAME_BYTES];

static void expect_page(const uint8_t *page) {
    for (unsigned y=0; y<HEIGHT; ++y) {
        if (page) assert(!memcmp(output[y], page + y*WIDTH*4, WIDTH*4));
        for (unsigned x=WIDTH; x<STRIDE; ++x) assert(output[y][x] == 0xabababab);
    }
}

int main(void) {
    (void)transmit;
    struct frame screen = {.pixels=&output[0][0], .stride=STRIDE};
    struct motion m = {.previous=old, .wallpaper=wall};
    memset(output, 0xab, sizeof output);
    memset(old, 0x12, sizeof old);
    memset(next, 0xe7, sizeof next);
    memset(wall, 0x55, sizeof wall);
    for (int kind=STILL+1; kind<TRANSITIONS; ++kind) {
        struct event e = {.op=FRAME, .a=kind, .b=240};
        start_motion(&m, &e, 1000);
        compose(&m, &screen, next, 0);
        expect_page(old);
        compose(&m, &screen, next, .5);
        expect_page(NULL);
        assert(output[HEIGHT/2][WIDTH/2] != 0xabababab);
        assert(advance_motion(&m, 241000));
        compose(&m, &screen, next, m.position);
        expect_page(next);
        e.c = 401;
        for (int commit=0; commit<=1; ++commit) {
            start_motion(&m, &e, 1000);
            int sign = kind == SHADE_DOWN ? 1 : -1;
            track_motion(&m, 400 - sign*5);
            assert(m.dragging && m.position == 0);
            track_motion(&m, 400 + sign*160);
            assert(m.position > 0 && m.position < 1 && m.dirty);
            assert(!advance_motion(&m, 800000) && !m.dirty);
            settle_motion(&m, commit, 810000);
            assert(!m.dragging && m.reverse == !commit);
            assert(!advance_motion(&m, 810000));
            assert(commit ? m.position > m.from : m.position < m.from);
            assert(advance_motion(&m, 1060000));
            assert(m.position == commit);
            compose(&m, &screen, next, m.position);
            expect_page(commit ? next : old);
        }
    }
    m.kind = UNLOCK;
    m.wallpaper = NULL;
    compose(&m, &screen, next, .5);
    expect_page(NULL);
    assert(output[HEIGHT/4][0] == 0x12121212 && output[3*HEIGHT/4][0] == 0xe7e7e7e7);
    puts("Motion checks passed");
    return 0;
}
