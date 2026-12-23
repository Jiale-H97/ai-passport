// main/pomo_fonts.h
// Generated Simplified Chinese subset fonts with Montserrat fallback descriptors.
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "lvgl.h"

void pomo_fonts_init(void);
const lv_font_t *pomo_font_body(void);   /* 14 px Noto Sans CJK SC Regular + M14 fallback */
const lv_font_t *pomo_font_title(void);  /* 18 px Noto Sans CJK SC Bold + M20 fallback */
const lv_font_t *pomo_font_timer(void);  /* 48 px digits + ':' */
bool pomo_font_has_glyph(const lv_font_t *font, uint32_t codepoint);
