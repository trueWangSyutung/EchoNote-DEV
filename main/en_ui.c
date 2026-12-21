// main/en_ui.c —— EchoNote 自研 LVGL 界面(design §3/§4.4/§8)。
// GB2312 全字符霞鹜文楷 + 配对二维码 + 四页(待机/录音/配对/信息)。
// 明确不用 demo 的 ui_pixel 壳(AGENTS 强制重设计);LVGL 操作一律在持锁上下文。
#include "en_app.h"

#include "bsp_display.h"
#include "bsp_battery.h"
#include "bsp_button.h"

#include "lvgl.h"
#include "esp_mac.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "esp_random.h"
#include "esp_system.h"

#include <stdio.h>
#include <string.h>

static const char *TAG = "en_ui";

// GB2312 全字符字体(assets/fonts/echonote_cjk_20.c,line_height 23)。
LV_FONT_DECLARE(echonote_cjk_20);
static lv_font_t s_font;   // 可写副本,fallback 到 Montserrat 20 供 LVGL 图标使用

// 设计 §3.3 深色主题色板(本产品 token,非 Miuix 默认)。
#define C_BG      0x101113
#define C_CARD    0x1C1E21
#define C_ACCENT  0x52D5B6
#define C_TEXT    0xF2F3F5
#define C_SUB     0xA2A8B2
#define C_REC     0xFF7777

typedef enum { PAGE_HOME = 0, PAGE_REC, PAGE_PAIR, PAGE_INFO } en_page_t;

static lv_obj_t *s_scr;
static lv_obj_t *s_page_root;
static en_page_t  s_page;
static bool       s_fonts_ready;

// 动态控件(切页时重建,可能为 NULL)。
static lv_obj_t *w_status;     // 首页/录音页状态
static lv_obj_t *w_timer;      // 录音页计时
static lv_obj_t *w_bar;        // 录音页电平条
static lv_obj_t *w_stat2;      // 录音/信息副统计
static lv_obj_t *w_heap;       // 信息页内存
static lv_obj_t *w_pair_tip;   // 配对页提示
static lv_obj_t *w_qr;         // 二维码控件

// 配对 nonce(design §4.4:128bit,120s 时效,仅供发现/配对挑战)。
static char     s_pair_url[112];
static uint8_t  s_nonce[16];
static int64_t  s_nonce_deadline_us;

void en_app_device_id(char out[13])
{
    uint8_t mac[6] = { 0 };
    esp_read_mac(mac, ESP_MAC_BT);
    snprintf(out, 13, "%02X%02X%02X%02X%02X%02X", mac[0], mac[1], mac[2],
             mac[3], mac[4], mac[5]);
}

const char *en_app_firmware_version(void) { return "1.0.0"; }

// ---- 布局小工具(调用方已持 LVGL 锁)----
static void fonts_init(void)
{
    if (s_fonts_ready) return;
    s_font = echonote_cjk_20;
    s_font.fallback = &lv_font_montserrat_20;
    s_fonts_ready = true;
}

// 承载自身文本的卡片:必须是真正的 lv_label(在容器 lv_obj 上调用
// lv_label_set_text* 会越界写 label 结构体之后的内存 -> Store access fault)。
// 高度取 LV_SIZE_CONTENT,按实际文本行数自适应,避免最后一行被裁。
static lv_obj_t *add_text_card(int x, int y, int w, uint32_t color)
{
    lv_obj_t *l = lv_label_create(s_page_root);
    lv_obj_set_pos(l, x, y);
    lv_obj_set_width(l, w);
    lv_obj_set_style_radius(l, 14, 0);
    lv_obj_set_style_bg_color(l, lv_color_hex(C_CARD), 0);
    lv_obj_set_style_bg_opa(l, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(l, 0, 0);
    lv_obj_set_style_pad_all(l, 8, 0);
    lv_obj_set_style_text_line_space(l, 2, 0);
    lv_obj_set_style_text_font(l, &s_font, 0);
    lv_obj_set_style_text_color(l, lv_color_hex(color), 0);
    lv_label_set_long_mode(l, LV_LABEL_LONG_WRAP);
    lv_obj_set_height(l, LV_SIZE_CONTENT);
    lv_obj_clear_flag(l, LV_OBJ_FLAG_SCROLLABLE);
    return l;
}

static lv_obj_t *add_label(lv_obj_t *parent, int x, int y, uint32_t color,
                           lv_text_align_t align, int width)
{
    lv_obj_t *l = lv_label_create(parent);
    lv_obj_set_style_text_font(l, &s_font, 0);
    lv_obj_set_style_text_color(l, lv_color_hex(color), 0);
    lv_obj_set_style_text_align(l, align, 0);
    lv_label_set_long_mode(l, LV_LABEL_LONG_WRAP);
    if (width > 0) lv_obj_set_width(l, width);
    lv_obj_set_pos(l, x, y);
    return l;
}

static lv_obj_t *add_title(const char *text)
{
    lv_obj_t *l = lv_label_create(s_page_root);
    lv_obj_set_style_text_font(l, &s_font, 0);
    lv_obj_set_style_text_color(l, lv_color_hex(C_ACCENT), 0);
    lv_label_set_text(l, text);
    lv_obj_align(l, LV_ALIGN_TOP_MID, 0, 6);
    return l;
}

// ---- 页面构建 ----
static void build_home(void)
{
    add_title("EchoNote 录音终端");

    lv_obj_t *dev = add_text_card(14, 40, 212, C_TEXT);
    char id[13];
    en_app_device_id(id);
    lv_label_set_text_fmt(dev, "设备  AI Passport\nID  %s\n固件  v%s  协议 v1", id,
                          en_app_firmware_version());

    w_status = add_text_card(14, 132, 212, C_SUB);
    lv_label_set_text(w_status, "状态");

    lv_obj_t *hint = add_text_card(14, 224, 212, C_SUB);
    lv_label_set_text(hint,
        "OK  开始录音\n上  配对二维码\n下  设备信息");
}

static void build_rec(void)
{
    add_title("正在录音");

    w_timer = add_label(s_page_root, 0, 40, C_TEXT, LV_TEXT_ALIGN_CENTER, 240);
    lv_label_set_text(w_timer, "00:00");

    w_bar = lv_bar_create(s_page_root);
    lv_obj_set_size(w_bar, 200, 16);
    lv_obj_set_pos(w_bar, 20, 104);
    lv_bar_set_range(w_bar, 0, 100);
    lv_obj_set_style_bg_color(w_bar, lv_color_hex(0x203E37), LV_PART_MAIN);
    lv_obj_set_style_bg_color(w_bar, lv_color_hex(C_ACCENT), LV_PART_INDICATOR);
    lv_obj_set_style_radius(w_bar, 8, LV_PART_MAIN);
    lv_obj_set_style_radius(w_bar, 8, LV_PART_INDICATOR);

    w_stat2 = add_text_card(14, 138, 212, C_SUB);
    lv_label_set_text(w_stat2, "标记 0   缺口 0\n已发块 0   蓝牙 未连接");

    lv_obj_t *hint = add_text_card(14, 214, 212, C_SUB);
    lv_label_set_text(hint, "OK 标记   下长按 暂停/恢复\nOK长按 结束录音");
}

static void new_nonce_and_url(void)
{
    esp_fill_random(s_nonce, sizeof(s_nonce));
    char id[13];
    en_app_device_id(id);
    char hex[33];
    for (int i = 0; i < 16; i++) snprintf(&hex[i * 2], 3, "%02x", s_nonce[i]);
    // design §4.4 scheme。广播筛选 ID(truncated SHA-256)与一次性挑战为待冻结的
    // 固件增量,尚未在此实现;二维码当前用于发现/引导配对。
    snprintf(s_pair_url, sizeof(s_pair_url),
             "echonote://pair?v=1&device_id=%s&board=passport&nonce=%s", id, hex);
    s_nonce_deadline_us = esp_timer_get_time() + 120LL * 1000 * 1000;
}

static void build_pair(void)
{
    add_title("配对二维码");
    new_nonce_and_url();

    w_qr = lv_qrcode_create(s_page_root);
    lv_qrcode_set_size(w_qr, 150);
    lv_qrcode_set_dark_color(w_qr, lv_color_hex(C_TEXT));
    lv_qrcode_set_light_color(w_qr, lv_color_hex(C_BG));
    lv_qrcode_set_quiet_zone(w_qr, true);
    lv_obj_align(w_qr, LV_ALIGN_TOP_MID, 0, 34);
    if (lv_qrcode_update(w_qr, s_pair_url, strlen(s_pair_url)) != LV_RESULT_OK) {
        ESP_LOGE(TAG, "二维码编码失败");
    }

    w_pair_tip = add_label(s_page_root, 12, 196, C_SUB, LV_TEXT_ALIGN_CENTER, 216);
    lv_label_set_text(w_pair_tip, "用手机 App 扫码连接");

    lv_obj_t *hint = add_text_card(14, 220, 212, C_SUB);
    lv_label_set_text(hint, "OK 刷新二维码   上键 返回");
}

static void build_info(void)
{
    add_title("设备信息");

    char id[13];
    en_app_device_id(id);
    w_status = add_text_card(14, 40, 212, C_TEXT);   // 承载设备信息(含电量/内存行)
    lv_label_set_text_fmt(w_status,
        "型号  AI Passport\n芯片  ESP32-C3\n固件  v%s\n协议  EchoNote v1\n"
        "设备  %s\n电量  --\n空闲  --", en_app_firmware_version(), id);
    lv_obj_t *hint = add_text_card(14, 260, 212, C_SUB);
    lv_label_set_text(hint, "任意键 返回");
}

static void select_page(en_page_t p)
{
    s_page = p;
    w_status = w_timer = w_bar = w_stat2 = w_heap = w_pair_tip = w_qr = NULL;
    lv_obj_clean(s_page_root);
    switch (p) {
    case PAGE_HOME: build_home(); break;
    case PAGE_REC:  build_rec();  break;
    case PAGE_PAIR: build_pair(); break;
    case PAGE_INFO: build_info(); break;
    }
}

// ---- 动态刷新(假定已持锁)----
static void ui_draw(void)
{
    bool conn = en_ble_connected();
    bool bound = en_ble_bound();
    en_rec_state_t st = en_stream_state();
    int battery = bsp_battery_soc();
    uint32_t code;
    bool pairing = en_ble_pairing_pending(&code);

    if (pairing) {
        // 数值比较确认覆盖当前页提示。
        if (w_status)
            lv_label_set_text_fmt(w_status, "配对确认  %03u %03u  按OK",
                                  (unsigned)(code / 1000), (unsigned)(code % 1000));
        else if (w_pair_tip)
            lv_label_set_text_fmt(w_pair_tip, "配对确认 %03u %03u 按OK接受",
                                  (unsigned)(code / 1000), (unsigned)(code % 1000));
        return;
    }

    const char *link = bound ? "已绑定" : (conn ? "已连接" : "未连接");

    switch (s_page) {
    case PAGE_HOME:
        if (w_status) {
            lv_label_set_text_fmt(w_status, "蓝牙  %s\n电量  %d%%\n录音  待机",
                                  link, battery);
        }
        break;
    case PAGE_REC: {
        uint32_t ms = en_stream_elapsed_ms();
        if (w_timer)
            lv_label_set_text_fmt(w_timer, st == EN_REC_PAUSED ? "已暂停 %02u:%02u" : "%02u:%02u",
                                  (unsigned)(ms / 60000), (unsigned)((ms / 1000) % 60));
        if (w_bar) lv_bar_set_value(w_bar, st == EN_REC_RUNNING ? en_stream_level() : 0, LV_ANIM_OFF);
        if (w_stat2)
            lv_label_set_text_fmt(w_stat2, "标记 %lu   缺口 %lu\n已发块 %lu   蓝牙 %s",
                                  (unsigned long)en_stream_marker_count(),
                                  (unsigned long)en_stream_gap_count(),
                                  (unsigned long)en_stream_next_block_seq(), link);
        break;
    }
    case PAGE_PAIR: {
        if (w_pair_tip) {
            int64_t left = (s_nonce_deadline_us - esp_timer_get_time()) / (1000 * 1000);
            if (left <= 0) {
                new_nonce_and_url();
                if (w_qr) lv_qrcode_update(w_qr, s_pair_url, strlen(s_pair_url));
                left = 120;
            }
            lv_label_set_text_fmt(w_pair_tip, "用手机 App 扫码连接   剩余 %llds",
                                  (long long)left);
        }
        break;
    }
    case PAGE_INFO:
        if (w_status) {
            char id[13];
            en_app_device_id(id);
            lv_label_set_text_fmt(w_status,
                "型号  AI Passport\n芯片  ESP32-C3\n固件  v%s\n协议  EchoNote v1\n"
                "设备  %s\n电量  %d%%\n空闲  %u KB",
                en_app_firmware_version(), id, battery,
                (unsigned)(esp_get_free_heap_size() / 1024));
        }
        break;
    }
}

static void ui_update_now(void)
{
    if (!s_scr) return;
    if (bsp_lvgl_lock(500)) {
        ui_draw();
        bsp_lvgl_unlock();
    }
}

static void timer_cb(lv_timer_t *t)
{
    (void)t;
    ui_draw();   // 已在 LVGL 线程,内部持锁
}

esp_err_t en_ui_init(void)
{
    if (!bsp_lvgl_lock(1000)) return ESP_ERR_TIMEOUT;
    fonts_init();

    s_scr = lv_obj_create(NULL);
    lv_obj_set_style_bg_color(s_scr, lv_color_hex(C_BG), 0);
    lv_obj_set_style_bg_opa(s_scr, LV_OPA_COVER, 0);
    lv_obj_clear_flag(s_scr, LV_OBJ_FLAG_SCROLLABLE);

    s_page_root = lv_obj_create(s_scr);
    lv_obj_set_size(s_page_root, 240, 320);
    lv_obj_set_pos(s_page_root, 0, 0);
    lv_obj_set_style_bg_opa(s_page_root, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(s_page_root, 0, 0);
    lv_obj_set_style_radius(s_page_root, 0, 0);
    lv_obj_set_style_pad_all(s_page_root, 0, 0);
    lv_obj_clear_flag(s_page_root, LV_OBJ_FLAG_SCROLLABLE);

    select_page(PAGE_HOME);
    ui_draw();
    lv_screen_load(s_scr);
    bsp_lvgl_unlock();

    lv_timer_create(timer_cb, 120, NULL);
    ESP_LOGI(TAG, "EchoNote UI 就绪(中文+二维码)");
    return ESP_OK;
}

void en_ui_refresh(void) { ui_update_now(); }

void en_ui_render_boot_ok(const char *diag)
{
    if (diag) ESP_LOGI(TAG, "boot: %s", diag);
}

// 由 main 的 input 任务调用(未持 LVGL 锁)。
// 先执行非 UI 动作(避免在持 LVGL 锁时调用 NimBLE/编码路径),再在锁内重建界面。
void en_ui_handle_key(int btn, int ev)
{
    bsp_btn_t b = (bsp_btn_t)btn;
    bsp_btn_ev_t e = (bsp_btn_ev_t)ev;
    uint32_t code;

    // 配对数值确认优先拦截(任意页)。
    if (en_ble_pairing_pending(&code)) {
        if (e == BSP_BTN_CLICK && b == BSP_BTN_OK) en_ble_confirm_pairing(true);
        else if ((e == BSP_BTN_CLICK || e == BSP_BTN_LONG) && b == BSP_BTN_UP) en_ble_confirm_pairing(false);
        ui_update_now();
        return;
    }
    if (e != BSP_BTN_CLICK && e != BSP_BTN_LONG) return;

    en_rec_state_t st = en_stream_state();
    en_page_t target = s_page;
    bool rebuild = false;   // 需要 select_page 重建
    bool refresh = false;   // 仅刷新动态字段

    switch (s_page) {
    case PAGE_HOME:
        if (b == BSP_BTN_OK && e == BSP_BTN_CLICK) {
            en_stream_start(); target = PAGE_REC; rebuild = true;
        } else if (b == BSP_BTN_DOWN && e == BSP_BTN_LONG) {
            en_stream_start(); target = PAGE_REC; rebuild = true;
        } else if (b == BSP_BTN_UP && e == BSP_BTN_CLICK) {
            target = PAGE_PAIR; rebuild = true;
        } else if (b == BSP_BTN_DOWN && e == BSP_BTN_CLICK) {
            target = PAGE_INFO; rebuild = true;
        }
        break;
    case PAGE_REC:
        if (b == BSP_BTN_OK && e == BSP_BTN_CLICK) {
            en_stream_mark(); refresh = true;
        } else if (b == BSP_BTN_DOWN && e == BSP_BTN_LONG) {
            if (st == EN_REC_RUNNING) en_stream_pause();
            else if (st == EN_REC_PAUSED) en_stream_resume();
            refresh = true;
        } else if (b == BSP_BTN_OK && e == BSP_BTN_LONG) {
            en_stream_stop(); target = PAGE_HOME; rebuild = true;
        }
        break;
    case PAGE_PAIR:
        if (b == BSP_BTN_OK && e == BSP_BTN_CLICK) {
            refresh = true;   // 锁内刷新 nonce + 重绘二维码
        } else if ((b == BSP_BTN_UP || b == BSP_BTN_DOWN) && e == BSP_BTN_CLICK) {
            target = PAGE_HOME; rebuild = true;
        }
        break;
    case PAGE_INFO:
        if (e == BSP_BTN_CLICK) { target = PAGE_HOME; rebuild = true; }
        break;
    }

    if (!bsp_lvgl_lock(500)) return;
    if (rebuild) {
        select_page(target);
    } else if (refresh && s_page == PAGE_PAIR) {
        new_nonce_and_url();
        if (w_qr) lv_qrcode_update(w_qr, s_pair_url, strlen(s_pair_url));
    }
    ui_draw();
    bsp_lvgl_unlock();
}
