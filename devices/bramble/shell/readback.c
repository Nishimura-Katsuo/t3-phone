// Snapshot the active KMS display, independent of WebKit and the seat.
// Root diagnostic for development only. Nothing in the UI can invoke this.
#include <drm.h>
#include <fcntl.h>
#include <png.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <unistd.h>

#define CHECK(call) do { if ((call) < 0) { perror(#call); return 1; } } while (0)

int main(void) {
    if (!access("/run/t3-display/camera-active", F_OK)) {
        fprintf(stderr, "Screen capture disabled during camera preview\n");
        return 1;
    }
    int fd = open("/dev/dri/card0", O_RDWR | O_CLOEXEC);
    CHECK(fd);
    uint32_t ids[16];
    struct drm_mode_card_res res = {.count_crtcs=16, .crtc_id_ptr=(uintptr_t)ids};
    CHECK(ioctl(fd, DRM_IOCTL_MODE_GETRESOURCES, &res));
    struct drm_mode_crtc crtc = {0};
    if (res.count_crtcs > 16) return 1;
    for (uint32_t i=0; i<res.count_crtcs; i++) {
        crtc.crtc_id = ids[i];
        CHECK(ioctl(fd, DRM_IOCTL_MODE_GETCRTC, &crtc));
        if (crtc.mode_valid && crtc.fb_id) break;
    }
    if (!crtc.mode_valid || !crtc.fb_id) return 1;
    struct drm_mode_fb_cmd fb = {.fb_id=crtc.fb_id};
    CHECK(ioctl(fd, DRM_IOCTL_MODE_GETFB, &fb));
    if (fb.width != 1080 || fb.height != 2340 || fb.bpp != 32 ||
        fb.pitch < 4320 || fb.pitch > 16384 || !fb.handle) return 1;
    struct drm_mode_map_dumb map = {.handle=fb.handle};
    CHECK(ioctl(fd, DRM_IOCTL_MODE_MAP_DUMB, &map));
    size_t size = (size_t)fb.pitch*fb.height;
    const uint8_t *data = mmap(NULL, size, PROT_READ, MAP_SHARED, fd, map.offset);
    if (data == MAP_FAILED) { perror("read scanout"); return 1; }
    // Snapshot before compressing. A PNG encoder can run for several flips.
    uint8_t *copy = malloc(size);
    if (!copy) return 1;
    memcpy(copy, data, size);
    munmap((void *)data, size);
    if (!access("/run/t3-display/camera-active", F_OK))
        return 1;
    png_structp png = png_create_write_struct(PNG_LIBPNG_VER_STRING, NULL, NULL, NULL);
    if (!png) return 1;
    png_infop info = png_create_info_struct(png);
    if (!info || setjmp(png_jmpbuf(png))) return 1;
    png_init_io(png, stdout);
    png_set_IHDR(png, info, fb.width, fb.height, 8, PNG_COLOR_TYPE_RGB,
        PNG_INTERLACE_NONE, PNG_COMPRESSION_TYPE_DEFAULT, PNG_FILTER_TYPE_DEFAULT);
    png_set_compression_level(png, 2);
    png_write_info(png, info);
    png_set_bgr(png);
    png_set_filler(png, 0, PNG_FILLER_AFTER);
    for (uint32_t y=0; y<fb.height; ++y) png_write_row(png, copy + y*fb.pitch);
    free(copy);
    png_write_end(png, info);
    png_destroy_write_struct(&png, &info);
    return 0;
}
