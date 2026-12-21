// main/en_stream.c —— 采集 -> Opus -> 1 s 分块 -> BLE 实时下发(design §5)。
//
// 流式设计:设备不长期存储。capture 任务只做 I2S 读取 + 写入 PCM 环形缓冲,
// encode 任务弹出整帧 -> Opus 编码 -> 按 50 帧(≈1 s)封装成一个音频块 -> 序列化为
// echonote_block 记录 -> en_ble_send_block 实时分片下发。若手机尚未订阅/链路拥塞,
// 块被丢弃并累加 GAP 计数(实时语义:不缓存丢失的历史)。
#include "en_app.h"

#include "bsp_audio.h"

#include "en_opus.h"
#include "en_pcm_ring.h"
#include "en_pack.h"
#include "en_markers.h"
#include "echonote_block.h"
#include "echonote_crc.h"
#include "echonote_frame.h"

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"

#include <string.h>

static const char *TAG = "en_stream";

// PCM 环形缓冲:cap 为 2 的幂且 >= 两帧;16384 B ≈ 25 帧 ≈ 500 ms 抖动余量。
#define PCM_POOL_BYTES 16384
static uint8_t       s_pcm_pool[PCM_POOL_BYTES];
static en_pcm_ring_t s_ring;

// 编码/封装状态(仅 encode 任务访问)。
static en_opus_t s_opus;
static en_pack_t s_pack;                 // ~4.2 KB
static uint8_t   s_enc_frame[EN_FRAME_BYTES];
static uint8_t   s_opus_out[EN_FRAME_BYTES];
static uint8_t   s_block_scratch[EN_BLOCK_MAX_BYTES];
static uint16_t  s_frames_in_block;

// 采集缓冲(仅 capture 任务访问)。
static int16_t s_cap_frame[EN_FRAME_SAMPLES];

// 时间轴/统计(volatile:encode/capture 任务写,UI 线程读)。
static volatile en_rec_state_t s_state;
static volatile bool           s_run;
static volatile uint32_t       s_encoded_samples; // 本会话已编码采样数
static volatile uint32_t       s_next_block_seq;
static volatile uint16_t       s_level;           // 0..100 波形包络
static volatile uint32_t       s_gap_count;
static volatile uint32_t       s_marker_count;
static en_marker_set_t         s_markers;

static TaskHandle_t s_cap_task;
static TaskHandle_t s_enc_task;

// ---- 封装回调:一个完整音频块 -> 序列化 -> 实时下发 ----
static bool on_block_ready(const en_block_hdr_t *h, const uint8_t *payload,
                           size_t payload_len, void *user)
{
    (void)user;
    uint32_t crc = en_crc32(payload, payload_len);
    uint8_t integrity[4] = {
        (uint8_t)(crc), (uint8_t)(crc >> 8), (uint8_t)(crc >> 16), (uint8_t)(crc >> 24)
    };
    en_block_hdr_t hdr = {
        .sequence      = h->sequence,
        .sample_offset = h->sample_offset,
        .frame_count   = h->frame_count,
        .payload_len   = (uint16_t)payload_len,
        .version       = EN_BLK_VERSION,
        .flags         = 0,
    };
    size_t n = en_block_serialize(&hdr, payload, integrity, s_block_scratch,
                                  sizeof(s_block_scratch));
    if (n == (size_t)-1) {
        ESP_LOGE(TAG, "block serialize overflow seq=%u", (unsigned)hdr.sequence);
        return true; // 实时:丢弃,不阻塞后续封装
    }
    if (en_ble_send_block(hdr.sequence, s_block_scratch, n) != 0) {
        s_gap_count++; // 未订阅/链路不可用 -> 记为缺口
    }
    s_next_block_seq = hdr.sequence + 1;
    return true;
}

// ---- 采集任务:priorities 见 design §10(audio_capture=20)----
static void capture_task(void *arg)
{
    (void)arg;
    for (;;) {
        if (!s_run || s_state != EN_REC_RUNNING) {
            vTaskDelay(pdMS_TO_TICKS(10));
            continue;
        }
        if (bsp_audio_read(s_cap_frame, sizeof(s_cap_frame)) != ESP_OK) {
            s_gap_count++;
            vTaskDelay(pdMS_TO_TICKS(5));
            continue;
        }
        int32_t peak = 0;
        for (int i = 0; i < EN_FRAME_SAMPLES; i++) {
            int32_t v = s_cap_frame[i];
            if (v < 0) v = -v;
            if (v > peak) peak = v;
        }
        if (peak > 16383) peak = 16383;
        s_level = (uint16_t)(peak * 100 / 16383);

        en_pcm_ring_write(&s_ring, (const uint8_t *)s_cap_frame, sizeof(s_cap_frame));
        if (s_ring.overrun) {
            s_gap_count++;
            s_ring.overrun = false;
        }
    }
}

// ---- 编码/封装任务:priorities 见 design §10(audio_encode=18)----
static void encode_task(void *arg)
{
    (void)arg;
    for (;;) {
        if (!s_run) {
            vTaskDelay(pdMS_TO_TICKS(10));
            continue;
        }
        if (!en_pcm_ring_read_frame(&s_ring, s_enc_frame)) {
            vTaskDelay(pdMS_TO_TICKS(2));
            continue;
        }
        int n = en_opus_encode(&s_opus, (const int16_t *)s_enc_frame,
                               s_opus_out, sizeof(s_opus_out));
        if (n <= 0) {
            s_gap_count++;
            continue;
        }
        if (en_pack_add_frame(&s_pack, s_opus_out, (uint16_t)n, on_block_ready, NULL) == -2) {
            s_gap_count++; // 背压:实时丢弃当前帧而非回退
        }
        s_encoded_samples += EN_FRAME_SAMPLES;
        if (++s_frames_in_block >= EN_FRAMES_PER_BLOCK) {
            en_pack_flush(&s_pack, on_block_ready, NULL);
            s_frames_in_block = 0;
        }
    }
}

// ---- 生命周期 ----
esp_err_t en_stream_init(void)
{
    en_pcm_ring_init(&s_ring, s_pcm_pool, sizeof(s_pcm_pool), EN_FRAME_BYTES);
    if (!en_opus_init(&s_opus, EN_SAMPLE_RATE, EN_FRAME_MS, EN_BITRATE_BPS)) {
        ESP_LOGE(TAG, "Opus 编码器创建失败");
        return ESP_FAIL;
    }
    en_marker_init(&s_markers, EN_SAMPLE_RATE / 10); // 100 ms 内合并
    s_state = EN_REC_OFF;
    s_run = false;

    if (bsp_audio_set_format(EN_SAMPLE_RATE, 16, 1) != ESP_OK) {
        ESP_LOGE(TAG, "audio set_format 失败");
    }

    if (xTaskCreatePinnedToCore(capture_task, "audio_cap", 4096, NULL, 20, &s_cap_task, 0) != pdPASS) {
        return ESP_ERR_NO_MEM;
    }
    // 编码任务栈需覆盖 Opus SILK 定点编码器的栈占用(实测 12KB 会 Stack protection
    // fault 于 silk_encode_frame_FIX),留足余量到 24KB。
    if (xTaskCreatePinnedToCore(encode_task, "audio_enc", 24576, NULL, 18, &s_enc_task, 0) != pdPASS) {
        vTaskDelete(s_cap_task);
        s_cap_task = NULL;
        return ESP_ERR_NO_MEM;
    }
    return ESP_OK;
}

static void begin_session(void)
{
    en_pcm_ring_reset(&s_ring);
    s_ring.dropped = 0;
    en_pack_init(&s_pack, 0, 0, EN_PACK_SAMPLES_PER_FRAME);
    en_marker_clear(&s_markers);
    s_encoded_samples = 0;
    s_next_block_seq = 0;
    s_frames_in_block = 0;
    s_level = 0;
    s_marker_count = 0;
}

esp_err_t en_stream_start(void)
{
    if (s_state == EN_REC_RUNNING) return ESP_OK;
    begin_session();
    s_run = true;
    s_state = EN_REC_RUNNING;
    ESP_LOGI(TAG, "流式录音开始");
    return ESP_OK;
}

esp_err_t en_stream_pause(void)
{
    if (s_state != EN_REC_RUNNING) return ESP_ERR_INVALID_STATE;
    s_state = EN_REC_PAUSED; // capture 任务停止入队,codec 保持打开
    ESP_LOGI(TAG, "流式录音暂停");
    return ESP_OK;
}

esp_err_t en_stream_resume(void)
{
    if (s_state != EN_REC_PAUSED) return ESP_ERR_INVALID_STATE;
    s_state = EN_REC_RUNNING;
    ESP_LOGI(TAG, "流式录音恢复");
    return ESP_OK;
}

esp_err_t en_stream_stop(void)
{
    if (s_state == EN_REC_OFF) return ESP_OK;
    s_state = EN_REC_STOPPING;
    s_run = false; // 让两个任务回到 idle;再 flush 未完成的尾巴
    en_pack_flush(&s_pack, on_block_ready, NULL);
    s_state = EN_REC_OFF;
    s_level = 0;
    ESP_LOGI(TAG, "流式录音结束 gap=%u", (unsigned)s_gap_count);
    return ESP_OK;
}

void en_stream_mark(void)
{
    int idx = en_marker_add(&s_markers, (uint64_t)s_encoded_samples, EN_MARKER_KIND_MARK);
    if (idx >= 0) {
        s_marker_count = (uint32_t)en_marker_count(&s_markers);
        ESP_LOGI(TAG, "标记 #%u @%uus", (unsigned)s_marker_count,
                 (unsigned)en_sample_to_ms((uint64_t)s_encoded_samples, EN_SAMPLE_RATE));
    }
}

en_rec_state_t en_stream_state(void) { return s_state; }
uint32_t en_stream_elapsed_ms(void)  { return s_encoded_samples / (EN_SAMPLE_RATE / 1000u); }
uint16_t en_stream_level(void)       { return s_level; }
uint32_t en_stream_next_block_seq(void) { return s_next_block_seq; }
uint32_t en_stream_gap_count(void)   { return s_gap_count; }
uint32_t en_stream_marker_count(void) { return s_marker_count; }
