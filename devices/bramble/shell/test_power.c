// Only exercise the gesture. No system manager, display or input devices.
#include <assert.h>
#include <stdio.h>
#include "power.h"

static struct power_hold hold;

static void press(uint32_t start, uint32_t length) {
    power_touch(&hold, DOWN, 180, 458, start);
    power_touch(&hold, UP, 180, 458, start+length);
}

int main(void) {
    (void)transmit;
    assert(!consume_power_hold(&hold, 0));
    press(0, POWER_HOLD_MS-1);
    assert(!consume_power_hold(&hold, POWER_HOLD_MS));
    press(0, POWER_HOLD_MS);
    assert(consume_power_hold(&hold, POWER_HOLD_MS+10));
    assert(!consume_power_hold(&hold, POWER_HOLD_MS+11));

    // A stale release, a stuck contact or a drag away and back cannot authorize.
    press(0, POWER_HOLD_MS);
    assert(!consume_power_hold(&hold, POWER_HOLD_MS+1500));
    press(0, 10000);
    assert(!consume_power_hold(&hold, 10000));
    power_touch(&hold, DOWN, 180, 458, 0);
    power_touch(&hold, MOVE, 180, 520, 1000);
    power_touch(&hold, UP, 180, 458, 1500);
    assert(!consume_power_hold(&hold, 1501));
    power_touch(&hold, DOWN, 180, 458, 0);
    power_touch(&hold, UP, 320, 458, 1500);
    assert(!consume_power_hold(&hold, 1501));
    power_touch(&hold, DOWN, 180, 429, 0);
    power_touch(&hold, UP, 180, 458, 1500);
    assert(!consume_power_hold(&hold, 1501));

    // The seat clock wraps every 2^32 ms.
    press(UINT32_MAX-100, POWER_HOLD_MS);
    assert(consume_power_hold(&hold, POWER_HOLD_MS));
    puts("Shutdown gesture checks passed");
}
