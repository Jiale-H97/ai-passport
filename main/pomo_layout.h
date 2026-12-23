// main/pomo_layout.h
// Screen geometry constants, pixel-budget assertions, viewport helpers, and
// pure Simplified Chinese text formatters for the 240x320 rounded portrait UI.
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "pomo_model.h"

#define POMO_SCR_W              240
#define POMO_SCR_H              320
#define POMO_SCR_RADIUS         30

/* Safe drawing box inside the 30 px rounded corners. */
#define POMO_SAFE_X             20
#define POMO_SAFE_W             200
#define POMO_SAFE_RIGHT         (POMO_SAFE_X + POMO_SAFE_W)
#define POMO_SAFE_TOP           14
#define POMO_SAFE_BOTTOM        306

/* Top bar: left phase pill + gap + right battery readout. */
#define POMO_TOP_BAR_Y          14
#define POMO_TOP_BAR_H          26
#define POMO_PHASE_PILL_X       20
#define POMO_PHASE_PILL_W       122
#define POMO_TOP_GAP            8
#define POMO_BATT_X             (POMO_PHASE_PILL_X + POMO_PHASE_PILL_W + POMO_TOP_GAP)
#define POMO_BATT_W             70

/* Idle timer ring. */
#define POMO_ARC_SIZE           178
#define POMO_ARC_WIDTH          10
#define POMO_ARC_X              ((POMO_SCR_W - POMO_ARC_SIZE) / 2)
#define POMO_ARC_Y              46
#define POMO_ARC_INNER_DIAM     (POMO_ARC_SIZE - 2 * POMO_ARC_WIDTH)

/* Active timer + quote split layout. */
#define POMO_QT_TIMER_X         20
#define POMO_QT_TIMER_Y         44
#define POMO_QT_TIMER_W         200
#define POMO_QT_TIMER_H         94

#define POMO_QUOTE_CARD_X       20
#define POMO_QUOTE_CARD_Y       143
#define POMO_QUOTE_CARD_W       200
#define POMO_QUOTE_CARD_H       136
#define POMO_QUOTE_INNER_W      176
#define POMO_QUOTE_INNER_H      102

/* Summary card & bottom key hint bar on timer screen. */
#define POMO_INFO_CARD_X        20
#define POMO_INFO_CARD_Y        232
#define POMO_INFO_CARD_W        200
#define POMO_INFO_CARD_H        42
#define POMO_HINT_X             16
#define POMO_HINT_Y             282
#define POMO_HINT_W             208
#define POMO_HINT_H             22

/* Multi-period Stats tabs, chart, and QR export geometry. */
#define POMO_TAB_Y              45
#define POMO_TAB_H              26
#define POMO_TAB_W              47
#define POMO_TAB_GAP            4

#define POMO_CHART_CARD_X       20
#define POMO_CHART_CARD_Y       152
#define POMO_CHART_CARD_W       200
#define POMO_CHART_CARD_H       86

#define POMO_QR_CARD_X          42
#define POMO_QR_CARD_Y          76
#define POMO_QR_CARD_W          156
#define POMO_QR_CARD_H          156
#define POMO_QR_SIZE            135

/* Settings list viewport (12 items, 4 visible rows). */
#define POMO_SETTINGS_VISIBLE   4U
#define POMO_SETTINGS_ROW_X     20
#define POMO_SETTINGS_ROW_Y0    54
#define POMO_SETTINGS_ROW_W     192
#define POMO_SETTINGS_ROW_H     48
#define POMO_SETTINGS_ROW_GAP   7

/* Compile-time pixel budget assertions. */
_Static_assert(POMO_BATT_X + POMO_BATT_W <= POMO_SAFE_RIGHT,
               "Battery widget overflows safe right edge");
_Static_assert(POMO_PHASE_PILL_X + POMO_PHASE_PILL_W + POMO_TOP_GAP <= POMO_BATT_X,
               "Phase pill overlaps battery widget");
_Static_assert(POMO_ARC_Y + POMO_ARC_SIZE <= POMO_INFO_CARD_Y,
               "Arc overlaps info card");
_Static_assert(POMO_INFO_CARD_Y + POMO_INFO_CARD_H <= POMO_HINT_Y,
               "Info card overlaps bottom hint");
_Static_assert(POMO_QT_TIMER_Y + POMO_QT_TIMER_H <= POMO_QUOTE_CARD_Y,
               "Compact timer card overlaps quote card");
_Static_assert(POMO_QUOTE_CARD_Y + POMO_QUOTE_CARD_H <= POMO_HINT_Y,
               "Quote card overlaps bottom hint");
_Static_assert(4 * POMO_TAB_W + 3 * POMO_TAB_GAP == POMO_SAFE_W,
               "4 stats tabs must span exact safe width");
_Static_assert(POMO_CHART_CARD_Y + POMO_CHART_CARD_H <= 244,
               "Chart card overlaps stats footer pill");
_Static_assert(POMO_QR_CARD_Y + POMO_QR_CARD_H <= 239,
               "QR card overlaps USB export button");
_Static_assert(POMO_HINT_Y + POMO_HINT_H <= POMO_SAFE_BOTTOM,
               "Bottom hint overflows safe bottom edge");
_Static_assert(POMO_SETTINGS_ROW_Y0 +
                   POMO_SETTINGS_VISIBLE * POMO_SETTINGS_ROW_H +
                   (POMO_SETTINGS_VISIBLE - 1) * POMO_SETTINGS_ROW_GAP <= POMO_HINT_Y,
               "Settings rows overlap bottom hint");
_Static_assert(POMO_SETTINGS_ROW_X + POMO_SETTINGS_ROW_W <= 216,
               "Settings rows collide with scroll indicator dots");

typedef enum {
    POMO_SCREEN_TIMER = 0,
    POMO_SCREEN_CONFIRM,
    POMO_SCREEN_COMPLETE,
    POMO_SCREEN_STATS,
    POMO_SCREEN_SETTINGS,
    POMO_SCREEN_DATE,
} pomo_screen_t;

typedef enum {
    POMO_STATS_TAB_DAY = 0,
    POMO_STATS_TAB_WEEK,
    POMO_STATS_TAB_MONTH,
    POMO_STATS_TAB_EXPORT,
    POMO_STATS_TAB_COUNT,
} pomo_stats_tab_t;

void pomo_fmt_mmss(uint32_t seconds, char *buf, size_t len);
void pomo_fmt_battery(int soc, char *buf, size_t len);
void pomo_fmt_focus_duration(uint32_t total_min, char *buf, size_t len);
void pomo_fmt_date(pomo_date_t d, char *buf, size_t len);
const char *pomo_weekday_short(uint8_t weekday); /* 0=Mon..6=Sun -> "一".."日" */
const char *pomo_weekday_full(uint8_t weekday);  /* 0=Mon..6=Sun -> "星期一".."星期日" */
const char *pomo_preset_name(uint8_t preset_index);
const char *pomo_phase_label(const pomo_model_t *model);
const char *pomo_setting_label(pomo_setting_id_t id);
void pomo_fmt_setting_value(const pomo_model_t *model, pomo_setting_id_t id,
                            bool motion_hw_present, bool reset_armed,
                            char *buf, size_t len);
const char *pomo_timer_hint(const pomo_model_t *model);

/* Windowed scrolling helper for fixed-height lists. */
uint8_t pomo_layout_window_start(uint8_t selected, uint8_t total,
                                 uint8_t visible);
