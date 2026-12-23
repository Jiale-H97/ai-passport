// main/main.c
// FoloToy AI Passport Pomodoro Timer (feature/pomodoro-timer).
// Compatibility mode: motion-enhanced (Standard + Motion editions).
#include "bsp_audio.h"
#include "bsp_battery.h"
#include "bsp_button.h"
#include "bsp_display.h"
#include "bsp_i2c.h"
#include "bsp_pins.h"
#include "key_guard.h"
#include "pomo_audio.h"
#include "pomo_export.h"
#include "pomo_fonts.h"
#include "pomo_layout.h"
#include "pomo_model.h"
#include "pomo_motion_task.h"
#include "pomo_power.h"
#include "pomo_store.h"
#include "pomo_ui.h"

#include "driver/usb_serial_jtag.h"
#include "esp_log.h"
#include "esp_sleep.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"

#include <errno.h>
#include <fcntl.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/time.h>
#include <unistd.h>

static const char *TAG = "pomo_app";

#define APP_QUEUE_DEPTH     24U
#define APP_TICK_PERIOD_US  (250ULL * 1000ULL)
#define KEY_GUARD_MAX_US    (10LL * 1000LL * 1000LL)
#define TOAST_DURATION_MS   1800ULL
#define BATTERY_POLL_MS     15000ULL
#define SERIAL_CMD_BUF_LEN  64U

typedef enum {
    APP_EV_KEY = 1,
    APP_EV_TICK,
    APP_EV_MOTION_GESTURE,
    APP_EV_MOTION_STATUS,
} app_ev_kind_t;

typedef struct {
    app_ev_kind_t kind;
    union {
        struct {
            bsp_btn_t btn;
            bsp_btn_ev_t ev;
        } key;
        pomo_motion_event_t motion;
        struct {
            bool hw_present;
            bool live;
        } motion_status;
    } data;
} app_event_t;

static QueueHandle_t s_queue;
static TaskHandle_t s_app_task;
static esp_timer_handle_t s_tick_timer;
static volatile bool s_input_ready;
static key_guard_t s_key_guard;

static pomo_model_t s_model;
static pomo_power_t s_power;
static pomo_screen_t s_screen = POMO_SCREEN_TIMER;
static pomo_stats_tab_t s_stats_tab = POMO_STATS_TAB_DAY;
static uint8_t s_settings_selected;
static bool s_settings_reset_armed;
static pomo_date_t s_edit_date;
static uint8_t s_date_field;
static uint8_t s_prev_nonzero_volume = 2;

static bool s_audio_hw_ready;
static bool s_battery_hw_ready;
static int s_battery_soc = -1;
static uint64_t s_last_battery_ms;
static uint64_t s_last_clock_poll_ms;
static bool s_motion_hw_present;
static bool s_motion_live;

static char s_serial_buf[SERIAL_CMD_BUF_LEN];
static size_t s_serial_len;

static char s_toast_buf[40];
static uint64_t s_toast_until_ms;

static uint64_t now_ms(void) {
    return (uint64_t)(esp_timer_get_time() / 1000LL);
}

static void show_toast(const char *msg, uint64_t t_ms) {
    if (!msg) return;
    strncpy(s_toast_buf, msg, sizeof(s_toast_buf) - 1U);
    s_toast_buf[sizeof(s_toast_buf) - 1U] = '\0';
    s_toast_until_ms = t_ms + TOAST_DURATION_MS;
}

static void sync_wall_clock_on_boot(void) {
    struct timeval tv = { 0 };
    if (gettimeofday(&tv, NULL) == 0 && tv.tv_sec >= POMO_EPOCH_UNIX_OFFSET) {
        const int64_t delta = (int64_t)tv.tv_sec - POMO_EPOCH_UNIX_OFFSET;
        const uint16_t rtc_day = (uint16_t)(delta / 86400LL);
        pomo_model_set_today(&s_model, rtc_day);
        s_model.saved_day_sec = (uint32_t)(delta % 86400LL);
        return;
    }
    const int64_t sec = POMO_EPOCH_UNIX_OFFSET +
                        (int64_t)s_model.today_epoch_day * 86400LL +
                        (int64_t)(s_model.saved_day_sec % 86400U);
    tv.tv_sec = (time_t)sec;
    tv.tv_usec = 0;
    (void)settimeofday(&tv, NULL);
}

static void apply_new_date(pomo_date_t d, uint32_t day_sec) {
    const uint16_t day = pomo_date_to_epoch_day(d);
    pomo_model_set_today(&s_model, day);
    s_model.saved_day_sec = day_sec % 86400U;
    struct timeval tv = {
        .tv_sec = (time_t)(POMO_EPOCH_UNIX_OFFSET +
                           (int64_t)day * 86400LL +
                           (int64_t)s_model.saved_day_sec),
        .tv_usec = 0,
    };
    (void)settimeofday(&tv, NULL);
    pomo_store_request_save(&s_model);
}

static bool poll_wall_clock(uint64_t t_ms) {
    if ((t_ms - s_last_clock_poll_ms) < 1000ULL) return false;
    s_last_clock_poll_ms = t_ms;

    struct timeval tv = { 0 };
    if (gettimeofday(&tv, NULL) != 0 || tv.tv_sec < POMO_EPOCH_UNIX_OFFSET) {
        return false;
    }
    const int64_t delta = (int64_t)tv.tv_sec - POMO_EPOCH_UNIX_OFFSET;
    const uint16_t day = (uint16_t)(delta / 86400LL);
    s_model.saved_day_sec = (uint32_t)(delta % 86400LL);
    if (day != s_model.today_epoch_day) {
        pomo_model_set_today(&s_model, day);
        pomo_store_request_save(&s_model);
        return true;
    }
    return false;
}

static void stdout_export_sink(const char *chunk, void *user) {
    (void)user;
    if (chunk) {
        (void)fputs(chunk, stdout);
    }
}

static void trigger_usb_export(uint64_t t_ms, bool from_cmd) {
    pomo_export_stream_all(&s_model, stdout_export_sink, NULL);
    (void)fflush(stdout);
    if (from_cmd) {
        show_toast("USB 已导出统计", t_ms);
    } else if (usb_serial_jtag_is_connected()) {
        show_toast("已通过 USB 导出", t_ms);
    } else {
        show_toast("已输出 · 可直接扫码", t_ms);
    }
}

static bool poll_usb_serial_cmds(uint64_t t_ms) {
    if (!usb_serial_jtag_is_connected()) return false;
    char rx[32];
    const ssize_t n = read(STDIN_FILENO, rx, sizeof(rx));
    if (n <= 0) return false;

    bool dirty = false;
    for (ssize_t i = 0; i < n; ++i) {
        const char ch = rx[i];
        if (ch == '\r' || ch == '\n') {
            if (s_serial_len == 0U) continue;
            s_serial_buf[s_serial_len] = '\0';
            if (strcmp(s_serial_buf, "EXPORT") == 0) {
                trigger_usb_export(t_ms, true);
                dirty = true;
            } else {
                pomo_date_t parsed_date;
                uint32_t day_sec = 0;
                if (pomo_export_parse_date_cmd(s_serial_buf, &parsed_date, &day_sec)) {
                    apply_new_date(parsed_date, day_sec);
                    show_toast("日期已同步", t_ms);
                    dirty = true;
                }
            }
            s_serial_len = 0U;
        } else if (s_serial_len + 1U < sizeof(s_serial_buf)) {
            s_serial_buf[s_serial_len++] = ch;
        } else {
            s_serial_len = 0U; /* Drop overly long command line */
        }
    }
    return dirty;
}

static void apply_backlight(void) {
    const uint8_t pct = pomo_power_backlight_percent(
        s_power.stage, s_model.settings.brightness_level);
    bsp_display_backlight(pct);
}

static void sync_screen_from_model(void) {
    if (s_screen == POMO_SCREEN_SETTINGS ||
        s_screen == POMO_SCREEN_STATS ||
        s_screen == POMO_SCREEN_DATE) {
        return;
    }
    if (s_model.state == POMO_ABANDON_CONFIRM) {
        s_screen = POMO_SCREEN_CONFIRM;
    } else if (s_model.state == POMO_COMPLETE_FOCUS ||
               s_model.state == POMO_COMPLETE_BREAK) {
        s_screen = POMO_SCREEN_COMPLETE;
    } else {
        s_screen = POMO_SCREEN_TIMER;
    }
}

static void refresh_ui(uint64_t t_ms) {
    if (s_power.stage == POMO_PWR_SCREEN_OFF ||
        s_power.stage == POMO_PWR_DEEP_SLEEP_READY) {
        return;
    }
    const char *toast = (s_toast_buf[0] != '\0' && t_ms < s_toast_until_ms)
                            ? s_toast_buf
                            : NULL;
    if (!toast && s_toast_buf[0] != '\0') {
        s_toast_buf[0] = '\0';
    }
    uint8_t confirm_pct = 100;
    if (s_model.state == POMO_ABANDON_CONFIRM) {
        if (t_ms >= s_model.confirm_deadline_ms) {
            confirm_pct = 0;
        } else {
            const uint64_t rem = s_model.confirm_deadline_ms - t_ms;
            confirm_pct = (uint8_t)((rem * 100ULL) / POMO_CONFIRM_TIMEOUT_MS);
        }
    }
    const pomo_ui_view_t view = {
        .model = &s_model,
        .screen = s_screen,
        .stats_tab = s_stats_tab,
        .battery_soc = s_battery_soc,
        .settings_selected = s_settings_selected,
        .settings_reset_armed = s_settings_reset_armed,
        .edit_date = s_edit_date,
        .date_field = s_date_field,
        .motion_hw_present = s_motion_hw_present,
        .motion_live = s_motion_live,
        .audio_hw_ready = s_audio_hw_ready,
        .confirm_remaining_pct = confirm_pct,
        .toast_text = toast,
    };
    if (bsp_lvgl_lock(500)) {
        pomo_ui_render(&view);
        bsp_lvgl_unlock();
    }
}

static void poll_battery(uint64_t t_ms, bool force) {
    if (!s_battery_hw_ready) return;
    if (!force && (t_ms - s_last_battery_ms) < BATTERY_POLL_MS) return;
    s_last_battery_ms = t_ms;
    s_battery_soc = bsp_battery_soc();
}

static void enter_screen_off(void) {
    bsp_display_backlight(0);
    pomo_audio_suspend();
    pomo_motion_task_set_paused(true);
}

static void exit_screen_off(uint64_t t_ms) {
    apply_backlight();
    pomo_audio_resume();
    pomo_motion_task_set_paused(false);
    poll_battery(t_ms, true);
    refresh_ui(t_ms);
}

static void log_shutdown_warn(const char *step, esp_err_t err) {
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "deep sleep step %s returned %s", step, esp_err_to_name(err));
    }
}

/* Follows the verified AI Passport peripheral power-off sequence. */
static void enter_deep_sleep(uint64_t t_ms) {
    const int mv = bsp_button_read_mv();
    if (mv >= 0 && mv < BSP_BTN_MV_RELEASED_MIN) {
        ESP_LOGW(TAG, "Button held (%d mV); postponing deep sleep", mv);
        s_power.stage = POMO_PWR_SCREEN_OFF;
        s_power.screen_off_since_ms = t_ms;
        return;
    }

    ESP_LOGI(TAG, "Entering deep sleep after extended idle");
    s_input_ready = false;
    if (s_tick_timer) {
        (void)esp_timer_stop(s_tick_timer);
    }

    pomo_store_request_save(&s_model);
    (void)pomo_store_flush_and_stop(1500);
    (void)pomo_motion_task_stop(1200);
    (void)pomo_audio_stop(1200);

    int level = 1;
    esp_err_t err = bsp_button_prepare_deep_sleep(&level);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Button deep-sleep release failed: %s; restarting",
                 esp_err_to_name(err));
        esp_restart();
    }
    log_shutdown_warn("gpio_wake",
                      esp_deep_sleep_enable_gpio_wakeup(
                          1ULL << BSP_BTN_GPIO, ESP_GPIO_WAKEUP_GPIO_LOW));

    log_shutdown_warn("battery_sleep", bsp_battery_sleep());
    log_shutdown_warn("audio_sleep", bsp_audio_sleep());
    log_shutdown_warn("audio_deep_sleep", bsp_audio_prepare_deep_sleep());
    log_shutdown_warn("i2c_deep_sleep", bsp_i2c_prepare_deep_sleep());

    if (!bsp_lvgl_lock(1000)) {
        ESP_LOGE(TAG, "Failed to lock LVGL before LCD sleep; restarting");
        esp_restart();
    }
    log_shutdown_warn("display_deep_sleep", bsp_display_prepare_deep_sleep());

    esp_deep_sleep_start();
    ESP_LOGE(TAG, "esp_deep_sleep_start returned unexpectedly; restarting");
    esp_restart();
}

static void toggle_mute_with_toast(uint64_t t_ms) {
    (void)pomo_model_toggle_mute(&s_model, &s_prev_nonzero_volume);
    const uint8_t pct = pomo_model_volume_percent(s_model.settings.volume_level);
    pomo_audio_set_volume(pct);
    if (pct > 0) {
        pomo_audio_play(POMO_SFX_PREVIEW);
        show_toast("音效已开", t_ms);
    } else {
        pomo_audio_cancel();
        show_toast("已静音", t_ms);
    }
    pomo_store_request_save(&s_model);
}

static void handle_key_timer(bsp_btn_t btn, bsp_btn_ev_t ev, uint64_t t_ms) {
    if (ev == BSP_BTN_LONG) {
        if (btn == BSP_BTN_UP) {
            s_stats_tab = POMO_STATS_TAB_DAY;
            s_screen = POMO_SCREEN_STATS;
            return;
        }
        if (btn == BSP_BTN_DOWN) {
            toggle_mute_with_toast(t_ms);
            return;
        }
        if (btn == BSP_BTN_OK) {
            if (s_model.state == POMO_IDLE) {
                s_settings_selected = 0;
                s_settings_reset_armed = false;
                s_screen = POMO_SCREEN_SETTINGS;
            } else if (s_model.state == POMO_FOCUS_RUNNING ||
                       s_model.state == POMO_FOCUS_PAUSED) {
                (void)pomo_model_request_abandon(&s_model, t_ms);
                sync_screen_from_model();
            } else if (s_model.state == POMO_BREAK_RUNNING ||
                       s_model.state == POMO_BREAK_PAUSED) {
                (void)pomo_model_skip_break(&s_model);
                show_toast("已跳过休息", t_ms);
                sync_screen_from_model();
            }
            return;
        }
        return;
    }

    if (ev != BSP_BTN_CLICK) return;

    if (btn == BSP_BTN_UP || btn == BSP_BTN_DOWN) {
        const int delta = (btn == BSP_BTN_UP) ? -1 : 1;
        if (s_model.state == POMO_IDLE) {
            if (pomo_model_cycle_preset(&s_model, delta)) {
                pomo_store_request_save(&s_model);
            }
        } else if (pomo_model_step_quote(&s_model, delta, t_ms)) {
            pomo_store_request_save(&s_model);
        }
        return;
    }

    if (btn == BSP_BTN_OK) {
        if (s_model.state == POMO_IDLE) {
            if (pomo_model_start_focus(&s_model, t_ms)) {
                pomo_audio_play(POMO_SFX_START);
                show_toast("开始专注", t_ms);
            }
        } else if (s_model.state == POMO_FOCUS_RUNNING ||
                   s_model.state == POMO_BREAK_RUNNING) {
            if (pomo_model_pause(&s_model, t_ms)) {
                pomo_audio_play(POMO_SFX_PAUSE);
                show_toast("已暂停", t_ms);
            }
        } else if (s_model.state == POMO_FOCUS_PAUSED ||
                   s_model.state == POMO_BREAK_PAUSED) {
            if (pomo_model_resume(&s_model, t_ms)) {
                pomo_audio_play(POMO_SFX_START);
                show_toast("继续计时", t_ms);
            }
        }
    }
}

static void handle_key_confirm(bsp_btn_t btn, bsp_btn_ev_t ev, uint64_t t_ms) {
    if (ev == BSP_BTN_LONG && btn == BSP_BTN_OK) {
        (void)pomo_model_cancel_abandon(&s_model, t_ms);
        sync_screen_from_model();
        return;
    }
    if (ev != BSP_BTN_CLICK) return;

    if (btn == BSP_BTN_UP || btn == BSP_BTN_DOWN) {
        s_model.confirm_choice = s_model.confirm_choice == 0 ? 1U : 0U;
        return;
    }
    if (btn == BSP_BTN_OK) {
        if (s_model.confirm_choice == 0) {
            (void)pomo_model_cancel_abandon(&s_model, t_ms);
        } else {
            (void)pomo_model_confirm_abandon(&s_model);
            pomo_store_request_save(&s_model);
            show_toast("已放弃专注", t_ms);
        }
        sync_screen_from_model();
    }
}

static void execute_complete_choice(uint8_t choice, uint64_t t_ms) {
    pomo_audio_cancel();
    pomo_model_cancel_auto_next(&s_model);

    if (s_model.state == POMO_COMPLETE_FOCUS) {
        if (choice == 0) {
            if (pomo_model_start_break(&s_model, t_ms)) {
                pomo_audio_play(POMO_SFX_START);
            }
        } else {
            (void)pomo_model_skip_break(&s_model);
        }
    } else if (s_model.state == POMO_COMPLETE_BREAK) {
        if (choice == 0) {
            if (pomo_model_start_focus(&s_model, t_ms)) {
                pomo_audio_play(POMO_SFX_START);
            }
        } else {
            (void)pomo_model_return_idle(&s_model);
        }
    }
    sync_screen_from_model();
}

static void handle_key_complete(bsp_btn_t btn, bsp_btn_ev_t ev, uint64_t t_ms) {
    if (ev == BSP_BTN_LONG && btn == BSP_BTN_OK) {
        pomo_audio_cancel();
        (void)pomo_model_return_idle(&s_model);
        sync_screen_from_model();
        return;
    }
    if (ev != BSP_BTN_CLICK) return;

    if (btn == BSP_BTN_UP || btn == BSP_BTN_DOWN) {
        pomo_model_cancel_auto_next(&s_model);
        s_model.complete_choice = s_model.complete_choice == 0 ? 1U : 0U;
        return;
    }
    if (btn == BSP_BTN_OK) {
        execute_complete_choice(s_model.complete_choice, t_ms);
    }
}

static void handle_key_stats(bsp_btn_t btn, bsp_btn_ev_t ev, uint64_t t_ms) {
    if (ev == BSP_BTN_LONG && btn == BSP_BTN_OK) {
        s_screen = POMO_SCREEN_TIMER;
        sync_screen_from_model();
        return;
    }
    if (ev != BSP_BTN_CLICK) return;

    if (btn == BSP_BTN_UP) {
        s_stats_tab = (pomo_stats_tab_t)(((unsigned)s_stats_tab +
                                          POMO_STATS_TAB_COUNT - 1U) %
                                         POMO_STATS_TAB_COUNT);
        return;
    }
    if (btn == BSP_BTN_DOWN) {
        s_stats_tab = (pomo_stats_tab_t)(((unsigned)s_stats_tab + 1U) %
                                         POMO_STATS_TAB_COUNT);
        return;
    }
    if (btn == BSP_BTN_OK) {
        if (s_stats_tab != POMO_STATS_TAB_EXPORT) {
            s_stats_tab = POMO_STATS_TAB_EXPORT;
        } else {
            trigger_usb_export(t_ms, false);
        }
    }
}

static void handle_key_settings(bsp_btn_t btn, bsp_btn_ev_t ev, uint64_t t_ms) {
    if (ev == BSP_BTN_LONG && btn == BSP_BTN_OK) {
        s_settings_reset_armed = false;
        s_screen = POMO_SCREEN_TIMER;
        sync_screen_from_model();
        return;
    }
    if (ev != BSP_BTN_CLICK) return;

    if (btn == BSP_BTN_UP) {
        s_settings_selected = (uint8_t)((s_settings_selected + POMO_SETTING_COUNT - 1U) %
                                        POMO_SETTING_COUNT);
        s_settings_reset_armed = false;
        return;
    }
    if (btn == BSP_BTN_DOWN) {
        s_settings_selected = (uint8_t)((s_settings_selected + 1U) % POMO_SETTING_COUNT);
        s_settings_reset_armed = false;
        return;
    }
    if (btn == BSP_BTN_OK) {
        const pomo_setting_id_t id = (pomo_setting_id_t)s_settings_selected;
        if (id == POMO_SETTING_BACK) {
            s_settings_reset_armed = false;
            s_screen = POMO_SCREEN_TIMER;
            sync_screen_from_model();
            return;
        }
        if (id == POMO_SETTING_DATE) {
            s_edit_date = pomo_epoch_day_to_date(s_model.today_epoch_day);
            s_date_field = 0;
            s_screen = POMO_SCREEN_DATE;
            return;
        }
        if (id == POMO_SETTING_RESET_STATS) {
            if (!s_settings_reset_armed) {
                s_settings_reset_armed = true;
                show_toast("再按确认重置", t_ms);
            } else {
                pomo_model_reset_stats(&s_model);
                pomo_store_request_save(&s_model);
                s_settings_reset_armed = false;
                show_toast("统计已重置", t_ms);
            }
            return;
        }
        if (id == POMO_SETTING_MOTION && !s_motion_hw_present) {
            show_toast("无体感传感器", t_ms);
            return;
        }
        if (pomo_model_cycle_setting(&s_model, id)) {
            if (id == POMO_SETTING_BRIGHTNESS) {
                apply_backlight();
            } else if (id == POMO_SETTING_VOLUME) {
                const uint8_t pct =
                    pomo_model_volume_percent(s_model.settings.volume_level);
                if (s_model.settings.volume_level > 0) {
                    s_prev_nonzero_volume = s_model.settings.volume_level;
                }
                pomo_audio_set_volume(pct);
                if (pct > 0) {
                    pomo_audio_play(POMO_SFX_PREVIEW);
                }
            } else if (id == POMO_SETTING_MOTION) {
                pomo_motion_task_set_enabled(s_model.settings.motion_enabled);
            }
            pomo_store_request_save(&s_model);
        }
    }
}

static void adjust_edit_date(int delta) {
    if (s_date_field == 0U) {
        int y = (int)s_edit_date.year + delta;
        if (y < (int)POMO_EPOCH_YEAR) y = (int)POMO_MAX_YEAR;
        if (y > (int)POMO_MAX_YEAR) y = (int)POMO_EPOCH_YEAR;
        s_edit_date.year = (uint16_t)y;
    } else if (s_date_field == 1U) {
        int m = (int)s_edit_date.month + delta;
        if (m < 1) m = 12;
        if (m > 12) m = 1;
        s_edit_date.month = (uint8_t)m;
    } else if (s_date_field == 2U) {
        const int dim = (int)pomo_days_in_month(s_edit_date.year, s_edit_date.month);
        int d = (int)s_edit_date.day + delta;
        if (d < 1) d = dim;
        if (d > dim) d = 1;
        s_edit_date.day = (uint8_t)d;
    } else {
        s_date_field = (delta > 0) ? 0U : 2U;
        return;
    }
    const uint8_t max_d = pomo_days_in_month(s_edit_date.year, s_edit_date.month);
    if (s_edit_date.day > max_d) s_edit_date.day = max_d;
}

static void handle_key_date(bsp_btn_t btn, bsp_btn_ev_t ev, uint64_t t_ms) {
    if (ev == BSP_BTN_LONG && btn == BSP_BTN_OK) {
        apply_new_date(s_edit_date, s_model.saved_day_sec);
        show_toast("日期已保存", t_ms);
        s_screen = POMO_SCREEN_SETTINGS;
        return;
    }
    if (ev != BSP_BTN_CLICK) return;

    if (btn == BSP_BTN_UP) {
        adjust_edit_date(1);
    } else if (btn == BSP_BTN_DOWN) {
        adjust_edit_date(-1);
    } else if (btn == BSP_BTN_OK) {
        if (s_date_field < 3U) {
            ++s_date_field;
        } else {
            apply_new_date(s_edit_date, s_model.saved_day_sec);
            show_toast("日期已保存", t_ms);
            s_screen = POMO_SCREEN_SETTINGS;
        }
    }
}

static void handle_key_event(bsp_btn_t btn, bsp_btn_ev_t ev, uint64_t t_ms) {
    const pomo_power_stage_t prev_stage = s_power.stage;
    const pomo_power_btn_result_t pwr =
        pomo_power_on_button(&s_power, ev == BSP_BTN_RELEASE, t_ms);

    if (prev_stage == POMO_PWR_SCREEN_OFF ||
        prev_stage == POMO_PWR_DEEP_SLEEP_READY) {
        exit_screen_off(t_ms);
        return;
    }
    if (prev_stage == POMO_PWR_DIM) {
        apply_backlight();
    }
    if (pwr == POMO_PWR_BTN_WAKE_CONSUMED) {
        return;
    }

    /* Only CLICK and LONG represent user intent; RELEASE never triggers actions. */
    if (ev != BSP_BTN_CLICK && ev != BSP_BTN_LONG) {
        if (prev_stage == POMO_PWR_DIM) refresh_ui(t_ms);
        return;
    }

    switch (s_screen) {
        case POMO_SCREEN_TIMER:
            handle_key_timer(btn, ev, t_ms);
            break;
        case POMO_SCREEN_CONFIRM:
            handle_key_confirm(btn, ev, t_ms);
            break;
        case POMO_SCREEN_COMPLETE:
            handle_key_complete(btn, ev, t_ms);
            break;
        case POMO_SCREEN_STATS:
            handle_key_stats(btn, ev, t_ms);
            break;
        case POMO_SCREEN_SETTINGS:
            handle_key_settings(btn, ev, t_ms);
            break;
        case POMO_SCREEN_DATE:
            handle_key_date(btn, ev, t_ms);
            break;
    }
    refresh_ui(t_ms);
}

static void handle_motion_gesture(pomo_motion_event_t gesture, uint64_t t_ms) {
    if (!s_model.settings.motion_enabled || !s_motion_hw_present) return;

    if (gesture == POMO_MOTION_EV_SHAKE &&
        (s_model.state == POMO_COMPLETE_FOCUS ||
         s_model.state == POMO_COMPLETE_BREAK)) {
        pomo_power_force_wake(&s_power, t_ms);
        apply_backlight();
        execute_complete_choice(0, t_ms);
        refresh_ui(t_ms);
        return;
    }

    if (gesture == POMO_MOTION_EV_FLIP_DOWN &&
        s_model.state == POMO_FOCUS_RUNNING) {
        if (pomo_model_pause(&s_model, t_ms)) {
            pomo_power_force_wake(&s_power, t_ms);
            apply_backlight();
            pomo_audio_play(POMO_SFX_PAUSE);
            show_toast("翻转暂停", t_ms);
            refresh_ui(t_ms);
        }
        return;
    }

    if (gesture == POMO_MOTION_EV_FLIP_UP &&
        s_model.state == POMO_FOCUS_PAUSED) {
        if (pomo_model_resume(&s_model, t_ms)) {
            pomo_power_force_wake(&s_power, t_ms);
            apply_backlight();
            pomo_audio_play(POMO_SFX_START);
            show_toast("翻转继续", t_ms);
            refresh_ui(t_ms);
        }
    }
}

static void handle_tick(uint64_t t_ms) {
    poll_battery(t_ms, false);
    bool need_redraw = poll_wall_clock(t_ms);
    if (poll_usb_serial_cmds(t_ms)) {
        need_redraw = true;
    }

    const pomo_event_t ev = pomo_model_tick(&s_model, t_ms);
    need_redraw = need_redraw || (ev != POMO_EV_NONE) ||
                  (s_model.state == POMO_ABANDON_CONFIRM);

    if (ev == POMO_EV_FOCUS_DONE) {
        pomo_store_request_save(&s_model);
        const bool was_off = (s_power.stage == POMO_PWR_SCREEN_OFF);
        pomo_power_force_wake(&s_power, t_ms);
        if (was_off) {
            exit_screen_off(t_ms);
        } else {
            apply_backlight();
        }
        pomo_audio_play(POMO_SFX_FOCUS_DONE);
        sync_screen_from_model();
        need_redraw = true;
    } else if (ev == POMO_EV_BREAK_DONE) {
        const bool was_off = (s_power.stage == POMO_PWR_SCREEN_OFF);
        pomo_power_force_wake(&s_power, t_ms);
        if (was_off) {
            exit_screen_off(t_ms);
        } else {
            apply_backlight();
        }
        pomo_audio_play(POMO_SFX_BREAK_DONE);
        sync_screen_from_model();
        need_redraw = true;
    } else if (ev == POMO_EV_CONFIRM_TIMEOUT || ev == POMO_EV_AUTO_NEXT_TRIGGERED) {
        if (ev == POMO_EV_AUTO_NEXT_TRIGGERED) {
            pomo_audio_play(POMO_SFX_START);
        }
        sync_screen_from_model();
        need_redraw = true;
    }

    const bool stage_changed = pomo_power_tick(
        &s_power, t_ms, s_model.settings.auto_off_level,
        pomo_model_is_timer_active(&s_model));
    if (stage_changed) {
        if (s_power.stage == POMO_PWR_DIM) {
            apply_backlight();
            need_redraw = true;
        } else if (s_power.stage == POMO_PWR_SCREEN_OFF) {
            enter_screen_off();
            need_redraw = false;
        } else if (s_power.stage == POMO_PWR_DEEP_SLEEP_READY) {
            enter_deep_sleep(t_ms);
            return;
        } else {
            apply_backlight();
            need_redraw = true;
        }
    }

    if (s_toast_buf[0] != '\0' && t_ms >= s_toast_until_ms) {
        need_redraw = true;
    }

    if (need_redraw) {
        refresh_ui(t_ms);
    }
}

static void app_task(void *arg) {
    (void)arg;
    app_event_t ev;
    for (;;) {
        if (xQueueReceive(s_queue, &ev, portMAX_DELAY) != pdTRUE) continue;
        const uint64_t t_ms = now_ms();
        switch (ev.kind) {
            case APP_EV_KEY:
                handle_key_event(ev.data.key.btn, ev.data.key.ev, t_ms);
                break;
            case APP_EV_TICK:
                handle_tick(t_ms);
                break;
            case APP_EV_MOTION_GESTURE:
                handle_motion_gesture(ev.data.motion, t_ms);
                break;
            case APP_EV_MOTION_STATUS:
                s_motion_hw_present = ev.data.motion_status.hw_present;
                s_motion_live = ev.data.motion_status.live;
                refresh_ui(t_ms);
                break;
        }
    }
}

static void on_tick_timer(void *arg) {
    (void)arg;
    if (!s_input_ready || !s_queue) return;
    const app_event_t ev = { .kind = APP_EV_TICK };
    (void)xQueueSend(s_queue, &ev, 0);
}

/* Runs on shared esp_timer task: enqueue only, never block or touch LVGL. */
static void on_key(bsp_btn_t btn, bsp_btn_ev_t ev, void *user) {
    (void)user;
    const bool was_armed = s_key_guard.armed;
    if (key_guard_consume(&s_key_guard, ev == BSP_BTN_RELEASE, esp_timer_get_time())) {
        if (was_armed && !s_key_guard.armed) {
            ESP_LOGI(TAG, "Wake key released; input re-armed");
        }
        return;
    }
    if (!s_input_ready || !s_queue) return;
    const app_event_t msg = {
        .kind = APP_EV_KEY,
        .data.key = { .btn = btn, .ev = ev },
    };
    (void)xQueueSend(s_queue, &msg, 0);
}

static void on_motion_gesture(pomo_motion_event_t gesture, void *user) {
    (void)user;
    if (!s_input_ready || !s_queue) return;
    const app_event_t msg = {
        .kind = APP_EV_MOTION_GESTURE,
        .data.motion = gesture,
    };
    (void)xQueueSend(s_queue, &msg, 0);
}

static void on_motion_status(bool hw_present, bool live, void *user) {
    (void)user;
    s_motion_hw_present = hw_present;
    s_motion_live = live;
    if (!s_input_ready || !s_queue) return;
    const app_event_t msg = {
        .kind = APP_EV_MOTION_STATUS,
        .data.motion_status = { .hw_present = hw_present, .live = live },
    };
    (void)xQueueSend(s_queue, &msg, 0);
}

void app_main(void) {
    ESP_LOGI(TAG, "FoloToy AI Passport Pomodoro Timer starting");

    const uint32_t wake_causes = esp_sleep_get_wakeup_causes();
    if (wake_causes & (1u << ESP_SLEEP_WAKEUP_GPIO)) {
        key_guard_arm(&s_key_guard, esp_timer_get_time(), KEY_GUARD_MAX_US);
        ESP_LOGI(TAG, "GPIO deep-sleep wake: guarding held key until release");
    }

    const int stdin_flags = fcntl(STDIN_FILENO, F_GETFL, 0);
    if (stdin_flags >= 0) {
        (void)fcntl(STDIN_FILENO, F_SETFL, stdin_flags | O_NONBLOCK);
    }

    (void)bsp_i2c_init();

    if (bsp_display_init() != ESP_OK || !bsp_lvgl_init()) {
        ESP_LOGE(TAG, "Display/LVGL init failed (MOSI=%d SCLK=%d CS=%d DC=%d BL=%d)",
                 BSP_LCD_MOSI, BSP_LCD_SCLK, BSP_LCD_CS, BSP_LCD_DC, BSP_LCD_BL);
        return;
    }

    (void)pomo_store_init(&s_model);
    sync_wall_clock_on_boot();
    s_edit_date = pomo_epoch_day_to_date(s_model.today_epoch_day);

    if (s_model.settings.volume_level > 0) {
        s_prev_nonzero_volume = s_model.settings.volume_level;
    }

    const uint64_t t_ms = now_ms();
    s_last_clock_poll_ms = t_ms;
    pomo_power_init(&s_power, t_ms);
    apply_backlight();

    s_queue = xQueueCreate(APP_QUEUE_DEPTH, sizeof(app_event_t));
    if (!s_queue ||
        xTaskCreate(app_task, "pomo_app", 4096, NULL, 5, &s_app_task) != pdPASS) {
        ESP_LOGE(TAG, "Failed to create app dispatch task");
        return;
    }

    if (bsp_button_init(on_key, NULL) != ESP_OK) {
        ESP_LOGE(TAG, "Button init failed");
    } else if (s_key_guard.armed) {
        const bool released = bsp_button_read_mv() >= BSP_BTN_MV_RELEASED_MIN;
        key_guard_sync_released(&s_key_guard, released);
    }

    s_battery_hw_ready = (bsp_battery_init() == ESP_OK);
    poll_battery(t_ms, true);

    s_audio_hw_ready = (bsp_audio_init() == ESP_OK);
    (void)pomo_audio_start(
        s_audio_hw_ready, pomo_model_volume_percent(s_model.settings.volume_level));

    pomo_motion_task_set_enabled(s_model.settings.motion_enabled);
    (void)pomo_motion_task_start(on_motion_gesture, on_motion_status, NULL);

    if (bsp_lvgl_lock(1000)) {
        pomo_fonts_init();
        const pomo_ui_view_t view = {
            .model = &s_model,
            .screen = s_screen,
            .stats_tab = s_stats_tab,
            .battery_soc = s_battery_soc,
            .settings_selected = s_settings_selected,
            .settings_reset_armed = s_settings_reset_armed,
            .edit_date = s_edit_date,
            .date_field = s_date_field,
            .motion_hw_present = s_motion_hw_present,
            .motion_live = s_motion_live,
            .audio_hw_ready = s_audio_hw_ready,
            .confirm_remaining_pct = 100,
            .toast_text = NULL,
        };
        pomo_ui_render(&view);
        bsp_lvgl_unlock();
    }

    const esp_timer_create_args_t tick_args = {
        .callback = on_tick_timer,
        .name = "pomo_tick",
        .skip_unhandled_events = true,
    };
    if (esp_timer_create(&tick_args, &s_tick_timer) == ESP_OK) {
        (void)esp_timer_start_periodic(s_tick_timer, APP_TICK_PERIOD_US);
    } else {
        ESP_LOGE(TAG, "Failed to create periodic tick timer");
    }

    s_input_ready = true;
    ESP_LOGI(TAG, "Ready: battery=%d audio=%d motion_hw=%d",
             s_battery_hw_ready, s_audio_hw_ready, s_motion_hw_present);
}
