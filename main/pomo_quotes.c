// main/pomo_quotes.c
#include "pomo_quotes.h"

#include <stdbool.h>
#include <string.h>

static const char *const k_quotes[POMO_QUOTE_COUNT] = {
    "在战略上要藐视敌人，在战术上要重视敌人！",
    "凡是敌人反对的我们就要拥护，凡是敌人拥护的我们就要反对！",
    "与天奋斗其乐无穷！与地奋斗其乐无穷！与人奋斗其乐无穷！",
    "哪里有压迫，哪里就有反抗！",
    "下定决心，不怕牺牲，排除万难，去争取胜利！",
    "不管风吹浪打，胜似闲庭信步！",
    "前途是光明的，道路是曲折的。",
    "打得赢就打，打不赢就走。",
    "贪污浪费是极大的犯罪。",
    "文明其精神，野蛮其体魄！",
    "世界上没有无缘无故的爱，也没有无缘无故的恨。",
    "学习一定要学到底，学习的最大敌人是不到“底”。自己懂了一点，就以为满足了，不要再学习了，这满足就是我们学习运动的最大顽敌。",
    "在忙的中间，想一个法子，叫做“挤”，用“挤”来对付忙。好比开会的时候，人多得很，就要挤进去，才得有座位。",
    "看不懂也有一个办法，叫做“钻”，如木匠钻木头一样地“钻”进去。看不懂的东西我们不要怕，就用“钻”来对付。",
    "工作忙就要“挤”，看不懂就要“钻”，用这两个法子来对付它，学习是一定可以获胜的。",
    "情况是在不断地变化，要使自己的思想适应新的情况，就得学习。",
    "不要只是昂首望天。没有眼睛向下的兴趣和决心，是一辈子也不会真正懂得中国的事情的。",
    "我们走过了许多弯路。但是错误常常是正确的先导。",
};

const char *pomo_quote_get(uint8_t index) {
    return k_quotes[index % POMO_QUOTE_COUNT];
}

static bool is_close_punct(uint32_t cp) {
    return cp == 0xFF0C || /* ， */
           cp == 0x3002 || /* 。 */
           cp == 0xFF01 || /* ！ */
           cp == 0xFF1F || /* ？ */
           cp == 0x3001 || /* 、 */
           cp == 0xFF1A || /* ： */
           cp == 0xFF1B || /* ； */
           cp == 0x201D || /* ” */
           cp == 0xFF09;   /* ） */
}

static bool is_open_punct(uint32_t cp) {
    return cp == 0x201C || /* “ */
           cp == 0xFF08;   /* （ */
}

static size_t decode_utf8(const char *src, uint32_t *cps, size_t max_cps) {
    size_t n = 0;
    const uint8_t *p = (const uint8_t *)src;
    while (*p && n < max_cps) {
        uint32_t cp = 0;
        if ((*p & 0x80U) == 0) {
            cp = *p++;
        } else if ((*p & 0xE0U) == 0xC0U && (p[1] & 0xC0U) == 0x80U) {
            cp = ((uint32_t)(p[0] & 0x1FU) << 6) | (uint32_t)(p[1] & 0x3FU);
            p += 2;
        } else if ((*p & 0xF0U) == 0xE0U && (p[1] & 0xC0U) == 0x80U &&
                   (p[2] & 0xC0U) == 0x80U) {
            cp = ((uint32_t)(p[0] & 0x0FU) << 12) |
                 ((uint32_t)(p[1] & 0x3FU) << 6) |
                 (uint32_t)(p[2] & 0x3FU);
            p += 3;
        } else if ((*p & 0xF8U) == 0xF0U && (p[1] & 0xC0U) == 0x80U &&
                   (p[2] & 0xC0U) == 0x80U && (p[3] & 0xC0U) == 0x80U) {
            cp = ((uint32_t)(p[0] & 0x07U) << 18) |
                 ((uint32_t)(p[1] & 0x3FU) << 12) |
                 ((uint32_t)(p[2] & 0x3FU) << 6) |
                 (uint32_t)(p[3] & 0x3FU);
            p += 4;
        } else {
            p++;
            continue;
        }
        cps[n++] = cp;
    }
    return n;
}

static size_t encode_utf8(uint32_t cp, char *dst, size_t avail) {
    if (cp < 0x80U) {
        if (avail < 1U) return 0;
        dst[0] = (char)cp;
        return 1U;
    }
    if (cp < 0x800U) {
        if (avail < 2U) return 0;
        dst[0] = (char)(0xC0U | (cp >> 6));
        dst[1] = (char)(0x80U | (cp & 0x3FU));
        return 2U;
    }
    if (cp < 0x10000U) {
        if (avail < 3U) return 0;
        dst[0] = (char)(0xE0U | (cp >> 12));
        dst[1] = (char)(0x80U | ((cp >> 6) & 0x3FU));
        dst[2] = (char)(0x80U | (cp & 0x3FU));
        return 3U;
    }
    if (avail < 4U) return 0;
    dst[0] = (char)(0xF0U | (cp >> 18));
    dst[1] = (char)(0x80U | ((cp >> 12) & 0x3FU));
    dst[2] = (char)(0x80U | ((cp >> 6) & 0x3FU));
    dst[3] = (char)(0x80U | (cp & 0x3FU));
    return 4U;
}

uint8_t pomo_quote_wrap(uint8_t index, uint8_t max_cols, char *out, size_t out_len) {
    if (!out || out_len == 0 || max_cols == 0) return 0;
    out[0] = '\0';

    const char *src = pomo_quote_get(index);
    uint32_t cps[96];
    const size_t total = decode_utf8(src, cps, sizeof(cps) / sizeof(cps[0]));
    if (total == 0) return 0;

    size_t pos = 0;
    uint8_t col = 0;
    uint8_t lines = 1;

    for (size_t i = 0; i < total; ++i) {
        const uint32_t cp = cps[i];
        bool need_break = false;

        if (col > 0) {
            if (is_open_punct(cp)) {
                size_t close_tail = 0;
                size_t j = i + 2U;
                while (j < total && is_close_punct(cps[j])) {
                    ++close_tail;
                    ++j;
                }
                const size_t grp = 2U + close_tail;
                if (col + 2U > max_cols || (grp <= max_cols && col + grp > max_cols)) {
                    need_break = true;
                }
            } else if (!is_close_punct(cp)) {
                size_t close_tail = 0;
                size_t j = i + 1U;
                while (j < total && is_close_punct(cps[j])) {
                    ++close_tail;
                    ++j;
                }
                if (col + 1U + close_tail > max_cols) {
                    need_break = true;
                }
            } else if (col >= max_cols) {
                need_break = true;
            }
        }

        if (need_break) {
            if (pos + 1U >= out_len) break;
            out[pos++] = '\n';
            col = 0;
            ++lines;
        }

        const size_t written = encode_utf8(cp, out + pos, out_len - pos - 1U);
        if (written == 0) break;
        pos += written;
        ++col;
    }

    out[pos] = '\0';
    return lines;
}
