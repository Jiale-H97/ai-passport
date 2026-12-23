// main/pomo_ui.h
// Warm-dark original LVGL 9.5 UI for the AI Passport Pomodoro timer.
// Supports Quote companion view, Daily/Weekly/Monthly stats, QR export, and Date editor.
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "pomo_layout.h"
#include "pomo_model.h"

typedef struct {
    const pomo_model_t *model;
    pomo_screen_t screen;
    pomo_stats_tab_t stats_tab;
    int battery_soc;            /* 0..100 or -1 if unavailable */
    uint8_t settings_selected;  /* 0..POMO_SETTING_COUNT-1 */
    bool settings_reset_armed;
    pomo_date_t edit_date;
    uint8_t date_field;         /* 0=year, 1=month, 2=day, 3=save */
    bool motion_hw_present;
    bool motion_live;
    bool audio_hw_ready;
    uint8_t confirm_remaining_pct; /* 0..100 for abandon confirm bar */
    const char *toast_text;     /* NULL when hidden */
} pomo_ui_view_t;

/* Build or refresh the active screen. Caller MUST hold bsp_lvgl_lock(). */
void pomo_ui_render(const pomo_ui_view_t *view);
/* Destroy UI state cleanly before shutdown. Caller MUST hold bsp_lvgl_lock(). */
void pomo_ui_destroy(void);
