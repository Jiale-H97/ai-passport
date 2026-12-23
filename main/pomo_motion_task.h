// main/pomo_motion_task.h
// Optional QMI8658A worker task for Motion edition; degrades cleanly on Standard.
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "pomo_motion.h"

typedef void (*pomo_motion_event_cb_t)(pomo_motion_event_t ev, void *user);
typedef void (*pomo_motion_status_cb_t)(bool hw_present, bool live, void *user);

bool pomo_motion_task_start(pomo_motion_event_cb_t ev_cb,
                            pomo_motion_status_cb_t status_cb, void *user);
void pomo_motion_task_set_enabled(bool enabled);
void pomo_motion_task_set_paused(bool paused);
void pomo_motion_task_recalibrate(void);
bool pomo_motion_task_hw_present(void);
bool pomo_motion_task_stop(uint32_t timeout_ms);
