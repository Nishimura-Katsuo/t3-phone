#pragma once
#include <errno.h>
#if __has_include(<drm/drm.h>)
#include <drm/drm.h>
#include <drm/drm_fourcc.h>
#else
#include <libdrm/drm.h>
#include <libdrm/drm_fourcc.h>
#endif
#include <fcntl.h>
#include <poll.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <unistd.h>

#define PTR(x) ((uintptr_t)(x))
#define CHECK(expr) do { if ((expr) < 0) { perror(#expr); return 1; } } while (0)

struct frame {
    uint32_t *pixels, stride, id;
};

static int prepare(int fd, struct frame *f) {
    struct drm_mode_create_dumb req = {.width = 1080, .height = 2340, .bpp = 32};
    CHECK(ioctl(fd, DRM_IOCTL_MODE_CREATE_DUMB, &req));
    struct drm_mode_map_dumb map = {.handle = req.handle};
    CHECK(ioctl(fd, DRM_IOCTL_MODE_MAP_DUMB, &map));
    f->pixels = mmap(NULL, req.size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, map.offset);
    if (f->pixels == MAP_FAILED) { perror("mmap"); return 1; }
    f->stride = req.pitch / 4;
    struct drm_mode_fb_cmd2 fb = {.width = req.width, .height = req.height,
        .pixel_format = DRM_FORMAT_XRGB8888, .handles = {req.handle}, .pitches = {req.pitch}};
    CHECK(ioctl(fd, DRM_IOCTL_MODE_ADDFB2, &fb));
    f->id = fb.fb_id;
    return 0;
}

struct kms {
    int fd;
    uint32_t connector, crtc, tick;
    uint32_t flips, sequence;
    uint64_t flip_us;
    struct drm_mode_modeinfo mode;
    struct frame frames[2];
};

static int kms_open(struct kms *display) {
    int fd = open("/dev/dri/card0", O_RDWR | O_CLOEXEC);
    CHECK(fd);
    uint32_t connectors[16], crtcs[16], encoders[16];
    struct drm_mode_card_res res = {
        .connector_id_ptr = PTR(connectors), .count_connectors = 16,
        .crtc_id_ptr = PTR(crtcs), .count_crtcs = 16,
    };
    CHECK(ioctl(fd, DRM_IOCTL_MODE_GETRESOURCES, &res));
    if (res.count_connectors > 16 || !res.count_crtcs || res.count_crtcs > 16) return 1;
    struct drm_mode_modeinfo modes[64];
    struct drm_mode_get_connector c = {0};
    for (unsigned i = 0; i < res.count_connectors; i++) {
        c = (struct drm_mode_get_connector){.connector_id = connectors[i],
            .modes_ptr = PTR(modes), .count_modes = 64,
            .encoders_ptr = PTR(encoders), .count_encoders = 16};
        CHECK(ioctl(fd, DRM_IOCTL_MODE_GETCONNECTOR, &c));
        if (c.connector_type == DRM_MODE_CONNECTOR_DSI && c.connection == 1 &&
            c.count_modes && c.count_modes <= 64 && c.count_encoders && c.count_encoders <= 16)
            break;
        c.connector_id = 0;
    }
    if (!c.connector_id || modes[0].hdisplay != 1080 || modes[0].vdisplay != 2340) {
        fprintf(stderr, "panel: no bramble DSI mode\n");
        return 1;
    }
    struct drm_mode_get_encoder enc = {.encoder_id = c.encoder_id ? c.encoder_id : encoders[0]};
    CHECK(ioctl(fd, DRM_IOCTL_MODE_GETENCODER, &enc));
    uint32_t crtc = enc.crtc_id;
    for (unsigned i = 0; !crtc && i < res.count_crtcs; ++i)
        if (enc.possible_crtcs & (1u << i)) crtc = crtcs[i];
    if (!crtc) return 1;
    struct frame *frames = display->frames;
    if (prepare(fd, &frames[0]) || prepare(fd, &frames[1])) return 1;
    display->fd = fd;
    display->connector = c.connector_id;
    display->crtc = crtc;
    display->mode = modes[0];
    display->tick = 0;
    return 0;
}

static struct frame *kms_next(struct kms *d) {
    return &d->frames[d->tick % 2];
}

// Only one flip may be in flight. An accepted ioctl does not release the
// previous scanout buffer. Return it to the producer only after the DRM event.
static int kms_wait_flip(struct kms *d, uint64_t token) {
    struct pollfd p = {.fd=d->fd, .events=POLLIN};
    for (int tries = 0; tries < 4; ++tries) {
        int rc = poll(&p, 1, 250);
        if (rc < 0 && errno == EINTR) continue;
        if (rc < 1 || !(p.revents & POLLIN)) break;
        union { uint64_t align; uint8_t bytes[1024]; } buf;
        ssize_t len = read(d->fd, buf.bytes, sizeof buf.bytes);
        if (len <= 0) break;
        size_t pos = 0;
        while (pos + sizeof(struct drm_event) <= (size_t)len) {
            struct drm_event header;
            memcpy(&header, buf.bytes + pos, sizeof header);
            if (header.length < sizeof header || header.length > (size_t)len - pos) break;
            if (header.type == DRM_EVENT_FLIP_COMPLETE &&
                header.length >= sizeof(struct drm_event_vblank)) {
                struct drm_event_vblank done;
                memcpy(&done, buf.bytes + pos, sizeof done);
                if (done.user_data == token) {
                    d->flips++;
                    d->sequence = done.sequence;
                    d->flip_us = (uint64_t)done.tv_sec * 1000000 + done.tv_usec;
                    return 0;
                }
            }
            pos += header.length;
        }
    }
    fprintf(stderr, "No completion event for KMS page flip %u\n", d->tick);
    return 1;
}

static int kms_present(struct kms *d) {
    struct frame *f = kms_next(d);
    if (!d->tick) {
        struct drm_mode_crtc set = {.crtc_id = d->crtc, .set_connectors_ptr = PTR(&d->connector),
            .count_connectors = 1, .mode = d->mode, .mode_valid = 1, .fb_id = f->id};
        CHECK(ioctl(d->fd, DRM_IOCTL_MODE_SETCRTC, &set));
    } else {
        struct drm_mode_crtc_page_flip flip = {.crtc_id = d->crtc, .fb_id = f->id,
            .flags = DRM_MODE_PAGE_FLIP_EVENT, .user_data = d->tick};
        for (int tries = 0; ; ++tries) {
            if (!ioctl(d->fd, DRM_IOCTL_MODE_PAGE_FLIP, &flip)) break;
            if (errno != EBUSY || tries >= 32) { perror("page flip"); return 1; }
            usleep(1000);
        }
        if (kms_wait_flip(d, flip.user_data)) return 1;
    }
    ++d->tick;
    return 0;
}
