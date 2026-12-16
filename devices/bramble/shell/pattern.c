// Synthetic I420 alignment source for development. This program never opens a device.
#include "../camera/size.h"
#include <stdint.h>
#include <stdio.h>
#include <unistd.h>

int main(void) {
    static uint8_t yuv[PREVIEW_BYTES];
    uint8_t *u = yuv + PREVIEW_W*PREVIEW_H, *v = u + PREVIEW_W*PREVIEW_H/4;
    static const uint8_t colors[][3] = {
        {201, 128, 128}, {178, 49, 137}, {158, 154, 42}, {129, 75, 64},
        {96, 181, 192}, {65, 101, 210}, {44, 207, 119}, {18, 128, 128}
    };
    for (int frame=0; ; frame=(frame+1) % (PREVIEW_W/4)) {
        for (int y=0; y<PREVIEW_H; y++) for (int x=0; x<PREVIEW_W; x++) {
            const uint8_t *c = colors[(PREVIEW_H - 1 - y)*8/PREVIEW_H];
            int i = (y/2)*(PREVIEW_W/2) + x/2;
            yuv[y*PREVIEW_W+x] = x/4 == frame ? 235 : c[0];
            u[i] = c[1];
            v[i] = c[2];
        }
        if (fwrite(yuv, 1, sizeof yuv, stdout) != sizeof yuv || fflush(stdout)) return 0;
        usleep(32000);
    }
}
