// main/pomo_audio.c
#include "pomo_audio.h"

#include "bsp_audio.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

#include <math.h>
#include <stddef.h>
#include <stdint.h>

#define AUDIO_SAMPLE_RATE   16000U
#define AUDIO_CHUNK_SAMPLES 256U
#define AUDIO_LUT_SIZE      256U

#define CMD_SFX_MASK        0x0FU
#define CMD_SUSPEND         (1U << 8)
#define CMD_RESUME          (1U << 9)
#define CMD_STOP            (1U << 10)

typedef struct {
    uint16_t freq_hz; /* 0 = silence rest */
    uint16_t dur_ms;
    uint16_t amp;
} pomo_note_t;

static const pomo_note_t k_sfx_start[] = {
    { 523, 95, 7200 },
    { 659, 130, 7600 },
};

static const pomo_note_t k_sfx_pause[] = {
    { 494, 85, 6500 },
    { 392, 120, 6200 },
};

static const pomo_note_t k_sfx_focus_done[] = {
    { 523, 140, 8200 },
    { 659, 140, 8400 },
    { 784, 160, 8600 },
    { 0,    70,    0 },
    { 1047, 290, 8800 },
};

static const pomo_note_t k_sfx_break_done[] = {
    { 784, 130, 8000 },
    { 659, 130, 8000 },
    { 587, 210, 7600 },
};

static const pomo_note_t k_sfx_preview[] = {
    { 659, 100, 7400 },
};

static const char *TAG = "pomo_audio";

static int16_t s_sine_lut[AUDIO_LUT_SIZE];
static bool s_lut_ready;
static bool s_hw_ready;
static volatile bool s_suspended;
static volatile bool s_cancel;
static volatile uint8_t s_volume_pct = 70;
static TaskHandle_t s_task;
static SemaphoreHandle_t s_done;
static SemaphoreHandle_t s_suspend_ack;
static int16_t s_pcm_buf[AUDIO_CHUNK_SAMPLES];

static void init_sine_lut(void) {
    if (s_lut_ready) return;
    const double two_pi = 6.28318530717958647692;
    for (size_t i = 0; i < AUDIO_LUT_SIZE; ++i) {
        s_sine_lut[i] = (int16_t)(sin(two_pi * (double)i / (double)AUDIO_LUT_SIZE) * 32767.0);
    }
    s_lut_ready = true;
}

static void play_sequence(const pomo_note_t *notes, size_t count) {
    if (!s_hw_ready || s_suspended || s_volume_pct == 0) return;

    if (bsp_audio_set_format(AUDIO_SAMPLE_RATE, 16, 1) != ESP_OK) {
        ESP_LOGW(TAG, "Audio set format failed");
        return;
    }
    bsp_audio_set_volume(s_volume_pct);

    uint32_t phase_q24 = 0;
    for (size_t i = 0; i < count && !s_cancel && !s_suspended; ++i) {
        const pomo_note_t *note = &notes[i];
        const uint32_t total = ((uint32_t)AUDIO_SAMPLE_RATE * note->dur_ms) / 1000U;
        const uint32_t attack = AUDIO_SAMPLE_RATE / 120U;  /* ~8 ms */
        const uint32_t release = total > 240U ? (total / 3U) : (total / 2U);
        const uint32_t step_q24 =
            (uint32_t)(((uint64_t)note->freq_hz << 24) / AUDIO_SAMPLE_RATE);

        uint32_t pos = 0;
        while (pos < total && !s_cancel && !s_suspended) {
            uint32_t n = total - pos;
            if (n > AUDIO_CHUNK_SAMPLES) n = AUDIO_CHUNK_SAMPLES;
            for (uint32_t k = 0; k < n; ++k) {
                const uint32_t idx = pos + k;
                if (note->freq_hz == 0) {
                    s_pcm_buf[k] = 0;
                    continue;
                }
                int32_t env = 256;
                if (attack > 0 && idx < attack) {
                    env = (int32_t)((idx * 256U) / attack);
                } else if (release > 0 && (total - idx) < release) {
                    env = (int32_t)(((total - idx) * 256U) / release);
                }
                const int32_t sample = s_sine_lut[(phase_q24 >> 16) & 0xFFU];
                phase_q24 += step_q24;
                s_pcm_buf[k] = (int16_t)(((sample * (int32_t)note->amp) >> 15) * env >> 8);
            }
            if (bsp_audio_write(s_pcm_buf, n * sizeof(int16_t)) != ESP_OK) {
                ESP_LOGW(TAG, "Audio write failed");
                return;
            }
            pos += n;
        }
    }
}

static void dispatch_sfx(pomo_sfx_t sfx) {
    switch (sfx) {
        case POMO_SFX_START:
            play_sequence(k_sfx_start, sizeof(k_sfx_start) / sizeof(k_sfx_start[0]));
            break;
        case POMO_SFX_PAUSE:
            play_sequence(k_sfx_pause, sizeof(k_sfx_pause) / sizeof(k_sfx_pause[0]));
            break;
        case POMO_SFX_FOCUS_DONE:
            play_sequence(k_sfx_focus_done,
                          sizeof(k_sfx_focus_done) / sizeof(k_sfx_focus_done[0]));
            break;
        case POMO_SFX_BREAK_DONE:
            play_sequence(k_sfx_break_done,
                          sizeof(k_sfx_break_done) / sizeof(k_sfx_break_done[0]));
            break;
        case POMO_SFX_PREVIEW:
            play_sequence(k_sfx_preview,
                          sizeof(k_sfx_preview) / sizeof(k_sfx_preview[0]));
            break;
        default:
            break;
    }
}

static void audio_task(void *arg) {
    (void)arg;
    for (;;) {
        uint32_t bits = 0;
        if (xTaskNotifyWait(0, UINT32_MAX, &bits, portMAX_DELAY) != pdTRUE) {
            continue;
        }
        if (bits & CMD_STOP) {
            break;
        }
        if (bits & CMD_SUSPEND) {
            if (s_hw_ready && !s_suspended) {
                (void)bsp_audio_sleep();
                s_suspended = true;
            }
            if (s_suspend_ack) {
                xSemaphoreGive(s_suspend_ack);
            }
            continue;
        }
        if (bits & CMD_RESUME) {
            if (s_hw_ready && s_suspended) {
                if (bsp_audio_wake() == ESP_OK) {
                    s_suspended = false;
                } else {
                    ESP_LOGW(TAG, "Audio wake failed");
                }
            }
            continue;
        }
        const uint32_t sfx = bits & CMD_SFX_MASK;
        if (sfx != 0) {
            s_cancel = false;
            dispatch_sfx((pomo_sfx_t)sfx);
        }
    }
    if (s_done) {
        xSemaphoreGive(s_done);
    }
    for (;;) {
        vTaskSuspend(NULL);
    }
}

bool pomo_audio_start(bool hw_ready, uint8_t initial_volume_pct) {
    if (s_task) return true;
    init_sine_lut();
    s_hw_ready = hw_ready;
    s_volume_pct = initial_volume_pct;
    s_suspended = false;
    s_cancel = false;

    if (!s_hw_ready) {
        ESP_LOGW(TAG, "Audio BSP unavailable; running silently");
        return false;
    }

    s_done = xSemaphoreCreateBinary();
    s_suspend_ack = xSemaphoreCreateBinary();
    if (!s_done || !s_suspend_ack ||
        xTaskCreate(audio_task, "pomo_audio", 3584, NULL, 4, &s_task) != pdPASS) {
        ESP_LOGE(TAG, "Failed to create audio worker task");
        if (s_done) { vSemaphoreDelete(s_done); s_done = NULL; }
        if (s_suspend_ack) { vSemaphoreDelete(s_suspend_ack); s_suspend_ack = NULL; }
        s_hw_ready = false;
        return false;
    }
    return true;
}

void pomo_audio_set_volume(uint8_t volume_pct) {
    s_volume_pct = volume_pct > 100 ? 100 : volume_pct;
}

void pomo_audio_play(pomo_sfx_t sfx) {
    if (!s_task || !s_hw_ready || s_suspended || s_volume_pct == 0) return;
    s_cancel = true;
    (void)xTaskNotify(s_task, (uint32_t)sfx & CMD_SFX_MASK, eSetValueWithOverwrite);
}

void pomo_audio_cancel(void) {
    s_cancel = true;
}

void pomo_audio_suspend(void) {
    if (!s_task || !s_hw_ready || s_suspended) return;
    s_cancel = true;
    (void)xSemaphoreTake(s_suspend_ack, 0);
    (void)xTaskNotify(s_task, CMD_SUSPEND, eSetValueWithOverwrite);
    (void)xSemaphoreTake(s_suspend_ack, pdMS_TO_TICKS(1500));
}

void pomo_audio_resume(void) {
    if (!s_task || !s_hw_ready || !s_suspended) return;
    (void)xTaskNotify(s_task, CMD_RESUME, eSetValueWithOverwrite);
}

bool pomo_audio_stop(uint32_t timeout_ms) {
    if (!s_task) return true;
    s_cancel = true;
    (void)xTaskNotify(s_task, CMD_STOP, eSetValueWithOverwrite);
    bool stopped = false;
    if (s_done && xSemaphoreTake(s_done, pdMS_TO_TICKS(timeout_ms)) == pdTRUE) {
        stopped = true;
    }
    if (stopped) {
        vTaskDelete(s_task);
        s_task = NULL;
        if (s_done) { vSemaphoreDelete(s_done); s_done = NULL; }
        if (s_suspend_ack) { vSemaphoreDelete(s_suspend_ack); s_suspend_ack = NULL; }
    }
    return stopped;
}
