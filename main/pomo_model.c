// main/pomo_model.c
#include "pomo_model.h"

#include "pomo_quotes.h"

#include <stddef.h>
#include <string.h>

#define BLOB_FLAG_AUTO_NEXT      (1U << 0)
#define BLOB_FLAG_MOTION_ENABLED (1U << 1)

#define QUOTE_ROTATE_1M_MS       60000ULL
#define QUOTE_ROTATE_3M_MS       180000ULL

typedef struct {
    uint32_t magic;
    uint16_t version;
    uint16_t size;
    uint8_t preset_index;
    uint8_t custom_focus_min;
    uint8_t custom_short_break_min;
    uint8_t custom_long_break_min;
    uint8_t brightness_level;
    uint8_t auto_off_level;
    uint8_t volume_level;
    uint8_t flags;
    uint8_t cycle_round;
    uint8_t reserved[3];
    uint32_t total_pomodoros;
    uint32_t total_focus_min;
    uint32_t current_streak;
    uint32_t best_streak;
    uint32_t crc32;
} pomo_blob_v1_t;

typedef struct {
    uint8_t focus_min;
    uint8_t short_break_min;
    uint8_t long_break_min;
} pomo_preset_t;

static const pomo_preset_t k_presets[POMO_PRESET_COUNT - 1U] = {
    { 25,  5, 15 }, /* 0: Classic 25/5 */
    { 15,  3, 10 }, /* 1: Quick 15/3   */
    { 45, 10, 20 }, /* 2: Deep 45/10   */
};

static const uint8_t k_focus_choices[] = { 10, 15, 20, 25, 30, 40, 45, 50, 60 };
static const uint8_t k_short_choices[] = { 3, 5, 8, 10 };
static const uint8_t k_long_choices[]  = { 10, 15, 20, 30 };

static const uint8_t k_brightness_pct[POMO_BRIGHTNESS_LEVELS] = { 30, 65, 90 };
static const uint8_t k_volume_pct[POMO_VOLUME_LEVELS]         = { 0, 45, 70, 90 };

static bool is_leap_year(uint16_t year) {
    return ((year % 4U) == 0U && (year % 100U) != 0U) || ((year % 400U) == 0U);
}

uint8_t pomo_days_in_month(uint16_t year, uint8_t month) {
    static const uint8_t k_days[12] = {
        31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31,
    };
    if (month < 1U || month > 12U) return 30U;
    if (month == 2U && is_leap_year(year)) return 29U;
    return k_days[month - 1U];
}

uint16_t pomo_date_to_epoch_day(pomo_date_t d) {
    if (d.year < POMO_EPOCH_YEAR) d.year = POMO_EPOCH_YEAR;
    if (d.year > POMO_MAX_YEAR) d.year = POMO_MAX_YEAR;
    if (d.month < 1U) d.month = 1U;
    if (d.month > 12U) d.month = 12U;
    const uint8_t dim = pomo_days_in_month(d.year, d.month);
    if (d.day < 1U) d.day = 1U;
    if (d.day > dim) d.day = dim;

    uint32_t days = 0;
    for (uint16_t y = POMO_EPOCH_YEAR; y < d.year; ++y) {
        days += is_leap_year(y) ? 366U : 365U;
    }
    for (uint8_t m = 1U; m < d.month; ++m) {
        days += pomo_days_in_month(d.year, m);
    }
    days += (uint32_t)(d.day - 1U);
    return (uint16_t)days;
}

pomo_date_t pomo_epoch_day_to_date(uint16_t epoch_day) {
    uint32_t rem = epoch_day;
    uint16_t year = POMO_EPOCH_YEAR;
    while (year < POMO_MAX_YEAR) {
        const uint32_t ydays = is_leap_year(year) ? 366U : 365U;
        if (rem < ydays) break;
        rem -= ydays;
        ++year;
    }
    uint8_t month = 1U;
    while (month < 12U) {
        const uint8_t mdays = pomo_days_in_month(year, month);
        if (rem < mdays) break;
        rem -= mdays;
        ++month;
    }
    const uint8_t max_d = pomo_days_in_month(year, month);
    const uint8_t day = (rem + 1U > max_d) ? max_d : (uint8_t)(rem + 1U);
    const pomo_date_t out = { .year = year, .month = month, .day = day };
    return out;
}

uint8_t pomo_epoch_day_weekday(uint16_t epoch_day) {
    /* 2020-01-01 (day 0) was Wednesday (index 2 where 0=Mon..6=Sun). */
    return (uint8_t)((epoch_day + 2U) % 7U);
}

uint16_t pomo_date_month_id(pomo_date_t d) {
    if (d.year < POMO_EPOCH_YEAR) d.year = POMO_EPOCH_YEAR;
    if (d.month < 1U) d.month = 1U;
    if (d.month > 12U) d.month = 12U;
    return (uint16_t)((d.year - POMO_EPOCH_YEAR) * 12U + (d.month - 1U));
}

static uint8_t snap_or_default(uint8_t value, const uint8_t *choices, size_t count,
                               uint8_t fallback) {
    for (size_t i = 0; i < count; ++i) {
        if (choices[i] == value) return value;
    }
    return fallback;
}

static uint8_t next_choice(uint8_t value, const uint8_t *choices, size_t count) {
    for (size_t i = 0; i < count; ++i) {
        if (choices[i] == value) {
            return choices[(i + 1U) % count];
        }
    }
    return choices[0];
}

static uint32_t ms_to_ceil_sec(uint32_t ms) {
    return (ms + 999U) / 1000U;
}

static uint64_t quote_period_ms(uint8_t quote_mode) {
    if (quote_mode == 0U) return QUOTE_ROTATE_1M_MS;
    if (quote_mode == 1U) return QUOTE_ROTATE_3M_MS;
    return 0ULL;
}

static void arm_quote_timer(pomo_model_t *model, uint64_t now_ms, uint64_t period_ms) {
    if (period_ms > 0ULL) {
        model->quote_deadline_ms = now_ms + period_ms;
        model->quote_remaining_ms = (uint32_t)period_ms;
    } else {
        model->quote_deadline_ms = 0ULL;
        model->quote_remaining_ms = 0U;
    }
}

static void prepare_phase_quote(pomo_model_t *model, uint64_t now_ms) {
    if (model->has_started_quote) {
        model->quote_index = (uint8_t)((model->quote_index + 1U) % POMO_QUOTE_COUNT);
    } else {
        model->has_started_quote = true;
    }
    arm_quote_timer(model, now_ms, quote_period_ms(model->settings.quote_mode));
}

static void sync_idle_duration(pomo_model_t *model) {
    const uint32_t total_ms = (uint32_t)pomo_model_focus_min(model) * 60U * 1000U;
    model->phase_total_ms = total_ms;
    model->remaining_ms = total_ms;
    model->last_displayed_sec = ms_to_ceil_sec(total_ms);
}

static void clear_runtime(pomo_model_t *model) {
    model->deadline_ms = 0;
    model->confirm_deadline_ms = 0;
    model->auto_next_deadline_ms = 0;
    model->quote_deadline_ms = 0;
    model->quote_remaining_ms = 0;
    model->auto_next_active = false;
    model->auto_next_remaining_sec = 0;
}

static void record_day_bucket(pomo_model_t *model, uint16_t epoch_day,
                              uint16_t add_pomo, uint16_t add_min) {
    for (uint8_t i = 0; i < model->day_count; ++i) {
        if (model->days[i].epoch_day == epoch_day) {
            model->days[i].pomodoros = (uint16_t)(model->days[i].pomodoros + add_pomo);
            model->days[i].focus_min = (uint16_t)(model->days[i].focus_min + add_min);
            return;
        }
    }

    uint8_t insert_at = model->day_count;
    while (insert_at > 0U && model->days[insert_at - 1U].epoch_day > epoch_day) {
        --insert_at;
    }

    if (model->day_count >= POMO_HISTORY_DAYS) {
        if (insert_at == 0U) {
            return; /* Older than all retained records. */
        }
        memmove(&model->days[0], &model->days[1],
                (size_t)(POMO_HISTORY_DAYS - 1U) * sizeof(pomo_day_rec_t));
        --model->day_count;
        --insert_at;
    }

    if (insert_at < model->day_count) {
        memmove(&model->days[insert_at + 1U], &model->days[insert_at],
                (size_t)(model->day_count - insert_at) * sizeof(pomo_day_rec_t));
    }
    model->days[insert_at].epoch_day = epoch_day;
    model->days[insert_at].pomodoros = add_pomo;
    model->days[insert_at].focus_min = add_min;
    ++model->day_count;
}

static void record_month_bucket(pomo_model_t *model, uint16_t month_id,
                                uint16_t add_pomo, uint32_t add_min) {
    for (uint8_t i = 0; i < model->month_count; ++i) {
        if (model->months[i].month_id == month_id) {
            model->months[i].pomodoros = (uint16_t)(model->months[i].pomodoros + add_pomo);
            model->months[i].focus_min += add_min;
            return;
        }
    }

    uint8_t insert_at = model->month_count;
    while (insert_at > 0U && model->months[insert_at - 1U].month_id > month_id) {
        --insert_at;
    }

    if (model->month_count >= POMO_HISTORY_MONTHS) {
        if (insert_at == 0U) {
            return;
        }
        memmove(&model->months[0], &model->months[1],
                (size_t)(POMO_HISTORY_MONTHS - 1U) * sizeof(pomo_month_rec_t));
        --model->month_count;
        --insert_at;
    }

    if (insert_at < model->month_count) {
        memmove(&model->months[insert_at + 1U], &model->months[insert_at],
                (size_t)(model->month_count - insert_at) * sizeof(pomo_month_rec_t));
    }
    model->months[insert_at].month_id = month_id;
    model->months[insert_at].pomodoros = add_pomo;
    model->months[insert_at].focus_min = add_min;
    ++model->month_count;
}

void pomo_model_record_session(pomo_model_t *model, uint16_t epoch_day,
                               uint16_t focus_min) {
    if (!model) return;
    record_day_bucket(model, epoch_day, 1U, focus_min);
    const pomo_date_t d = pomo_epoch_day_to_date(epoch_day);
    record_month_bucket(model, pomo_date_month_id(d), 1U, focus_min);
}

uint32_t pomo_model_crc32(const void *data, size_t len) {
    const uint8_t *bytes = (const uint8_t *)data;
    uint32_t crc = 0xFFFFFFFFU;
    for (size_t i = 0; i < len; ++i) {
        crc ^= bytes[i];
        for (int bit = 0; bit < 8; ++bit) {
            const uint32_t mask = (uint32_t)-(int32_t)(crc & 1U);
            crc = (crc >> 1) ^ (0xEDB88320U & mask);
        }
    }
    return ~crc;
}

void pomo_model_sanitize_settings(pomo_settings_t *settings) {
    if (!settings) return;
    if (settings->preset_index >= POMO_PRESET_COUNT) {
        settings->preset_index = 0;
    }
    settings->custom_focus_min = snap_or_default(
        settings->custom_focus_min, k_focus_choices,
        sizeof(k_focus_choices) / sizeof(k_focus_choices[0]), 25);
    settings->custom_short_break_min = snap_or_default(
        settings->custom_short_break_min, k_short_choices,
        sizeof(k_short_choices) / sizeof(k_short_choices[0]), 5);
    settings->custom_long_break_min = snap_or_default(
        settings->custom_long_break_min, k_long_choices,
        sizeof(k_long_choices) / sizeof(k_long_choices[0]), 15);
    if (settings->brightness_level >= POMO_BRIGHTNESS_LEVELS) {
        settings->brightness_level = 1;
    }
    if (settings->auto_off_level >= POMO_AUTO_OFF_LEVELS) {
        settings->auto_off_level = 1;
    }
    if (settings->volume_level >= POMO_VOLUME_LEVELS) {
        settings->volume_level = 2;
    }
    if (settings->quote_mode >= POMO_QUOTE_MODES) {
        settings->quote_mode = 0;
    }
}

void pomo_model_sanitize_stats(pomo_stats_t *stats) {
    if (!stats) return;
    if (stats->cycle_round >= POMO_CYCLE_ROUNDS) {
        stats->cycle_round %= POMO_CYCLE_ROUNDS;
    }
    if (stats->best_streak < stats->current_streak) {
        stats->best_streak = stats->current_streak;
    }
}

void pomo_model_init(pomo_model_t *model) {
    if (!model) return;
    memset(model, 0, sizeof(*model));
    model->settings.preset_index = 0;
    model->settings.custom_focus_min = 25;
    model->settings.custom_short_break_min = 5;
    model->settings.custom_long_break_min = 15;
    model->settings.brightness_level = 1; /* 65% */
    model->settings.auto_off_level = 1;   /* 1 min */
    model->settings.volume_level = 2;     /* 70% */
    model->settings.quote_mode = 0;       /* 1m auto-rotate */
    model->settings.auto_next = false;
    model->settings.motion_enabled = true;
    model->today_epoch_day = POMO_DEFAULT_EPOCH_DAY;
    model->saved_day_sec = 0;
    model->quote_index = 0;
    model->has_started_quote = false;
    model->state = POMO_IDLE;
    model->prev_state = POMO_IDLE;
    model->next_break_kind = POMO_BREAK_SHORT;
    sync_idle_duration(model);
}

void pomo_model_set_today(pomo_model_t *model, uint16_t epoch_day) {
    if (!model) return;
    const uint16_t max_day = pomo_date_to_epoch_day(
        (pomo_date_t){ .year = POMO_MAX_YEAR, .month = 12U, .day = 31U });
    model->today_epoch_day = epoch_day > max_day ? max_day : epoch_day;
}

uint8_t pomo_model_focus_min(const pomo_model_t *model) {
    if (!model) return 25;
    if (model->settings.preset_index < 3U) {
        return k_presets[model->settings.preset_index].focus_min;
    }
    return model->settings.custom_focus_min;
}

uint8_t pomo_model_short_break_min(const pomo_model_t *model) {
    if (!model) return 5;
    if (model->settings.preset_index < 3U) {
        return k_presets[model->settings.preset_index].short_break_min;
    }
    return model->settings.custom_short_break_min;
}

uint8_t pomo_model_long_break_min(const pomo_model_t *model) {
    if (!model) return 15;
    if (model->settings.preset_index < 3U) {
        return k_presets[model->settings.preset_index].long_break_min;
    }
    return model->settings.custom_long_break_min;
}

uint8_t pomo_model_brightness_percent(uint8_t brightness_level) {
    if (brightness_level >= POMO_BRIGHTNESS_LEVELS) {
        return k_brightness_pct[1];
    }
    return k_brightness_pct[brightness_level];
}

uint8_t pomo_model_volume_percent(uint8_t volume_level) {
    if (volume_level >= POMO_VOLUME_LEVELS) {
        return k_volume_pct[2];
    }
    return k_volume_pct[volume_level];
}

uint32_t pomo_model_remaining_sec(const pomo_model_t *model) {
    if (!model) return 0;
    return ms_to_ceil_sec(model->remaining_ms);
}

uint16_t pomo_model_progress_permille(const pomo_model_t *model) {
    if (!model || model->phase_total_ms == 0) return 0;
    if (model->remaining_ms >= model->phase_total_ms) return 0;
    const uint32_t elapsed = model->phase_total_ms - model->remaining_ms;
    return (uint16_t)(((uint64_t)elapsed * 1000ULL) / model->phase_total_ms);
}

bool pomo_model_is_timer_active(const pomo_model_t *model) {
    if (!model) return false;
    return model->state == POMO_FOCUS_RUNNING ||
           model->state == POMO_FOCUS_PAUSED ||
           model->state == POMO_ABANDON_CONFIRM ||
           model->state == POMO_BREAK_RUNNING ||
           model->state == POMO_BREAK_PAUSED;
}

bool pomo_model_is_running(const pomo_model_t *model) {
    if (!model) return false;
    if (model->state == POMO_FOCUS_RUNNING || model->state == POMO_BREAK_RUNNING) {
        return true;
    }
    if (model->state == POMO_ABANDON_CONFIRM &&
        model->prev_state == POMO_FOCUS_RUNNING) {
        return true;
    }
    return false;
}

bool pomo_model_is_break(const pomo_model_t *model) {
    if (!model) return false;
    return model->state == POMO_BREAK_RUNNING ||
           model->state == POMO_BREAK_PAUSED ||
           model->state == POMO_COMPLETE_BREAK;
}

void pomo_model_get_day_stats(const pomo_model_t *model, uint16_t epoch_day,
                              uint32_t *out_pomo, uint32_t *out_min) {
    uint32_t p = 0;
    uint32_t m = 0;
    if (model) {
        for (uint8_t i = 0; i < model->day_count; ++i) {
            if (model->days[i].epoch_day == epoch_day) {
                p = model->days[i].pomodoros;
                m = model->days[i].focus_min;
                break;
            }
        }
    }
    if (out_pomo) *out_pomo = p;
    if (out_min) *out_min = m;
}

void pomo_model_get_day_summary(const pomo_model_t *model,
                                pomo_day_summary_t *out) {
    if (!out) return;
    memset(out, 0, sizeof(*out));
    if (!model) return;
    for (int i = 0; i < 7; ++i) {
        const int offset = 6 - i;
        if ((uint32_t)model->today_epoch_day >= (uint32_t)offset) {
            const uint16_t key = (uint16_t)(model->today_epoch_day - (uint16_t)offset);
            out->day_keys[i] = key;
            pomo_model_get_day_stats(model, key, &out->bar_pomo[i], &out->bar_min[i]);
        }
    }
    out->today_pomo = out->bar_pomo[6];
    out->today_min = out->bar_min[6];
}

void pomo_model_get_week_summary(const pomo_model_t *model,
                                 pomo_week_summary_t *out) {
    if (!out) return;
    memset(out, 0, sizeof(*out));
    if (!model) return;
    const uint8_t wd = pomo_epoch_day_weekday(model->today_epoch_day);
    const uint16_t monday = (model->today_epoch_day >= wd)
                                ? (uint16_t)(model->today_epoch_day - wd)
                                : 0U;
    out->monday_epoch_day = monday;
    for (uint8_t i = 0; i < 7U; ++i) {
        uint32_t p = 0;
        uint32_t m = 0;
        pomo_model_get_day_stats(model, (uint16_t)(monday + i), &p, &m);
        out->bar_pomo[i] = p;
        out->pomodoros += p;
        out->focus_min += m;
        if (p > 0U) ++out->active_days;
    }
}

void pomo_model_get_month_summary(const pomo_model_t *model,
                                  pomo_month_summary_t *out) {
    if (!out) return;
    memset(out, 0, sizeof(*out));
    if (!model) return;

    const pomo_date_t today = pomo_epoch_day_to_date(model->today_epoch_day);
    const uint16_t cur_mid = pomo_date_month_id(today);
    out->year = today.year;
    out->month = today.month;

    for (int i = 0; i < 6; ++i) {
        const int offset = 5 - i;
        if ((int)cur_mid >= offset) {
            const uint16_t mid = (uint16_t)(cur_mid - (uint16_t)offset);
            out->bar_months[i] = (uint8_t)((mid % 12U) + 1U);
            for (uint8_t k = 0; k < model->month_count; ++k) {
                if (model->months[k].month_id == mid) {
                    out->bar_pomo[i] = model->months[k].pomodoros;
                    if (mid == cur_mid) {
                        out->pomodoros = model->months[k].pomodoros;
                        out->focus_min = model->months[k].focus_min;
                    }
                    break;
                }
            }
        } else {
            out->bar_months[i] = (uint8_t)(((int)cur_mid - offset + 12) % 12 + 1);
        }
    }

    for (uint8_t i = 0; i < model->day_count; ++i) {
        if (model->days[i].pomodoros == 0U) continue;
        const pomo_date_t d = pomo_epoch_day_to_date(model->days[i].epoch_day);
        if (d.year == today.year && d.month == today.month) {
            ++out->active_days;
        }
    }
    if (out->pomodoros > 0U && out->active_days == 0U) {
        out->active_days = 1U;
    }
}

bool pomo_model_cycle_preset(pomo_model_t *model, int delta) {
    if (!model || model->state != POMO_IDLE) return false;
    int idx = (int)model->settings.preset_index + delta;
    while (idx < 0) idx += (int)POMO_PRESET_COUNT;
    model->settings.preset_index = (uint8_t)(idx % (int)POMO_PRESET_COUNT);
    sync_idle_duration(model);
    return true;
}

bool pomo_model_cycle_setting(pomo_model_t *model, pomo_setting_id_t id) {
    if (!model) return false;
    switch (id) {
        case POMO_SETTING_FOCUS_MIN: {
            const uint8_t cur = pomo_model_focus_min(model);
            model->settings.custom_focus_min = next_choice(
                cur, k_focus_choices,
                sizeof(k_focus_choices) / sizeof(k_focus_choices[0]));
            model->settings.custom_short_break_min = pomo_model_short_break_min(model);
            model->settings.custom_long_break_min = pomo_model_long_break_min(model);
            model->settings.preset_index = 3U; /* custom */
            if (model->state == POMO_IDLE) sync_idle_duration(model);
            return true;
        }
        case POMO_SETTING_SHORT_BREAK_MIN: {
            const uint8_t cur = pomo_model_short_break_min(model);
            model->settings.custom_focus_min = pomo_model_focus_min(model);
            model->settings.custom_short_break_min = next_choice(
                cur, k_short_choices,
                sizeof(k_short_choices) / sizeof(k_short_choices[0]));
            model->settings.custom_long_break_min = pomo_model_long_break_min(model);
            model->settings.preset_index = 3U;
            return true;
        }
        case POMO_SETTING_LONG_BREAK_MIN: {
            const uint8_t cur = pomo_model_long_break_min(model);
            model->settings.custom_focus_min = pomo_model_focus_min(model);
            model->settings.custom_short_break_min = pomo_model_short_break_min(model);
            model->settings.custom_long_break_min = next_choice(
                cur, k_long_choices,
                sizeof(k_long_choices) / sizeof(k_long_choices[0]));
            model->settings.preset_index = 3U;
            return true;
        }
        case POMO_SETTING_QUOTE_MODE:
            model->settings.quote_mode =
                (uint8_t)((model->settings.quote_mode + 1U) % POMO_QUOTE_MODES);
            return true;
        case POMO_SETTING_BRIGHTNESS:
            model->settings.brightness_level =
                (uint8_t)((model->settings.brightness_level + 1U) % POMO_BRIGHTNESS_LEVELS);
            return true;
        case POMO_SETTING_AUTO_OFF:
            model->settings.auto_off_level =
                (uint8_t)((model->settings.auto_off_level + 1U) % POMO_AUTO_OFF_LEVELS);
            return true;
        case POMO_SETTING_VOLUME:
            model->settings.volume_level =
                (uint8_t)((model->settings.volume_level + 1U) % POMO_VOLUME_LEVELS);
            return true;
        case POMO_SETTING_AUTO_NEXT:
            model->settings.auto_next = !model->settings.auto_next;
            if (!model->settings.auto_next) {
                model->auto_next_active = false;
                model->auto_next_remaining_sec = 0;
            }
            return true;
        case POMO_SETTING_MOTION:
            model->settings.motion_enabled = !model->settings.motion_enabled;
            return true;
        case POMO_SETTING_DATE:
        case POMO_SETTING_RESET_STATS:
        case POMO_SETTING_BACK:
        case POMO_SETTING_COUNT:
        default:
            return false;
    }
}

bool pomo_model_toggle_mute(pomo_model_t *model, uint8_t *prev_nonzero_level) {
    if (!model) return false;
    if (model->settings.volume_level > 0) {
        if (prev_nonzero_level) *prev_nonzero_level = model->settings.volume_level;
        model->settings.volume_level = 0;
    } else {
        uint8_t restore = (prev_nonzero_level && *prev_nonzero_level > 0 &&
                           *prev_nonzero_level < POMO_VOLUME_LEVELS)
                              ? *prev_nonzero_level
                              : 2U;
        model->settings.volume_level = restore;
    }
    return true;
}

bool pomo_model_step_quote(pomo_model_t *model, int delta, uint64_t now_ms) {
    if (!model || model->settings.quote_mode == 3U) return false;
    if (model->state != POMO_FOCUS_RUNNING &&
        model->state != POMO_FOCUS_PAUSED &&
        model->state != POMO_BREAK_RUNNING &&
        model->state != POMO_BREAK_PAUSED) {
        return false;
    }
    int idx = (int)model->quote_index + delta;
    while (idx < 0) idx += (int)POMO_QUOTE_COUNT;
    model->quote_index = (uint8_t)(idx % (int)POMO_QUOTE_COUNT);
    model->has_started_quote = true;
    arm_quote_timer(model, now_ms, quote_period_ms(model->settings.quote_mode));
    return true;
}

bool pomo_model_start_focus(pomo_model_t *model, uint64_t now_ms) {
    if (!model) return false;
    if (model->state != POMO_IDLE && model->state != POMO_COMPLETE_BREAK) {
        return false;
    }
    clear_runtime(model);
    model->active_focus_min = pomo_model_focus_min(model);
    model->phase_total_ms = model->active_focus_min * 60U * 1000U;
    model->remaining_ms = model->phase_total_ms;
    model->last_displayed_sec = ms_to_ceil_sec(model->remaining_ms);
    model->deadline_ms = now_ms + model->phase_total_ms;
    model->state = POMO_FOCUS_RUNNING;
    model->prev_state = POMO_FOCUS_RUNNING;
    prepare_phase_quote(model, now_ms);
    return true;
}

bool pomo_model_pause(pomo_model_t *model, uint64_t now_ms) {
    if (!model) return false;
    if (model->state != POMO_FOCUS_RUNNING && model->state != POMO_BREAK_RUNNING) {
        return false;
    }
    if (now_ms >= model->deadline_ms) {
        model->remaining_ms = 0;
    } else {
        model->remaining_ms = (uint32_t)(model->deadline_ms - now_ms);
    }
    if (model->quote_deadline_ms > 0ULL && now_ms < model->quote_deadline_ms) {
        model->quote_remaining_ms = (uint32_t)(model->quote_deadline_ms - now_ms);
    } else {
        model->quote_remaining_ms = 0U;
    }
    model->last_displayed_sec = ms_to_ceil_sec(model->remaining_ms);
    model->state = (model->state == POMO_FOCUS_RUNNING)
                       ? POMO_FOCUS_PAUSED
                       : POMO_BREAK_PAUSED;
    model->prev_state = model->state;
    return true;
}

bool pomo_model_resume(pomo_model_t *model, uint64_t now_ms) {
    if (!model) return false;
    if (model->state != POMO_FOCUS_PAUSED && model->state != POMO_BREAK_PAUSED) {
        return false;
    }
    model->deadline_ms = now_ms + model->remaining_ms;
    const uint64_t period = quote_period_ms(model->settings.quote_mode);
    if (period > 0ULL) {
        const uint64_t rem = (model->quote_remaining_ms > 0U &&
                              model->quote_remaining_ms <= period)
                                 ? model->quote_remaining_ms
                                 : period;
        model->quote_deadline_ms = now_ms + rem;
    } else {
        model->quote_deadline_ms = 0ULL;
    }
    model->state = (model->state == POMO_FOCUS_PAUSED)
                       ? POMO_FOCUS_RUNNING
                       : POMO_BREAK_RUNNING;
    model->prev_state = model->state;
    return true;
}

bool pomo_model_request_abandon(pomo_model_t *model, uint64_t now_ms) {
    if (!model) return false;
    if (model->state != POMO_FOCUS_RUNNING && model->state != POMO_FOCUS_PAUSED) {
        return false;
    }
    if (model->state == POMO_FOCUS_RUNNING) {
        if (now_ms >= model->deadline_ms) {
            model->remaining_ms = 0;
        } else {
            model->remaining_ms = (uint32_t)(model->deadline_ms - now_ms);
        }
        if (model->quote_deadline_ms > 0ULL && now_ms < model->quote_deadline_ms) {
            model->quote_remaining_ms = (uint32_t)(model->quote_deadline_ms - now_ms);
        }
    }
    model->prev_state = model->state;
    model->confirm_choice = 0; /* default: continue focus */
    model->confirm_deadline_ms = now_ms + POMO_CONFIRM_TIMEOUT_MS;
    model->state = POMO_ABANDON_CONFIRM;
    return true;
}

bool pomo_model_cancel_abandon(pomo_model_t *model, uint64_t now_ms) {
    if (!model || model->state != POMO_ABANDON_CONFIRM) return false;
    model->confirm_deadline_ms = 0;
    model->state = model->prev_state;
    if (model->state == POMO_FOCUS_RUNNING) {
        model->deadline_ms = now_ms + model->remaining_ms;
        const uint64_t period = quote_period_ms(model->settings.quote_mode);
        if (period > 0ULL) {
            const uint64_t rem = (model->quote_remaining_ms > 0U &&
                                  model->quote_remaining_ms <= period)
                                     ? model->quote_remaining_ms
                                     : period;
            model->quote_deadline_ms = now_ms + rem;
        }
    }
    return true;
}

bool pomo_model_confirm_abandon(pomo_model_t *model) {
    if (!model || model->state != POMO_ABANDON_CONFIRM) return false;
    clear_runtime(model);
    model->stats.current_streak = 0;
    model->state = POMO_IDLE;
    model->prev_state = POMO_IDLE;
    model->active_focus_min = 0;
    sync_idle_duration(model);
    return true;
}

bool pomo_model_start_break(pomo_model_t *model, uint64_t now_ms) {
    if (!model || model->state != POMO_COMPLETE_FOCUS) return false;
    clear_runtime(model);
    const uint8_t minutes = (model->next_break_kind == POMO_BREAK_LONG)
                                ? pomo_model_long_break_min(model)
                                : pomo_model_short_break_min(model);
    model->phase_total_ms = (uint32_t)minutes * 60U * 1000U;
    model->remaining_ms = model->phase_total_ms;
    model->last_displayed_sec = ms_to_ceil_sec(model->remaining_ms);
    model->deadline_ms = now_ms + model->phase_total_ms;
    model->state = POMO_BREAK_RUNNING;
    model->prev_state = POMO_BREAK_RUNNING;
    prepare_phase_quote(model, now_ms);
    return true;
}

bool pomo_model_skip_break(pomo_model_t *model) {
    if (!model) return false;
    if (model->state != POMO_COMPLETE_FOCUS &&
        model->state != POMO_BREAK_RUNNING &&
        model->state != POMO_BREAK_PAUSED) {
        return false;
    }
    clear_runtime(model);
    model->state = POMO_IDLE;
    model->prev_state = POMO_IDLE;
    sync_idle_duration(model);
    return true;
}

bool pomo_model_return_idle(pomo_model_t *model) {
    if (!model) return false;
    clear_runtime(model);
    model->state = POMO_IDLE;
    model->prev_state = POMO_IDLE;
    sync_idle_duration(model);
    return true;
}

void pomo_model_cancel_auto_next(pomo_model_t *model) {
    if (!model) return;
    model->auto_next_active = false;
    model->auto_next_remaining_sec = 0;
    model->auto_next_deadline_ms = 0;
}

void pomo_model_reset_stats(pomo_model_t *model) {
    if (!model) return;
    memset(&model->stats, 0, sizeof(model->stats));
    memset(model->days, 0, sizeof(model->days));
    memset(model->months, 0, sizeof(model->months));
    model->day_count = 0;
    model->month_count = 0;
    model->next_break_kind = POMO_BREAK_SHORT;
}

pomo_event_t pomo_model_tick(pomo_model_t *model, uint64_t now_ms) {
    if (!model) return POMO_EV_NONE;

    if (model->state == POMO_ABANDON_CONFIRM) {
        if (now_ms >= model->confirm_deadline_ms) {
            (void)pomo_model_cancel_abandon(model, now_ms);
            return POMO_EV_CONFIRM_TIMEOUT;
        }
        return POMO_EV_NONE;
    }

    if (model->state == POMO_FOCUS_RUNNING || model->state == POMO_BREAK_RUNNING) {
        if (now_ms >= model->deadline_ms) {
            model->remaining_ms = 0;
            model->last_displayed_sec = 0;
            model->deadline_ms = 0;
            model->quote_deadline_ms = 0;
            model->quote_remaining_ms = 0;
            model->complete_choice = 0;

            if (model->state == POMO_FOCUS_RUNNING) {
                const uint32_t focus_min = model->active_focus_min > 0
                                               ? model->active_focus_min
                                               : pomo_model_focus_min(model);
                model->stats.total_pomodoros += 1U;
                model->stats.total_focus_min += focus_min;
                model->stats.current_streak += 1U;
                if (model->stats.current_streak > model->stats.best_streak) {
                    model->stats.best_streak = model->stats.current_streak;
                }
                model->stats.cycle_round += 1U;
                if (model->stats.cycle_round >= POMO_CYCLE_ROUNDS) {
                    model->stats.cycle_round = 0;
                    model->next_break_kind = POMO_BREAK_LONG;
                } else {
                    model->next_break_kind = POMO_BREAK_SHORT;
                }
                pomo_model_record_session(model, model->today_epoch_day,
                                          (uint16_t)focus_min);
                model->state = POMO_COMPLETE_FOCUS;
                model->prev_state = POMO_COMPLETE_FOCUS;
                if (model->settings.auto_next) {
                    model->auto_next_active = true;
                    model->auto_next_deadline_ms = now_ms + POMO_AUTO_NEXT_DELAY_MS;
                    model->auto_next_remaining_sec =
                        ms_to_ceil_sec((uint32_t)POMO_AUTO_NEXT_DELAY_MS);
                }
                return POMO_EV_FOCUS_DONE;
            } else {
                model->state = POMO_COMPLETE_BREAK;
                model->prev_state = POMO_COMPLETE_BREAK;
                if (model->settings.auto_next) {
                    model->auto_next_active = true;
                    model->auto_next_deadline_ms = now_ms + POMO_AUTO_NEXT_DELAY_MS;
                    model->auto_next_remaining_sec =
                        ms_to_ceil_sec((uint32_t)POMO_AUTO_NEXT_DELAY_MS);
                }
                return POMO_EV_BREAK_DONE;
            }
        }

        bool changed = false;
        const uint64_t period = quote_period_ms(model->settings.quote_mode);
        if (period > 0ULL && model->quote_deadline_ms > 0ULL &&
            now_ms >= model->quote_deadline_ms) {
            model->quote_index = (uint8_t)((model->quote_index + 1U) % POMO_QUOTE_COUNT);
            arm_quote_timer(model, now_ms, period);
            changed = true;
        } else if (period > 0ULL && model->quote_deadline_ms == 0ULL) {
            arm_quote_timer(model, now_ms, period);
        }

        const uint32_t rem_ms = (uint32_t)(model->deadline_ms - now_ms);
        model->remaining_ms = rem_ms;
        const uint32_t sec = ms_to_ceil_sec(rem_ms);
        if (sec != model->last_displayed_sec) {
            model->last_displayed_sec = sec;
            changed = true;
        }
        return changed ? POMO_EV_SECOND_TICK : POMO_EV_NONE;
    }

    if ((model->state == POMO_COMPLETE_FOCUS || model->state == POMO_COMPLETE_BREAK) &&
        model->auto_next_active) {
        if (now_ms >= model->auto_next_deadline_ms) {
            if (model->state == POMO_COMPLETE_FOCUS) {
                (void)pomo_model_start_break(model, now_ms);
            } else {
                (void)pomo_model_start_focus(model, now_ms);
            }
            return POMO_EV_AUTO_NEXT_TRIGGERED;
        }
        const uint32_t rem_ms = (uint32_t)(model->auto_next_deadline_ms - now_ms);
        const uint32_t sec = ms_to_ceil_sec(rem_ms);
        if (sec != model->auto_next_remaining_sec) {
            model->auto_next_remaining_sec = sec;
            return POMO_EV_SECOND_TICK;
        }
    }

    return POMO_EV_NONE;
}

void pomo_model_encode_blob(const pomo_model_t *model, pomo_blob_t *out) {
    if (!model || !out) return;
    memset(out, 0, sizeof(*out));
    out->magic = POMO_MODEL_BLOB_MAGIC;
    out->version = POMO_MODEL_BLOB_VERSION;
    out->size = (uint16_t)sizeof(*out);
    out->preset_index = model->settings.preset_index;
    out->custom_focus_min = model->settings.custom_focus_min;
    out->custom_short_break_min = model->settings.custom_short_break_min;
    out->custom_long_break_min = model->settings.custom_long_break_min;
    out->brightness_level = model->settings.brightness_level;
    out->auto_off_level = model->settings.auto_off_level;
    out->volume_level = model->settings.volume_level;
    out->quote_mode = model->settings.quote_mode;
    out->flags = 0;
    if (model->settings.auto_next) out->flags |= BLOB_FLAG_AUTO_NEXT;
    if (model->settings.motion_enabled) out->flags |= BLOB_FLAG_MOTION_ENABLED;
    out->cycle_round = model->stats.cycle_round;
    out->quote_index = (uint8_t)(model->quote_index % POMO_QUOTE_COUNT);
    out->day_count = model->day_count <= POMO_HISTORY_DAYS
                         ? model->day_count
                         : POMO_HISTORY_DAYS;
    out->month_count = model->month_count <= POMO_HISTORY_MONTHS
                           ? model->month_count
                           : POMO_HISTORY_MONTHS;
    out->today_epoch_day = model->today_epoch_day;
    out->saved_day_sec = model->saved_day_sec % 86400U;
    out->total_pomodoros = model->stats.total_pomodoros;
    out->total_focus_min = model->stats.total_focus_min;
    out->current_streak = model->stats.current_streak;
    out->best_streak = model->stats.best_streak;
    if (out->day_count > 0U) {
        memcpy(out->days, model->days,
               (size_t)out->day_count * sizeof(pomo_day_rec_t));
    }
    if (out->month_count > 0U) {
        memcpy(out->months, model->months,
               (size_t)out->month_count * sizeof(pomo_month_rec_t));
    }
    out->crc32 = pomo_model_crc32(out, offsetof(pomo_blob_t, crc32));
}

bool pomo_model_decode_blob(const pomo_blob_t *blob, pomo_model_t *out) {
    if (!blob || !out) return false;
    return pomo_model_decode_blob_bytes(blob, sizeof(*blob), out);
}

bool pomo_model_decode_blob_bytes(const void *raw, size_t raw_len,
                                  pomo_model_t *out) {
    if (!raw || !out || raw_len < sizeof(pomo_blob_v1_t)) return false;

    if (raw_len == sizeof(pomo_blob_t)) {
        const pomo_blob_t *blob = (const pomo_blob_t *)raw;
        if (blob->magic != POMO_MODEL_BLOB_MAGIC ||
            blob->version != POMO_MODEL_BLOB_VERSION ||
            blob->size != sizeof(*blob)) {
            return false;
        }
        const uint32_t expected_crc =
            pomo_model_crc32(blob, offsetof(pomo_blob_t, crc32));
        if (blob->crc32 != expected_crc) {
            return false;
        }

        pomo_model_init(out);
        out->settings.preset_index = blob->preset_index;
        out->settings.custom_focus_min = blob->custom_focus_min;
        out->settings.custom_short_break_min = blob->custom_short_break_min;
        out->settings.custom_long_break_min = blob->custom_long_break_min;
        out->settings.brightness_level = blob->brightness_level;
        out->settings.auto_off_level = blob->auto_off_level;
        out->settings.volume_level = blob->volume_level;
        out->settings.quote_mode = blob->quote_mode;
        out->settings.auto_next = (blob->flags & BLOB_FLAG_AUTO_NEXT) != 0;
        out->settings.motion_enabled = (blob->flags & BLOB_FLAG_MOTION_ENABLED) != 0;
        pomo_model_sanitize_settings(&out->settings);

        out->stats.cycle_round = blob->cycle_round;
        out->stats.total_pomodoros = blob->total_pomodoros;
        out->stats.total_focus_min = blob->total_focus_min;
        out->stats.current_streak = blob->current_streak;
        out->stats.best_streak = blob->best_streak;
        pomo_model_sanitize_stats(&out->stats);

        pomo_model_set_today(out, blob->today_epoch_day);
        out->saved_day_sec = blob->saved_day_sec % 86400U;
        out->quote_index = (uint8_t)(blob->quote_index % POMO_QUOTE_COUNT);

        const uint8_t dc = blob->day_count <= POMO_HISTORY_DAYS
                               ? blob->day_count
                               : POMO_HISTORY_DAYS;
        for (uint8_t i = 0; i < dc; ++i) {
            record_day_bucket(out, blob->days[i].epoch_day,
                              blob->days[i].pomodoros, blob->days[i].focus_min);
        }
        const uint8_t mc = blob->month_count <= POMO_HISTORY_MONTHS
                               ? blob->month_count
                               : POMO_HISTORY_MONTHS;
        for (uint8_t i = 0; i < mc; ++i) {
            record_month_bucket(out, blob->months[i].month_id,
                                blob->months[i].pomodoros, blob->months[i].focus_min);
        }

        out->state = POMO_IDLE;
        out->prev_state = POMO_IDLE;
        sync_idle_duration(out);
        return true;
    }

    if (raw_len == sizeof(pomo_blob_v1_t)) {
        const pomo_blob_v1_t *v1 = (const pomo_blob_v1_t *)raw;
        if (v1->magic != POMO_MODEL_BLOB_MAGIC ||
            v1->version != POMO_MODEL_BLOB_V1_VERSION ||
            v1->size != sizeof(*v1)) {
            return false;
        }
        const uint32_t expected_crc =
            pomo_model_crc32(v1, offsetof(pomo_blob_v1_t, crc32));
        if (v1->crc32 != expected_crc) {
            return false;
        }

        pomo_model_init(out);
        out->settings.preset_index = v1->preset_index;
        out->settings.custom_focus_min = v1->custom_focus_min;
        out->settings.custom_short_break_min = v1->custom_short_break_min;
        out->settings.custom_long_break_min = v1->custom_long_break_min;
        out->settings.brightness_level = v1->brightness_level;
        out->settings.auto_off_level = v1->auto_off_level;
        out->settings.volume_level = v1->volume_level;
        out->settings.quote_mode = 0U;
        out->settings.auto_next = (v1->flags & BLOB_FLAG_AUTO_NEXT) != 0;
        out->settings.motion_enabled = (v1->flags & BLOB_FLAG_MOTION_ENABLED) != 0;
        pomo_model_sanitize_settings(&out->settings);

        out->stats.cycle_round = v1->cycle_round;
        out->stats.total_pomodoros = v1->total_pomodoros;
        out->stats.total_focus_min = v1->total_focus_min;
        out->stats.current_streak = v1->current_streak;
        out->stats.best_streak = v1->best_streak;
        pomo_model_sanitize_stats(&out->stats);

        /* Migrate legacy cumulative stats into current day/month summary buckets. */
        if (out->stats.total_pomodoros > 0U) {
            const uint16_t p = out->stats.total_pomodoros > 65535U
                                   ? 65535U
                                   : (uint16_t)out->stats.total_pomodoros;
            const uint16_t dm = out->stats.total_focus_min > 65535U
                                    ? 65535U
                                    : (uint16_t)out->stats.total_focus_min;
            record_day_bucket(out, out->today_epoch_day, p, dm);
            const pomo_date_t d = pomo_epoch_day_to_date(out->today_epoch_day);
            record_month_bucket(out, pomo_date_month_id(d), p, out->stats.total_focus_min);
        }

        out->state = POMO_IDLE;
        out->prev_state = POMO_IDLE;
        sync_idle_duration(out);
        return true;
    }

    return false;
}
