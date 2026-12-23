// main/pomo_motion.c
#include "pomo_motion.h"

#include <string.h>

static int32_t isqrt64(int64_t value) {
    if (value <= 0) return 0;
    uint64_t rem = (uint64_t)value;
    uint64_t res = 0;
    uint64_t bit = 1ULL << 62;
    while (bit > rem) bit >>= 2;
    while (bit != 0) {
        if (rem >= res + bit) {
            rem -= res + bit;
            res = (res >> 1) + bit;
        } else {
            res >>= 1;
        }
        bit >>= 2;
    }
    return (int32_t)res;
}

static int32_t accel_mag_counts(const int16_t accel[3]) {
    const int64_t x = accel[0];
    const int64_t y = accel[1];
    const int64_t z = accel[2];
    const int64_t sq = x * x + y * y + z * z;
    return isqrt64(sq);
}

static void clear_gestures(pomo_motion_filter_t *f) {
    f->shake_peaks = 0;
    f->shake_high_active = false;
    f->shake_first_peak_ms = 0;
    f->flip_down_active = false;
    f->flip_down_since_ms = 0;
    f->flip_up_active = false;
    f->flip_up_since_ms = 0;
}

void pomo_motion_init(pomo_motion_filter_t *f) {
    if (!f) return;
    memset(f, 0, sizeof(*f));
    f->upright_sign = 1;
}

void pomo_motion_reset_calibration(pomo_motion_filter_t *f) {
    if (!f) return;
    f->calibrated = false;
    f->is_face_down = false;
    clear_gestures(f);
}

void pomo_motion_check_stall(pomo_motion_filter_t *f, uint64_t now_ms) {
    if (!f || !f->has_sample) return;
    if (now_ms > f->last_fresh_ms &&
        (now_ms - f->last_fresh_ms) > POMO_MOTION_STALL_TIMEOUT_MS) {
        f->live = false;
        f->fresh_count = 0;
        clear_gestures(f);
    }
}

pomo_motion_event_t pomo_motion_update(pomo_motion_filter_t *f,
                                       const int16_t accel[3], uint64_t now_ms) {
    if (!f || !accel) return POMO_MOTION_EV_NONE;

    const int32_t mag = accel_mag_counts(accel);
    f->has_sample = true;
    f->last_fresh_ms = now_ms;

    if (!f->live) {
        /* Confirm consecutive plausible 1 g samples before trusting IMU input. */
        if (mag >= POMO_MOTION_MIN_VALID_MAG && mag <= POMO_MOTION_MAX_VALID_MAG) {
            if (f->fresh_count < POMO_MOTION_REQUIRED_FRESH) {
                f->fresh_count += 1U;
            }
            if (f->fresh_count >= POMO_MOTION_REQUIRED_FRESH) {
                f->live = true;
                if (!f->calibrated) {
                    f->upright_sign = (accel[2] < 0) ? -1 : 1;
                    f->calibrated = true;
                    f->is_face_down = false;
                }
            }
        } else {
            f->fresh_count = 0;
        }
        return POMO_MOTION_EV_NONE;
    }

    if (now_ms < f->cooldown_until_ms) {
        clear_gestures(f);
        return POMO_MOTION_EV_NONE;
    }

    /* 1. Shake detection: 2+ peaks with |mag - 1g| > 0.65 g inside 600 ms. */
    int32_t dev = mag - POMO_MOTION_COUNTS_PER_G;
    if (dev < 0) dev = -dev;

    if (dev > POMO_MOTION_SHAKE_DELTA_COUNTS) {
        if (!f->shake_high_active) {
            f->shake_high_active = true;
            if (f->shake_peaks == 0 ||
                (now_ms - f->shake_first_peak_ms) > POMO_MOTION_SHAKE_WINDOW_MS) {
                f->shake_peaks = 1U;
                f->shake_first_peak_ms = now_ms;
            } else {
                f->shake_peaks += 1U;
            }
            if (f->shake_peaks >= 2U) {
                clear_gestures(f);
                f->cooldown_until_ms = now_ms + POMO_MOTION_COOLDOWN_MS;
                return POMO_MOTION_EV_SHAKE;
            }
        }
    } else if (dev < (POMO_MOTION_SHAKE_DELTA_COUNTS / 2)) {
        f->shake_high_active = false;
    }
    if (f->shake_peaks > 0 &&
        (now_ms - f->shake_first_peak_ms) > POMO_MOTION_SHAKE_WINDOW_MS) {
        f->shake_peaks = 0;
    }

    /* 2. Face-down / face-up flip relative to calibrated resting polarity. */
    const int32_t norm_z = (int32_t)accel[2] * (int32_t)f->upright_sign;
    const bool steady = (mag >= POMO_MOTION_MIN_VALID_MAG &&
                         mag <= POMO_MOTION_MAX_VALID_MAG);

    if (steady && !f->is_face_down && norm_z < POMO_MOTION_FLIP_DOWN_Z) {
        f->flip_up_active = false;
        if (!f->flip_down_active) {
            f->flip_down_active = true;
            f->flip_down_since_ms = now_ms;
        } else if ((now_ms - f->flip_down_since_ms) >= POMO_MOTION_FLIP_HOLD_MS) {
            f->is_face_down = true;
            clear_gestures(f);
            f->cooldown_until_ms = now_ms + POMO_MOTION_COOLDOWN_MS;
            return POMO_MOTION_EV_FLIP_DOWN;
        }
    } else if (steady && f->is_face_down && norm_z > POMO_MOTION_FLIP_UP_Z) {
        f->flip_down_active = false;
        if (!f->flip_up_active) {
            f->flip_up_active = true;
            f->flip_up_since_ms = now_ms;
        } else if ((now_ms - f->flip_up_since_ms) >= POMO_MOTION_FLIP_HOLD_MS) {
            f->is_face_down = false;
            clear_gestures(f);
            f->cooldown_until_ms = now_ms + POMO_MOTION_COOLDOWN_MS;
            return POMO_MOTION_EV_FLIP_UP;
        }
    } else {
        f->flip_down_active = false;
        f->flip_up_active = false;
    }

    return POMO_MOTION_EV_NONE;
}
