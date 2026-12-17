#pragma once
#include "wire.h"

// A request from the shell is insufficient. Only real panel events can
// authorize one request, on the confirmation screen, shortly after release.
struct power_hold {
    uint32_t since;
    enum { POWER_IDLE, POWER_HELD, POWER_RELEASED } state;
};

static void power_touch(struct power_hold *hold, unsigned op, int x, int y, uint32_t now) {
    // Bounds of #power-confirm in CSS pixels on the 360 x 780 panel.
    if (x < 40 || x >= 320 || y < 430 || y >= 486) {
        hold->state = POWER_IDLE;
    } else if (op == DOWN) {
        *hold = (struct power_hold){now, POWER_HELD};
    } else if (op == UP) {
        uint32_t elapsed = now - hold->since;
        int valid = hold->state == POWER_HELD && elapsed >= POWER_HOLD_MS && elapsed < 10000;
        *hold = (struct power_hold){now, valid ? POWER_RELEASED : POWER_IDLE};
    }
}

static int consume_power_hold(struct power_hold *hold, uint32_t now) {
    int ok = hold->state == POWER_RELEASED && now - hold->since < 1500;
    hold->state = POWER_IDLE;
    return ok;
}
