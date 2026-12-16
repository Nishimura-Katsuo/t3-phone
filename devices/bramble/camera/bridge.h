#pragma once
#include <cutils/native_handle.h>
#include <stdint.h>
#include "size.h"

enum { BUFFER_COUNT=6 };
struct preview_io {
    int (*allocate)(uint64_t);
    buffer_handle_t *buffers;
    int (*wait_fence)(int);
    int (*consume)(buffer_handle_t, int);
    void (*release)(void);
    int (*quitting)(void);
};
typedef int (*pixel_fn)(int lens, int preview, const struct preview_io *io);
