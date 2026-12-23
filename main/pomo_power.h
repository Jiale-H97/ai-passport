// main/pomo_power.h
// Staged idle power policy (Active -> Dim -> Screen-Off -> Deep-Sleep Ready)
// and wake-press consumption guard. Pure C, zero ESP-IDF dependencies.
#pragma once

#include <stdbool.h>
#include <stdint.h>

#define POMO_POWER_DIM_PERCENT          18U
#define POMO_POWER_DEEP_SLEEP_IDLE_MS   (15ULL * 60ULL * 1000ULL)
#define POMO_POWER_WAKE_SWALLOW_MAX_MS  5000ULL

typedef enum {
    POMO_PWR_ACTIVE = 0,
    POMO_PWR_DIM,
    POMO_PWR_SCREEN_OFF,
    POMO_PWR_DEEP_SLEEP_READY,
} pomo_power_stage_t;

typedef enum {
    POMO_PWR_BTN_PASS = 0,
    POMO_PWR_BTN_WAKE_CONSUMED,
} pomo_power_btn_result_t;

typedef struct {
    pomo_power_stage_t stage;
    uint64_t last_activity_ms;
    uint64_t screen_off_since_ms;
    uint64_t wake_swallow_deadline_ms;
    bool wake_swallow;
} pomo_power_t;

void pomo_power_init(pomo_power_t *pwr, uint64_t now_ms);
void pomo_power_force_wake(pomo_power_t *pwr, uint64_t now_ms);

/* Call on every button event. When waking from SCREEN_OFF, swallows all
 * events until release (or POMO_POWER_WAKE_SWALLOW_MAX_MS safety deadline).
 * Waking from DIM passes through so the click feels immediate. */
pomo_power_btn_result_t pomo_power_on_button(pomo_power_t *pwr, bool is_release,
                                             uint64_t now_ms);

/* Advances idle power stages. Never enters DEEP_SLEEP_READY while timer_active
 * is true or auto_off_level == 3 (Always On). Returns true if stage changed. */
bool pomo_power_tick(pomo_power_t *pwr, uint64_t now_ms, uint8_t auto_off_level,
                     bool timer_active);

uint8_t pomo_power_backlight_percent(pomo_power_stage_t stage,
                                     uint8_t brightness_level);
void pomo_power_timeouts_ms(uint8_t auto_off_level, uint64_t *dim_ms,
                            uint64_t *off_ms);
