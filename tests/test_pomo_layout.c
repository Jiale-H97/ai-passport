// tests/test_pomo_layout.c
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "bsp_display_rounding.h"
#include "pomo_layout.h"
#include "pomo_model.h"

static void assert_rect_visible(int32_t x, int32_t y, int32_t w, int32_t h) {
    assert(w > 0 && h > 0);
    for (int32_t row = y; row < y + h; ++row) {
        int32_t x1 = 0, x2 = 0;
        assert(bsp_display_rounded_row_span(
            row, POMO_SCR_W, POMO_SCR_H, POMO_SCR_RADIUS, &x1, &x2));
        assert(x >= x1 && (x + w - 1) <= x2);
    }
}

int main(void) {
    char buf[48];

    pomo_fmt_mmss(0, buf, sizeof(buf));
    assert(strcmp(buf, "00:00") == 0);
    pomo_fmt_mmss(25U * 60U, buf, sizeof(buf));
    assert(strcmp(buf, "25:00") == 0);
    pomo_fmt_mmss(9U * 60U + 7U, buf, sizeof(buf));
    assert(strcmp(buf, "09:07") == 0);
    pomo_fmt_mmss(99999U, buf, sizeof(buf));
    assert(strcmp(buf, "99:59") == 0);

    pomo_fmt_battery(-1, buf, sizeof(buf));
    assert(strcmp(buf, "--") == 0);
    pomo_fmt_battery(86, buf, sizeof(buf));
    assert(strcmp(buf, "86%") == 0);
    pomo_fmt_battery(142, buf, sizeof(buf));
    assert(strcmp(buf, "100%") == 0);

    pomo_fmt_focus_duration(0, buf, sizeof(buf));
    assert(strcmp(buf, "0 分钟") == 0);
    pomo_fmt_focus_duration(45, buf, sizeof(buf));
    assert(strcmp(buf, "45 分钟") == 0);
    pomo_fmt_focus_duration(150, buf, sizeof(buf));
    assert(strcmp(buf, "2.5 小时") == 0);

    pomo_fmt_date((pomo_date_t){ 2026, 12, 23 }, buf, sizeof(buf));
    assert(strcmp(buf, "2026-12-23") == 0);
    assert(strcmp(pomo_weekday_short(2), "三") == 0);
    assert(strcmp(pomo_weekday_full(2), "星期三") == 0);

    /* Viewport scrolling across 12 settings items in 4 visible rows. */
    assert(pomo_layout_window_start(0, 12, 4) == 0);
    assert(pomo_layout_window_start(3, 12, 4) == 0);
    assert(pomo_layout_window_start(4, 12, 4) == 1);
    assert(pomo_layout_window_start(11, 12, 4) == 8);
    assert(pomo_layout_window_start(2, 3, 4) == 0);

    /* Rounded-corner visibility checks for all key cards. */
    assert_rect_visible(POMO_PHASE_PILL_X, POMO_TOP_BAR_Y, POMO_PHASE_PILL_W, POMO_TOP_BAR_H);
    assert_rect_visible(POMO_BATT_X, POMO_TOP_BAR_Y, POMO_BATT_W, POMO_TOP_BAR_H);
    assert_rect_visible(POMO_ARC_X, POMO_ARC_Y, POMO_ARC_SIZE, POMO_ARC_SIZE);
    assert_rect_visible(POMO_QT_TIMER_X, POMO_QT_TIMER_Y, POMO_QT_TIMER_W, POMO_QT_TIMER_H);
    assert_rect_visible(POMO_QUOTE_CARD_X, POMO_QUOTE_CARD_Y, POMO_QUOTE_CARD_W, POMO_QUOTE_CARD_H);
    assert_rect_visible(POMO_CHART_CARD_X, POMO_CHART_CARD_Y, POMO_CHART_CARD_W, POMO_CHART_CARD_H);
    assert_rect_visible(POMO_QR_CARD_X, POMO_QR_CARD_Y, POMO_QR_CARD_W, POMO_QR_CARD_H);
    assert_rect_visible(POMO_INFO_CARD_X, POMO_INFO_CARD_Y, POMO_INFO_CARD_W, POMO_INFO_CARD_H);
    assert_rect_visible(POMO_HINT_X, POMO_HINT_Y, POMO_HINT_W, POMO_HINT_H);
    for (uint8_t r = 0; r < POMO_SETTINGS_VISIBLE; ++r) {
        const int32_t y = POMO_SETTINGS_ROW_Y0 +
                          (int32_t)r * (POMO_SETTINGS_ROW_H + POMO_SETTINGS_ROW_GAP);
        assert_rect_visible(POMO_SETTINGS_ROW_X, y, POMO_SETTINGS_ROW_W, POMO_SETTINGS_ROW_H);
    }

    pomo_model_t m;
    pomo_model_init(&m);
    for (unsigned i = 0; i < (unsigned)POMO_SETTING_COUNT; ++i) {
        assert(pomo_setting_label((pomo_setting_id_t)i)[0] != '\0');
        pomo_fmt_setting_value(&m, (pomo_setting_id_t)i, false, false, buf, sizeof(buf));
        assert(buf[0] != '\0');
        pomo_fmt_setting_value(&m, (pomo_setting_id_t)i, true, true, buf, sizeof(buf));
        assert(buf[0] != '\0');
    }

    puts("test_pomo_layout: PASS");
    return 0;
}
