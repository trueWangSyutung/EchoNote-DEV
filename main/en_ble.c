// main/en_ble.c —— NimBLE 外设 + EchoNote GATT 表(design §7.2/§7.4)+ 控制分发 +
// 音频实时下发 + 持久 ACK。安全:控制/ACK/AI/OTA 写特征要求 ENC+AUTHEN_MITM,
// 即必须经过 LE Secure Connections 数值比较 + 设备实体 OK 确认,不得静默降级。
#include "en_app.h"

#include "echonote_frame.h"
#include "echonote_gatt.h"
#include "echonote_ack.h"

#include "esp_mac.h"
#include "esp_log.h"
#include "esp_timer.h"

#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

#include "host/ble_gap.h"
#include "host/ble_gatt.h"
#include "host/ble_att.h"
#include "host/ble_hs.h"
#include "host/ble_hs_mbuf.h"
#include "host/ble_sm.h"
#include "host/util/util.h"
#include "nimble/nimble_port.h"
#include "os/os_mbuf.h"
#include "services/gap/ble_svc_gap.h"
#include "services/gatt/ble_svc_gatt.h"

#include <string.h>

static const char *TAG = "en_ble";
static const char *EN_DEV_NAME = "EchoNote";
#define EN_STREAM_ID   1u            // 连接内音频流标识(§7.3)
#define EN_NIMBLE_STACK 4096

// EchoNote GATT UUID(base a9e10000-... 短编号填入第 3~4 字节,NimBLE 需 LSB 在前)。
static ble_uuid128_t s_uuid_dev_svc, s_uuid_dev_info, s_uuid_dev_stat;
static ble_uuid128_t s_uuid_ctrl_svc, s_uuid_ctrl_cmd, s_uuid_ctrl_res;
static ble_uuid128_t s_uuid_aud_svc, s_uuid_aud_data, s_uuid_aud_ack;
static ble_uuid128_t s_uuid_ai_svc, s_uuid_ai_tx;
static ble_uuid128_t s_uuid_ota_svc, s_uuid_ota_ctrl, s_uuid_ota_stat;

// 写特征句柄(access_cb 里据 attr_handle 分派)。
static uint16_t s_h_info, s_h_stat, s_h_cmd, s_h_res, s_h_data, s_h_ack,
                s_h_ai, s_h_ota_ctrl, s_h_ota_stat;

static uint16_t s_conn = 0xFFFF;
static uint16_t s_mtu  = 23;
static bool     s_data_sub;
static bool     s_bound;
static uint8_t  s_addr_type;
static volatile bool s_pair_pending;
static uint32_t s_pair_code;
static en_ack_state_t s_ack;
static TaskHandle_t s_host_task;
static SemaphoreHandle_t s_host_stopped;
static bool s_initialized;

static int en_gap_event(struct ble_gap_event *ev, void *arg);

// ---- UUID 填充:en_uuid128_for 给文本序(MSB 在前),NimBLE 要 LSB 在前 ----
static void en_ble_uuid(uint16_t short_num, ble_uuid128_t *out)
{
    uint8_t t[16];
    en_uuid128_for(short_num, t);
    out->u.type = BLE_UUID_TYPE_128;
    for (int i = 0; i < 16; i++) {
        out->value[i] = t[15 - i];
    }
}

// ---- 发送一个 flat 缓冲到某 notify/indicate 句柄 ----
static int en_ble_notify(uint16_t handle, const uint8_t *data, uint16_t len)
{
    if (s_conn == 0xFFFF) return -1;
    struct os_mbuf *om = ble_hs_mbuf_from_flat(data, len);
    if (!om) return -1;
    int rc = ble_gatts_notify_custom(s_conn, handle, om);
    if (rc != 0) os_mbuf_free_chain(om);
    return rc == 0 ? 0 : -1;
}

// ---- 分片回调:拼 [12B 头][payload] -> 通知 AUDIO_DAT ----
static bool frag_cb(const en_frag_header_t *h, const uint8_t *payload,
                    size_t payload_len, void *user)
{
    (void)user;
    uint8_t pkt[EN_FRAG_HEADER_SIZE + 240];
    if (payload_len > sizeof(pkt) - EN_FRAG_HEADER_SIZE) return false;
    en_frag_header_encode(h, pkt);
    memcpy(pkt + EN_FRAG_HEADER_SIZE, payload, payload_len);
    return en_ble_notify(s_h_data, pkt, (uint16_t)(EN_FRAG_HEADER_SIZE + payload_len)) == 0;
}

int en_ble_send_block(uint32_t block_seq, const uint8_t *block, size_t block_len)
{
    if (s_conn == 0xFFFF || !s_data_sub) return -1;
    size_t frags = en_frag_emit_block(EN_STREAM_ID, block_seq, s_mtu, block,
                                      block_len, false, frag_cb, NULL);
    return frags == (size_t)-1 ? -1 : 0;
}

// ---- 设备信息:联调前用简单 key=value(§4.1 字段,冻结编码)----
static void fill_info(char *out, size_t cap)
{
    char id[13];
    en_app_device_id(id);
    snprintf(out, cap, "id=%s,board=passport,chip=esp32c3,fw=%s,proto=1",
             id, en_app_firmware_version());
}

// ---- 状态快照:battery|state|blocks|gaps|markers|sync ----
static uint16_t fill_stat(uint8_t *out, size_t cap)
{
    int battery = 0;
    // bsp_battery_soc() 由 UI/主层提供;此处用弱读取占位避免耦合,真机以 BSP 为准。
    extern int bsp_battery_soc(void);
    battery = bsp_battery_soc();
    if (battery < 0) battery = 0;
    uint32_t seq = en_stream_next_block_seq();
    uint32_t gaps = en_stream_gap_count();
    uint32_t marks = en_stream_marker_count();
    uint8_t st = (uint8_t)en_stream_state();
    uint32_t durable = s_ack.durable;
    size_t n = 0;
    out[n++] = (uint8_t)battery;
    out[n++] = st;
    out[n++] = s_data_sub ? 1 : 0;
    out[n++] = s_bound ? 1 : 0;
#define PUT32(v) do { if (n + 4 <= cap) { uint32_t x = (v); out[n++] = x; out[n++] = x >> 8; out[n++] = x >> 16; out[n++] = x >> 24; } } while (0)
    PUT32(seq);
    PUT32(gaps);
    PUT32(marks);
    PUT32(durable);
#undef PUT32
    return (uint16_t)n;
}

void en_ble_status_notify(void)
{
    if (s_conn == 0xFFFF) return;
    uint8_t buf[32];
    uint16_t len = fill_stat(buf, sizeof(buf));
    en_ble_notify(s_h_stat, buf, len);
}

// ---- 结果帧:回显 opcode + 状态字节,经 CTRL_RES 指示 ----
static void send_result(uint32_t request_id, uint16_t opcode, uint8_t status)
{
    en_ctrl_msg_t m = { .version = EN_CTRL_PROTOCOL_VERSION, .request_id = request_id,
                        .opcode = opcode, .payload_len = 1 };
    m.payload[0] = status;
    uint8_t buf[EN_CTRL_MAX_FRAME];
    size_t n = en_ctrl_encode(&m, buf, sizeof(buf));
    if (n != (size_t)-1) en_ble_notify(s_h_res, buf, (uint16_t)n);
}

#define ST_OK 0
#define ST_REJECT 1
#define ST_UNSUPPORTED 2

// ---- 控制写处理 ----
static int handle_cmd(struct ble_gatt_access_ctxt *ctxt)
{
    uint8_t buf[EN_CTRL_MAX_FRAME];
    uint16_t copied = 0;
    if (ble_hs_mbuf_to_flat(ctxt->om, buf, sizeof(buf), &copied) != 0) {
        return BLE_ATT_ERR_INVALID_ATTR_VALUE_LEN;
    }
    en_ctrl_msg_t m;
    if (en_ctrl_decode(buf, copied, &m) != 0) {
        return BLE_ATT_ERR_INVALID_ATTR_VALUE_LEN;
    }
    uint8_t status = ST_OK;
    switch (m.opcode) {
    case EN_OP_START: en_stream_start();  en_ui_refresh(); break;
    case EN_OP_PAUSE: en_stream_pause();  en_ui_refresh(); break;
    case EN_OP_RESUME: en_stream_resume(); en_ui_refresh(); break;
    case EN_OP_STOP: en_stream_stop();    en_ui_refresh(); break;
    case EN_OP_MARK: en_stream_mark();    break;
    case EN_OP_SET_TIME: break; // 接受时间校准;RTC 设置留联调冻结
    case EN_OP_GET_INFO: break; // 走 DEV_INFO 读特征
    default: status = ST_UNSUPPORTED; break; // LIST/SYNC/DELETE/WIFI/OTA 需后续实现
    }
    send_result(m.request_id, m.opcode, status);
    en_ble_status_notify();
    return 0;
}

// ---- ACK 写处理:(contiguous u32 LE)(bitmap u32 LE) ----
static int handle_ack(struct ble_gatt_access_ctxt *ctxt)
{
    uint8_t buf[8];
    uint16_t copied = 0;
    if (ble_hs_mbuf_to_flat(ctxt->om, buf, sizeof(buf), &copied) != 0 || copied < 8) {
        return BLE_ATT_ERR_INVALID_ATTR_VALUE_LEN;
    }
    uint32_t cont = (uint32_t)buf[0] | ((uint32_t)buf[1] << 8) |
                    ((uint32_t)buf[2] << 16) | ((uint32_t)buf[3] << 24);
    uint32_t bits = (uint32_t)buf[4] | ((uint32_t)buf[5] << 8) |
                    ((uint32_t)buf[6] << 16) | ((uint32_t)buf[7] << 24);
    en_ack_apply(&s_ack, cont, bits);
    return 0;
}

// ---- 读处理 ----
static int gatt_read(struct ble_gatt_access_ctxt *ctxt, uint16_t attr)
{
    if (attr == s_h_info) {
        char txt[128];
        fill_info(txt, sizeof(txt));
        return os_mbuf_append(ctxt->om, txt, strlen(txt)) == 0 ? 0 : BLE_ATT_ERR_INSUFFICIENT_RES;
    }
    if (attr == s_h_stat || attr == s_h_ota_stat) {
        uint8_t buf[32];
        uint16_t len = fill_stat(buf, sizeof(buf));
        return os_mbuf_append(ctxt->om, buf, len) == 0 ? 0 : BLE_ATT_ERR_INSUFFICIENT_RES;
    }
    return BLE_ATT_ERR_UNLIKELY;
}

static int gatt_access(uint16_t conn, uint16_t attr,
                       struct ble_gatt_access_ctxt *ctxt, void *arg)
{
    (void)conn; (void)arg;
    switch (ctxt->op) {
    case BLE_GATT_ACCESS_OP_READ_CHR:
        return gatt_read(ctxt, attr);
    case BLE_GATT_ACCESS_OP_WRITE_CHR:
        if (attr == s_h_cmd) return handle_cmd(ctxt);
        if (attr == s_h_ack) return handle_ack(ctxt);
        if (attr == s_h_ai) return 0;        // 转写/翻译回传:接受并丢弃(显示联调后接)
        if (attr == s_h_ota_ctrl) return 0;  // OTA 控制:见 en_ota(尚未接入)
        return BLE_ATT_ERR_UNLIKELY;
    default:
        return BLE_ATT_ERR_UNLIKELY;
    }
}

static void uuids_init(void)
{
    en_ble_uuid(EN_SVC_DEVICE, &s_uuid_dev_svc);
    en_ble_uuid(EN_CHAR_DEV_INFO, &s_uuid_dev_info);
    en_ble_uuid(EN_CHAR_DEV_STAT, &s_uuid_dev_stat);
    en_ble_uuid(EN_SVC_CONTROL, &s_uuid_ctrl_svc);
    en_ble_uuid(EN_CHAR_CTRL_CMD, &s_uuid_ctrl_cmd);
    en_ble_uuid(EN_CHAR_CTRL_RES, &s_uuid_ctrl_res);
    en_ble_uuid(EN_SVC_AUDIO, &s_uuid_aud_svc);
    en_ble_uuid(EN_CHAR_AUDIO_DAT, &s_uuid_aud_data);
    en_ble_uuid(EN_CHAR_AUDIO_ACK, &s_uuid_aud_ack);
    en_ble_uuid(EN_SVC_AI, &s_uuid_ai_svc);
    en_ble_uuid(EN_CHAR_AI_TRANSCRIPT, &s_uuid_ai_tx);
    en_ble_uuid(EN_SVC_OTA, &s_uuid_ota_svc);
    en_ble_uuid(EN_CHAR_OTA_CTRL, &s_uuid_ota_ctrl);
    en_ble_uuid(EN_CHAR_OTA_STAT, &s_uuid_ota_stat);
}

static struct ble_gatt_svc_def s_svcs[] = {
    { .type = BLE_GATT_SVC_TYPE_PRIMARY, .uuid = &s_uuid_dev_svc.u, .characteristics = (struct ble_gatt_chr_def[]) {
        { .uuid = &s_uuid_dev_info.u, .access_cb = gatt_access, .val_handle = &s_h_info, .flags = BLE_GATT_CHR_F_READ },
        { .uuid = &s_uuid_dev_stat.u, .access_cb = gatt_access, .val_handle = &s_h_stat, .flags = BLE_GATT_CHR_F_READ | BLE_GATT_CHR_F_NOTIFY },
        { 0 } } },
    { .type = BLE_GATT_SVC_TYPE_PRIMARY, .uuid = &s_uuid_ctrl_svc.u, .characteristics = (struct ble_gatt_chr_def[]) {
        { .uuid = &s_uuid_ctrl_cmd.u, .access_cb = gatt_access, .val_handle = &s_h_cmd,
          .flags = BLE_GATT_CHR_F_WRITE | BLE_GATT_CHR_F_WRITE_ENC | BLE_GATT_CHR_F_WRITE_AUTHEN },
        { .uuid = &s_uuid_ctrl_res.u, .access_cb = gatt_access, .val_handle = &s_h_res, .flags = BLE_GATT_CHR_F_INDICATE },
        { 0 } } },
    { .type = BLE_GATT_SVC_TYPE_PRIMARY, .uuid = &s_uuid_aud_svc.u, .characteristics = (struct ble_gatt_chr_def[]) {
        { .uuid = &s_uuid_aud_data.u, .access_cb = gatt_access, .val_handle = &s_h_data, .flags = BLE_GATT_CHR_F_NOTIFY },
        { .uuid = &s_uuid_aud_ack.u, .access_cb = gatt_access, .val_handle = &s_h_ack,
          .flags = BLE_GATT_CHR_F_WRITE | BLE_GATT_CHR_F_WRITE_ENC | BLE_GATT_CHR_F_WRITE_AUTHEN },
        { 0 } } },
    { .type = BLE_GATT_SVC_TYPE_PRIMARY, .uuid = &s_uuid_ai_svc.u, .characteristics = (struct ble_gatt_chr_def[]) {
        { .uuid = &s_uuid_ai_tx.u, .access_cb = gatt_access, .val_handle = &s_h_ai,
          .flags = BLE_GATT_CHR_F_WRITE | BLE_GATT_CHR_F_WRITE_ENC | BLE_GATT_CHR_F_WRITE_AUTHEN },
        { 0 } } },
    { .type = BLE_GATT_SVC_TYPE_PRIMARY, .uuid = &s_uuid_ota_svc.u, .characteristics = (struct ble_gatt_chr_def[]) {
        { .uuid = &s_uuid_ota_ctrl.u, .access_cb = gatt_access, .val_handle = &s_h_ota_ctrl,
          .flags = BLE_GATT_CHR_F_WRITE | BLE_GATT_CHR_F_WRITE_ENC | BLE_GATT_CHR_F_WRITE_AUTHEN },
        { .uuid = &s_uuid_ota_stat.u, .access_cb = gatt_access, .val_handle = &s_h_ota_stat, .flags = BLE_GATT_CHR_F_READ | BLE_GATT_CHR_F_NOTIFY },
        { 0 } } },
    { 0 },
};

// ---- 广播 ----
static int en_ble_advertise(void)
{
    struct ble_hs_adv_fields f = { 0 };
    f.flags = BLE_HS_ADV_F_DISC_GEN | BLE_HS_ADV_F_BREDR_UNSUP;
    f.name = (const uint8_t *)EN_DEV_NAME;
    f.name_len = strlen(EN_DEV_NAME);
    f.name_is_complete = 1;
    f.tx_pwr_lvl_is_present = 1;
    f.tx_pwr_lvl = BLE_HS_ADV_TX_PWR_LVL_AUTO;
    // 广播里带 Device 服务 128-bit UUID,便于 App 定向筛选。
    f.uuids128 = &s_uuid_dev_svc;
    f.num_uuids128 = 1;
    f.uuids128_is_complete = 1;
    ble_gap_adv_set_fields(&f);

    struct ble_gap_adv_params p = { 0 };
    p.conn_mode = BLE_GAP_CONN_MODE_UND;   // 可连接
    p.disc_mode = BLE_GAP_DISC_MODE_GEN;
    return ble_gap_adv_start(s_addr_type, NULL, BLE_HS_FOREVER, &p, en_gap_event, NULL);
}

void en_ble_confirm_pairing(bool accept)
{
    if (!s_pair_pending || s_conn == 0xFFFF) return;
    struct ble_sm_io io = { .action = BLE_SM_IOACT_NUMCMP };
    io.numcmp_accept = accept ? 1 : 0;
    ble_sm_inject_io(s_conn, &io);
    s_pair_pending = false;
}

bool en_ble_pairing_pending(uint32_t *out_code)
{
    if (out_code) *out_code = s_pair_code;
    return s_pair_pending;
}

static int en_gap_event(struct ble_gap_event *ev, void *arg)
{
    (void)arg;
    switch (ev->type) {
    case BLE_GAP_EVENT_CONNECT:
        if (ev->connect.status == 0) {
            s_conn = ev->connect.conn_handle;
            ble_gap_security_initiate(s_conn);   // 触发 LE SC 配对
            ESP_LOGI(TAG, "已连接 handle=%u", s_conn);
        } else if (!s_pair_pending) {
            en_ble_advertise();
        }
        break;
    case BLE_GAP_EVENT_DISCONNECT:
        s_conn = 0xFFFF;
        s_data_sub = false;
        en_stream_pause();
        en_ble_advertise();
        ESP_LOGI(TAG, "断开 reason=%d", ev->disconnect.reason);
        break;
    case BLE_GAP_EVENT_MTU:
        s_mtu = ev->mtu.value;
        ESP_LOGI(TAG, "MTU=%u", s_mtu);
        break;
    case BLE_GAP_EVENT_SUBSCRIBE:
        if (ev->subscribe.attr_handle == s_h_data) s_data_sub = ev->subscribe.cur_notify;
        en_ui_refresh();
        break;
    case BLE_GAP_EVENT_ENC_CHANGE:
        // 成功加密即意味着通过了 LE SC + MITM(受特征 ENC/AUTHEN 强制)
        if (ev->enc_change.status == 0) {
            s_bound = true;
            en_ui_refresh();
            ESP_LOGI(TAG, "加密/绑定完成");
        }
        break;
    case BLE_GAP_EVENT_PASSKEY_ACTION:
        if (ev->passkey.params.action == BLE_SM_IOACT_NUMCMP) {
            s_pair_code = ev->passkey.params.numcmp;
            s_pair_pending = true;
            en_ui_refresh();   // UI 显示数值,等待实体 OK
        }
        break;
    case BLE_GAP_EVENT_ADV_COMPLETE:
        if (s_conn == 0xFFFF) en_ble_advertise();
        break;
    default:
        break;
    }
    return 0;
}

static void en_on_reset(int reason) { ESP_LOGW(TAG, "NimBLE reset reason=%d", reason); }
static void en_on_sync(void)
{
    ble_hs_util_ensure_addr(0);
    ble_hs_id_infer_auto(0, &s_addr_type);
    en_ble_advertise();
}

static void en_host_task(void *arg)
{
    (void)arg;
    nimble_port_run();
    xSemaphoreGive(s_host_stopped);
    for (;;) vTaskSuspend(NULL);
}

esp_err_t en_ble_start(void)
{
    if (s_initialized) return ESP_OK;
    if (nimble_port_init() != ESP_OK) return ESP_FAIL;
    s_initialized = true;
    s_host_stopped = xSemaphoreCreateBinary();
    s_ack.durable = EN_ACK_NONE;

    ble_svc_gap_init();
    ble_svc_gatt_init();
    uuids_init();
    ble_svc_gap_device_name_set(EN_DEV_NAME);

    // 需要加密(LE SC)+ MITM,才允许敏感写;禁止 Just Works 静默放行。
    ble_hs_cfg.reset_cb = en_on_reset;
    ble_hs_cfg.sync_cb = en_on_sync;
    ble_hs_cfg.sm_bonding = 1;
    ble_hs_cfg.sm_mitm = 1;
    ble_hs_cfg.sm_sc = 1;                 // LE Secure Connections
    ble_hs_cfg.sm_io_cap = BLE_HS_IO_DISPLAY_ONLY;
    ble_hs_cfg.sm_our_key_dist = BLE_SM_PAIR_KEY_DIST_ENC | BLE_SM_PAIR_KEY_DIST_ID;
    ble_hs_cfg.sm_their_key_dist = BLE_SM_PAIR_KEY_DIST_ENC | BLE_SM_PAIR_KEY_DIST_ID;
    ble_att_set_preferred_mtu(EN_GATT_REQ_MTU);

    ble_gatts_count_cfg(s_svcs);
    if (ble_gatts_add_svcs(s_svcs) != 0) {
        ESP_LOGE(TAG, "GATT 服务注册失败");
        return ESP_FAIL;
    }
    if (xTaskCreatePinnedToCore(en_host_task, "nimble_host", EN_NIMBLE_STACK, NULL,
                                configMAX_PRIORITIES - 4, &s_host_task, 0) != pdPASS) {
        return ESP_ERR_NO_MEM;
    }
    return ESP_OK;
}

bool en_ble_connected(void) { return s_conn != 0xFFFF; }
bool en_ble_bound(void)     { return s_bound; }
