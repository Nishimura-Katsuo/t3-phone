// Compare a completed shader output with the same rectangle in the live
// KMS framebuffer. This reads our own diagnostic panel on the RAM boot only.
#include <drm/drm.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <unistd.h>

#define CHECK(expr) do { if ((expr) < 0) { perror(#expr); return 1; } } while (0)

int main(void) {
    FILE *tile = fopen("/run/tile", "rb");
    if (!tile) { perror("tile"); return 1; }
    int fd = open("/dev/dri/card0", O_RDWR | O_CLOEXEC);
    CHECK(fd);
    uint32_t ids[16];
    struct drm_mode_card_res res = {.count_crtcs=16, .crtc_id_ptr=(uintptr_t)ids};
    CHECK(ioctl(fd, DRM_IOCTL_MODE_GETRESOURCES, &res));
    if (!res.count_crtcs || res.count_crtcs > 16) return 1;
    struct drm_mode_crtc crtc = {0};
    for (uint32_t i=0; i<res.count_crtcs; ++i) {
        crtc.crtc_id = ids[i];
        CHECK(ioctl(fd, DRM_IOCTL_MODE_GETCRTC, &crtc));
        if (crtc.mode_valid && crtc.fb_id) break;
    }
    if (!crtc.mode_valid || !crtc.fb_id) return 1;
    struct drm_mode_fb_cmd fb = {.fb_id=crtc.fb_id};
    CHECK(ioctl(fd, DRM_IOCTL_MODE_GETFB, &fb));
    printf("active CRTC %u framebuffer %u %ux%u pitch %u\n", crtc.crtc_id, crtc.fb_id,
           fb.width, fb.height, fb.pitch);
    if (fb.width != 1080 || fb.height != 2340 || fb.bpp != 32 ||
        fb.pitch < 4320 || fb.pitch > 16384 || !fb.handle) return 1;
    struct drm_mode_map_dumb map = {.handle=fb.handle};
    CHECK(ioctl(fd, DRM_IOCTL_MODE_MAP_DUMB, &map));
    size_t size = (size_t)fb.pitch*fb.height;
    const uint8_t *data = mmap(NULL, size, PROT_READ, MAP_SHARED, fd, map.offset);
    if (data == MAP_FAILED) { perror("read scanout"); return 1; }
    uint32_t row[768];
    for (int y=0; y<256; ++y) {
        if (fread(row, sizeof row, 1, tile) != 1 ||
            memcmp(row, data+(1590+y)*fb.pitch+156*4, sizeof row)) {
            fprintf(stderr, "frame mismatch at row %d (check for a touch overlay)\n", y);
            return 1;
        }
    }
    puts("PASS exact KMS scanout match: 196608 pixels");
    return 0;
}
