<p align="right">
  <a href="README.zh_CN.md">简体中文</a> · <strong>English</strong>
</p>

# AI Passport Pomodoro Timer

A standalone, offline Pomodoro focus companion for **FoloToy AI Passport** (ESP32-C3, 8 MB Flash, no PSRAM, 240 × 320 rounded portrait display).

- **Compatibility mode**: `motion-enhanced` — full experience via the 3 physical buttons on both Standard and Motion editions; adds optional shake/flip gestures on Motion edition with automatic button fallback.
- **Quotes during focus & break**: 18 built-in Mao Zedong quotes with Kinsoku line wrapping (`<= 12` chars/line, `<= 6` lines), configurable rotation (`1 min` / `3 min` / `manual` / `off`), and instant `UP`/`DOWN` switching during active sessions.
- **Multi-period statistics & export**: 90-day daily & 12-month monthly history persisted in NVS (v2 CRC32 blob, automatic migration from v1), presented across `日 / 周 / 月 / 导出` tabs with bar charts, an offline scannable QR code summary (`lv_qrcode`), and full USB Serial CSV/JSON streaming export.
- **UI**: Warm obsidian theme built from scratch in LVGL 9.5 with Simplified Chinese subset fonts (`Noto Sans CJK SC`), battery indicator, and staged low-power screen management.
- **Offline**: BLE/NimBLE disabled to conserve Flash and internal SRAM.

## Screens & Controls

1. **Timer Screen (`专注待机 / 专注中 / 休息中`)**
   - `UP` / `DOWN` click: switch preset when idle (`经典 25/5`, `快节奏 15/3`, `深度 45/10`, `自定义`), or step through the 18 quotes during focus/break.
   - `OK` click: start, pause, or resume.
   - `OK` long press: open **Settings** (when idle), request **Abandon Confirm** (during focus), or skip break.
   - `UP` long press: open **Stats**.
   - `DOWN` long press: toggle mute/unmute.
   - Motion edition (optional): flip face-down to pause focus, flip face-up to resume.
2. **Abandon Confirm Modal** (`8 s` auto-cancel): `UP`/`DOWN` select (`继续专注` / `确认放弃`), `OK` execute.
3. **Completion Screen**: `UP`/`DOWN` select (`开始短休`/`开始长休`/`跳过休息` or `开始专注`/`返回待机`), `OK` confirm (silences chime). Motion edition: shake to continue.
4. **Stats Screen** (`日 / 周 / 月 / 导出`):
   - `UP` / `DOWN` click: switch tabs (`日` 7-day trend, `周` Mon–Sun, `月` 6-month trend, `导出` QR summary).
   - `OK` click: jump to `导出` tab from chart tabs, or stream CSV + JSON over USB Serial when on `导出`.
   - `OK` long press: return to timer.
5. **Settings Screen** (12 items, 4-row scrollable window): focus/short/long durations, quote mode (`语录展示`), current date (`当前日期` editor), brightness, auto screen-off, volume, auto-next, motion gestures, two-step stats reset (`重置统计`), and back.
6. **Date Editor Screen**: `UP`/`DOWN` adjust year/month/day, `OK` advances field or saves on `保存并返回`, `OK` long press saves immediately.

## USB Serial Export & Date Sync

Use [`tools/export_pomodoro_stats.py`](tools/export_pomodoro_stats.py) while the device is connected over USB:

```bash
# Sync host date and export CSV + JSON directly from the device
python3 tools/export_pomodoro_stats.py --port /dev/ttyACM0 --sync-date \
  --csv stats.csv --json stats.json

# Or parse a previously captured serial log offline
python3 tools/export_pomodoro_stats.py --from-stream capture.log \
  --csv stats.csv --json stats.json
```

## Power Management

- **Dim stage**: lowers backlight to `18%` after half of the screen-off timeout.
- **Screen-off stage**: turns backlight to `0%`, suspends ES8311 audio, and pauses IMU polling. Any key wakes immediately and the wake-up press is consumed so it never triggers an unintended action.
- **Deep-sleep fallback**: enters deep sleep after `15 min` of screen-off inactivity **only when no timer is active**, following the verified `CW2017 → ES8311 → I2S → I2C → LCD` shutdown order and restoring GPIO0 digital pull-up wake-up (`key_guard.h` blocks held wake keys on boot).

## Build & Validation

```bash
# Regenerate fonts after changing UI copy or quotes in main/
python3 tools/gen_pomo_fonts.py

# Static checks and host unit tests
./tools/validate.sh --static

# Full gate (requires ESP-IDF v5.5.3 activated)
source <path-to-esp-idf-v5.5.3>/export.sh
./tools/validate.sh
```

Flash the verified merged image `build/FoloToy-AI-Passport-full.bin` at offset `0x0` (may reset existing NVS settings):

```bash
python3 -m esptool --chip esp32c3 -p <port> -b 460800 \
  write-flash 0x0 build/FoloToy-AI-Passport-full.bin
```
