// main/pomo_store.c
#include "pomo_store.h"

#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "nvs.h"
#include "nvs_flash.h"

#define POMO_NVS_NAMESPACE "pomo_v1"
#define POMO_NVS_KEY       "state"

static const char *TAG = "pomo_store";

static QueueHandle_t s_queue;
static TaskHandle_t s_task;
static SemaphoreHandle_t s_done;
static nvs_handle_t s_nvs;
static bool s_ready;
static volatile bool s_stop_requested;
static volatile bool s_error;

static void write_blob(const pomo_blob_t *blob) {
    esp_err_t err = nvs_set_blob(s_nvs, POMO_NVS_KEY, blob, sizeof(*blob));
    if (err == ESP_OK) {
        err = nvs_commit(s_nvs);
    }
    if (err != ESP_OK) {
        s_error = true;
        ESP_LOGE(TAG, "NVS save failed: %s", esp_err_to_name(err));
    }
}

static void save_task(void *arg) {
    (void)arg;
    pomo_blob_t blob;
    for (;;) {
        if (xQueueReceive(s_queue, &blob, pdMS_TO_TICKS(100)) == pdTRUE) {
            write_blob(&blob);
        }
        if (s_stop_requested) {
            while (xQueueReceive(s_queue, &blob, 0) == pdTRUE) {
                write_blob(&blob);
            }
            break;
        }
    }
    if (s_done) {
        xSemaphoreGive(s_done);
    }
    for (;;) {
        vTaskSuspend(NULL);
    }
}

bool pomo_store_init(pomo_model_t *model) {
    if (!model) return false;
    if (s_ready) return true;

    pomo_model_init(model);

    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_LOGW(TAG, "NVS partition needs recovery: %s", esp_err_to_name(err));
        err = nvs_flash_erase();
        if (err == ESP_OK) {
            err = nvs_flash_init();
        }
    }
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "NVS init failed: %s", esp_err_to_name(err));
        s_error = true;
        return false;
    }

    err = nvs_open(POMO_NVS_NAMESPACE, NVS_READWRITE, &s_nvs);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "NVS open failed: %s", esp_err_to_name(err));
        s_error = true;
        return false;
    }

    pomo_blob_t blob;
    size_t size = 0;
    err = nvs_get_blob(s_nvs, POMO_NVS_KEY, NULL, &size);
    if (err == ESP_OK && size > 0 && size <= sizeof(blob)) {
        err = nvs_get_blob(s_nvs, POMO_NVS_KEY, &blob, &size);
        if (err == ESP_OK && pomo_model_decode_blob_bytes(&blob, size, model)) {
            ESP_LOGI(TAG, "Restored state (size=%u): total=%lu, streak=%lu",
                     (unsigned)size,
                     (unsigned long)model->stats.total_pomodoros,
                     (unsigned long)model->stats.current_streak);
        } else {
            ESP_LOGW(TAG, "Stored state invalid or version mismatch; using defaults");
        }
    } else if (err == ESP_OK) {
        ESP_LOGW(TAG, "Stored state size %u unexpected; using defaults",
                 (unsigned)size);
    } else if (err != ESP_ERR_NVS_NOT_FOUND) {
        ESP_LOGW(TAG, "NVS read failed (%s); using defaults", esp_err_to_name(err));
    }

    s_queue = xQueueCreate(1, sizeof(pomo_blob_t));
    s_done = xSemaphoreCreateBinary();
    s_stop_requested = false;
    if (!s_queue || !s_done ||
        xTaskCreate(save_task, "pomo_save", 3072, NULL, 3, &s_task) != pdPASS) {
        ESP_LOGE(TAG, "Failed to create NVS worker task");
        if (s_queue) { vQueueDelete(s_queue); s_queue = NULL; }
        if (s_done) { vSemaphoreDelete(s_done); s_done = NULL; }
        nvs_close(s_nvs);
        s_error = true;
        return false;
    }

    s_ready = true;
    return true;
}

void pomo_store_request_save(const pomo_model_t *model) {
    if (!s_ready || !model || s_stop_requested || !s_queue) return;
    pomo_blob_t blob;
    pomo_model_encode_blob(model, &blob);
    (void)xQueueOverwrite(s_queue, &blob);
}

bool pomo_store_flush_and_stop(uint32_t timeout_ms) {
    if (!s_ready) return true;
    s_stop_requested = true;
    bool stopped = false;
    if (s_done && xSemaphoreTake(s_done, pdMS_TO_TICKS(timeout_ms)) == pdTRUE) {
        stopped = true;
    }
    if (stopped && s_task) {
        vTaskDelete(s_task);
        s_task = NULL;
    }
    if (stopped) {
        if (s_queue) { vQueueDelete(s_queue); s_queue = NULL; }
        if (s_done) { vSemaphoreDelete(s_done); s_done = NULL; }
        nvs_close(s_nvs);
        s_ready = false;
    }
    return stopped;
}

bool pomo_store_has_error(void) {
    return s_error;
}
