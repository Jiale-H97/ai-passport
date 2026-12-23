// tests/test_pomo_power.c
#include <assert.h>
#include <stdio.h>

#include "pomo_power.h"

int main(void) {
    pomo_power_t p;
    pomo_power_init(&p, 0);

    /* Level 1 (default: 30s dim, 60s off) */
    assert(pomo_power_backlight_percent(POMO_PWR_ACTIVE, 1) == 65);
    assert(pomo_power_backlight_percent(POMO_PWR_DIM, 1) == POMO_POWER_DIM_PERCENT);
    assert(pomo_power_backlight_percent(POMO_PWR_SCREEN_OFF, 1) == 0);

    assert(!pomo_power_tick(&p, 29000, 1, false));
    assert(p.stage == POMO_PWR_ACTIVE);

    assert(pomo_power_tick(&p, 30000, 1, false));
    assert(p.stage == POMO_PWR_DIM);

    /* Button click during DIM wakes and passes through immediately. */
    assert(pomo_power_on_button(&p, false, 35000) == POMO_PWR_BTN_PASS);
    assert(p.stage == POMO_PWR_ACTIVE);

    /* Advance to SCREEN_OFF with active timer: must NOT enter deep sleep. */
    assert(pomo_power_tick(&p, 35000 + 30000, 1, true));
    assert(p.stage == POMO_PWR_DIM);
    assert(pomo_power_tick(&p, 35000 + 60000, 1, true));
    assert(p.stage == POMO_PWR_SCREEN_OFF);
    assert(!pomo_power_tick(&p, 35000 + 60000 + POMO_POWER_DEEP_SLEEP_IDLE_MS + 1000, 1, true));
    assert(p.stage == POMO_PWR_SCREEN_OFF);

    /* Once timer stops, deep sleep becomes ready after extended idle. */
    assert(pomo_power_tick(&p, 35000 + 60000 + POMO_POWER_DEEP_SLEEP_IDLE_MS + 2000, 1, false));
    assert(p.stage == POMO_PWR_DEEP_SLEEP_READY);

    /* Wake press from SCREEN_OFF is swallowed until release. */
    p.stage = POMO_PWR_SCREEN_OFF;
    assert(pomo_power_on_button(&p, false, 200000) == POMO_PWR_BTN_WAKE_CONSUMED);
    assert(p.stage == POMO_PWR_ACTIVE);
    assert(pomo_power_on_button(&p, false, 200300) == POMO_PWR_BTN_WAKE_CONSUMED);
    assert(pomo_power_on_button(&p, true, 200400) == POMO_PWR_BTN_WAKE_CONSUMED);
    assert(!p.wake_swallow);
    assert(pomo_power_on_button(&p, false, 200600) == POMO_PWR_BTN_PASS);

    /* Safety deadline releases swallow even if release event is lost. */
    p.stage = POMO_PWR_SCREEN_OFF;
    assert(pomo_power_on_button(&p, false, 300000) == POMO_PWR_BTN_WAKE_CONSUMED);
    assert(pomo_power_on_button(&p, false, 300000 + POMO_POWER_WAKE_SWALLOW_MAX_MS) == POMO_PWR_BTN_WAKE_CONSUMED);
    assert(!p.wake_swallow);

    /* Always On mode (level 3) never dims or sleeps. */
    pomo_power_init(&p, 0);
    assert(!pomo_power_tick(&p, 10000000, 3, false));
    assert(p.stage == POMO_PWR_ACTIVE);

    /* Force wake from completion illuminates screen immediately. */
    p.stage = POMO_PWR_SCREEN_OFF;
    pomo_power_force_wake(&p, 500000);
    assert(p.stage == POMO_PWR_ACTIVE);

    puts("test_pomo_power: PASS");
    return 0;
}
