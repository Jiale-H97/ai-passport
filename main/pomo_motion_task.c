// main/pomo_motion_task.c
#include "pomo_motion_task.h"

#include "bsp_motion.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

#define MOTION_POLL_MS 25U

static const char *TAG = "pomo_motion";

static TaskHandle_t s_task;
static SemaphoreHandle_t s_done;
static pomo_motion_event_cb_t s_ev_cb;
static pomo_motion_status_cb_t s_status_cb;
static void *s_user;

static volatile bool s_hw_present;
static volatile bool s_enabled = true;
static volatile bool s_paused;
static volatile bool s_recal_req;
static volatile bool s_stop_req;

static void motion_task(void *arg) {
    (void)arg;
    /* Standard edition has no QMI8658A; treat ESP_ERR_NOT_FOUND as normal. */
    esp_err_t init_err = bsp_motion_init(BSP_MOTION_ACCEL);
    if (init_err != ESP_OK) {
        ESP_LOGI(TAG, "IMU unavailable (%s); continuing with buttons only",
                 esp_err_to_name(init_err));
        s_hw_present = false;
        if (s_status_cb) {
            s_status_cb(false, false, s_user);
        }
        if (s_done) {
            xSemaphoreGive(s_done);
        }
        for (;;) {
            if (s_stop_req) break;
            vTaskDelay(pdMS_TO_TICKS(500));
        }
        for (;;) vTaskSuspend(NULL);
    }

    s_hw_present = true;
    ESP_LOGI(TAG, "QMI8658A detected; waiting for fresh samples");
    if (s_status_cb) {
        s_status_cb(true, false, s_user);
    }

    pomo_motion_filter_t filter;
    pomo_motion_init(&filter);
    bool last_live = false;

    while (!s_stop_req) {
        if (s_recal_req) {
            s_recal_req = false;
            pomo_motion_reset_calibration(&filter);
        }

        if (s_paused || !s_enabled) {
            vTaskDelay(pdMS_TO_TICKS(100));
            continue;
        }

        const uint64_t now_ms = (uint64_t)(esp_timer_get_time() / 1000LL);
        bsp_motion_sample_t sample;
        esp_err_t err = bsp_motion_read(&sample);
        if (err == ESP_OK) {
            pomo_motion_event_t ev = pomo_motion_update(&filter, sample.accel, now_ms);
            if (filter.live != last_live) {
                last_live = filter.live;
                if (s_status_cb) {
                    s_status_cb(true, last_live, s_user);
                }
            }
            if (ev != POMO_MOTION_EV_NONE && s_ev_cb) {
                s_ev_cb(ev, s_user);
            }
        } else {
            pomo_motion_check_stall(&filter, now_ms);
            if (filter.live != last_live) {
                last_live = filter.live;
                ESP_LOGW(TAG, "IMU stalled; falling back to buttons");
                if (s_status_cb) {
                    s_status_cb(true, false, s_user);
                }
            }
        }

        vTaskDelay(pdMS_TO_TICKS(MOTION_POLL_MS));
    }

    (void)bsp_motion_deinit();
    if (s_done) {
        xSemaphoreGive(s_done);
    }
    for (;;) {
        vTaskSuspend(NULL);
    }
}

bool pomo_motion_task_start(pomo_motion_event_cb_t ev_cb,
                            pomo_motion_status_cb_t status_cb, void *user) {
    if (s_task) return true;
    s_ev_cb = ev_cb;
    s_status_cb = status_cb;
    s_user = user;
    s_stop_req = false;
    s_paused = false;
    s_recal_req = false;
    s_done = xSemaphoreCreateBinary();
    if (!s_done ||
        xTaskCreate(motion_task, "pomo_imu", 3072, NULL, 3, &s_task) != pdPASS) {
        ESP_LOGW(TAG, "Failed to create IMU worker; buttons only");
        if (s_done) { vSemaphoreDelete(s_done); s_done = NULL; }
        return false;
    }
    return true;
}

void pomo_motion_task_set_enabled(bool enabled) {
    s_enabled = enabled;
    if (enabled) {
        s_recal_req = true;
    }
}

void pomo_motion_task_set_paused(bool paused) {
    if (s_paused && !paused) {
        s_recal_req = true;
    }
    s_paused = paused;
}

void pomo_motion_task_recalibrate(void) {
    s_recal_req = true;
}

bool pomo_motion_task_hw_present(void) {
    return s_hw_present;
}

bool pomo_motion_task_stop(uint32_t timeout_ms) {
    if (!s_task) return true;
    s_stop_req = true;
    bool stopped = false;
    if (s_done && xSemaphoreTake(s_done, pdMS_TO_TICKS(timeout_ms)) == pdTRUE) {
        stopped = true;
    }
    if (stopped) {
        vTaskDelete(s_task);
        s_task = NULL;
        if (s_done) { vSemaphoreDelete(s_done); s_done = NULL; }
    }
    return stopped;
}
