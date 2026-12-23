<p align="right">
  <strong>简体中文</strong> · <a href="README.md">English</a>
</p>

# AI Passport 番茄钟应用

为 **FoloToy AI Passport**（ESP32-C3、8 MB Flash、无 PSRAM、240 × 320 圆角竖屏）打造的独立离线番茄钟专注伴侣。

- **兼容模式**：`motion-enhanced` — 标准版与体感版均可通过三颗实体按键完整使用；体感版额外支持翻转暂停/继续、摇一摇确认完成，传感器缺失或超时自动退回按键操作。
- **专注/休息毛主席语录**：内置 18 条毛主席语录，采用中文避头尾（Kinsoku）断行（每行最多 12 字、最多 6 行），支持 `1分轮换` / `3分轮换` / `手动切换` / `关闭`，并在专注或休息期间通过 `UP`/`DOWN` 随时翻阅。
- **日/周/月统计与双通道导出**：NVS v2（带 CRC32，自动兼容迁移 v1）持久化保存近 90 天每日明细与近 12 个月月度汇总。统计页分为 `日 / 周 / 月 / 导出` 四个标签页，支持趋势柱状图、离线扫码二维码摘要（`lv_qrcode`）及 USB 串口完整 CSV/JSON 流式导出。
- **界面**：全新暖黑主题 LVGL 9.5 界面，内嵌 `Noto Sans CJK SC` 简体中文字体子集、右上角电量指示与分级低功耗策略。
- **离线精简**：关闭未使用的 BLE/NimBLE 以节省 Flash 与内部 SRAM。

## 页面与三键操作

1. **主计时页（专注待机 / 专注中 / 休息中）**
   - `UP` / `DOWN` 短按：待机态切换预设（`经典 25/5`、`快节奏 15/3`、`深度 45/10`、`自定义`）；专注/休息中切换上/下一条语录。
   - `OK` 短按：开始 / 暂停 / 继续。
   - `OK` 长按：待机态进入**设置**；专注中弹出**放弃确认**；休息中跳过休息。
   - `UP` 长按：打开**专注统计**；`DOWN` 长按：切换静音/开声。
   - 体感版（可选）：屏幕朝下翻转暂停专注，翻回正面继续。
2. **放弃确认弹窗**（8 秒无操作自动取消）：`UP`/`DOWN` 切换（`继续专注` / `确认放弃`），`OK` 执行。
3. **完成提示页**：`UP`/`DOWN` 切换（`开始短休`/`开始长休`/`跳过休息` 或 `开始专注`/`返回待机`），`OK` 确认并停止提示音。体感版可摇一摇直接继续。
4. **专注统计页（日 / 周 / 月 / 导出）**
   - `UP` / `DOWN` 短按：在 `日`（近 7 日柱状图）、`周`（周一至周日）、`月`（近 6 个月趋势）、`导出`（二维码摘要）间切换。
   - `OK` 短按：图表页一键跳转至 `导出` 页；在 `导出` 页触发 USB 串口输出完整 CSV 与 JSON。
   - `OK` 长按：返回主计时页。
5. **专注设置页**（12 项，4 行滚动窗口）：专注/短休/长休时长、`语录展示`、`当前日期`、屏幕亮度、自动息屏、提示音量、自动连播、体感手势、二次确认`重置统计`、`返回计时`。
6. **日期设置页**：`UP`/`DOWN` 调整年/月/日，`OK` 切换字段或在 `保存并返回` 保存，任意位置长按 `OK` 直接保存返回。

## USB 串口导出与日期同步

通过 [`tools/export_pomodoro_stats.py`](tools/export_pomodoro_stats.py) 同步主机日期并导出完整统计文件：

```bash
# 连接设备后同步日期并导出 CSV 与 JSON
python3 tools/export_pomodoro_stats.py --port /dev/ttyACM0 --sync-date \
  --csv stats.csv --json stats.json

# 或从已保存的串口日志离线解析
python3 tools/export_pomodoro_stats.py --from-stream capture.log \
  --csv stats.csv --json stats.json
```

## 亮度与低功耗策略

- **调暗阶段**：达到息屏超时一半时背光降至 `18%`。
- **息屏待机**：关闭背光（`0%`），挂起 ES8311 音频并暂停 IMU 轮询；任意按键唤醒且吞掉本次唤醒按键，防止误触发。
- **深睡兜底**：仅在**无进行中计时**且息屏满 `15 分钟` 后进入深睡，严格执行 `CW2017 → ES8311 → I2S → I2C → LCD` 断电顺序并恢复 GPIO0 数字上拉唤醒（启动时通过 `key_guard.h` 屏蔽仍按住的唤醒键）。

## 构建与验证

```bash
# 修改 main/ 中界面文案或语录后重新生成字体
python3 tools/gen_pomo_fonts.py

# 静态检查与主机单元测试
./tools/validate.sh --static

# 完整验证（需先激活 ESP-IDF v5.5.3）
source <path-to-esp-idf-v5.5.3>/export.sh
./tools/validate.sh
```

烧录验证后的合并镜像 `build/FoloToy-AI-Passport-full.bin` 到 `0x0`（可能重置原有 NVS 设置）：

```bash
python3 -m esptool --chip esp32c3 -p <port> -b 460800 \
  write-flash 0x0 build/FoloToy-AI-Passport-full.bin
```
