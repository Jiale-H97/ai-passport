// main/pomo_fonts.c
#include "pomo_fonts.h"

LV_FONT_DECLARE(pomo_font_cjk_14);
LV_FONT_DECLARE(pomo_font_cjk_18);
LV_FONT_DECLARE(pomo_font_digits_48);

static lv_font_t s_font_body;
static lv_font_t s_font_title;
static lv_font_t s_font_timer;
static bool s_initialized;

void pomo_fonts_init(void) {
    if (s_initialized) return;
    s_font_body = pomo_font_cjk_14;
    s_font_body.fallback = &lv_font_montserrat_14;

    s_font_title = pomo_font_cjk_18;
    s_font_title.fallback = &lv_font_montserrat_20;

    s_font_timer = pomo_font_digits_48;
    s_font_timer.fallback = NULL;

    s_initialized = true;
}

const lv_font_t *pomo_font_body(void) {
    return s_initialized ? &s_font_body : &lv_font_montserrat_14;
}

const lv_font_t *pomo_font_title(void) {
    return s_initialized ? &s_font_title : &lv_font_montserrat_20;
}

const lv_font_t *pomo_font_timer(void) {
    return s_initialized ? &s_font_timer : &lv_font_montserrat_20;
}

bool pomo_font_has_glyph(const lv_font_t *font, uint32_t codepoint) {
    if (!font) return false;
    lv_font_glyph_dsc_t glyph = { 0 };
    return lv_font_get_glyph_dsc(font, &glyph, codepoint, 0) &&
           !glyph.is_placeholder;
}
