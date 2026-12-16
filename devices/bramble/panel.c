// Direct KMS diagnostic. CPU-rendered XRGB buffers, no compositor or GPU claim.
#include "kms.h"

static void rect(struct frame *f, int x, int y, int w, int h, uint32_t color) {
    for (int row = y; row < y + h; ++row) {
        if (row < 0 || row >= 2340) continue;
        for (int col = x; col < x + w; ++col)
            if (col >= 0 && col < 1080) f->pixels[row * f->stride + col] = color;
    }
}

static void draw(struct frame *f, int tick) {
    const uint32_t ink = 0xe8eef5, mint = 0x4ae4b0, bg = 0x0a121e;
    rect(f, 0, 0, 1080, 2340, bg);
    // T3 and a moving test bar. Upper left and lower right mark touch targets.
    rect(f, 165, 888, 340, 78, ink);
    rect(f, 296, 952, 78, 354, ink);
    for (int i = 0; i < 3; i++) rect(f, 575, 888 + 170*i, 340, 78, mint);
    rect(f, 837, 888, 78, 418, mint);
    rect(f, 165, 1460, 750, 18, 0x243546);
    int progress = tick % 40;
    rect(f, 165 + 32 * (progress <= 20 ? progress : 40-progress), 1460, 110, 18, ink);
    FILE *tile = fopen("/run/tile", "rb");
    if (tile) {
        for (int y = 0; y < 256; ++y)
            if (fread(f->pixels + (1590+y)*f->stride + 156, 4, 768, tile) != 768) break;
        fclose(tile);
    }
    for (int i = 0; i < 2; ++i) {
        int x = i ? 920 : 160, y = i ? 2160 : 300;
        rect(f, x-46, y-5, 92, 10, mint);
        rect(f, x-5, y-46, 10, 92, mint);
    }
    FILE *last = fopen("/run/point", "r");
    if (last) {
        int x, y;
        if (fscanf(last, "%d %d", &x, &y) == 2 && x >= 0 && x < 1080 && y >= 0 && y < 2340) {
            rect(f, x-60, y-60, 120, 120, 0xffae58);
            rect(f, x-47, y-47, 94, 94, bg);
        }
        fclose(last);
    }
}

int main(void) {
    struct kms display;
    if (kms_open(&display)) return 1;
    for (int tick = 0; ; ++tick) {
        draw(kms_next(&display), tick);
        if (kms_present(&display)) return 1;
        if (!tick) {
            FILE *light = fopen("/sys/class/backlight/panel0-backlight/brightness", "w");
            if (light) { fputs("160\n", light); fclose(light); }
        }
        if (tick % 100 == 0)
            fprintf(stderr, "panel: %s on DSI %u, flips=%d\n", display.mode.name, display.connector, tick);
        usleep(200000);
    }
}
