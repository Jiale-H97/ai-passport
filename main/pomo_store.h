// main/pomo_store.h
// Async NVS persistence worker for Pomodoro settings and statistics.
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "pomo_model.h"

bool pomo_store_init(pomo_model_t *model);
void pomo_store_request_save(const pomo_model_t *model);
bool pomo_store_flush_and_stop(uint32_t timeout_ms);
bool pomo_store_has_error(void);
