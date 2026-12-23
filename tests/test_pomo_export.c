// tests/test_pomo_export.c
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "pomo_export.h"
#include "pomo_model.h"

typedef struct {
    char buf[8192];
    size_t len;
} mem_sink_t;

static void append_sink(const char *chunk, void *user) {
    mem_sink_t *s = (mem_sink_t *)user;
    const size_t n = strlen(chunk);
    assert(s->len + n < sizeof(s->buf));
    memcpy(s->buf + s->len, chunk, n);
    s->len += n;
    s->buf[s->len] = '\0';
}

int main(void) {
    pomo_model_t m;
    pomo_model_init(&m);

    /* Populate records spanning across month & year boundaries. */
    const uint16_t dec23 = pomo_date_to_epoch_day((pomo_date_t){ 2026, 12, 23 });
    pomo_model_set_today(&m, dec23);

    pomo_model_record_session(&m, pomo_date_to_epoch_day((pomo_date_t){ 2026, 11, 28 }), 25);
    pomo_model_record_session(&m, pomo_date_to_epoch_day((pomo_date_t){ 2026, 12, 21 }), 25);
    pomo_model_record_session(&m, pomo_date_to_epoch_day((pomo_date_t){ 2026, 12, 22 }), 45);
    pomo_model_record_session(&m, dec23, 25);
    pomo_model_record_session(&m, dec23, 25);
    m.stats.total_pomodoros = 5;
    m.stats.total_focus_min = 145;
    m.stats.current_streak = 4;
    m.stats.best_streak = 4;

    /* QR CSV must stay <= 148 bytes and include day/week/month/total. */
    char qr[256];
    const size_t qn = pomo_export_qr_csv(&m, qr, sizeof(qr));
    assert(qn > 0 && qn <= POMO_EXPORT_QR_MAX_BYTES);
    assert(strstr(qr, "day,2026-12-23,2,50") != NULL);
    assert(strstr(qr, "week,12/21-12/27,4,120") != NULL);
    assert(strstr(qr, "month,2026-12,4,120") != NULL);
    assert(strstr(qr, "all,total,5,145") != NULL);

    /* Extreme values must still obey QR budget via fallback format. */
    m.stats.total_pomodoros = 99999;
    m.stats.total_focus_min = 2499975;
    const size_t qn_big = pomo_export_qr_csv(&m, qr, sizeof(qr));
    assert(qn_big > 0 && qn_big <= POMO_EXPORT_QR_MAX_BYTES);

    /* Restore realistic totals and test streaming CSV + JSON. */
    m.stats.total_pomodoros = 5;
    m.stats.total_focus_min = 145;
    mem_sink_t sink = { 0 };
    pomo_export_stream_all(&m, append_sink, &sink);
    assert(strstr(sink.buf, "--- POMODORO_EXPORT_CSV_BEGIN ---") != NULL);
    assert(strstr(sink.buf, "--- POMODORO_EXPORT_CSV_END ---") != NULL);
    assert(strstr(sink.buf, "summary_day,2026-12-23,2,50,today") != NULL);
    assert(strstr(sink.buf, "daily,2026-11-28,1,25,") != NULL);
    assert(strstr(sink.buf, "monthly,2026-12,4,120,") != NULL);
    assert(strstr(sink.buf, "--- POMODORO_EXPORT_JSON_BEGIN ---") != NULL);
    assert(strstr(sink.buf, "--- POMODORO_EXPORT_JSON_END ---") != NULL);
    assert(strstr(sink.buf, "\"generated_date\":\"2026-12-23\"") != NULL);

    /* Test DATE command parser. */
    pomo_date_t d = { 0 };
    uint32_t sec = 0;
    assert(pomo_export_parse_date_cmd("DATE 2026-12-23", &d, &sec));
    assert(d.year == 2026 && d.month == 12 && d.day == 23 && sec == 0);
    assert(pomo_export_parse_date_cmd("DATE 2024-02-29 14:30:15", &d, &sec));
    assert(d.year == 2024 && d.month == 2 && d.day == 29);
    assert(sec == 14U * 3600U + 30U * 60U + 15U);

    assert(!pomo_export_parse_date_cmd("DATE 2026-02-29", &d, &sec));
    assert(!pomo_export_parse_date_cmd("DATE 2026-13-01", &d, &sec));
    assert(!pomo_export_parse_date_cmd("DATE 2026-12-23 25:00:00", &d, &sec));
    assert(!pomo_export_parse_date_cmd("FOO 2026-12-23", &d, &sec));

    puts("test_pomo_export: PASS");
    return 0;
}
