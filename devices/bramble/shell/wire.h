#pragma once
#include <stdint.h>
#include <sys/socket.h>

enum { WIDTH = 1080, HEIGHT = 2340, SCALE = 3, FRAME_BYTES = WIDTH * HEIGHT * 4 };
enum { SHARED_BYTES = 2 * FRAME_BYTES }; // WPE page followed by a clean wallpaper
enum { KEY_HEIGHT = 232, APP_TOP = 45, APP_BOTTOM = 36, APP_HEIGHT = HEIGHT/SCALE - APP_TOP - APP_BOTTOM, APP_PAGE = 10 };
enum { POWER_PAGE = 11, POWER_HOLD_MS = 1200 };
enum transition {
    STILL, SHADE_DOWN, SHADE_UP, APP_IN, APP_OUT, UNLOCK, FADE, TRANSITIONS
};
enum message {
    FRAME = 1, PRESENTED, DOWN, MOVE, UP, BRIGHTNESS, STATE, WAKE, BLANK, HOME,
    RELOAD, TORCH, LOCK, TIMEOUT, ACTIVE, CAMERA, LENS, SHUTTER, RECONNECT, SETTLE, APP_KEY, APP_MIC,
    POWER_OFF
};

struct event {
    uint32_t op, time, address;
    int a, b, c, d, e, f, g, h, i, j;
};

static int transmit(int fd, struct event event) {
    return send(fd, &event, sizeof event, MSG_NOSIGNAL | MSG_DONTWAIT) == sizeof event;
}
