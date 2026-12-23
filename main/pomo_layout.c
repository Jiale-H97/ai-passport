// main/pomo_layout.c
#include "pomo_layout.h"

#include <stdio.h>

void pomo_fmt_mmss(uint32_t seconds, char *buf, size_t len) {
    if (!buf || len == 0) return;
    if (seconds > 99U * 60U + 59U) {
        seconds = 99U * 60U + 59U;
    }
    const uint32_t mins = seconds / 60U;
    const uint32_t secs = seconds % 60U;
    (void)snprintf(buf, len, "%02lu:%02lu", (unsigned long)mins,
                   (unsigned long)secs);
}

void pomo_fmt_battery(int soc, char *buf, size_t len) {
    if (!buf || len == 0) return;
    if (soc < 0) {
        (void)snprintf(buf, len, "--");
        return;
    }
    if (soc > 100) soc = 100;
    (void)snprintf(buf, len, "%d%%", soc);
}

void pomo_fmt_focus_duration(uint32_t total_min, char *buf, size_t len) {
    if (!buf || len == 0) return;
    if (total_min < 60U) {
        (void)snprintf(buf, len, "%lu 分钟", (unsigned long)total_min);
        return;
    }
    const uint32_t hours = total_min / 60U;
    const uint32_t tenths = ((total_min % 60U) * 10U) / 60U;
    if (tenths == 0) {
        (void)snprintf(buf, len, "%lu 小时", (unsigned long)hours);
    } else {
        (void)snprintf(buf, len, "%lu.%lu 小时", (unsigned long)hours,
                       (unsigned long)tenths);
    }
}

void pomo_fmt_date(pomo_date_t d, char *buf, size_t len) {
    if (!buf || len == 0) return;
    (void)snprintf(buf, len, "%04u-%02u-%02u",
                   (unsigned)d.year, (unsigned)d.month, (unsigned)d.day);
}

const char *pomo_weekday_short(uint8_t weekday) {
    static const char *const k_short[7] = {
        "一", "二", "三", "四", "五", "六", "日",
    };
    return k_short[weekday % 7U];
}

const char *pomo_weekday_full(uint8_t weekday) {
    static const char *const k_full[7] = {
        "星期一", "星期二", "星期三", "星期四", "星期五", "星期六", "星期日",
    };
    return k_full[weekday % 7U];
}

const char *pomo_preset_name(uint8_t preset_index) {
    static const char *const k_names[POMO_PRESET_COUNT] = {
        "经典 25/5",
        "快节奏 15/3",
        "深度 45/10",
        "自定义",
    };
    if (preset_index >= POMO_PRESET_COUNT) return k_names[0];
    return k_names[preset_index];
}

const char *pomo_phase_label(const pomo_model_t *model) {
    if (!model) return "专注待机";
    switch (model->state) {
        case POMO_IDLE:
            return "专注待机";
        case POMO_FOCUS_RUNNING:
            return "专注中";
        case POMO_FOCUS_PAUSED:
        case POMO_ABANDON_CONFIRM:
            return "专注暂停";
        case POMO_COMPLETE_FOCUS:
            return "专注完成";
        case POMO_BREAK_RUNNING:
            return (model->next_break_kind == POMO_BREAK_LONG)
                       ? "长休息中"
                       : "短休息中";
        case POMO_BREAK_PAUSED:
            return "休息暂停";
        case POMO_COMPLETE_BREAK:
            return "休息结束";
        default:
            return "专注待机";
    }
}

const char *pomo_setting_label(pomo_setting_id_t id) {
    static const char *const k_labels[POMO_SETTING_COUNT] = {
        "专注时长",
        "短休时长",
        "长休时长",
        "语录展示",
        "当前日期",
        "屏幕亮度",
        "自动息屏",
        "提示音量",
        "自动连播",
        "体感手势",
        "重置统计",
        "返回计时",
    };
    if ((unsigned)id >= (unsigned)POMO_SETTING_COUNT) return "";
    return k_labels[id];
}

void pomo_fmt_setting_value(const pomo_model_t *model, pomo_setting_id_t id,
                            bool motion_hw_present, bool reset_armed,
                            char *buf, size_t len) {
    if (!model || !buf || len == 0) return;
    static const char *const k_quote_labels[POMO_QUOTE_MODES] = {
        "1分轮换",
        "3分轮换",
        "手动切换",
        "关闭",
    };
    static const char *const k_brightness_labels[POMO_BRIGHTNESS_LEVELS] = {
        "低 30%",
        "中 65%",
        "高 90%",
    };
    static const char *const k_auto_off_labels[POMO_AUTO_OFF_LEVELS] = {
        "30 秒",
        "1 分钟",
        "3 分钟",
        "常亮",
    };
    static const char *const k_volume_labels[POMO_VOLUME_LEVELS] = {
        "静音",
        "低 45%",
        "中 70%",
        "高 90%",
    };

    switch (id) {
        case POMO_SETTING_FOCUS_MIN:
            (void)snprintf(buf, len, "%u 分钟",
                           (unsigned)pomo_model_focus_min(model));
            break;
        case POMO_SETTING_SHORT_BREAK_MIN:
            (void)snprintf(buf, len, "%u 分钟",
                           (unsigned)pomo_model_short_break_min(model));
            break;
        case POMO_SETTING_LONG_BREAK_MIN:
            (void)snprintf(buf, len, "%u 分钟",
                           (unsigned)pomo_model_long_break_min(model));
            break;
        case POMO_SETTING_QUOTE_MODE:
            (void)snprintf(buf, len, "%s",
                           k_quote_labels[model->settings.quote_mode %
                                          POMO_QUOTE_MODES]);
            break;
        case POMO_SETTING_DATE: {
            const pomo_date_t d = pomo_epoch_day_to_date(model->today_epoch_day);
            pomo_fmt_date(d, buf, len);
            break;
        }
        case POMO_SETTING_BRIGHTNESS:
            (void)snprintf(buf, len, "%s",
                           k_brightness_labels[model->settings.brightness_level %
                                               POMO_BRIGHTNESS_LEVELS]);
            break;
        case POMO_SETTING_AUTO_OFF:
            (void)snprintf(buf, len, "%s",
                           k_auto_off_labels[model->settings.auto_off_level %
                                             POMO_AUTO_OFF_LEVELS]);
            break;
        case POMO_SETTING_VOLUME:
            (void)snprintf(buf, len, "%s",
                           k_volume_labels[model->settings.volume_level %
                                           POMO_VOLUME_LEVELS]);
            break;
        case POMO_SETTING_AUTO_NEXT:
            (void)snprintf(buf, len, "%s", model->settings.auto_next ? "开" : "关");
            break;
        case POMO_SETTING_MOTION:
            if (!motion_hw_present) {
                (void)snprintf(buf, len, "未检测到");
            } else {
                (void)snprintf(buf, len, "%s",
                               model->settings.motion_enabled ? "开" : "关");
            }
            break;
        case POMO_SETTING_RESET_STATS:
            (void)snprintf(buf, len, "%s", reset_armed ? "再按确认" : "点击重置");
            break;
        case POMO_SETTING_BACK:
            (void)snprintf(buf, len, "确定");
            break;
        case POMO_SETTING_COUNT:
        default:
            buf[0] = '\0';
            break;
    }
}

const char *pomo_timer_hint(const pomo_model_t *model) {
    if (!model) return "上下选 · 确定开始 · 长按设置";
    const bool quotes_on = (model->settings.quote_mode != 3U);
    switch (model->state) {
        case POMO_IDLE:
            return "上下选 · 确定开始 · 长按设置";
        case POMO_FOCUS_RUNNING:
            return quotes_on ? "上下换语录 · 暂停 · 长按放弃"
                             : "确定暂停 · 长按放弃";
        case POMO_FOCUS_PAUSED:
            return quotes_on ? "上下换语录 · 继续 · 长按放弃"
                             : "确定继续 · 长按放弃";
        case POMO_BREAK_RUNNING:
            return quotes_on ? "上下换语录 · 暂停 · 长按跳过"
                             : "确定暂停 · 长按跳过";
        case POMO_BREAK_PAUSED:
            return quotes_on ? "上下换语录 · 继续 · 长按跳过"
                             : "确定继续 · 长按跳过";
        case POMO_ABANDON_CONFIRM:
        case POMO_COMPLETE_FOCUS:
        case POMO_COMPLETE_BREAK:
        default:
            return "上下选 · 确定执行";
    }
}

uint8_t pomo_layout_window_start(uint8_t selected, uint8_t total,
                                 uint8_t visible) {
    if (visible == 0 || total <= visible) return 0;
    if (selected >= total) selected = (uint8_t)(total - 1U);
    if (selected < visible) return 0;
    const uint8_t start = (uint8_t)(selected - visible + 1U);
    const uint8_t max_start = (uint8_t)(total - visible);
    return start > max_start ? max_start : start;
}
