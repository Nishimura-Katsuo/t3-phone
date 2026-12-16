#pragma once
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include "buffers.h"

static volatile sig_atomic_t stopping;
static void stop_stream(int unused) { (void)unused; stopping = 1; }

// Fixed-size I420 only. No scene data is printed in diagnostics or written to storage.
static int deliver(buffer_handle_t handle, int preview) {
    android_flex_plane_t planes[4] = {0};
    struct android_flex_layout layout = {.planes=planes, .num_planes=4};
    REQUIRE(map_buffer(handle, &layout));
    static uint8_t pixels[PREVIEW_W*PREVIEW_H*3/2];
    if (preview) {
        uint8_t *out = pixels;
        for (int i=0; i<3; i++) {
            int width = PREVIEW_W >> !!i, height = PREVIEW_H >> !!i;
            for (int y=0; y<height; ++y) {
                const uint8_t *src = planes[i].top_left + y*planes[i].v_increment;
                if (planes[i].h_increment == 1) memcpy(out, src, width);
                else for (int x=0; x<width; x++) out[x] = src[x*planes[i].h_increment];
                out += width;
            }
        }
    }
    REQUIRE(unmap_buffer(handle));
    if (preview) {
        size_t sent = 0;
        while (!stopping && sent < sizeof pixels) {
            ssize_t length = write(STDOUT_FILENO, pixels+sent, sizeof pixels-sent);
            if (length <= 0) return -1;
            sent += (size_t)length;
        }
    }
    return 0;
}
