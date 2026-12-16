#pragma once
#include <dlfcn.h>
#include <hardware/gralloc1.h>
#include <poll.h>
#include <stdio.h>
#include <unistd.h>

#include "bridge.h"
static gralloc1_device_t *gralloc;
static buffer_handle_t pool[BUFFER_COUNT];
static const gralloc1_rect_t rect = {0, 0, PREVIEW_W, PREVIEW_H};
static const uint64_t cpu_read = GRALLOC1_CONSUMER_USAGE_CPU_READ_OFTEN;
#define REQUIRE(op) do { int error = (op); if (error) { \
    fprintf(stderr, "%s failed (%d)\n", #op, error); return -1; } } while (0)
#define FUNC(name) ((GRALLOC1_PFN_##name)gralloc->getFunction(gralloc, GRALLOC1_FUNCTION_##name))

static int wait_fence(int fd) {
    if (fd < 0) return 0;
    struct pollfd p = {.fd=fd, .events=POLLIN};
    int ready = poll(&p, 1, 1500);
    close(fd);
    return (ready == 1 && (p.revents & POLLIN)) ? 0 : -1;
}

static int make_buffers(uint64_t producer) {
    void *lib = dlopen("/vendor/lib64/hw/gralloc.lito.so", RTLD_NOW | RTLD_GLOBAL);
    if (!lib) { fprintf(stderr, "gralloc: %s\n", dlerror()); return -1; }
    hw_module_t *module = dlsym(lib, HAL_MODULE_INFO_SYM_AS_STR);
    if (!module) return -1;
    REQUIRE(gralloc1_open(module, &gralloc));
    if (!FUNC(CREATE_DESCRIPTOR) || !FUNC(SET_DIMENSIONS) || !FUNC(SET_FORMAT) ||
        !FUNC(SET_CONSUMER_USAGE) || !FUNC(SET_PRODUCER_USAGE) || !FUNC(ALLOCATE) ||
        !FUNC(DESTROY_DESCRIPTOR) || !FUNC(RELEASE) || !FUNC(LOCK_FLEX) || !FUNC(UNLOCK)) return -1;
    gralloc1_buffer_descriptor_t desc;
    REQUIRE(FUNC(CREATE_DESCRIPTOR)(gralloc, &desc));
    REQUIRE(FUNC(SET_DIMENSIONS)(gralloc, desc, PREVIEW_W, PREVIEW_H));
    REQUIRE(FUNC(SET_FORMAT)(gralloc, desc, HAL_PIXEL_FORMAT_YCbCr_420_888));
    REQUIRE(FUNC(SET_CONSUMER_USAGE)(gralloc, desc, cpu_read));
    REQUIRE(FUNC(SET_PRODUCER_USAGE)(gralloc, desc, producer | GRALLOC1_PRODUCER_USAGE_CAMERA));
    for (int i=0; i<BUFFER_COUNT; i++) REQUIRE(FUNC(ALLOCATE)(gralloc, 1, &desc, &pool[i]));
    REQUIRE(FUNC(DESTROY_DESCRIPTOR)(gralloc, desc));
    return 0;
}

static int map_buffer(buffer_handle_t handle, struct android_flex_layout *layout) {
    REQUIRE(FUNC(LOCK_FLEX)(gralloc, handle, 0, cpu_read, &rect, layout, -1));
    if (layout->num_planes != 3) {
        fprintf(stderr, "Unexpected planes %u format %d\n", layout->num_planes, layout->format);
        return -1;
    }
    for (int i=0; i<3; ++i) {
        const android_flex_plane_t *p = layout->planes + i;
        if (!p->top_left || p->component != (1U << i) || p->bits_used != 8 ||
            p->h_increment < 1 || p->h_increment > 4 || p->v_increment < 1 ||
            p->v_increment > PREVIEW_W*4 || p->v_increment < (PREVIEW_W >> !!i)*p->h_increment ||
            (i && (p->h_subsampling != 2 || p->v_subsampling != 2))) {
            fprintf(stderr, "plane %d present=%d component=%d bpp=%d pitch=%d step=%d sub=%d,%d\n",
                i, !!p->top_left, p->component, p->bits_used, p->v_increment, p->h_increment,
                p->h_subsampling, p->v_subsampling);
            return -1;
        }
    }
    return 0;
}

static int unmap_buffer(buffer_handle_t handle) {
    int fence = -1;
    REQUIRE(FUNC(UNLOCK)(gralloc, handle, &fence));
    return wait_fence(fence);
}

static void release_buffers(void) {
    for (int i=0; i<BUFFER_COUNT; i++)
        if (pool[i]) FUNC(RELEASE)(gralloc, pool[i]);
    gralloc1_close(gralloc);
}

static int test_buffers(void) {
    REQUIRE(make_buffers(GRALLOC1_PRODUCER_USAGE_CAMERA));
    android_flex_plane_t planes[4] = {0};
    struct android_flex_layout layout = {.planes=planes, .num_planes=4};
    REQUIRE(map_buffer(pool[0], &layout));
    for (int j=0; j<3; j++) fprintf(stderr, "plane %d step %d pitch %d\n",
        j, planes[j].h_increment, planes[j].v_increment);
    REQUIRE(unmap_buffer(pool[0]));
    release_buffers();
    return 0;
}
