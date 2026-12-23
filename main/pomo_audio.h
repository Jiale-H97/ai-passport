// main/pomo_audio.h
// Dedicated worker task for synthesized ES8311 Pomodoro notification chimes.
#pragma once

#include <stdbool.h>
#include <stdint.h>

typedef enum {
    POMO_SFX_START = 1,
    POMO_SFX_PAUSE,
    POMO_SFX_FOCUS_DONE,
    POMO_SFX_BREAK_DONE,
    POMO_SFX_PREVIEW,
} pomo_sfx_t;

bool pomo_audio_start(bool hw_ready, uint8_t initial_volume_pct);
void pomo_audio_set_volume(uint8_t volume_pct);
void pomo_audio_play(pomo_sfx_t sfx);
void pomo_audio_cancel(void);
void pomo_audio_suspend(void);
void pomo_audio_resume(void);
bool pomo_audio_stop(uint32_t timeout_ms);
