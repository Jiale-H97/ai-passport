// tests/test_pomo_motion.c
#include <assert.h>
#include <stdio.h>

#include "pomo_motion.h"

int main(void) {
    pomo_motion_filter_t f;
    pomo_motion_init(&f);

    const int16_t upright[3] = { 0, 0, 8192 };
    const int16_t outlier[3] = { 0, 0, 0 };
    const int16_t shake_hi[3] = { 16000, 0, 8192 };
    const int16_t facedown[3] = { 0, 0, -8192 };

    /* Outliers reset the liveness counter. */
    assert(pomo_motion_update(&f, upright, 0) == POMO_MOTION_EV_NONE);
    assert(pomo_motion_update(&f, upright, 25) == POMO_MOTION_EV_NONE);
    assert(pomo_motion_update(&f, outlier, 50) == POMO_MOTION_EV_NONE);
    assert(!f.live);
    assert(f.fresh_count == 0);

    /* 5 consecutive valid samples enable liveness & calibrate upright polarity. */
    for (int i = 0; i < 4; ++i) {
        assert(pomo_motion_update(&f, upright, (uint64_t)(100 + i * 25)) == POMO_MOTION_EV_NONE);
        assert(!f.live);
    }
    assert(pomo_motion_update(&f, upright, 200) == POMO_MOTION_EV_NONE);
    assert(f.live);
    assert(f.calibrated);
    assert(f.upright_sign == 1);

    /* Shake: two high peaks inside 600 ms trigger once, then cooldown applies. */
    assert(pomo_motion_update(&f, shake_hi, 300) == POMO_MOTION_EV_NONE);
    assert(pomo_motion_update(&f, upright, 360) == POMO_MOTION_EV_NONE);
    assert(pomo_motion_update(&f, shake_hi, 420) == POMO_MOTION_EV_SHAKE);
    assert(pomo_motion_update(&f, upright, 480) == POMO_MOTION_EV_NONE);
    assert(pomo_motion_update(&f, shake_hi, 520) == POMO_MOTION_EV_NONE);
    assert(pomo_motion_update(&f, upright, 580) == POMO_MOTION_EV_NONE);
    assert(pomo_motion_update(&f, shake_hi, 640) == POMO_MOTION_EV_NONE); /* in cooldown */

    /* Face-down hold >= 700 ms triggers FLIP_DOWN, then face-up triggers FLIP_UP. */
    assert(pomo_motion_update(&f, facedown, 2100) == POMO_MOTION_EV_NONE);
    assert(pomo_motion_update(&f, facedown, 2700) == POMO_MOTION_EV_NONE);
    assert(pomo_motion_update(&f, facedown, 2850) == POMO_MOTION_EV_FLIP_DOWN);

    assert(pomo_motion_update(&f, upright, 4500) == POMO_MOTION_EV_NONE);
    assert(pomo_motion_update(&f, upright, 5250) == POMO_MOTION_EV_FLIP_UP);

    /* >500 ms stall disables liveness cleanly for button fallback. */
    pomo_motion_check_stall(&f, 5700);
    assert(f.live);
    pomo_motion_check_stall(&f, 5800);
    assert(!f.live);

    puts("test_pomo_motion: PASS");
    return 0;
}
