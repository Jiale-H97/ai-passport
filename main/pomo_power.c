// main/pomo_power.c
#include "pomo_power.h"

#include "pomo_model.h"

void pomo_power_timeouts_ms(uint8_t auto_off_level, uint64_t *dim_ms,
                            uint64_t *off_ms) {
    uint64_t d = 0;
    uint64_t o = 0;
    switch (auto_off_level) {
        case 0: /* 30 s */
            d = 15ULL * 1000ULL;
            o = 30ULL * 1000ULL;
            break;
        case 1: /* 1 min (default) */
            d = 30ULL * 1000ULL;
            o = 60ULL * 1000ULL;
            break;
        case 2: /* 3 min */
            d = 60ULL * 1000ULL;
            o = 180ULL * 1000ULL;
            break;
        case 3: /* Always On */
        default:
            d = 0;
            o = 0;
            break;
    }
    if (dim_ms) *dim_ms = d;
    if (off_ms) *off_ms = o;
}

void pomo_power_init(pomo_power_t *pwr, uint64_t now_ms) {
    if (!pwr) return;
    pwr->stage = POMO_PWR_ACTIVE;
    pwr->last_activity_ms = now_ms;
    pwr->screen_off_since_ms = 0;
    pwr->wake_swallow_deadline_ms = 0;
    pwr->wake_swallow = false;
}

void pomo_power_force_wake(pomo_power_t *pwr, uint64_t now_ms) {
    if (!pwr) return;
    pwr->stage = POMO_PWR_ACTIVE;
    pwr->last_activity_ms = now_ms;
    pwr->screen_off_since_ms = 0;
}

pomo_power_btn_result_t pomo_power_on_button(pomo_power_t *pwr, bool is_release,
                                             uint64_t now_ms) {
    if (!pwr) return POMO_PWR_BTN_PASS;

    pwr->last_activity_ms = now_ms;

    if (pwr->wake_swallow) {
        if (is_release || now_ms >= pwr->wake_swallow_deadline_ms) {
            pwr->wake_swallow = false;
            pwr->wake_swallow_deadline_ms = 0;
        }
        return POMO_PWR_BTN_WAKE_CONSUMED;
    }

    if (pwr->stage == POMO_PWR_SCREEN_OFF || pwr->stage == POMO_PWR_DEEP_SLEEP_READY) {
        pwr->stage = POMO_PWR_ACTIVE;
        pwr->screen_off_since_ms = 0;
        if (!is_release) {
            pwr->wake_swallow = true;
            pwr->wake_swallow_deadline_ms = now_ms + POMO_POWER_WAKE_SWALLOW_MAX_MS;
        }
        return POMO_PWR_BTN_WAKE_CONSUMED;
    }

    if (pwr->stage == POMO_PWR_DIM) {
        pwr->stage = POMO_PWR_ACTIVE;
    }
    return POMO_PWR_BTN_PASS;
}

bool pomo_power_tick(pomo_power_t *pwr, uint64_t now_ms, uint8_t auto_off_level,
                     bool timer_active) {
    if (!pwr) return false;

    if (pwr->wake_swallow && now_ms >= pwr->wake_swallow_deadline_ms) {
        pwr->wake_swallow = false;
        pwr->wake_swallow_deadline_ms = 0;
    }

    uint64_t dim_ms = 0;
    uint64_t off_ms = 0;
    pomo_power_timeouts_ms(auto_off_level, &dim_ms, &off_ms);

    const pomo_power_stage_t prev = pwr->stage;

    if (off_ms == 0) {
        /* Always On mode keeps screen lit and never enters deep sleep. */
        pwr->stage = POMO_PWR_ACTIVE;
        pwr->screen_off_since_ms = 0;
        return pwr->stage != prev;
    }

    const uint64_t idle_ms = (now_ms >= pwr->last_activity_ms)
                                 ? (now_ms - pwr->last_activity_ms)
                                 : 0;

    if (pwr->stage == POMO_PWR_ACTIVE) {
        if (idle_ms >= off_ms) {
            pwr->stage = POMO_PWR_SCREEN_OFF;
            pwr->screen_off_since_ms = now_ms;
        } else if (idle_ms >= dim_ms) {
            pwr->stage = POMO_PWR_DIM;
        }
    } else if (pwr->stage == POMO_PWR_DIM) {
        if (idle_ms >= off_ms) {
            pwr->stage = POMO_PWR_SCREEN_OFF;
            pwr->screen_off_since_ms = now_ms;
        }
    } else if (pwr->stage == POMO_PWR_SCREEN_OFF) {
        if (!timer_active && now_ms >= pwr->screen_off_since_ms &&
            (now_ms - pwr->screen_off_since_ms) >= POMO_POWER_DEEP_SLEEP_IDLE_MS) {
            pwr->stage = POMO_PWR_DEEP_SLEEP_READY;
        }
    }

    return pwr->stage != prev;
}

uint8_t pomo_power_backlight_percent(pomo_power_stage_t stage,
                                     uint8_t brightness_level) {
    switch (stage) {
        case POMO_PWR_ACTIVE:
            return pomo_model_brightness_percent(brightness_level);
        case POMO_PWR_DIM:
            return POMO_POWER_DIM_PERCENT;
        case POMO_PWR_SCREEN_OFF:
        case POMO_PWR_DEEP_SLEEP_READY:
        default:
            return 0;
    }
}
