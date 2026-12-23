// main/pomo_quotes.h
// Built-in Mao Zedong quotes with UTF-8 Kinsoku line wrapping.
// Pure C11, zero ESP-IDF or LVGL dependencies.
#pragma once

#include <stddef.h>
#include <stdint.h>

#define POMO_QUOTE_COUNT     18U
#define POMO_QUOTE_MAX_COLS  12U
#define POMO_QUOTE_MAX_LINES 6U

/* Returns the verbatim UTF-8 quote string for index % POMO_QUOTE_COUNT. */
const char *pomo_quote_get(uint8_t index);

/* Wraps quote at index into at most max_cols codepoints per line using
 * Kinsoku rules (no leading closing punctuation, no trailing opening quotes).
 * Returns the number of resulting lines (0 on invalid output buffer). */
uint8_t pomo_quote_wrap(uint8_t index, uint8_t max_cols, char *out, size_t out_len);
