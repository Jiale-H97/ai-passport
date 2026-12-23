// main/pomo_export.h
// Compact QR CSV exporter, streaming CSV/JSON serial exporter, and DATE command parser.
// Pure C11, zero ESP-IDF/LVGL dependencies, zero dynamic allocation.
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "pomo_model.h"

#define POMO_EXPORT_QR_MAX_BYTES 148U

typedef void (*pomo_export_sink_t)(const char *chunk, void *user);

/* Generates compact RFC-4180 CSV guaranteed <= POMO_EXPORT_QR_MAX_BYTES bytes
 * so QR Version <= 7 (ECC Medium) fits cleanly inside the 135x135 widget. */
size_t pomo_export_qr_csv(const pomo_model_t *model, char *buf, size_t len);

/* Streams delimited CSV and JSON blocks containing summary + daily + monthly history. */
void pomo_export_stream_all(const pomo_model_t *model,
                            pomo_export_sink_t sink, void *user);

/* Parses "DATE YYYY-MM-DD" or "DATE YYYY-MM-DD HH:MM:SS".
 * Sets *out_day_sec (0 if time omitted). Returns false on malformed input. */
bool pomo_export_parse_date_cmd(const char *line, pomo_date_t *out_date,
                                uint32_t *out_day_sec);
