// main/en_app.h —— EchoNote 录音终端运行时:模块间共享配置与接口。
// 应用态与任务放 main(BSP 复用),纯逻辑内核在 components/*。流式设计:
// 采集 -> Opus -> 1s 分块 -> BLE 实时下发,设备端只做有界在途缓存,不做长期存储。
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "freertos/FreeRTOS.h"
#include "esp_err.h"

// ---- 音频/封装配置(design §5,与纯模块默认对齐)----
#define EN_SAMPLE_RATE   16000
#define EN_FRAME_MS         20
#define EN_FRAME_SAMPLES   320                       // 20ms @16k
#define EN_FRAME_BYTES     (EN_FRAME_SAMPLES * 2)     // int16 mono = 640 B
#define EN_BITRATE_BPS   16000
#define EN_FRAMES_PER_BLOCK 50                        // ~1 s per wire block

// 在途未确认块的有界缓存(≈ 3 秒),超出按实时语义丢弃并记 GAP。
#define EN_POOL_SLOTS       3

typedef enum {
    EN_REC_OFF = 0,
    EN_REC_RUNNING,
    EN_REC_PAUSED,
    EN_REC_STOPPING,
} en_rec_state_t;

// ---- en_stream:采集+编码+封装 + 1s 分块 ----
esp_err_t en_stream_init(void);
esp_err_t en_stream_start(void);   // 进入 RUNNING,启动 capture/encode 任务
esp_err_t en_stream_pause(void);
esp_err_t en_stream_resume(void);
esp_err_t en_stream_stop(void);    // 收尾:flush 末块,停任务
void      en_stream_mark(void);    // FR-02 重点标记当前采样点
en_rec_state_t en_stream_state(void);
uint32_t  en_stream_elapsed_ms(void);
uint16_t  en_stream_level(void);   // 0..100 波形包络
uint32_t  en_stream_next_block_seq(void);
uint32_t  en_stream_gap_count(void);
uint32_t  en_stream_marker_count(void);

// ---- en_ble:NimBLE EchoNote GATT + 控制分发 + 音频下发 ----
esp_err_t en_ble_start(void);
esp_err_t en_ble_stop(void);
bool      en_ble_connected(void);
bool      en_ble_bound(void);
// 把一个已序列化音频块分片实时下发。0=已入队,-1=未订阅/未连接(丢弃)。
int       en_ble_send_block(uint32_t block_seq, const uint8_t *block, size_t block_len);
// 状态变化后向 DEV_STAT 推送一帧(从持锁上下文之外调用亦可,NimBLE 内部加锁)。
void      en_ble_status_notify(void);
// 配对确认(UI 在设备 OK 长按/短按后调用):接受或拒绝数值比较。
void      en_ble_confirm_pairing(bool accept);
// 若正等待用户确认配对,返回 true 并给出待显示数值;供 UI 轮询。
bool      en_ble_pairing_pending(uint32_t *out_code);

// ---- en_ui:LVGL 自研界面 ----
esp_err_t en_ui_init(void);
void      en_ui_render_boot_ok(const char *diag);
// 处理一个按键事件(在 input 任务里、持 LVGL 锁之前调用)。
void      en_ui_handle_key(int btn, int ev);
void      en_ui_refresh(void);     // 周期刷新计时/电量/状态(lv_timer 里持锁调用)

// 设备标识:来自 NVS/EFuse 的稳定 ID;此处从 MAC 生成,联调后可替换为产线写入。
void      en_app_device_id(char out[13]);
const char *en_app_firmware_version(void);
