// main/pomo_model.h
// Pure Pomodoro state machine, settings/stats model, calendar rollups,
// quote rotation, and versioned CRC32 NVS codec.
// Zero ESP-IDF or LVGL dependencies so all logic runs in host unit tests.
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define POMO_MODEL_BLOB_MAGIC       0x504F4D32U /* "POM2" */
#define POMO_MODEL_BLOB_V1_VERSION  1U
#define POMO_MODEL_BLOB_VERSION     2U

#define POMO_PRESET_COUNT           4U
#define POMO_CYCLE_ROUNDS           4U

#define POMO_BRIGHTNESS_LEVELS      3U
#define POMO_AUTO_OFF_LEVELS        4U
#define POMO_VOLUME_LEVELS          4U
#define POMO_QUOTE_MODES            4U /* 0=1m, 1=3m, 2=manual, 3=off */

#define POMO_HISTORY_DAYS           90U
#define POMO_HISTORY_MONTHS         12U
#define POMO_EPOCH_YEAR             2020U
#define POMO_MAX_YEAR               2099U
#define POMO_DEFAULT_EPOCH_DAY      2548U /* 2026-12-23 (Wednesday) */
#define POMO_EPOCH_UNIX_OFFSET      1577836800LL /* 2020-01-01T00:00:00Z */

#define POMO_CONFIRM_TIMEOUT_MS     8000ULL
#define POMO_AUTO_NEXT_DELAY_MS     5000ULL

typedef enum {
    POMO_IDLE = 0,
    POMO_FOCUS_RUNNING,
    POMO_FOCUS_PAUSED,
    POMO_ABANDON_CONFIRM,
    POMO_COMPLETE_FOCUS,
    POMO_BREAK_RUNNING,
    POMO_BREAK_PAUSED,
    POMO_COMPLETE_BREAK,
} pomo_state_t;

typedef enum {
    POMO_BREAK_SHORT = 0,
    POMO_BREAK_LONG,
} pomo_break_kind_t;

typedef enum {
    POMO_EV_NONE = 0,
    POMO_EV_SECOND_TICK,
    POMO_EV_FOCUS_DONE,
    POMO_EV_BREAK_DONE,
    POMO_EV_CONFIRM_TIMEOUT,
    POMO_EV_AUTO_NEXT_TRIGGERED,
} pomo_event_t;

typedef enum {
    POMO_SETTING_FOCUS_MIN = 0,
    POMO_SETTING_SHORT_BREAK_MIN,
    POMO_SETTING_LONG_BREAK_MIN,
    POMO_SETTING_QUOTE_MODE,
    POMO_SETTING_DATE,
    POMO_SETTING_BRIGHTNESS,
    POMO_SETTING_AUTO_OFF,
    POMO_SETTING_VOLUME,
    POMO_SETTING_AUTO_NEXT,
    POMO_SETTING_MOTION,
    POMO_SETTING_RESET_STATS,
    POMO_SETTING_BACK,
    POMO_SETTING_COUNT,
} pomo_setting_id_t;

typedef struct {
    uint16_t year;  /* 2020..2099 */
    uint8_t month;  /* 1..12 */
    uint8_t day;    /* 1..31 */
} pomo_date_t;

typedef struct {
    uint16_t epoch_day; /* days since 2020-01-01 */
    uint16_t pomodoros;
    uint16_t focus_min;
} pomo_day_rec_t;

typedef struct {
    uint16_t month_id;  /* (year - 2020) * 12 + (month - 1) */
    uint16_t pomodoros;
    uint32_t focus_min;
} pomo_month_rec_t;

typedef struct {
    uint16_t day_keys[7];   /* [0]=today-6 .. [6]=today */
    uint32_t bar_pomo[7];
    uint32_t bar_min[7];
    uint32_t today_pomo;
    uint32_t today_min;
} pomo_day_summary_t;

typedef struct {
    uint16_t monday_epoch_day;
    uint32_t pomodoros;
    uint32_t focus_min;
    uint8_t active_days;
    uint32_t bar_pomo[7];   /* [0]=Mon .. [6]=Sun */
} pomo_week_summary_t;

typedef struct {
    uint16_t year;
    uint8_t month;
    uint32_t pomodoros;
    uint32_t focus_min;
    uint8_t active_days;
    uint8_t bar_months[6];  /* calendar month numbers 1..12 for M-5..M */
    uint32_t bar_pomo[6];
} pomo_month_summary_t;

typedef struct {
    uint8_t preset_index;           /* 0..3; 3 = custom */
    uint8_t custom_focus_min;       /* 10, 15, 20, 25, 30, 40, 45, 50, 60 */
    uint8_t custom_short_break_min; /* 3, 5, 8, 10 */
    uint8_t custom_long_break_min;  /* 10, 15, 20, 30 */
    uint8_t brightness_level;       /* 0=low(30), 1=mid(65), 2=high(90) */
    uint8_t auto_off_level;         /* 0=30s, 1=1m, 2=3m, 3=always-on */
    uint8_t volume_level;           /* 0=mute, 1=45, 2=70, 3=90 */
    uint8_t quote_mode;             /* 0=1m, 1=3m, 2=manual, 3=off */
    bool auto_next;
    bool motion_enabled;
} pomo_settings_t;

typedef struct {
    uint32_t total_pomodoros;
    uint32_t total_focus_min;
    uint32_t current_streak;
    uint32_t best_streak;
    uint8_t cycle_round;            /* 0..3 completed in current cycle */
} pomo_stats_t;

typedef struct {
    pomo_settings_t settings;
    pomo_stats_t stats;

    /* Daily & monthly history buckets sorted ascending by key. */
    pomo_day_rec_t days[POMO_HISTORY_DAYS];
    uint8_t day_count;
    pomo_month_rec_t months[POMO_HISTORY_MONTHS];
    uint8_t month_count;
    uint16_t today_epoch_day;
    uint32_t saved_day_sec;         /* 0..86399 */

    /* Quote state. */
    uint8_t quote_index;            /* 0..POMO_QUOTE_COUNT-1 */
    bool has_started_quote;

    pomo_state_t state;
    pomo_state_t prev_state;        /* State to restore when canceling abandon */
    pomo_break_kind_t next_break_kind;
    uint8_t confirm_choice;         /* 0=continue focus (default), 1=abandon */
    uint8_t complete_choice;        /* 0=primary next phase (default), 1=skip/idle */

    uint32_t phase_total_ms;
    uint32_t remaining_ms;
    uint32_t active_focus_min;      /* Focus duration locked when session starts */
    uint32_t last_displayed_sec;
    uint32_t auto_next_remaining_sec;

    /* Runtime monotonic deadlines (never persisted to NVS). */
    uint64_t deadline_ms;
    uint64_t confirm_deadline_ms;
    uint64_t auto_next_deadline_ms;
    uint64_t quote_deadline_ms;
    uint32_t quote_remaining_ms;
    bool auto_next_active;
} pomo_model_t;

/* Fixed-size serialized v2 persistence record (versioned with CRC32). */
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
    uint8_t quote_mode;
    uint8_t flags;                  /* bit0=auto_next, bit1=motion_enabled */
    uint8_t cycle_round;
    uint8_t quote_index;
    uint8_t day_count;
    uint8_t month_count;
    uint8_t reserved;
    uint16_t today_epoch_day;
    uint32_t saved_day_sec;
    uint32_t total_pomodoros;
    uint32_t total_focus_min;
    uint32_t current_streak;
    uint32_t best_streak;
    pomo_day_rec_t days[POMO_HISTORY_DAYS];
    pomo_month_rec_t months[POMO_HISTORY_MONTHS];
    uint32_t crc32;
} pomo_blob_t;

/* Proleptic Gregorian calendar helpers (2020-01-01 = day 0, Wednesday). */
uint8_t pomo_days_in_month(uint16_t year, uint8_t month);
uint16_t pomo_date_to_epoch_day(pomo_date_t d);
pomo_date_t pomo_epoch_day_to_date(uint16_t epoch_day);
uint8_t pomo_epoch_day_weekday(uint16_t epoch_day); /* 0=Mon .. 6=Sun */
uint16_t pomo_date_month_id(pomo_date_t d);

void pomo_model_init(pomo_model_t *model);
void pomo_model_sanitize_settings(pomo_settings_t *settings);
void pomo_model_sanitize_stats(pomo_stats_t *stats);
void pomo_model_set_today(pomo_model_t *model, uint16_t epoch_day);
void pomo_model_record_session(pomo_model_t *model, uint16_t epoch_day,
                               uint16_t focus_min);

uint8_t pomo_model_focus_min(const pomo_model_t *model);
uint8_t pomo_model_short_break_min(const pomo_model_t *model);
uint8_t pomo_model_long_break_min(const pomo_model_t *model);
uint8_t pomo_model_brightness_percent(uint8_t brightness_level);
uint8_t pomo_model_volume_percent(uint8_t volume_level);

/* Returns rounded-up remaining seconds for display (e.g. 1..1000 ms -> 1 s). */
uint32_t pomo_model_remaining_sec(const pomo_model_t *model);
/* Progress in permille [0..1000] elapsed in current phase. */
uint16_t pomo_model_progress_permille(const pomo_model_t *model);
bool pomo_model_is_timer_active(const pomo_model_t *model);
bool pomo_model_is_running(const pomo_model_t *model);
bool pomo_model_is_break(const pomo_model_t *model);

/* Multi-period statistics queries. */
void pomo_model_get_day_stats(const pomo_model_t *model, uint16_t epoch_day,
                              uint32_t *out_pomo, uint32_t *out_min);
void pomo_model_get_day_summary(const pomo_model_t *model,
                                pomo_day_summary_t *out);
void pomo_model_get_week_summary(const pomo_model_t *model,
                                 pomo_week_summary_t *out);
void pomo_model_get_month_summary(const pomo_model_t *model,
                                  pomo_month_summary_t *out);

/* Preset selection (allowed only in POMO_IDLE). */
bool pomo_model_cycle_preset(pomo_model_t *model, int delta);
/* Cycles a setting value and updates idle preview duration if applicable. */
bool pomo_model_cycle_setting(pomo_model_t *model, pomo_setting_id_t id);
bool pomo_model_toggle_mute(pomo_model_t *model, uint8_t *prev_nonzero_level);
bool pomo_model_step_quote(pomo_model_t *model, int delta, uint64_t now_ms);

/* Phase transitions. */
bool pomo_model_start_focus(pomo_model_t *model, uint64_t now_ms);
bool pomo_model_pause(pomo_model_t *model, uint64_t now_ms);
bool pomo_model_resume(pomo_model_t *model, uint64_t now_ms);
bool pomo_model_request_abandon(pomo_model_t *model, uint64_t now_ms);
bool pomo_model_cancel_abandon(pomo_model_t *model, uint64_t now_ms);
bool pomo_model_confirm_abandon(pomo_model_t *model);
bool pomo_model_start_break(pomo_model_t *model, uint64_t now_ms);
bool pomo_model_skip_break(pomo_model_t *model);
bool pomo_model_return_idle(pomo_model_t *model);
void pomo_model_cancel_auto_next(pomo_model_t *model);
void pomo_model_reset_stats(pomo_model_t *model);

/* Periodic monotonic tick. */
pomo_event_t pomo_model_tick(pomo_model_t *model, uint64_t now_ms);

/* Versioned CRC32 persistence codec (v2 + legacy v1 migration). */
void pomo_model_encode_blob(const pomo_model_t *model, pomo_blob_t *out);
bool pomo_model_decode_blob(const pomo_blob_t *blob, pomo_model_t *out);
bool pomo_model_decode_blob_bytes(const void *raw, size_t raw_len,
                                  pomo_model_t *out);
uint32_t pomo_model_crc32(const void *data, size_t len);
