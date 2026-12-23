// main/pomo_ui.c
#include "pomo_ui.h"

#include "pomo_export.h"
#include "pomo_fonts.h"
#include "pomo_quotes.h"
#include "lvgl.h"

#include <stdio.h>
#include <string.h>

/* Warm obsidian palette tailored for the pocket focus companion. */
#define COL_BG          0x141216
#define COL_CARD        0x1F1C24
#define COL_CARD_ACTIVE 0x2B2531
#define COL_BORDER      0x312C3A
#define COL_TEXT        0xF4F0F7
#define COL_MUTED       0x9B94A8
#define COL_FOCUS       0xFF5A47
#define COL_SHORT_BREAK 0x34C78A
#define COL_LONG_BREAK  0x4CA3FF
#define COL_AMBER       0xFFB84D
#define COL_TRACK       0x2E2936
#define COL_DANGER      0xF04E5E

#define CHART_MAX_BARS  7U

typedef struct {
    lv_obj_t *scr;
    pomo_screen_t screen_kind;
    bool timer_with_quote_built;
    pomo_stats_tab_t stats_tab_built;

    /* Shared chrome */
    lv_obj_t *phase_pill;
    lv_obj_t *phase_dot;
    lv_obj_t *phase_lbl;
    lv_obj_t *batt_lbl;
    lv_obj_t *batt_fill;
    lv_obj_t *hint_lbl;
    lv_obj_t *toast_box;
    lv_obj_t *toast_lbl;

    /* Timer screen (shared + idle ring) */
    lv_obj_t *arc;
    lv_obj_t *preset_lbl;
    lv_obj_t *time_lbl;
    lv_obj_t *cycle_dots[POMO_CYCLE_ROUNDS];
    lv_obj_t *info_left_lbl;
    lv_obj_t *info_right_lbl;
    lv_obj_t *status_icon_lbl;

    /* Timer + Quote split view */
    lv_obj_t *qt_bar;
    lv_obj_t *qt_card;
    lv_obj_t *qt_header_lbl;
    lv_obj_t *qt_index_lbl;
    lv_obj_t *qt_body_lbl;
    uint8_t last_quote_index;
    bool quote_text_valid;

    /* Confirm screen */
    lv_obj_t *confirm_rem_lbl;
    lv_obj_t *confirm_bar;
    lv_obj_t *confirm_btns[2];

    /* Complete screen */
    lv_obj_t *comp_badge;
    lv_obj_t *comp_badge_lbl;
    lv_obj_t *comp_title_lbl;
    lv_obj_t *comp_sub_lbl;
    lv_obj_t *comp_auto_lbl;
    lv_obj_t *comp_btns[2];
    lv_obj_t *comp_btn_lbls[2];

    /* Stats screen (4 tabs: Day / Week / Month / Export) */
    lv_obj_t *tab_btns[POMO_STATS_TAB_COUNT];
    lv_obj_t *tab_lbls[POMO_STATS_TAB_COUNT];
    lv_obj_t *stat_period_lbl;
    lv_obj_t *stat_metric_titles[2];
    lv_obj_t *stat_metric_vals[2];
    lv_obj_t *chart_bars[CHART_MAX_BARS];
    lv_obj_t *chart_vals[CHART_MAX_BARS];
    lv_obj_t *chart_xlbls[CHART_MAX_BARS];
    lv_obj_t *stat_footer_lbl;

    /* Export tab */
    lv_obj_t *qr_obj;
    lv_obj_t *qr_fallback_lbl;
    char last_qr_csv[POMO_EXPORT_QR_MAX_BYTES + 1U];

    /* Settings screen */
    lv_obj_t *set_rows[POMO_SETTINGS_VISIBLE];
    lv_obj_t *set_name_lbls[POMO_SETTINGS_VISIBLE];
    lv_obj_t *set_val_lbls[POMO_SETTINGS_VISIBLE];
    lv_obj_t *set_dots[POMO_SETTING_COUNT];

    /* Date editor screen */
    lv_obj_t *date_preview_lbl;
    lv_obj_t *date_weekday_lbl;
    lv_obj_t *date_fields[3];
    lv_obj_t *date_field_lbls[3];
    lv_obj_t *date_save_btn;
    lv_obj_t *date_save_lbl;
} ui_ctx_t;

static ui_ctx_t s_ui;

static uint32_t accent_for_model(const pomo_model_t *m) {
    if (!m) return COL_FOCUS;
    switch (m->state) {
        case POMO_FOCUS_PAUSED:
        case POMO_BREAK_PAUSED:
        case POMO_ABANDON_CONFIRM:
            return COL_AMBER;
        case POMO_BREAK_RUNNING:
        case POMO_COMPLETE_BREAK:
        case POMO_COMPLETE_FOCUS:
            return (m->next_break_kind == POMO_BREAK_LONG) ? COL_LONG_BREAK
                                                           : COL_SHORT_BREAK;
        case POMO_IDLE:
        case POMO_FOCUS_RUNNING:
        default:
            return COL_FOCUS;
    }
}

static bool wants_timer_with_quote(const pomo_model_t *m) {
    return m && m->state != POMO_IDLE && m->settings.quote_mode != 3U;
}

static void style_plain(lv_obj_t *obj) {
    lv_obj_remove_flag(obj, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_border_width(obj, 0, 0);
    lv_obj_set_style_pad_all(obj, 0, 0);
    lv_obj_set_style_radius(obj, 0, 0);
}

static lv_obj_t *make_screen_base(void) {
    lv_obj_t *scr = lv_obj_create(NULL);
    lv_obj_remove_flag(scr, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_bg_color(scr, lv_color_hex(COL_BG), 0);
    lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);
    lv_obj_set_style_pad_all(scr, 0, 0);
    lv_obj_set_style_border_width(scr, 0, 0);
    return scr;
}

static void build_top_bar(lv_obj_t *scr, const char *phase_text, uint32_t accent) {
    s_ui.phase_pill = lv_obj_create(scr);
    style_plain(s_ui.phase_pill);
    lv_obj_set_pos(s_ui.phase_pill, POMO_PHASE_PILL_X, POMO_TOP_BAR_Y);
    lv_obj_set_size(s_ui.phase_pill, POMO_PHASE_PILL_W, POMO_TOP_BAR_H);
    lv_obj_set_style_radius(s_ui.phase_pill, 13, 0);
    lv_obj_set_style_bg_color(s_ui.phase_pill, lv_color_hex(COL_CARD), 0);
    lv_obj_set_style_bg_opa(s_ui.phase_pill, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(s_ui.phase_pill, 1, 0);
    lv_obj_set_style_border_color(s_ui.phase_pill, lv_color_hex(COL_BORDER), 0);

    s_ui.phase_dot = lv_obj_create(s_ui.phase_pill);
    style_plain(s_ui.phase_dot);
    lv_obj_set_size(s_ui.phase_dot, 8, 8);
    lv_obj_set_style_radius(s_ui.phase_dot, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(s_ui.phase_dot, lv_color_hex(accent), 0);
    lv_obj_set_style_bg_opa(s_ui.phase_dot, LV_OPA_COVER, 0);
    lv_obj_align(s_ui.phase_dot, LV_ALIGN_LEFT_MID, 10, 0);

    s_ui.phase_lbl = lv_label_create(s_ui.phase_pill);
    lv_obj_set_style_text_font(s_ui.phase_lbl, pomo_font_body(), 0);
    lv_obj_set_style_text_color(s_ui.phase_lbl, lv_color_hex(COL_TEXT), 0);
    lv_label_set_text(s_ui.phase_lbl, phase_text);
    lv_obj_align(s_ui.phase_lbl, LV_ALIGN_LEFT_MID, 23, 0);

    lv_obj_t *batt_box = lv_obj_create(scr);
    style_plain(batt_box);
    lv_obj_set_pos(batt_box, POMO_BATT_X, POMO_TOP_BAR_Y);
    lv_obj_set_size(batt_box, POMO_BATT_W, POMO_TOP_BAR_H);
    lv_obj_set_style_bg_opa(batt_box, LV_OPA_TRANSP, 0);

    s_ui.batt_lbl = lv_label_create(batt_box);
    lv_obj_set_style_text_font(s_ui.batt_lbl, pomo_font_body(), 0);
    lv_obj_set_style_text_color(s_ui.batt_lbl, lv_color_hex(COL_MUTED), 0);
    lv_obj_set_width(s_ui.batt_lbl, 42);
    lv_obj_set_style_text_align(s_ui.batt_lbl, LV_TEXT_ALIGN_RIGHT, 0);
    lv_label_set_text(s_ui.batt_lbl, "--");
    lv_obj_align(s_ui.batt_lbl, LV_ALIGN_LEFT_MID, 0, 0);

    lv_obj_t *shell = lv_obj_create(batt_box);
    style_plain(shell);
    lv_obj_set_size(shell, 20, 12);
    lv_obj_set_style_radius(shell, 3, 0);
    lv_obj_set_style_bg_opa(shell, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(shell, 1, 0);
    lv_obj_set_style_border_color(shell, lv_color_hex(COL_MUTED), 0);
    lv_obj_align(shell, LV_ALIGN_RIGHT_MID, -3, 0);

    s_ui.batt_fill = lv_obj_create(shell);
    style_plain(s_ui.batt_fill);
    lv_obj_set_size(s_ui.batt_fill, 0, 8);
    lv_obj_set_style_radius(s_ui.batt_fill, 1, 0);
    lv_obj_set_style_bg_color(s_ui.batt_fill, lv_color_hex(COL_SHORT_BREAK), 0);
    lv_obj_set_style_bg_opa(s_ui.batt_fill, LV_OPA_COVER, 0);
    lv_obj_align(s_ui.batt_fill, LV_ALIGN_LEFT_MID, 1, 0);

    lv_obj_t *nub = lv_obj_create(batt_box);
    style_plain(nub);
    lv_obj_set_size(nub, 2, 6);
    lv_obj_set_style_radius(nub, 1, 0);
    lv_obj_set_style_bg_color(nub, lv_color_hex(COL_MUTED), 0);
    lv_obj_set_style_bg_opa(nub, LV_OPA_COVER, 0);
    lv_obj_align(nub, LV_ALIGN_RIGHT_MID, 0, 0);
}

static void build_hint_and_toast(lv_obj_t *scr) {
    s_ui.hint_lbl = lv_label_create(scr);
    lv_obj_set_pos(s_ui.hint_lbl, POMO_HINT_X, POMO_HINT_Y);
    lv_obj_set_size(s_ui.hint_lbl, POMO_HINT_W, POMO_HINT_H);
    lv_obj_set_style_text_font(s_ui.hint_lbl, pomo_font_body(), 0);
    lv_obj_set_style_text_color(s_ui.hint_lbl, lv_color_hex(COL_MUTED), 0);
    lv_obj_set_style_text_align(s_ui.hint_lbl, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_long_mode(s_ui.hint_lbl, LV_LABEL_LONG_CLIP);
    lv_label_set_text(s_ui.hint_lbl, "");

    s_ui.toast_box = lv_obj_create(scr);
    style_plain(s_ui.toast_box);
    lv_obj_set_size(s_ui.toast_box, 160, 28);
    lv_obj_align(s_ui.toast_box, LV_ALIGN_TOP_MID, 0, 240);
    lv_obj_set_style_radius(s_ui.toast_box, 14, 0);
    lv_obj_set_style_bg_color(s_ui.toast_box, lv_color_hex(0x363042), 0);
    lv_obj_set_style_bg_opa(s_ui.toast_box, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(s_ui.toast_box, 1, 0);
    lv_obj_set_style_border_color(s_ui.toast_box, lv_color_hex(COL_AMBER), 0);
    lv_obj_add_flag(s_ui.toast_box, LV_OBJ_FLAG_HIDDEN);

    s_ui.toast_lbl = lv_label_create(s_ui.toast_box);
    lv_obj_set_style_text_font(s_ui.toast_lbl, pomo_font_body(), 0);
    lv_obj_set_style_text_color(s_ui.toast_lbl, lv_color_hex(COL_TEXT), 0);
    lv_label_set_text(s_ui.toast_lbl, "");
    lv_obj_center(s_ui.toast_lbl);
}

static void update_shared_chrome(const pomo_ui_view_t *view,
                                 const char *phase_text, uint32_t accent,
                                 const char *hint_text) {
    lv_obj_set_style_bg_color(s_ui.phase_dot, lv_color_hex(accent), 0);
    lv_label_set_text(s_ui.phase_lbl, phase_text);

    char bbuf[12];
    pomo_fmt_battery(view->battery_soc, bbuf, sizeof(bbuf));
    lv_label_set_text(s_ui.batt_lbl, bbuf);

    if (view->battery_soc < 0) {
        lv_obj_add_flag(s_ui.batt_fill, LV_OBJ_FLAG_HIDDEN);
    } else {
        int pct = view->battery_soc;
        if (pct > 100) pct = 100;
        int w = (pct * 16 + 99) / 100;
        if (w < 2 && pct > 0) w = 2;
        lv_obj_remove_flag(s_ui.batt_fill, LV_OBJ_FLAG_HIDDEN);
        lv_obj_set_width(s_ui.batt_fill, w);
        uint32_t bcol = pct <= 20 ? COL_DANGER
                                  : (pct <= 45 ? COL_AMBER : COL_SHORT_BREAK);
        lv_obj_set_style_bg_color(s_ui.batt_fill, lv_color_hex(bcol), 0);
    }

    lv_label_set_text(s_ui.hint_lbl, hint_text);

    if (view->toast_text && view->toast_text[0] != '\0') {
        lv_label_set_text(s_ui.toast_lbl, view->toast_text);
        lv_obj_remove_flag(s_ui.toast_box, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_add_flag(s_ui.toast_box, LV_OBJ_FLAG_HIDDEN);
    }
}

static lv_obj_t *make_pill_btn(lv_obj_t *parent, int x, int y, int w, int h,
                               const char *text, lv_obj_t **out_lbl) {
    lv_obj_t *btn = lv_obj_create(parent);
    style_plain(btn);
    lv_obj_set_pos(btn, x, y);
    lv_obj_set_size(btn, w, h);
    lv_obj_set_style_radius(btn, 10, 0);
    lv_obj_set_style_bg_color(btn, lv_color_hex(COL_CARD), 0);
    lv_obj_set_style_bg_opa(btn, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(btn, 1, 0);
    lv_obj_set_style_border_color(btn, lv_color_hex(COL_BORDER), 0);

    lv_obj_t *lbl = lv_label_create(btn);
    lv_obj_set_style_text_font(lbl, pomo_font_body(), 0);
    lv_obj_set_style_text_color(lbl, lv_color_hex(COL_TEXT), 0);
    lv_label_set_text(lbl, text);
    lv_obj_center(lbl);
    if (out_lbl) *out_lbl = lbl;
    return btn;
}

static void style_pill_btn_selected(lv_obj_t *btn, lv_obj_t *lbl, bool selected,
                                    uint32_t accent) {
    if (selected) {
        lv_obj_set_style_bg_color(btn, lv_color_hex(accent), 0);
        lv_obj_set_style_border_color(btn, lv_color_hex(accent), 0);
        if (lbl) lv_obj_set_style_text_color(lbl, lv_color_hex(0x141216), 0);
    } else {
        lv_obj_set_style_bg_color(btn, lv_color_hex(COL_CARD_ACTIVE), 0);
        lv_obj_set_style_border_color(btn, lv_color_hex(COL_BORDER), 0);
        if (lbl) lv_obj_set_style_text_color(lbl, lv_color_hex(COL_TEXT), 0);
    }
}

/* ---------- Screen builders ---------- */

static void build_timer_ring_screen(const pomo_ui_view_t *view) {
    lv_obj_t *scr = make_screen_base();
    s_ui.scr = scr;
    s_ui.screen_kind = POMO_SCREEN_TIMER;
    s_ui.timer_with_quote_built = false;

    build_top_bar(scr, pomo_phase_label(view->model), accent_for_model(view->model));

    s_ui.arc = lv_arc_create(scr);
    lv_obj_set_pos(s_ui.arc, POMO_ARC_X, POMO_ARC_Y);
    lv_obj_set_size(s_ui.arc, POMO_ARC_SIZE, POMO_ARC_SIZE);
    lv_arc_set_rotation(s_ui.arc, 270);
    lv_arc_set_bg_angles(s_ui.arc, 0, 360);
    lv_arc_set_range(s_ui.arc, 0, 1000);
    lv_obj_remove_style(s_ui.arc, NULL, LV_PART_KNOB);
    lv_obj_remove_flag(s_ui.arc, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_arc_width(s_ui.arc, POMO_ARC_WIDTH, LV_PART_MAIN);
    lv_obj_set_style_arc_width(s_ui.arc, POMO_ARC_WIDTH, LV_PART_INDICATOR);
    lv_obj_set_style_arc_color(s_ui.arc, lv_color_hex(COL_TRACK), LV_PART_MAIN);
    lv_obj_set_style_arc_color(s_ui.arc, lv_color_hex(COL_FOCUS), LV_PART_INDICATOR);
    lv_obj_set_style_arc_rounded(s_ui.arc, true, LV_PART_INDICATOR);

    s_ui.preset_lbl = lv_label_create(scr);
    lv_obj_set_width(s_ui.preset_lbl, 134);
    lv_obj_set_style_text_font(s_ui.preset_lbl, pomo_font_body(), 0);
    lv_obj_set_style_text_color(s_ui.preset_lbl, lv_color_hex(COL_MUTED), 0);
    lv_obj_set_style_text_align(s_ui.preset_lbl, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align_to(s_ui.preset_lbl, s_ui.arc, LV_ALIGN_CENTER, 0, -40);

    s_ui.time_lbl = lv_label_create(scr);
    lv_obj_set_width(s_ui.time_lbl, 148);
    lv_obj_set_style_text_font(s_ui.time_lbl, pomo_font_timer(), 0);
    lv_obj_set_style_text_color(s_ui.time_lbl, lv_color_hex(COL_TEXT), 0);
    lv_obj_set_style_text_align(s_ui.time_lbl, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align_to(s_ui.time_lbl, s_ui.arc, LV_ALIGN_CENTER, 0, -2);

    const int dots_w = (int)POMO_CYCLE_ROUNDS * 8 + (int)(POMO_CYCLE_ROUNDS - 1) * 8;
    const int dot_x0 = (POMO_SCR_W - dots_w) / 2;
    const int dot_y = POMO_ARC_Y + POMO_ARC_SIZE / 2 + 34;
    for (uint8_t i = 0; i < POMO_CYCLE_ROUNDS; ++i) {
        s_ui.cycle_dots[i] = lv_obj_create(scr);
        style_plain(s_ui.cycle_dots[i]);
        lv_obj_set_pos(s_ui.cycle_dots[i], dot_x0 + i * 16, dot_y);
        lv_obj_set_size(s_ui.cycle_dots[i], 8, 8);
        lv_obj_set_style_radius(s_ui.cycle_dots[i], LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_color(s_ui.cycle_dots[i], lv_color_hex(COL_TRACK), 0);
        lv_obj_set_style_bg_opa(s_ui.cycle_dots[i], LV_OPA_COVER, 0);
    }

    s_ui.status_icon_lbl = lv_label_create(scr);
    lv_obj_set_width(s_ui.status_icon_lbl, 120);
    lv_obj_set_style_text_font(s_ui.status_icon_lbl, pomo_font_body(), 0);
    lv_obj_set_style_text_color(s_ui.status_icon_lbl, lv_color_hex(COL_MUTED), 0);
    lv_obj_set_style_text_align(s_ui.status_icon_lbl, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_pos(s_ui.status_icon_lbl, 60, dot_y + 12);

    lv_obj_t *card = lv_obj_create(scr);
    style_plain(card);
    lv_obj_set_pos(card, POMO_INFO_CARD_X, POMO_INFO_CARD_Y);
    lv_obj_set_size(card, POMO_INFO_CARD_W, POMO_INFO_CARD_H);
    lv_obj_set_style_radius(card, 12, 0);
    lv_obj_set_style_bg_color(card, lv_color_hex(COL_CARD), 0);
    lv_obj_set_style_bg_opa(card, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(card, 1, 0);
    lv_obj_set_style_border_color(card, lv_color_hex(COL_BORDER), 0);

    lv_obj_t *div = lv_obj_create(card);
    style_plain(div);
    lv_obj_set_size(div, 1, 20);
    lv_obj_set_style_bg_color(div, lv_color_hex(COL_BORDER), 0);
    lv_obj_set_style_bg_opa(div, LV_OPA_COVER, 0);
    lv_obj_center(div);

    s_ui.info_left_lbl = lv_label_create(card);
    lv_obj_set_width(s_ui.info_left_lbl, 94);
    lv_obj_set_style_text_font(s_ui.info_left_lbl, pomo_font_body(), 0);
    lv_obj_set_style_text_color(s_ui.info_left_lbl, lv_color_hex(COL_TEXT), 0);
    lv_obj_set_style_text_align(s_ui.info_left_lbl, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(s_ui.info_left_lbl, LV_ALIGN_LEFT_MID, 4, 0);

    s_ui.info_right_lbl = lv_label_create(card);
    lv_obj_set_width(s_ui.info_right_lbl, 94);
    lv_obj_set_style_text_font(s_ui.info_right_lbl, pomo_font_body(), 0);
    lv_obj_set_style_text_color(s_ui.info_right_lbl, lv_color_hex(COL_TEXT), 0);
    lv_obj_set_style_text_align(s_ui.info_right_lbl, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(s_ui.info_right_lbl, LV_ALIGN_RIGHT_MID, -4, 0);

    build_hint_and_toast(scr);
}

static void build_timer_quote_screen(const pomo_ui_view_t *view) {
    lv_obj_t *scr = make_screen_base();
    s_ui.scr = scr;
    s_ui.screen_kind = POMO_SCREEN_TIMER;
    s_ui.timer_with_quote_built = true;

    const uint32_t accent = accent_for_model(view->model);
    build_top_bar(scr, pomo_phase_label(view->model), accent);

    /* Compact timer card at top. */
    lv_obj_t *tcard = lv_obj_create(scr);
    style_plain(tcard);
    lv_obj_set_pos(tcard, POMO_QT_TIMER_X, POMO_QT_TIMER_Y);
    lv_obj_set_size(tcard, POMO_QT_TIMER_W, POMO_QT_TIMER_H);
    lv_obj_set_style_radius(tcard, 12, 0);
    lv_obj_set_style_bg_color(tcard, lv_color_hex(COL_CARD), 0);
    lv_obj_set_style_bg_opa(tcard, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(tcard, 1, 0);
    lv_obj_set_style_border_color(tcard, lv_color_hex(COL_BORDER), 0);

    s_ui.preset_lbl = lv_label_create(tcard);
    lv_obj_set_width(s_ui.preset_lbl, 112);
    lv_obj_set_style_text_font(s_ui.preset_lbl, pomo_font_body(), 0);
    lv_obj_set_style_text_color(s_ui.preset_lbl, lv_color_hex(COL_MUTED), 0);
    lv_obj_set_pos(s_ui.preset_lbl, 12, 7);

    for (uint8_t i = 0; i < POMO_CYCLE_ROUNDS; ++i) {
        s_ui.cycle_dots[i] = lv_obj_create(tcard);
        style_plain(s_ui.cycle_dots[i]);
        lv_obj_set_pos(s_ui.cycle_dots[i], 138 + i * 14, 12);
        lv_obj_set_size(s_ui.cycle_dots[i], 8, 8);
        lv_obj_set_style_radius(s_ui.cycle_dots[i], LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_color(s_ui.cycle_dots[i], lv_color_hex(COL_TRACK), 0);
        lv_obj_set_style_bg_opa(s_ui.cycle_dots[i], LV_OPA_COVER, 0);
    }

    s_ui.time_lbl = lv_label_create(tcard);
    lv_obj_set_width(s_ui.time_lbl, 176);
    lv_obj_set_style_text_font(s_ui.time_lbl, pomo_font_timer(), 0);
    lv_obj_set_style_text_color(s_ui.time_lbl, lv_color_hex(COL_TEXT), 0);
    lv_obj_set_style_text_align(s_ui.time_lbl, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_pos(s_ui.time_lbl, 12, 28);

    s_ui.qt_bar = lv_bar_create(tcard);
    lv_obj_set_pos(s_ui.qt_bar, 12, 76);
    lv_obj_set_size(s_ui.qt_bar, 176, 6);
    lv_bar_set_range(s_ui.qt_bar, 0, 1000);
    lv_obj_set_style_bg_color(s_ui.qt_bar, lv_color_hex(COL_TRACK), LV_PART_MAIN);
    lv_obj_set_style_bg_color(s_ui.qt_bar, lv_color_hex(accent), LV_PART_INDICATOR);

    /* Quote companion card. */
    s_ui.qt_card = lv_obj_create(scr);
    style_plain(s_ui.qt_card);
    lv_obj_set_pos(s_ui.qt_card, POMO_QUOTE_CARD_X, POMO_QUOTE_CARD_Y);
    lv_obj_set_size(s_ui.qt_card, POMO_QUOTE_CARD_W, POMO_QUOTE_CARD_H);
    lv_obj_set_style_radius(s_ui.qt_card, 12, 0);
    lv_obj_set_style_bg_color(s_ui.qt_card, lv_color_hex(COL_CARD), 0);
    lv_obj_set_style_bg_opa(s_ui.qt_card, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(s_ui.qt_card, 1, 0);
    lv_obj_set_style_border_color(s_ui.qt_card, lv_color_hex(accent), 0);

    s_ui.qt_header_lbl = lv_label_create(s_ui.qt_card);
    lv_obj_set_style_text_font(s_ui.qt_header_lbl, pomo_font_body(), 0);
    lv_obj_set_style_text_color(s_ui.qt_header_lbl, lv_color_hex(accent), 0);
    lv_label_set_text(s_ui.qt_header_lbl, "毛主席语录");
    lv_obj_set_pos(s_ui.qt_header_lbl, 12, 7);

    s_ui.qt_index_lbl = lv_label_create(s_ui.qt_card);
    lv_obj_set_width(s_ui.qt_index_lbl, 56);
    lv_obj_set_style_text_font(s_ui.qt_index_lbl, pomo_font_body(), 0);
    lv_obj_set_style_text_color(s_ui.qt_index_lbl, lv_color_hex(COL_MUTED), 0);
    lv_obj_set_style_text_align(s_ui.qt_index_lbl, LV_TEXT_ALIGN_RIGHT, 0);
    lv_obj_set_pos(s_ui.qt_index_lbl, 132, 7);

    lv_obj_t *qdiv = lv_obj_create(s_ui.qt_card);
    style_plain(qdiv);
    lv_obj_set_pos(qdiv, 12, 26);
    lv_obj_set_size(qdiv, 176, 1);
    lv_obj_set_style_bg_color(qdiv, lv_color_hex(COL_BORDER), 0);
    lv_obj_set_style_bg_opa(qdiv, LV_OPA_COVER, 0);

    lv_obj_t *qbody = lv_obj_create(s_ui.qt_card);
    style_plain(qbody);
    lv_obj_set_pos(qbody, 12, 30);
    lv_obj_set_size(qbody, POMO_QUOTE_INNER_W, POMO_QUOTE_INNER_H);
    lv_obj_set_style_bg_opa(qbody, LV_OPA_TRANSP, 0);

    s_ui.qt_body_lbl = lv_label_create(qbody);
    lv_obj_set_width(s_ui.qt_body_lbl, POMO_QUOTE_INNER_W);
    lv_obj_set_style_text_font(s_ui.qt_body_lbl, pomo_font_body(), 0);
    lv_obj_set_style_text_color(s_ui.qt_body_lbl, lv_color_hex(COL_TEXT), 0);
    lv_obj_set_style_text_line_space(s_ui.qt_body_lbl, 0, 0);
    lv_obj_set_style_text_align(s_ui.qt_body_lbl, LV_TEXT_ALIGN_LEFT, 0);
    lv_label_set_long_mode(s_ui.qt_body_lbl, LV_LABEL_LONG_CLIP);
    lv_obj_align(s_ui.qt_body_lbl, LV_ALIGN_LEFT_MID, 0, 0);

    build_hint_and_toast(scr);
}

static void update_timer_screen(const pomo_ui_view_t *view) {
    const pomo_model_t *m = view->model;
    const uint32_t accent = accent_for_model(m);
    update_shared_chrome(view, pomo_phase_label(m), accent, pomo_timer_hint(m));

    char tbuf[16];
    pomo_fmt_mmss(pomo_model_remaining_sec(m), tbuf, sizeof(tbuf));
    lv_label_set_text(s_ui.time_lbl, tbuf);

    if (m->state == POMO_IDLE) {
        lv_label_set_text(s_ui.preset_lbl, pomo_preset_name(m->settings.preset_index));
    } else if (pomo_model_is_break(m)) {
        lv_label_set_text(s_ui.preset_lbl,
                          m->next_break_kind == POMO_BREAK_LONG ? "长休息" : "短休息");
    } else {
        char rbuf[24];
        snprintf(rbuf, sizeof(rbuf), "第 %u/%u 轮",
                 (unsigned)(m->stats.cycle_round + 1U),
                 (unsigned)POMO_CYCLE_ROUNDS);
        lv_label_set_text(s_ui.preset_lbl, rbuf);
    }

    for (uint8_t i = 0; i < POMO_CYCLE_ROUNDS; ++i) {
        const bool filled = (i < m->stats.cycle_round);
        lv_obj_set_style_bg_color(
            s_ui.cycle_dots[i],
            lv_color_hex(filled ? accent : COL_TRACK), 0);
    }

    const uint16_t permille = pomo_model_progress_permille(m);
    if (!s_ui.timer_with_quote_built) {
        lv_arc_set_value(s_ui.arc, (m->state == POMO_IDLE) ? 1000 : (1000 - permille));
        lv_obj_set_style_arc_color(s_ui.arc, lv_color_hex(accent), LV_PART_INDICATOR);

        if (m->settings.volume_level == 0) {
            lv_label_set_text(s_ui.status_icon_lbl, "静音");
        } else if (view->motion_hw_present && view->motion_live &&
                   m->settings.motion_enabled) {
            lv_label_set_text(s_ui.status_icon_lbl, "体感已就绪");
        } else {
            lv_label_set_text(s_ui.status_icon_lbl, "");
        }

        uint32_t today_p = 0;
        uint32_t today_m = 0;
        pomo_model_get_day_stats(m, m->today_epoch_day, &today_p, &today_m);
        char left_buf[28];
        char dur_buf[24];
        snprintf(left_buf, sizeof(left_buf), "今日 %lu 个", (unsigned long)today_p);
        pomo_fmt_focus_duration(today_m, dur_buf, sizeof(dur_buf));
        lv_label_set_text(s_ui.info_left_lbl, left_buf);
        lv_label_set_text(s_ui.info_right_lbl, dur_buf);
    } else {
        lv_bar_set_value(s_ui.qt_bar, 1000 - permille, LV_ANIM_OFF);
        lv_obj_set_style_bg_color(s_ui.qt_bar, lv_color_hex(accent), LV_PART_INDICATOR);
        lv_obj_set_style_border_color(s_ui.qt_card, lv_color_hex(accent), 0);
        lv_obj_set_style_text_color(s_ui.qt_header_lbl, lv_color_hex(accent), 0);

        const uint8_t qidx = (uint8_t)(m->quote_index % POMO_QUOTE_COUNT);
        if (!s_ui.quote_text_valid || s_ui.last_quote_index != qidx) {
            char ibuf[16];
            snprintf(ibuf, sizeof(ibuf), "%u/%u",
                     (unsigned)(qidx + 1U), (unsigned)POMO_QUOTE_COUNT);
            lv_label_set_text(s_ui.qt_index_lbl, ibuf);

            char wrapped[320];
            (void)pomo_quote_wrap(qidx, POMO_QUOTE_MAX_COLS, wrapped, sizeof(wrapped));
            lv_label_set_text(s_ui.qt_body_lbl, wrapped);
            lv_obj_align(s_ui.qt_body_lbl, LV_ALIGN_LEFT_MID, 0, 0);
            s_ui.last_quote_index = qidx;
            s_ui.quote_text_valid = true;
        }
    }
}

static void build_confirm_screen(const pomo_ui_view_t *view) {
    lv_obj_t *scr = make_screen_base();
    s_ui.scr = scr;
    s_ui.screen_kind = POMO_SCREEN_CONFIRM;

    build_top_bar(scr, "确认放弃", COL_AMBER);

    lv_obj_t *card = lv_obj_create(scr);
    style_plain(card);
    lv_obj_set_pos(card, 20, 62);
    lv_obj_set_size(card, 200, 194);
    lv_obj_set_style_radius(card, 14, 0);
    lv_obj_set_style_bg_color(card, lv_color_hex(COL_CARD), 0);
    lv_obj_set_style_bg_opa(card, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(card, 1, 0);
    lv_obj_set_style_border_color(card, lv_color_hex(COL_AMBER), 0);

    lv_obj_t *title = lv_label_create(card);
    lv_obj_set_width(title, 180);
    lv_obj_set_style_text_font(title, pomo_font_title(), 0);
    lv_obj_set_style_text_color(title, lv_color_hex(COL_TEXT), 0);
    lv_obj_set_style_text_align(title, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_text(title, "放弃本次专注？");
    lv_obj_align(title, LV_ALIGN_TOP_MID, 0, 20);

    s_ui.confirm_rem_lbl = lv_label_create(card);
    lv_obj_set_width(s_ui.confirm_rem_lbl, 180);
    lv_obj_set_style_text_font(s_ui.confirm_rem_lbl, pomo_font_body(), 0);
    lv_obj_set_style_text_color(s_ui.confirm_rem_lbl, lv_color_hex(COL_MUTED), 0);
    lv_obj_set_style_text_align(s_ui.confirm_rem_lbl, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(s_ui.confirm_rem_lbl, LV_ALIGN_TOP_MID, 0, 56);

    lv_obj_t *warn = lv_label_create(card);
    lv_obj_set_width(warn, 180);
    lv_obj_set_style_text_font(warn, pomo_font_body(), 0);
    lv_obj_set_style_text_color(warn, lv_color_hex(COL_AMBER), 0);
    lv_obj_set_style_text_align(warn, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_text(warn, "当前连击将归零");
    lv_obj_align(warn, LV_ALIGN_TOP_MID, 0, 82);

    s_ui.confirm_bar = lv_bar_create(card);
    lv_obj_set_size(s_ui.confirm_bar, 156, 6);
    lv_bar_set_range(s_ui.confirm_bar, 0, 100);
    lv_obj_set_style_bg_color(s_ui.confirm_bar, lv_color_hex(COL_TRACK), LV_PART_MAIN);
    lv_obj_set_style_bg_color(s_ui.confirm_bar, lv_color_hex(COL_AMBER), LV_PART_INDICATOR);
    lv_obj_align(s_ui.confirm_bar, LV_ALIGN_TOP_MID, 0, 114);

    s_ui.confirm_btns[0] = make_pill_btn(card, 12, 138, 84, 38, "继续专注", NULL);
    s_ui.confirm_btns[1] = make_pill_btn(card, 104, 138, 84, 38, "确认放弃", NULL);

    build_hint_and_toast(scr);
    (void)view;
}

static void update_confirm_screen(const pomo_ui_view_t *view) {
    const pomo_model_t *m = view->model;
    update_shared_chrome(view, "确认放弃", COL_AMBER, "上下切换 · 确定执行");

    char tbuf[16];
    char rbuf[32];
    pomo_fmt_mmss(pomo_model_remaining_sec(m), tbuf, sizeof(tbuf));
    snprintf(rbuf, sizeof(rbuf), "剩余 %s", tbuf);
    lv_label_set_text(s_ui.confirm_rem_lbl, rbuf);

    lv_obj_t *lbl0 = lv_obj_get_child(s_ui.confirm_btns[0], 0);
    lv_obj_t *lbl1 = lv_obj_get_child(s_ui.confirm_btns[1], 0);
    style_pill_btn_selected(s_ui.confirm_btns[0], lbl0, m->confirm_choice == 0,
                            COL_SHORT_BREAK);
    style_pill_btn_selected(s_ui.confirm_btns[1], lbl1, m->confirm_choice == 1,
                            COL_DANGER);
    lv_bar_set_value(s_ui.confirm_bar,
                     view->confirm_remaining_pct > 100 ? 100 : view->confirm_remaining_pct,
                     LV_ANIM_OFF);
}

static void build_complete_screen(const pomo_ui_view_t *view) {
    lv_obj_t *scr = make_screen_base();
    s_ui.scr = scr;
    s_ui.screen_kind = POMO_SCREEN_COMPLETE;

    const uint32_t accent = accent_for_model(view->model);
    build_top_bar(scr, pomo_phase_label(view->model), accent);

    lv_obj_t *card = lv_obj_create(scr);
    style_plain(card);
    lv_obj_set_pos(card, 20, 52);
    lv_obj_set_size(card, 200, 162);
    lv_obj_set_style_radius(card, 14, 0);
    lv_obj_set_style_bg_color(card, lv_color_hex(COL_CARD), 0);
    lv_obj_set_style_bg_opa(card, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(card, 1, 0);
    lv_obj_set_style_border_color(card, lv_color_hex(accent), 0);

    s_ui.comp_badge = lv_obj_create(card);
    style_plain(s_ui.comp_badge);
    lv_obj_set_size(s_ui.comp_badge, 56, 56);
    lv_obj_set_style_radius(s_ui.comp_badge, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(s_ui.comp_badge, lv_color_hex(accent), 0);
    lv_obj_set_style_bg_opa(s_ui.comp_badge, LV_OPA_COVER, 0);
    lv_obj_align(s_ui.comp_badge, LV_ALIGN_TOP_MID, 0, 14);

    s_ui.comp_badge_lbl = lv_label_create(s_ui.comp_badge);
    lv_obj_set_style_text_font(s_ui.comp_badge_lbl, pomo_font_title(), 0);
    lv_obj_set_style_text_color(s_ui.comp_badge_lbl, lv_color_hex(0x141216), 0);
    lv_obj_center(s_ui.comp_badge_lbl);

    s_ui.comp_title_lbl = lv_label_create(card);
    lv_obj_set_width(s_ui.comp_title_lbl, 184);
    lv_obj_set_style_text_font(s_ui.comp_title_lbl, pomo_font_title(), 0);
    lv_obj_set_style_text_color(s_ui.comp_title_lbl, lv_color_hex(COL_TEXT), 0);
    lv_obj_set_style_text_align(s_ui.comp_title_lbl, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(s_ui.comp_title_lbl, LV_ALIGN_TOP_MID, 0, 80);

    s_ui.comp_sub_lbl = lv_label_create(card);
    lv_obj_set_width(s_ui.comp_sub_lbl, 184);
    lv_obj_set_style_text_font(s_ui.comp_sub_lbl, pomo_font_body(), 0);
    lv_obj_set_style_text_color(s_ui.comp_sub_lbl, lv_color_hex(COL_MUTED), 0);
    lv_obj_set_style_text_align(s_ui.comp_sub_lbl, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(s_ui.comp_sub_lbl, LV_ALIGN_TOP_MID, 0, 109);

    s_ui.comp_auto_lbl = lv_label_create(card);
    lv_obj_set_width(s_ui.comp_auto_lbl, 184);
    lv_obj_set_style_text_font(s_ui.comp_auto_lbl, pomo_font_body(), 0);
    lv_obj_set_style_text_color(s_ui.comp_auto_lbl, lv_color_hex(COL_AMBER), 0);
    lv_obj_set_style_text_align(s_ui.comp_auto_lbl, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(s_ui.comp_auto_lbl, LV_ALIGN_TOP_MID, 0, 134);

    s_ui.comp_btns[0] = make_pill_btn(scr, 20, 226, 96, 40, "", &s_ui.comp_btn_lbls[0]);
    s_ui.comp_btns[1] = make_pill_btn(scr, 124, 226, 96, 40, "", &s_ui.comp_btn_lbls[1]);

    build_hint_and_toast(scr);
}

static void update_complete_screen(const pomo_ui_view_t *view) {
    const pomo_model_t *m = view->model;
    const uint32_t accent = accent_for_model(m);
    const char *hint = (view->motion_hw_present && view->motion_live &&
                        m->settings.motion_enabled)
                           ? "上下选 · 摇一摇继续"
                           : "上下选 · 确定执行";
    update_shared_chrome(view, pomo_phase_label(m), accent, hint);

    lv_obj_set_style_bg_color(s_ui.comp_badge, lv_color_hex(accent), 0);

    if (m->state == POMO_COMPLETE_FOCUS) {
        lv_label_set_text(s_ui.comp_badge_lbl, "完成");
        lv_label_set_text(s_ui.comp_title_lbl, "专注完成！");
        char sub[40];
        snprintf(sub, sizeof(sub), "已累计 %lu 个 · 连击 %lu 轮",
                 (unsigned long)m->stats.total_pomodoros,
                 (unsigned long)m->stats.current_streak);
        lv_label_set_text(s_ui.comp_sub_lbl, sub);
        lv_label_set_text(s_ui.comp_btn_lbls[0],
                          m->next_break_kind == POMO_BREAK_LONG ? "开始长休"
                                                                : "开始短休");
        lv_label_set_text(s_ui.comp_btn_lbls[1], "跳过休息");
    } else {
        lv_label_set_text(s_ui.comp_badge_lbl, "休息");
        lv_label_set_text(s_ui.comp_title_lbl, "休息结束！");
        lv_label_set_text(s_ui.comp_sub_lbl, "准备好再战一轮");
        lv_label_set_text(s_ui.comp_btn_lbls[0], "开始专注");
        lv_label_set_text(s_ui.comp_btn_lbls[1], "返回待机");
    }

    if (m->auto_next_active) {
        char abuf[32];
        snprintf(abuf, sizeof(abuf), "%lu 秒后自动开始",
                 (unsigned long)m->auto_next_remaining_sec);
        lv_label_set_text(s_ui.comp_auto_lbl, abuf);
    } else {
        lv_label_set_text(s_ui.comp_auto_lbl, "");
    }

    style_pill_btn_selected(s_ui.comp_btns[0], s_ui.comp_btn_lbls[0],
                            m->complete_choice == 0, accent);
    style_pill_btn_selected(s_ui.comp_btns[1], s_ui.comp_btn_lbls[1],
                            m->complete_choice == 1, COL_AMBER);
}

static void build_stats_screen(const pomo_ui_view_t *view) {
    lv_obj_t *scr = make_screen_base();
    s_ui.scr = scr;
    s_ui.screen_kind = POMO_SCREEN_STATS;
    s_ui.stats_tab_built = view->stats_tab;

    build_top_bar(scr, "专注统计", COL_FOCUS);

    static const char *const k_tabs[POMO_STATS_TAB_COUNT] = {
        "日", "周", "月", "导出",
    };
    for (uint8_t i = 0; i < POMO_STATS_TAB_COUNT; ++i) {
        const int tx = POMO_SAFE_X + (int)i * (POMO_TAB_W + POMO_TAB_GAP);
        s_ui.tab_btns[i] = make_pill_btn(scr, tx, POMO_TAB_Y, POMO_TAB_W, POMO_TAB_H,
                                         k_tabs[i], &s_ui.tab_lbls[i]);
        lv_obj_set_style_radius(s_ui.tab_btns[i], 8, 0);
    }

    if (view->stats_tab == POMO_STATS_TAB_EXPORT) {
        lv_obj_t *qr_card = lv_obj_create(scr);
        style_plain(qr_card);
        lv_obj_set_pos(qr_card, POMO_QR_CARD_X, POMO_QR_CARD_Y);
        lv_obj_set_size(qr_card, POMO_QR_CARD_W, POMO_QR_CARD_H);
        lv_obj_set_style_radius(qr_card, 10, 0);
        lv_obj_set_style_bg_color(qr_card, lv_color_hex(0xFFFFFF), 0);
        lv_obj_set_style_bg_opa(qr_card, LV_OPA_COVER, 0);

#if LV_USE_QRCODE
        s_ui.qr_obj = lv_qrcode_create(qr_card);
        lv_qrcode_set_size(s_ui.qr_obj, POMO_QR_SIZE);
        lv_qrcode_set_dark_color(s_ui.qr_obj, lv_color_hex(COL_BG));
        lv_qrcode_set_light_color(s_ui.qr_obj, lv_color_hex(0xFFFFFF));
        lv_qrcode_set_quiet_zone(s_ui.qr_obj, false);
        lv_obj_center(s_ui.qr_obj);
#else
        s_ui.qr_fallback_lbl = lv_label_create(qr_card);
        lv_obj_set_style_text_font(s_ui.qr_fallback_lbl, pomo_font_body(), 0);
        lv_obj_set_style_text_color(s_ui.qr_fallback_lbl, lv_color_hex(COL_BG), 0);
        lv_label_set_text(s_ui.qr_fallback_lbl, "请使用 USB 导出");
        lv_obj_center(s_ui.qr_fallback_lbl);
#endif

        lv_obj_t *exp_lbl = NULL;
        lv_obj_t *exp_btn = make_pill_btn(scr, 20, 239, 200, 35,
                                          "确定：USB 导出 CSV/JSON", &exp_lbl);
        style_pill_btn_selected(exp_btn, exp_lbl, true, COL_LONG_BREAK);
    } else {
        s_ui.stat_period_lbl = lv_label_create(scr);
        lv_obj_set_pos(s_ui.stat_period_lbl, 20, 76);
        lv_obj_set_width(s_ui.stat_period_lbl, 200);
        lv_obj_set_style_text_font(s_ui.stat_period_lbl, pomo_font_body(), 0);
        lv_obj_set_style_text_color(s_ui.stat_period_lbl, lv_color_hex(COL_MUTED), 0);
        lv_obj_set_style_text_align(s_ui.stat_period_lbl, LV_TEXT_ALIGN_CENTER, 0);

        for (int i = 0; i < 2; ++i) {
            lv_obj_t *card = lv_obj_create(scr);
            style_plain(card);
            lv_obj_set_pos(card, 20 + i * 104, 96);
            lv_obj_set_size(card, 96, 50);
            lv_obj_set_style_radius(card, 10, 0);
            lv_obj_set_style_bg_color(card, lv_color_hex(COL_CARD), 0);
            lv_obj_set_style_bg_opa(card, LV_OPA_COVER, 0);
            lv_obj_set_style_border_width(card, 1, 0);
            lv_obj_set_style_border_color(card, lv_color_hex(COL_BORDER), 0);

            s_ui.stat_metric_titles[i] = lv_label_create(card);
            lv_obj_set_style_text_font(s_ui.stat_metric_titles[i], pomo_font_body(), 0);
            lv_obj_set_style_text_color(s_ui.stat_metric_titles[i], lv_color_hex(COL_MUTED), 0);
            lv_obj_align(s_ui.stat_metric_titles[i], LV_ALIGN_TOP_MID, 0, 6);

            s_ui.stat_metric_vals[i] = lv_label_create(card);
            lv_obj_set_width(s_ui.stat_metric_vals[i], 88);
            lv_obj_set_style_text_font(s_ui.stat_metric_vals[i], pomo_font_body(), 0);
            lv_obj_set_style_text_color(s_ui.stat_metric_vals[i], lv_color_hex(COL_TEXT), 0);
            lv_obj_set_style_text_align(s_ui.stat_metric_vals[i], LV_TEXT_ALIGN_CENTER, 0);
            lv_obj_align(s_ui.stat_metric_vals[i], LV_ALIGN_BOTTOM_MID, 0, -6);
        }

        lv_obj_t *chart = lv_obj_create(scr);
        style_plain(chart);
        lv_obj_set_pos(chart, POMO_CHART_CARD_X, POMO_CHART_CARD_Y);
        lv_obj_set_size(chart, POMO_CHART_CARD_W, POMO_CHART_CARD_H);
        lv_obj_set_style_radius(chart, 12, 0);
        lv_obj_set_style_bg_color(chart, lv_color_hex(COL_CARD), 0);
        lv_obj_set_style_bg_opa(chart, LV_OPA_COVER, 0);
        lv_obj_set_style_border_width(chart, 1, 0);
        lv_obj_set_style_border_color(chart, lv_color_hex(COL_BORDER), 0);

        lv_obj_t *baseline = lv_obj_create(chart);
        style_plain(baseline);
        lv_obj_set_pos(baseline, 8, 61);
        lv_obj_set_size(baseline, 184, 1);
        lv_obj_set_style_bg_color(baseline, lv_color_hex(COL_BORDER), 0);
        lv_obj_set_style_bg_opa(baseline, LV_OPA_COVER, 0);

        const uint8_t nbars = (view->stats_tab == POMO_STATS_TAB_MONTH) ? 6U : 7U;
        const int slot_w = (nbars == 6U) ? 30 : 26;
        const int x0 = (POMO_CHART_CARD_W - (int)nbars * slot_w) / 2;
        const int bar_w = (nbars == 6U) ? 16 : 12;

        for (uint8_t i = 0; i < nbars; ++i) {
            const int sx = x0 + (int)i * slot_w;
            s_ui.chart_vals[i] = lv_label_create(chart);
            lv_obj_set_width(s_ui.chart_vals[i], slot_w);
            lv_obj_set_pos(s_ui.chart_vals[i], sx, 2);
            lv_obj_set_style_text_font(s_ui.chart_vals[i], pomo_font_body(), 0);
            lv_obj_set_style_text_color(s_ui.chart_vals[i], lv_color_hex(COL_MUTED), 0);
            lv_obj_set_style_text_align(s_ui.chart_vals[i], LV_TEXT_ALIGN_CENTER, 0);

            s_ui.chart_bars[i] = lv_obj_create(chart);
            style_plain(s_ui.chart_bars[i]);
            lv_obj_set_pos(s_ui.chart_bars[i], sx + (slot_w - bar_w) / 2, 59);
            lv_obj_set_size(s_ui.chart_bars[i], bar_w, 2);
            lv_obj_set_style_radius(s_ui.chart_bars[i], 3, 0);
            lv_obj_set_style_bg_color(s_ui.chart_bars[i], lv_color_hex(COL_FOCUS), 0);
            lv_obj_set_style_bg_opa(s_ui.chart_bars[i], LV_OPA_COVER, 0);

            s_ui.chart_xlbls[i] = lv_label_create(chart);
            lv_obj_set_width(s_ui.chart_xlbls[i], slot_w);
            lv_obj_set_pos(s_ui.chart_xlbls[i], sx, 64);
            lv_obj_set_style_text_font(s_ui.chart_xlbls[i], pomo_font_body(), 0);
            lv_obj_set_style_text_color(s_ui.chart_xlbls[i], lv_color_hex(COL_MUTED), 0);
            lv_obj_set_style_text_align(s_ui.chart_xlbls[i], LV_TEXT_ALIGN_CENTER, 0);
        }

        lv_obj_t *footer = lv_obj_create(scr);
        style_plain(footer);
        lv_obj_set_pos(footer, 20, 244);
        lv_obj_set_size(footer, 200, 30);
        lv_obj_set_style_radius(footer, 10, 0);
        lv_obj_set_style_bg_color(footer, lv_color_hex(COL_CARD), 0);
        lv_obj_set_style_bg_opa(footer, LV_OPA_COVER, 0);
        lv_obj_set_style_border_width(footer, 1, 0);
        lv_obj_set_style_border_color(footer, lv_color_hex(COL_BORDER), 0);

        s_ui.stat_footer_lbl = lv_label_create(footer);
        lv_obj_set_width(s_ui.stat_footer_lbl, 188);
        lv_obj_set_style_text_font(s_ui.stat_footer_lbl, pomo_font_body(), 0);
        lv_obj_set_style_text_color(s_ui.stat_footer_lbl, lv_color_hex(COL_LONG_BREAK), 0);
        lv_obj_set_style_text_align(s_ui.stat_footer_lbl, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_center(s_ui.stat_footer_lbl);
    }

    build_hint_and_toast(scr);
}

static void render_bar_series(uint8_t count, const uint32_t *values,
                              const char *const *xlbls, uint8_t highlight_idx,
                              uint32_t active_col) {
    uint32_t max_val = 0;
    for (uint8_t i = 0; i < count; ++i) {
        if (values[i] > max_val) max_val = values[i];
    }
    const int max_h = 38;
    const int base_y = 60;
    for (uint8_t i = 0; i < count; ++i) {
        const uint32_t v = values[i];
        int h = 0;
        if (v > 0 && max_val > 0) {
            h = (int)((v * (uint32_t)max_h + max_val - 1U) / max_val);
            if (h < 4) h = 4;
            if (h > max_h) h = max_h;
        } else {
            h = 2;
        }
        lv_obj_set_height(s_ui.chart_bars[i], h);
        lv_obj_set_y(s_ui.chart_bars[i], base_y - h);
        const uint32_t col = (v == 0) ? COL_TRACK
                                      : (i == highlight_idx ? active_col : 0x5B516E);
        lv_obj_set_style_bg_color(s_ui.chart_bars[i], lv_color_hex(col), 0);

        if (v > 0) {
            char vbuf[12];
            snprintf(vbuf, sizeof(vbuf), "%lu", (unsigned long)v);
            lv_label_set_text(s_ui.chart_vals[i], vbuf);
        } else {
            lv_label_set_text(s_ui.chart_vals[i], "");
        }
        lv_label_set_text(s_ui.chart_xlbls[i], xlbls[i]);
        lv_obj_set_style_text_color(
            s_ui.chart_xlbls[i],
            lv_color_hex(i == highlight_idx ? COL_TEXT : COL_MUTED), 0);
    }
}

static void update_stats_screen(const pomo_ui_view_t *view) {
    const pomo_model_t *m = view->model;
    const bool is_export = (view->stats_tab == POMO_STATS_TAB_EXPORT);
    const char *hint = is_export ? "扫码得摘要 · 长按返回"
                                 : "上下切页 · 导出 · 长按返回";
    update_shared_chrome(view, "专注统计", COL_FOCUS, hint);

    for (uint8_t i = 0; i < POMO_STATS_TAB_COUNT; ++i) {
        const uint32_t tab_col = (i == POMO_STATS_TAB_EXPORT) ? COL_LONG_BREAK
                               : (i == POMO_STATS_TAB_WEEK)   ? COL_SHORT_BREAK
                                                              : COL_FOCUS;
        style_pill_btn_selected(s_ui.tab_btns[i], s_ui.tab_lbls[i],
                                i == view->stats_tab, tab_col);
    }

    if (is_export) {
#if LV_USE_QRCODE
        char qr_csv[POMO_EXPORT_QR_MAX_BYTES + 1U];
        const size_t n = pomo_export_qr_csv(m, qr_csv, sizeof(qr_csv));
        if (n > 0 && strcmp(s_ui.last_qr_csv, qr_csv) != 0) {
            (void)lv_qrcode_update(s_ui.qr_obj, qr_csv, (uint32_t)n);
            strncpy(s_ui.last_qr_csv, qr_csv, sizeof(s_ui.last_qr_csv) - 1U);
            s_ui.last_qr_csv[sizeof(s_ui.last_qr_csv) - 1U] = '\0';
        }
#endif
        return;
    }

    char buf[48];
    char dur[24];
    const pomo_date_t today = pomo_epoch_day_to_date(m->today_epoch_day);

    if (view->stats_tab == POMO_STATS_TAB_DAY) {
        pomo_day_summary_t ds;
        pomo_model_get_day_summary(m, &ds);
        snprintf(buf, sizeof(buf), "%04u-%02u-%02u · %s",
                 (unsigned)today.year, (unsigned)today.month, (unsigned)today.day,
                 pomo_weekday_full(pomo_epoch_day_weekday(m->today_epoch_day)));
        lv_label_set_text(s_ui.stat_period_lbl, buf);

        lv_label_set_text(s_ui.stat_metric_titles[0], "今日番茄");
        snprintf(buf, sizeof(buf), "%lu 个", (unsigned long)ds.today_pomo);
        lv_label_set_text(s_ui.stat_metric_vals[0], buf);

        lv_label_set_text(s_ui.stat_metric_titles[1], "专注时长");
        pomo_fmt_focus_duration(ds.today_min, dur, sizeof(dur));
        lv_label_set_text(s_ui.stat_metric_vals[1], dur);

        char xbuf[7][8];
        const char *xptrs[7];
        for (int i = 0; i < 7; ++i) {
            const pomo_date_t d = pomo_epoch_day_to_date(ds.day_keys[i]);
            snprintf(xbuf[i], sizeof(xbuf[i]), "%u", (unsigned)d.day);
            xptrs[i] = xbuf[i];
        }
        render_bar_series(7, ds.bar_pomo, xptrs, 6, COL_FOCUS);

        snprintf(buf, sizeof(buf), "累计 %lu 个 · 连击 %lu 轮",
                 (unsigned long)m->stats.total_pomodoros,
                 (unsigned long)m->stats.current_streak);
        lv_label_set_text(s_ui.stat_footer_lbl, buf);
    } else if (view->stats_tab == POMO_STATS_TAB_WEEK) {
        pomo_week_summary_t ws;
        pomo_model_get_week_summary(m, &ws);
        const pomo_date_t mon = pomo_epoch_day_to_date(ws.monday_epoch_day);
        const pomo_date_t sun = pomo_epoch_day_to_date((uint16_t)(ws.monday_epoch_day + 6U));
        snprintf(buf, sizeof(buf), "本周 %02u/%02u - %02u/%02u",
                 (unsigned)mon.month, (unsigned)mon.day,
                 (unsigned)sun.month, (unsigned)sun.day);
        lv_label_set_text(s_ui.stat_period_lbl, buf);

        lv_label_set_text(s_ui.stat_metric_titles[0], "本周番茄");
        snprintf(buf, sizeof(buf), "%lu 个", (unsigned long)ws.pomodoros);
        lv_label_set_text(s_ui.stat_metric_vals[0], buf);

        lv_label_set_text(s_ui.stat_metric_titles[1], "专注时长");
        pomo_fmt_focus_duration(ws.focus_min, dur, sizeof(dur));
        lv_label_set_text(s_ui.stat_metric_vals[1], dur);

        const char *xptrs[7];
        for (uint8_t i = 0; i < 7U; ++i) {
            xptrs[i] = pomo_weekday_short(i);
        }
        render_bar_series(7, ws.bar_pomo, xptrs,
                          pomo_epoch_day_weekday(m->today_epoch_day),
                          COL_SHORT_BREAK);

        snprintf(buf, sizeof(buf), "活跃 %u 天 · 最长 %lu 轮",
                 (unsigned)ws.active_days, (unsigned long)m->stats.best_streak);
        lv_label_set_text(s_ui.stat_footer_lbl, buf);
    } else {
        pomo_month_summary_t ms;
        pomo_model_get_month_summary(m, &ms);
        snprintf(buf, sizeof(buf), "%04u 年 %u 月",
                 (unsigned)ms.year, (unsigned)ms.month);
        lv_label_set_text(s_ui.stat_period_lbl, buf);

        lv_label_set_text(s_ui.stat_metric_titles[0], "本月番茄");
        snprintf(buf, sizeof(buf), "%lu 个", (unsigned long)ms.pomodoros);
        lv_label_set_text(s_ui.stat_metric_vals[0], buf);

        lv_label_set_text(s_ui.stat_metric_titles[1], "专注时长");
        pomo_fmt_focus_duration(ms.focus_min, dur, sizeof(dur));
        lv_label_set_text(s_ui.stat_metric_vals[1], dur);

        char xbuf[6][8];
        const char *xptrs[6];
        for (int i = 0; i < 6; ++i) {
            snprintf(xbuf[i], sizeof(xbuf[i]), "%u", (unsigned)ms.bar_months[i]);
            xptrs[i] = xbuf[i];
        }
        render_bar_series(6, ms.bar_pomo, xptrs, 5, COL_LONG_BREAK);

        snprintf(buf, sizeof(buf), "活跃 %u 天 · 累计 %lu 个",
                 (unsigned)ms.active_days,
                 (unsigned long)m->stats.total_pomodoros);
        lv_label_set_text(s_ui.stat_footer_lbl, buf);
    }
}

static void build_settings_screen(const pomo_ui_view_t *view) {
    lv_obj_t *scr = make_screen_base();
    s_ui.scr = scr;
    s_ui.screen_kind = POMO_SCREEN_SETTINGS;

    build_top_bar(scr, "专注设置", COL_FOCUS);

    for (uint8_t r = 0; r < POMO_SETTINGS_VISIBLE; ++r) {
        const int y = POMO_SETTINGS_ROW_Y0 +
                      (int)r * (POMO_SETTINGS_ROW_H + POMO_SETTINGS_ROW_GAP);
        lv_obj_t *row = lv_obj_create(scr);
        style_plain(row);
        lv_obj_set_pos(row, POMO_SETTINGS_ROW_X, y);
        lv_obj_set_size(row, POMO_SETTINGS_ROW_W, POMO_SETTINGS_ROW_H);
        lv_obj_set_style_radius(row, 12, 0);
        lv_obj_set_style_bg_color(row, lv_color_hex(COL_CARD), 0);
        lv_obj_set_style_bg_opa(row, LV_OPA_COVER, 0);
        lv_obj_set_style_border_width(row, 1, 0);
        lv_obj_set_style_border_color(row, lv_color_hex(COL_BORDER), 0);
        s_ui.set_rows[r] = row;

        s_ui.set_name_lbls[r] = lv_label_create(row);
        lv_obj_set_style_text_font(s_ui.set_name_lbls[r], pomo_font_body(), 0);
        lv_obj_set_style_text_color(s_ui.set_name_lbls[r], lv_color_hex(COL_TEXT), 0);
        lv_obj_align(s_ui.set_name_lbls[r], LV_ALIGN_LEFT_MID, 12, 0);

        s_ui.set_val_lbls[r] = lv_label_create(row);
        lv_obj_set_width(s_ui.set_val_lbls[r], 96);
        lv_obj_set_style_text_font(s_ui.set_val_lbls[r], pomo_font_body(), 0);
        lv_obj_set_style_text_color(s_ui.set_val_lbls[r], lv_color_hex(COL_MUTED), 0);
        lv_obj_set_style_text_align(s_ui.set_val_lbls[r], LV_TEXT_ALIGN_RIGHT, 0);
        lv_obj_align(s_ui.set_val_lbls[r], LV_ALIGN_RIGHT_MID, -12, 0);
    }

    const int dots_y0 = 96;
    for (uint8_t i = 0; i < POMO_SETTING_COUNT; ++i) {
        s_ui.set_dots[i] = lv_obj_create(scr);
        style_plain(s_ui.set_dots[i]);
        lv_obj_set_pos(s_ui.set_dots[i], 220, dots_y0 + (int)i * 10);
        lv_obj_set_size(s_ui.set_dots[i], 4, 4);
        lv_obj_set_style_radius(s_ui.set_dots[i], LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_color(s_ui.set_dots[i], lv_color_hex(COL_TRACK), 0);
        lv_obj_set_style_bg_opa(s_ui.set_dots[i], LV_OPA_COVER, 0);
    }

    build_hint_and_toast(scr);
    (void)view;
}

static void update_settings_screen(const pomo_ui_view_t *view) {
    update_shared_chrome(view, "专注设置", COL_FOCUS, "上下选 · 确定切换 · 长按返回");

    const uint8_t start = pomo_layout_window_start(
        view->settings_selected, POMO_SETTING_COUNT, POMO_SETTINGS_VISIBLE);

    for (uint8_t r = 0; r < POMO_SETTINGS_VISIBLE; ++r) {
        const uint8_t idx = (uint8_t)(start + r);
        const bool selected = (idx == view->settings_selected);
        char vbuf[24];
        pomo_fmt_setting_value(view->model, (pomo_setting_id_t)idx,
                               view->motion_hw_present,
                               view->settings_reset_armed,
                               vbuf, sizeof(vbuf));
        lv_label_set_text(s_ui.set_name_lbls[r],
                          pomo_setting_label((pomo_setting_id_t)idx));
        lv_label_set_text(s_ui.set_val_lbls[r], vbuf);

        const uint32_t hl = (idx == POMO_SETTING_RESET_STATS &&
                             view->settings_reset_armed)
                                ? COL_DANGER
                                : COL_FOCUS;
        lv_obj_set_style_bg_color(
            s_ui.set_rows[r],
            lv_color_hex(selected ? COL_CARD_ACTIVE : COL_CARD), 0);
        lv_obj_set_style_border_color(
            s_ui.set_rows[r],
            lv_color_hex(selected ? hl : COL_BORDER), 0);
        lv_obj_set_style_text_color(
            s_ui.set_val_lbls[r],
            lv_color_hex(selected ? hl : COL_MUTED), 0);
    }

    for (uint8_t i = 0; i < POMO_SETTING_COUNT; ++i) {
        lv_obj_set_style_bg_color(
            s_ui.set_dots[i],
            lv_color_hex(i == view->settings_selected ? COL_FOCUS : COL_TRACK),
            0);
    }
}

static void build_date_screen(const pomo_ui_view_t *view) {
    lv_obj_t *scr = make_screen_base();
    s_ui.scr = scr;
    s_ui.screen_kind = POMO_SCREEN_DATE;

    build_top_bar(scr, "日期设置", COL_LONG_BREAK);

    lv_obj_t *card = lv_obj_create(scr);
    style_plain(card);
    lv_obj_set_pos(card, 20, 58);
    lv_obj_set_size(card, 200, 198);
    lv_obj_set_style_radius(card, 14, 0);
    lv_obj_set_style_bg_color(card, lv_color_hex(COL_CARD), 0);
    lv_obj_set_style_bg_opa(card, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(card, 1, 0);
    lv_obj_set_style_border_color(card, lv_color_hex(COL_BORDER), 0);

    s_ui.date_preview_lbl = lv_label_create(card);
    lv_obj_set_width(s_ui.date_preview_lbl, 180);
    lv_obj_set_style_text_font(s_ui.date_preview_lbl, pomo_font_title(), 0);
    lv_obj_set_style_text_color(s_ui.date_preview_lbl, lv_color_hex(COL_TEXT), 0);
    lv_obj_set_style_text_align(s_ui.date_preview_lbl, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(s_ui.date_preview_lbl, LV_ALIGN_TOP_MID, 0, 16);

    s_ui.date_weekday_lbl = lv_label_create(card);
    lv_obj_set_width(s_ui.date_weekday_lbl, 180);
    lv_obj_set_style_text_font(s_ui.date_weekday_lbl, pomo_font_body(), 0);
    lv_obj_set_style_text_color(s_ui.date_weekday_lbl, lv_color_hex(COL_MUTED), 0);
    lv_obj_set_style_text_align(s_ui.date_weekday_lbl, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(s_ui.date_weekday_lbl, LV_ALIGN_TOP_MID, 0, 46);

    const char *fnames[3] = { "年", "月", "日" };
    for (int i = 0; i < 3; ++i) {
        lv_obj_t *flbl = lv_label_create(card);
        lv_obj_set_width(flbl, 56);
        lv_obj_set_pos(flbl, 10 + i * 62, 68);
        lv_obj_set_style_text_font(flbl, pomo_font_body(), 0);
        lv_obj_set_style_text_color(flbl, lv_color_hex(COL_MUTED), 0);
        lv_obj_set_style_text_align(flbl, LV_TEXT_ALIGN_CENTER, 0);
        lv_label_set_text(flbl, fnames[i]);

        s_ui.date_fields[i] = make_pill_btn(card, 10 + i * 62, 88, 56, 38, "",
                                            &s_ui.date_field_lbls[i]);
    }

    s_ui.date_save_btn = make_pill_btn(card, 24, 142, 152, 38, "保存并返回",
                                       &s_ui.date_save_lbl);

    build_hint_and_toast(scr);
    (void)view;
}

static void update_date_screen(const pomo_ui_view_t *view) {
    update_shared_chrome(view, "日期设置", COL_LONG_BREAK,
                         "上下改值 · 下一项 · 长按保存");

    char dbuf[20];
    pomo_fmt_date(view->edit_date, dbuf, sizeof(dbuf));
    lv_label_set_text(s_ui.date_preview_lbl, dbuf);
    const uint16_t ed = pomo_date_to_epoch_day(view->edit_date);
    lv_label_set_text(s_ui.date_weekday_lbl,
                      pomo_weekday_full(pomo_epoch_day_weekday(ed)));

    snprintf(dbuf, sizeof(dbuf), "%04u", (unsigned)view->edit_date.year);
    lv_label_set_text(s_ui.date_field_lbls[0], dbuf);
    snprintf(dbuf, sizeof(dbuf), "%02u", (unsigned)view->edit_date.month);
    lv_label_set_text(s_ui.date_field_lbls[1], dbuf);
    snprintf(dbuf, sizeof(dbuf), "%02u", (unsigned)view->edit_date.day);
    lv_label_set_text(s_ui.date_field_lbls[2], dbuf);

    for (uint8_t i = 0; i < 3U; ++i) {
        style_pill_btn_selected(s_ui.date_fields[i], s_ui.date_field_lbls[i],
                                view->date_field == i, COL_LONG_BREAK);
    }
    style_pill_btn_selected(s_ui.date_save_btn, s_ui.date_save_lbl,
                            view->date_field == 3U, COL_SHORT_BREAK);
}

void pomo_ui_render(const pomo_ui_view_t *view) {
    if (!view || !view->model) return;

    const bool want_qt = wants_timer_with_quote(view->model);
    const bool rebuild =
        (s_ui.scr == NULL) ||
        (s_ui.screen_kind != view->screen) ||
        (view->screen == POMO_SCREEN_TIMER &&
         s_ui.timer_with_quote_built != want_qt) ||
        (view->screen == POMO_SCREEN_STATS &&
         s_ui.stats_tab_built != view->stats_tab);

    if (rebuild) {
        lv_obj_t *old_scr = s_ui.scr;
        memset(&s_ui, 0, sizeof(s_ui));

        switch (view->screen) {
            case POMO_SCREEN_TIMER:
                if (want_qt) {
                    build_timer_quote_screen(view);
                } else {
                    build_timer_ring_screen(view);
                }
                break;
            case POMO_SCREEN_CONFIRM:
                build_confirm_screen(view);
                break;
            case POMO_SCREEN_COMPLETE:
                build_complete_screen(view);
                break;
            case POMO_SCREEN_STATS:
                build_stats_screen(view);
                break;
            case POMO_SCREEN_SETTINGS:
                build_settings_screen(view);
                break;
            case POMO_SCREEN_DATE:
                build_date_screen(view);
                break;
        }
        /* Load new screen before deleting old screen to avoid dangling active ptr. */
        lv_screen_load(s_ui.scr);
        if (old_scr) {
            lv_obj_delete(old_scr);
        }
    }

    switch (view->screen) {
        case POMO_SCREEN_TIMER:
            update_timer_screen(view);
            break;
        case POMO_SCREEN_CONFIRM:
            update_confirm_screen(view);
            break;
        case POMO_SCREEN_COMPLETE:
            update_complete_screen(view);
            break;
        case POMO_SCREEN_STATS:
            update_stats_screen(view);
            break;
        case POMO_SCREEN_SETTINGS:
            update_settings_screen(view);
            break;
        case POMO_SCREEN_DATE:
            update_date_screen(view);
            break;
    }
}

void pomo_ui_destroy(void) {
    if (s_ui.scr) {
        lv_obj_delete(s_ui.scr);
    }
    memset(&s_ui, 0, sizeof(s_ui));
}
