// main/pomo_export.c
#include "pomo_export.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>

static void emit(pomo_export_sink_t sink, void *user, const char *text) {
    if (sink && text) {
        sink(text, user);
    }
}

size_t pomo_export_qr_csv(const pomo_model_t *model, char *buf, size_t len) {
    if (!model || !buf || len == 0U) return 0U;
    const size_t cap = len < (POMO_EXPORT_QR_MAX_BYTES + 1U)
                           ? len
                           : (POMO_EXPORT_QR_MAX_BYTES + 1U);

    pomo_day_summary_t ds;
    pomo_week_summary_t ws;
    pomo_month_summary_t ms;
    pomo_model_get_day_summary(model, &ds);
    pomo_model_get_week_summary(model, &ws);
    pomo_model_get_month_summary(model, &ms);

    const pomo_date_t today = pomo_epoch_day_to_date(model->today_epoch_day);
    const pomo_date_t mon = pomo_epoch_day_to_date(ws.monday_epoch_day);
    const pomo_date_t sun = pomo_epoch_day_to_date((uint16_t)(ws.monday_epoch_day + 6U));

    int n = snprintf(
        buf, cap,
        "type,key,pomo,min\n"
        "day,%04u-%02u-%02u,%lu,%lu\n"
        "week,%02u/%02u-%02u/%02u,%lu,%lu\n"
        "month,%04u-%02u,%lu,%lu\n"
        "all,total,%lu,%lu\n"
        "7d,pomo,%lu|%lu|%lu|%lu|%lu|%lu|%lu",
        (unsigned)today.year, (unsigned)today.month, (unsigned)today.day,
        (unsigned long)ds.today_pomo, (unsigned long)ds.today_min,
        (unsigned)mon.month, (unsigned)mon.day,
        (unsigned)sun.month, (unsigned)sun.day,
        (unsigned long)ws.pomodoros, (unsigned long)ws.focus_min,
        (unsigned)ms.year, (unsigned)ms.month,
        (unsigned long)ms.pomodoros, (unsigned long)ms.focus_min,
        (unsigned long)model->stats.total_pomodoros,
        (unsigned long)model->stats.total_focus_min,
        (unsigned long)ds.bar_pomo[0], (unsigned long)ds.bar_pomo[1],
        (unsigned long)ds.bar_pomo[2], (unsigned long)ds.bar_pomo[3],
        (unsigned long)ds.bar_pomo[4], (unsigned long)ds.bar_pomo[5],
        (unsigned long)ds.bar_pomo[6]);
    if (n < 0) {
        buf[0] = '\0';
        return 0U;
    }
    if ((size_t)n >= cap) {
        /* Fallback compact format without 7d series so payload always fits QR budget. */
        n = snprintf(
            buf, cap,
            "type,key,pomo,min\n"
            "d,%04u%02u%02u,%lu,%lu\n"
            "w,%02u%02u,%lu,%lu\n"
            "m,%04u%02u,%lu,%lu\n"
            "all,t,%lu,%lu",
            (unsigned)today.year, (unsigned)today.month, (unsigned)today.day,
            (unsigned long)ds.today_pomo, (unsigned long)ds.today_min,
            (unsigned)mon.month, (unsigned)mon.day,
            (unsigned long)ws.pomodoros, (unsigned long)ws.focus_min,
            (unsigned)ms.year, (unsigned)ms.month,
            (unsigned long)ms.pomodoros, (unsigned long)ms.focus_min,
            (unsigned long)model->stats.total_pomodoros,
            (unsigned long)model->stats.total_focus_min);
        if (n < 0) {
            buf[0] = '\0';
            return 0U;
        }
        if ((size_t)n >= cap) {
            buf[cap - 1U] = '\0';
            return cap - 1U;
        }
    }
    return (size_t)n;
}

void pomo_export_stream_all(const pomo_model_t *model,
                            pomo_export_sink_t sink, void *user) {
    if (!model || !sink) return;

    pomo_day_summary_t ds;
    pomo_week_summary_t ws;
    pomo_month_summary_t ms;
    pomo_model_get_day_summary(model, &ds);
    pomo_model_get_week_summary(model, &ws);
    pomo_model_get_month_summary(model, &ms);

    const pomo_date_t today = pomo_epoch_day_to_date(model->today_epoch_day);
    const pomo_date_t mon = pomo_epoch_day_to_date(ws.monday_epoch_day);
    const pomo_date_t sun = pomo_epoch_day_to_date((uint16_t)(ws.monday_epoch_day + 6U));
    char line[256];

    /* 1. CSV Block */
    emit(sink, user, "--- POMODORO_EXPORT_CSV_BEGIN ---\n");
    emit(sink, user, "section,key,pomodoros,focus_min,extra\n");

    snprintf(line, sizeof(line), "summary_day,%04u-%02u-%02u,%lu,%lu,today\n",
             (unsigned)today.year, (unsigned)today.month, (unsigned)today.day,
             (unsigned long)ds.today_pomo, (unsigned long)ds.today_min);
    emit(sink, user, line);

    snprintf(line, sizeof(line),
             "summary_week,%04u-%02u-%02u_%04u-%02u-%02u,%lu,%lu,active_days=%u\n",
             (unsigned)mon.year, (unsigned)mon.month, (unsigned)mon.day,
             (unsigned)sun.year, (unsigned)sun.month, (unsigned)sun.day,
             (unsigned long)ws.pomodoros, (unsigned long)ws.focus_min,
             (unsigned)ws.active_days);
    emit(sink, user, line);

    snprintf(line, sizeof(line),
             "summary_month,%04u-%02u,%lu,%lu,active_days=%u\n",
             (unsigned)ms.year, (unsigned)ms.month,
             (unsigned long)ms.pomodoros, (unsigned long)ms.focus_min,
             (unsigned)ms.active_days);
    emit(sink, user, line);

    snprintf(line, sizeof(line),
             "summary_total,all,%lu,%lu,streak=%lu;best=%lu\n",
             (unsigned long)model->stats.total_pomodoros,
             (unsigned long)model->stats.total_focus_min,
             (unsigned long)model->stats.current_streak,
             (unsigned long)model->stats.best_streak);
    emit(sink, user, line);

    for (uint8_t i = 0; i < model->day_count; ++i) {
        const pomo_date_t d = pomo_epoch_day_to_date(model->days[i].epoch_day);
        snprintf(line, sizeof(line), "daily,%04u-%02u-%02u,%u,%u,\n",
                 (unsigned)d.year, (unsigned)d.month, (unsigned)d.day,
                 (unsigned)model->days[i].pomodoros,
                 (unsigned)model->days[i].focus_min);
        emit(sink, user, line);
    }

    for (uint8_t i = 0; i < model->month_count; ++i) {
        const uint16_t year = (uint16_t)(POMO_EPOCH_YEAR + model->months[i].month_id / 12U);
        const uint8_t month = (uint8_t)((model->months[i].month_id % 12U) + 1U);
        snprintf(line, sizeof(line), "monthly,%04u-%02u,%u,%lu,\n",
                 (unsigned)year, (unsigned)month,
                 (unsigned)model->months[i].pomodoros,
                 (unsigned long)model->months[i].focus_min);
        emit(sink, user, line);
    }
    emit(sink, user, "--- POMODORO_EXPORT_CSV_END ---\n");

    /* 2. JSON Block */
    emit(sink, user, "--- POMODORO_EXPORT_JSON_BEGIN ---\n");
    snprintf(line, sizeof(line),
             "{\"generated_date\":\"%04u-%02u-%02u\","
             "\"today\":{\"date\":\"%04u-%02u-%02u\",\"pomodoros\":%lu,\"focus_min\":%lu},"
             "\"week\":{\"start\":\"%04u-%02u-%02u\",\"end\":\"%04u-%02u-%02u\","
             "\"pomodoros\":%lu,\"focus_min\":%lu,\"active_days\":%u},",
             (unsigned)today.year, (unsigned)today.month, (unsigned)today.day,
             (unsigned)today.year, (unsigned)today.month, (unsigned)today.day,
             (unsigned long)ds.today_pomo, (unsigned long)ds.today_min,
             (unsigned)mon.year, (unsigned)mon.month, (unsigned)mon.day,
             (unsigned)sun.year, (unsigned)sun.month, (unsigned)sun.day,
             (unsigned long)ws.pomodoros, (unsigned long)ws.focus_min,
             (unsigned)ws.active_days);
    emit(sink, user, line);

    snprintf(line, sizeof(line),
             "\"month\":{\"month\":\"%04u-%02u\",\"pomodoros\":%lu,"
             "\"focus_min\":%lu,\"active_days\":%u},"
             "\"total\":{\"pomodoros\":%lu,\"focus_min\":%lu,"
             "\"current_streak\":%lu,\"best_streak\":%lu},"
             "\"daily\":[",
             (unsigned)ms.year, (unsigned)ms.month,
             (unsigned long)ms.pomodoros, (unsigned long)ms.focus_min,
             (unsigned)ms.active_days,
             (unsigned long)model->stats.total_pomodoros,
             (unsigned long)model->stats.total_focus_min,
             (unsigned long)model->stats.current_streak,
             (unsigned long)model->stats.best_streak);
    emit(sink, user, line);

    for (uint8_t i = 0; i < model->day_count; ++i) {
        const pomo_date_t d = pomo_epoch_day_to_date(model->days[i].epoch_day);
        snprintf(line, sizeof(line),
                 "%s{\"date\":\"%04u-%02u-%02u\",\"pomodoros\":%u,\"focus_min\":%u}",
                 i == 0U ? "" : ",",
                 (unsigned)d.year, (unsigned)d.month, (unsigned)d.day,
                 (unsigned)model->days[i].pomodoros,
                 (unsigned)model->days[i].focus_min);
        emit(sink, user, line);
    }
    emit(sink, user, "],\"monthly\":[");

    for (uint8_t i = 0; i < model->month_count; ++i) {
        const uint16_t year = (uint16_t)(POMO_EPOCH_YEAR + model->months[i].month_id / 12U);
        const uint8_t month = (uint8_t)((model->months[i].month_id % 12U) + 1U);
        snprintf(line, sizeof(line),
                 "%s{\"month\":\"%04u-%02u\",\"pomodoros\":%u,\"focus_min\":%lu}",
                 i == 0U ? "" : ",",
                 (unsigned)year, (unsigned)month,
                 (unsigned)model->months[i].pomodoros,
                 (unsigned long)model->months[i].focus_min);
        emit(sink, user, line);
    }
    emit(sink, user, "]}\n--- POMODORO_EXPORT_JSON_END ---\n");
}

static bool parse_uint_digits(const char *s, size_t count, unsigned *out) {
    unsigned val = 0;
    for (size_t i = 0; i < count; ++i) {
        if (!isdigit((unsigned char)s[i])) return false;
        val = val * 10U + (unsigned)(s[i] - '0');
    }
    *out = val;
    return true;
}

bool pomo_export_parse_date_cmd(const char *line, pomo_date_t *out_date,
                                uint32_t *out_day_sec) {
    if (!line || !out_date) return false;
    while (*line == ' ' || *line == '\t') ++line;
    if (strncmp(line, "DATE ", 5) != 0) return false;
    const char *p = line + 5;
    while (*p == ' ' || *p == '\t') ++p;

    /* Expect YYYY-MM-DD */
    if (strlen(p) < 10U || p[4] != '-' || p[7] != '-') return false;
    unsigned y = 0, m = 0, d = 0;
    if (!parse_uint_digits(p, 4, &y) ||
        !parse_uint_digits(p + 5, 2, &m) ||
        !parse_uint_digits(p + 8, 2, &d)) {
        return false;
    }
    if (y < POMO_EPOCH_YEAR || y > POMO_MAX_YEAR || m < 1U || m > 12U) return false;
    if (d < 1U || d > pomo_days_in_month((uint16_t)y, (uint8_t)m)) return false;

    uint32_t day_sec = 0;
    p += 10;
    while (*p == ' ' || *p == '\t') ++p;
    if (*p != '\0' && *p != '\r' && *p != '\n') {
        if (strlen(p) < 8U || p[2] != ':' || p[5] != ':') return false;
        unsigned hh = 0, mm = 0, ss = 0;
        if (!parse_uint_digits(p, 2, &hh) ||
            !parse_uint_digits(p + 3, 2, &mm) ||
            !parse_uint_digits(p + 6, 2, &ss)) {
            return false;
        }
        if (hh > 23U || mm > 59U || ss > 59U) return false;
        day_sec = hh * 3600U + mm * 60U + ss;
    }

    out_date->year = (uint16_t)y;
    out_date->month = (uint8_t)m;
    out_date->day = (uint8_t)d;
    if (out_day_sec) *out_day_sec = day_sec;
    return true;
}
