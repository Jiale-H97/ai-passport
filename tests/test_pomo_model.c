// tests/test_pomo_model.c
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "pomo_model.h"
#include "pomo_quotes.h"

typedef struct {
    uint32_t magic;
    uint16_t version;
    uint16_t size;
    uint8_t preset_index;
    uint8_t custom_focus_min;
    uint8_t custom_short_break_min;
    uint8_t custom_long_break_min;
    uint8_t brightness_level;
    uint8_t auto_off_level;
    uint8_t volume_level;
    uint8_t flags;
    uint8_t cycle_round;
    uint8_t reserved[3];
    uint32_t total_pomodoros;
    uint32_t total_focus_min;
    uint32_t current_streak;
    uint32_t best_streak;
    uint32_t crc32;
} test_blob_v1_t;

static void test_defaults_and_presets(void) {
    pomo_model_t m;
    pomo_model_init(&m);

    assert(m.state == POMO_IDLE);
    assert(m.settings.preset_index == 0);
    assert(m.settings.quote_mode == 0);
    assert(m.today_epoch_day == POMO_DEFAULT_EPOCH_DAY);
    assert(pomo_model_focus_min(&m) == 25);
    assert(pomo_model_short_break_min(&m) == 5);
    assert(pomo_model_long_break_min(&m) == 15);
    assert(pomo_model_remaining_sec(&m) == 25U * 60U);
    assert(pomo_model_progress_permille(&m) == 0);
    assert(!pomo_model_is_timer_active(&m));

    assert(pomo_model_cycle_preset(&m, 1));
    assert(m.settings.preset_index == 1);
    assert(pomo_model_focus_min(&m) == 15);
    assert(pomo_model_remaining_sec(&m) == 15U * 60U);

    assert(pomo_model_cycle_preset(&m, 1));
    assert(pomo_model_focus_min(&m) == 45);

    assert(pomo_model_cycle_preset(&m, -3));
    assert(m.settings.preset_index == 3); /* custom */

    assert(pomo_model_cycle_setting(&m, POMO_SETTING_FOCUS_MIN));
    assert(m.settings.preset_index == 3);
    assert(pomo_model_focus_min(&m) == 30);
    assert(pomo_model_remaining_sec(&m) == 30U * 60U);
}

static void test_calendar_and_rollups(void) {
    /* 2020-01-01 = day 0, Wednesday (weekday index 2). */
    assert(pomo_date_to_epoch_day((pomo_date_t){ 2020, 1, 1 }) == 0U);
    assert(pomo_epoch_day_weekday(0U) == 2U);

    /* Leap day 2024-02-29 round-trip. */
    const pomo_date_t leap = { 2024, 2, 29 };
    const uint16_t leap_ed = pomo_date_to_epoch_day(leap);
    const pomo_date_t back = pomo_epoch_day_to_date(leap_ed);
    assert(back.year == 2024 && back.month == 2 && back.day == 29);
    assert(pomo_days_in_month(2024, 2) == 29);
    assert(pomo_days_in_month(2026, 2) == 28);

    /* Default day 2026-12-23 = Wednesday (weekday index 2). */
    const pomo_date_t def = pomo_epoch_day_to_date(POMO_DEFAULT_EPOCH_DAY);
    assert(def.year == 2026 && def.month == 12 && def.day == 23);
    assert(pomo_epoch_day_weekday(POMO_DEFAULT_EPOCH_DAY) == 2U);

    /* Multi-day / multi-week / multi-month aggregation. */
    pomo_model_t m;
    pomo_model_init(&m);
    const uint16_t today = pomo_date_to_epoch_day((pomo_date_t){ 2026, 12, 23 });
    pomo_model_set_today(&m, today);

    /* Fill 95 consecutive days to test 90-day retention cap & eviction. */
    for (uint16_t d = (uint16_t)(today - 94U); d <= today; ++d) {
        pomo_model_record_session(&m, d, 25);
    }
    assert(m.day_count == POMO_HISTORY_DAYS);
    assert(m.days[0].epoch_day == (uint16_t)(today - (POMO_HISTORY_DAYS - 1U)));

    pomo_day_summary_t ds;
    pomo_model_get_day_summary(&m, &ds);
    assert(ds.today_pomo == 1 && ds.today_min == 25);
    for (int i = 0; i < 7; ++i) {
        assert(ds.bar_pomo[i] == 1);
    }

    pomo_week_summary_t ws;
    pomo_model_get_week_summary(&m, &ws);
    /* Mon 2026-12-21, Tue 2026-12-22, Wed 2026-12-23 have 1 each. */
    assert(ws.pomodoros == 3 && ws.focus_min == 75 && ws.active_days == 3);
    assert(ws.bar_pomo[0] == 1 && ws.bar_pomo[1] == 1 && ws.bar_pomo[2] == 1);
    assert(ws.bar_pomo[3] == 0);

    pomo_month_summary_t ms;
    pomo_model_get_month_summary(&m, &ms);
    assert(ms.year == 2026 && ms.month == 12);
    assert(ms.pomodoros == 23 && ms.focus_min == 23U * 25U && ms.active_days == 23);
    assert(ms.bar_months[5] == 12 && ms.bar_pomo[5] == 23);
    assert(ms.bar_months[4] == 11 && ms.bar_pomo[4] == 30);

    /* Fill 14 months to verify 12-month retention cap. */
    pomo_model_reset_stats(&m);
    for (int k = 0; k < 14; ++k) {
        const uint16_t y = (uint16_t)(2025 + k / 12);
        const uint8_t mo = (uint8_t)((k % 12) + 1);
        pomo_model_record_session(&m, pomo_date_to_epoch_day((pomo_date_t){ y, mo, 5 }), 20);
    }
    assert(m.month_count == POMO_HISTORY_MONTHS);
}

static void test_quote_rotation_and_pause(void) {
    pomo_model_t m;
    pomo_model_init(&m);
    assert(m.quote_index == 0);

    assert(pomo_model_start_focus(&m, 0));
    assert(m.quote_index == 0); /* first phase starts at index 0 */

    /* After 60 s in mode 0 (1m rotate), advances to quote 1. */
    assert(pomo_model_tick(&m, 60000ULL) == POMO_EV_SECOND_TICK);
    assert(m.quote_index == 1);

    /* Pause at 90 s (30 s remaining until next rotation), resume later. */
    assert(pomo_model_pause(&m, 90000ULL));
    assert(m.quote_remaining_ms == 30000U);
    assert(pomo_model_resume(&m, 200000ULL));
    assert(pomo_model_tick(&m, 229000ULL) == POMO_EV_SECOND_TICK);
    assert(m.quote_index == 1);
    assert(pomo_model_tick(&m, 230000ULL) == POMO_EV_SECOND_TICK);
    assert(m.quote_index == 2);

    /* Manual stepping wraps cleanly. */
    assert(pomo_model_step_quote(&m, -3, 230000ULL));
    assert(m.quote_index == (uint8_t)(POMO_QUOTE_COUNT - 1U));
    assert(pomo_model_step_quote(&m, 1, 230000ULL));
    assert(m.quote_index == 0);

    /* Mode 3 (off) disables stepping. */
    m.settings.quote_mode = 3;
    assert(!pomo_model_step_quote(&m, 1, 230000ULL));
}

static void test_focus_pause_resume_and_cycle(void) {
    pomo_model_t m;
    pomo_model_init(&m);
    assert(pomo_model_cycle_preset(&m, 1)); /* 15 / 3 / 10 */

    uint64_t t = 1000;
    for (uint8_t round = 0; round < 4U; ++round) {
        assert(pomo_model_start_focus(&m, t));
        assert(m.state == POMO_FOCUS_RUNNING);
        assert(pomo_model_is_timer_active(&m));
        assert(!pomo_model_cycle_preset(&m, 1));

        t += 10000;
        assert(pomo_model_pause(&m, t));
        assert(m.state == POMO_FOCUS_PAUSED);
        const uint32_t saved_rem = m.remaining_ms;
        assert(pomo_model_tick(&m, t + 60000) == POMO_EV_NONE);
        assert(m.remaining_ms == saved_rem);

        assert(pomo_model_resume(&m, t + 60000));
        t += 60000;
        assert(m.state == POMO_FOCUS_RUNNING);

        t += saved_rem;
        assert(pomo_model_tick(&m, t) == POMO_EV_FOCUS_DONE);
        assert(m.state == POMO_COMPLETE_FOCUS);
        assert(m.stats.total_pomodoros == (uint32_t)(round + 1U));
        assert(m.stats.total_focus_min == (uint32_t)(round + 1U) * 15U);
        assert(m.stats.current_streak == (uint32_t)(round + 1U));
        assert(m.stats.best_streak == (uint32_t)(round + 1U));

        if (round < 3U) {
            assert(m.next_break_kind == POMO_BREAK_SHORT);
            assert(pomo_model_start_break(&m, t));
            assert(pomo_model_remaining_sec(&m) == 3U * 60U);
        } else {
            assert(m.next_break_kind == POMO_BREAK_LONG);
            assert(m.stats.cycle_round == 0);
            assert(pomo_model_start_break(&m, t));
            assert(pomo_model_remaining_sec(&m) == 10U * 60U);
        }

        t += m.phase_total_ms;
        assert(pomo_model_tick(&m, t) == POMO_EV_BREAK_DONE);
        assert(m.state == POMO_COMPLETE_BREAK);
        t += 1000;
    }

    uint32_t dp = 0, dm = 0;
    pomo_model_get_day_stats(&m, m.today_epoch_day, &dp, &dm);
    assert(dp == 4 && dm == 60);
}

static void test_abandon_confirm_and_timeout(void) {
    pomo_model_t m;
    pomo_model_init(&m);
    m.stats.current_streak = 3;
    m.stats.best_streak = 5;

    assert(pomo_model_start_focus(&m, 500));
    assert(pomo_model_request_abandon(&m, 5500));
    assert(m.state == POMO_ABANDON_CONFIRM);
    assert(m.confirm_choice == 0);

    assert(pomo_model_tick(&m, 5500 + POMO_CONFIRM_TIMEOUT_MS) == POMO_EV_CONFIRM_TIMEOUT);
    assert(m.state == POMO_FOCUS_RUNNING);
    assert(m.stats.current_streak == 3);

    assert(pomo_model_request_abandon(&m, 15000));
    assert(pomo_model_confirm_abandon(&m));
    assert(m.state == POMO_IDLE);
    assert(m.stats.current_streak == 0);
    assert(m.stats.best_streak == 5);
}

static void test_auto_next_and_mute_toggle(void) {
    pomo_model_t m;
    pomo_model_init(&m);
    assert(pomo_model_cycle_setting(&m, POMO_SETTING_AUTO_NEXT));
    assert(m.settings.auto_next);

    assert(pomo_model_start_focus(&m, 0));
    const uint64_t end = 25ULL * 60ULL * 1000ULL;
    assert(pomo_model_tick(&m, end) == POMO_EV_FOCUS_DONE);
    assert(m.auto_next_active);
    assert(m.auto_next_remaining_sec == 5U);

    assert(pomo_model_tick(&m, end + 1500ULL) == POMO_EV_SECOND_TICK);
    assert(m.auto_next_remaining_sec == 4U);

    assert(pomo_model_tick(&m, end + POMO_AUTO_NEXT_DELAY_MS) == POMO_EV_AUTO_NEXT_TRIGGERED);
    assert(m.state == POMO_BREAK_RUNNING);

    uint8_t prev = 2;
    m.settings.volume_level = 3;
    assert(pomo_model_toggle_mute(&m, &prev));
    assert(m.settings.volume_level == 0);
    assert(prev == 3);
    assert(pomo_model_toggle_mute(&m, &prev));
    assert(m.settings.volume_level == 3);
}

static void test_blob_codec_v2_and_v1_migration(void) {
    pomo_model_t src;
    pomo_model_init(&src);
    src.settings.preset_index = 3;
    src.settings.custom_focus_min = 40;
    src.settings.custom_short_break_min = 8;
    src.settings.custom_long_break_min = 20;
    src.settings.brightness_level = 2;
    src.settings.auto_off_level = 3;
    src.settings.volume_level = 1;
    src.settings.quote_mode = 2;
    src.settings.auto_next = true;
    src.settings.motion_enabled = false;
    src.today_epoch_day = pomo_date_to_epoch_day((pomo_date_t){ 2026, 12, 23 });
    src.saved_day_sec = 43210U;
    src.quote_index = 13U;
    src.stats.total_pomodoros = 12;
    src.stats.total_focus_min = 360;
    src.stats.current_streak = 4;
    src.stats.best_streak = 7;
    src.stats.cycle_round = 2;
    pomo_model_record_session(&src, src.today_epoch_day, 40);
    pomo_model_record_session(&src, (uint16_t)(src.today_epoch_day - 1U), 25);
    src.state = POMO_FOCUS_RUNNING;

    pomo_blob_t blob;
    pomo_model_encode_blob(&src, &blob);

    pomo_model_t dst;
    assert(pomo_model_decode_blob(&blob, &dst));
    assert(dst.state == POMO_IDLE);
    assert(dst.settings.preset_index == 3);
    assert(dst.settings.quote_mode == 2);
    assert(dst.today_epoch_day == src.today_epoch_day);
    assert(dst.saved_day_sec == 43210U);
    assert(dst.quote_index == 13U);
    assert(dst.day_count == 2 && dst.month_count == 1);
    assert(dst.stats.total_pomodoros == 12);

    /* Corrupt CRC */
    pomo_blob_t bad = blob;
    bad.total_pomodoros ^= 1U;
    assert(!pomo_model_decode_blob(&bad, &dst));

    /* Corrupt version */
    bad = blob;
    bad.version = 99;
    bad.crc32 = pomo_model_crc32(&bad, offsetof(pomo_blob_t, crc32));
    assert(!pomo_model_decode_blob(&bad, &dst));

    /* Out-of-range fields with valid CRC must clamp safely. */
    bad = blob;
    bad.preset_index = 42;
    bad.quote_mode = 99;
    bad.quote_index = 250;
    bad.crc32 = pomo_model_crc32(&bad, offsetof(pomo_blob_t, crc32));
    assert(pomo_model_decode_blob(&bad, &dst));
    assert(dst.settings.preset_index == 0);
    assert(dst.settings.quote_mode == 0);
    assert(dst.quote_index == (uint8_t)(250U % POMO_QUOTE_COUNT));

    /* Legacy v1 blob migration. */
    test_blob_v1_t v1;
    memset(&v1, 0, sizeof(v1));
    v1.magic = POMO_MODEL_BLOB_MAGIC;
    v1.version = POMO_MODEL_BLOB_V1_VERSION;
    v1.size = (uint16_t)sizeof(v1);
    v1.preset_index = 1;
    v1.custom_focus_min = 25;
    v1.custom_short_break_min = 5;
    v1.custom_long_break_min = 15;
    v1.brightness_level = 2;
    v1.auto_off_level = 0;
    v1.volume_level = 3;
    v1.flags = 0x02; /* motion_enabled */
    v1.total_pomodoros = 6;
    v1.total_focus_min = 90;
    v1.current_streak = 2;
    v1.best_streak = 5;
    v1.crc32 = pomo_model_crc32(&v1, offsetof(test_blob_v1_t, crc32));
    assert(pomo_model_decode_blob_bytes(&v1, sizeof(v1), &dst));
    assert(dst.settings.preset_index == 1);
    assert(dst.settings.quote_mode == 0);
    assert(dst.stats.total_pomodoros == 6);
    assert(dst.day_count == 1 && dst.month_count == 1);
    assert(dst.days[0].pomodoros == 6 && dst.days[0].focus_min == 90);

    pomo_model_reset_stats(&dst);
    assert(dst.stats.total_pomodoros == 0);
    assert(dst.day_count == 0 && dst.month_count == 0);
}

int main(void) {
    test_defaults_and_presets();
    test_calendar_and_rollups();
    test_quote_rotation_and_pause();
    test_focus_pause_resume_and_cycle();
    test_abandon_confirm_and_timeout();
    test_auto_next_and_mute_toggle();
    test_blob_codec_v2_and_v1_migration();
    puts("test_pomo_model: PASS");
    return 0;
}
