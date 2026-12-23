// tests/test_pomo_quotes.c
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "pomo_quotes.h"

static bool is_close_punct(uint32_t cp) {
    return cp == 0xFF0C || cp == 0x3002 || cp == 0xFF01 || cp == 0xFF1F ||
           cp == 0x3001 || cp == 0xFF1A || cp == 0xFF1B || cp == 0x201D ||
           cp == 0xFF09;
}

static bool is_open_punct(uint32_t cp) {
    return cp == 0x201C || cp == 0xFF08;
}

static size_t decode_line(const char *s, size_t len, uint32_t *out, size_t max_out) {
    size_t n = 0;
    size_t i = 0;
    while (i < len && n < max_out) {
        const uint8_t b = (uint8_t)s[i];
        uint32_t cp = 0;
        if ((b & 0x80U) == 0) {
            cp = b;
            i += 1;
        } else if ((b & 0xE0U) == 0xC0U) {
            assert(i + 1 < len);
            cp = ((uint32_t)(b & 0x1FU) << 6) | (uint32_t)((uint8_t)s[i + 1] & 0x3FU);
            i += 2;
        } else if ((b & 0xF0U) == 0xE0U) {
            assert(i + 2 < len);
            cp = ((uint32_t)(b & 0x0FU) << 12) |
                 ((uint32_t)((uint8_t)s[i + 1] & 0x3FU) << 6) |
                 (uint32_t)((uint8_t)s[i + 2] & 0x3FU);
            i += 3;
        } else {
            assert(false);
        }
        out[n++] = cp;
    }
    return n;
}

int main(void) {
    assert(POMO_QUOTE_COUNT == 18U);
    assert(pomo_quote_get(0) == pomo_quote_get(POMO_QUOTE_COUNT));

    for (uint8_t i = 0; i < POMO_QUOTE_COUNT; ++i) {
        const char *raw = pomo_quote_get(i);
        assert(raw && raw[0] != '\0');

        char wrapped[320];
        const uint8_t lines = pomo_quote_wrap(i, POMO_QUOTE_MAX_COLS,
                                              wrapped, sizeof(wrapped));
        assert(lines >= 1U && lines <= POMO_QUOTE_MAX_LINES);

        /* Verify round-trip text equality when stripping newlines. */
        char rejoined[320];
        size_t rpos = 0;
        for (size_t k = 0; wrapped[k] != '\0'; ++k) {
            if (wrapped[k] != '\n') {
                rejoined[rpos++] = wrapped[k];
            }
        }
        rejoined[rpos] = '\0';
        assert(strcmp(rejoined, raw) == 0);

        /* Check per-line width and Kinsoku rules. */
        const char *p = wrapped;
        uint8_t seen_lines = 0;
        while (*p != '\0') {
            const char *nl = strchr(p, '\n');
            const size_t len = nl ? (size_t)(nl - p) : strlen(p);
            uint32_t cps[32];
            const size_t cnt = decode_line(p, len, cps, 32);
            assert(cnt >= 1U && cnt <= POMO_QUOTE_MAX_COLS);
            assert(!is_close_punct(cps[0]));
            assert(!is_open_punct(cps[cnt - 1U]));
            ++seen_lines;
            if (!nl) break;
            p = nl + 1;
        }
        assert(seen_lines == lines);
    }

    puts("test_pomo_quotes: PASS");
    return 0;
}
