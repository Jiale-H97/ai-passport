// main/pomo_motion.h
// Pure IMU liveness gating, stall detection, shake, and face-down/up flip filter.
// Zero ESP-IDF dependencies; counts are scaled for QMI8658A ±4 g (8192 counts/g).
#pragma once

#include <stdbool.h>
#include <stdint.h>

#define POMO_MOTION_COUNTS_PER_G        8192
#define POMO_MOTION_REQUIRED_FRESH      5U
#define POMO_MOTION_STALL_TIMEOUT_MS    500ULL
#define POMO_MOTION_MIN_VALID_MAG       5000   /* ~0.61 g */
#define POMO_MOTION_MAX_VALID_MAG       13000  /* ~1.59 g */
#define POMO_MOTION_SHAKE_DELTA_COUNTS  5325   /* ~0.65 g deviation from 1 g */
#define POMO_MOTION_SHAKE_WINDOW_MS     600ULL
#define POMO_MOTION_FLIP_DOWN_Z         (-5734) /* < -0.70 g */
#define POMO_MOTION_FLIP_UP_Z           4506    /* > +0.55 g */
#define POMO_MOTION_FLIP_HOLD_MS        700ULL
#define POMO_MOTION_COOLDOWN_MS         1500ULL

typedef enum {
    POMO_MOTION_EV_NONE = 0,
    POMO_MOTION_EV_SHAKE,
    POMO_MOTION_EV_FLIP_DOWN,
    POMO_MOTION_EV_FLIP_UP,
} pomo_motion_event_t;

typedef struct {
    bool live;
    bool calibrated;
    int8_t upright_sign;        /* +1 if resting Z >= 0, -1 if resting Z < 0 */
    uint8_t fresh_count;
    bool has_sample;
    uint64_t last_fresh_ms;

    uint8_t shake_peaks;
    bool shake_high_active;
    uint64_t shake_first_peak_ms;

    bool flip_down_active;
    uint64_t flip_down_since_ms;
    bool flip_up_active;
    uint64_t flip_up_since_ms;
    bool is_face_down;

    uint64_t cooldown_until_ms;
} pomo_motion_filter_t;

void pomo_motion_init(pomo_motion_filter_t *f);
void pomo_motion_reset_calibration(pomo_motion_filter_t *f);

/* Call when a fresh sample arrives from bsp_motion_read(). */
pomo_motion_event_t pomo_motion_update(pomo_motion_filter_t *f,
                                       const int16_t accel[3], uint64_t now_ms);

/* Call periodically even if no fresh sample arrived to detect >500 ms stalls. */
void pomo_motion_check_stall(pomo_motion_filter_t *f, uint64_t now_ms);
