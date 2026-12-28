#include "audio.h"
#include "config.h"
#include "wake.h"
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <driver/i2s_std.h>
#include <esp_afe_sr_models.h>
#include <esp_heap_caps.h>
#include <esp_log.h>
#include <esp_random.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/stream_buffer.h>
#include <freertos/task.h>
#include <mutex>

static const char *TAG = "audio";
static const int BLK = 256;                                  // 16 мс
static const size_t PLAY_BYTES = 30 * 16000 * 2;             // 30 с наперед
static const size_t CAP_MAX = 25 * 16000, PRE = 16000;
static i2s_chan_handle_t rx, tx;
static StreamBufferHandle_t ring;
static esp_afe_sr_iface_t *afe;
static esp_afe_sr_data_t *afe_d;
static std::atomic<bool> stopped{false}, wake_ev{false}, barge_ev{false}, barge_ok{false}, capturing{false};
static std::atomic<int64_t> last_sound{0};
static std::atomic<float> lvl_out{0}, lvl_in{0};
static std::atomic<int> cap_state{0};
static std::mutex cap_mx;
static int16_t *cap, *pre;
static size_t cap_n, pre_pos, pre_n;
static int cap_voiced, cap_silence, cap_skip;
// самоперевірка
static std::atomic<int> test_left{0};
static int16_t *test_mic, *test_ref;
static int test_len;

static float rms(const int16_t *p, size_t n) {
    float s = 0;
    for (size_t i = 0; i < n; i++) s += (float)p[i] * p[i];
    return n ? sqrtf(s / n) : 0;
}

// Мікрофон і динамік ідуть крок у крок: прочитали блок, записали блок. Тому затримка між тим, що
// віддано в динамік, і його відлунням у мікрофоні стала, і ехоподавлювач отримує рівну опору.
static void io_task(void *) {
    static int32_t raw[BLK];
    static int16_t out[BLK];
    int chunk = afe->get_feed_chunksize(afe_d), fill = 0;
    int16_t *feed = (int16_t *)heap_caps_malloc(chunk * 4, MALLOC_CAP_INTERNAL);
    const int DL = 4096;
    int16_t *dly = (int16_t *)heap_caps_calloc(DL, 2, MALLOC_CAP_INTERNAL);
    int dp = 0;
    size_t got;
    memset(out, 0, sizeof out);
    for (int i = 0; i < 2; i++) i2s_channel_write(tx, out, sizeof out, &got, pdMS_TO_TICKS(100));
    for (;;) {
        if (i2s_channel_read(rx, raw, sizeof raw, &got, pdMS_TO_TICKS(1000)) != ESP_OK) {
            ESP_LOGW(TAG, "мікрофон не відповідає"); continue;
        }
        size_t n = 0;
        if (test_left > 0) {
            for (auto &s : out) s = (int16_t)(esp_random() % 12000) - 6000;
        } else {
            if (stopped) { while (xStreamBufferReceive(ring, out, sizeof out, 0)) {} }
            else n = xStreamBufferReceive(ring, out, sizeof out, 0) / 2;
            memset(out + n, 0, (BLK - n) * 2);
            float v = cfg::num("volume") / 100.0f;
            v *= v;                                         // вухо чує логарифмічно
            for (size_t i = 0; i < n; i++) out[i] = out[i] * v;
            lvl_out = n ? std::min(1.0f, rms(out, n) / (6000 * v + 1)) : 0;
            if (n) last_sound = esp_timer_get_time();
        }
        size_t w;
        i2s_channel_write(tx, out, sizeof out, &w, pdMS_TO_TICKS(100));
        int gain = std::clamp(cfg::num("mic_gain"), 1, 32), delay = std::clamp(cfg::num("aec_delay"), 0, DL - BLK - 1);
        for (int i = 0; i < BLK; i++) {
            int16_t mic = std::clamp<int32_t>((raw[i] >> 16) * gain + ((raw[i] >> 8 & 255) * gain >> 8), -32768, 32767);
            dly[dp] = out[i];
            if (test_left > 0) { int k = test_len - test_left; test_mic[k] = mic; test_ref[k] = out[i]; test_left--; }
            feed[fill * 2] = mic;
            feed[fill * 2 + 1] = dly[(dp - delay + DL) % DL];
            dp = (dp + 1) % DL;
            if (++fill == chunk) { afe->feed(afe_d, feed); fill = 0; }
        }
    }
}

static void capture_push(const int16_t *d, int n, bool voiced, int ms) {
    std::lock_guard<std::mutex> l(cap_mx);
    for (int i = 0; i < n; i++) { pre[pre_pos] = d[i]; pre_pos = (pre_pos + 1) % PRE; }
    pre_n = std::min(PRE, pre_n + n);
    if (!capturing || cap_state == 2) return;
    if (cap_skip > 0) { cap_skip -= ms; return; }                // власний сигнал «слухаю»
    size_t k = std::min<size_t>(n, CAP_MAX - cap_n);
    memcpy(cap + cap_n, d, k * 2);
    cap_n += k;
    if (voiced) { cap_voiced += ms; cap_silence = 0; } else cap_silence += ms;
    if (cap_state == 0) {
        if (cap_voiced >= 200) cap_state = 1;
        else if (cap_silence > 600) {
            cap_voiced = 0;
            if (cap_n > PRE) {                                   // тиша до фрази: лишаємо останні пів секунди
                memmove(cap, cap + cap_n - PRE / 2, PRE);
                cap_n = PRE / 2;
            }
        }
    } else if (cap_silence >= cfg::num("silence_ms") || cap_n >= CAP_MAX) cap_state = 2;
}

static void detect_task(void *) {
    float floor = 60, echo = 0;
    int barge = 0, play_ms = 0;
    for (;;) {
        afe_fetch_result_t *r = afe->fetch(afe_d);
        if (!r || r->ret_value == ESP_FAIL) { vTaskDelay(1); continue; }
        int n = r->data_size / 2, ms = n * 1000 / audio::RATE;
        float e = rms(r->data, n);
        bool vad = r->vad_state == VAD_SPEECH, play = audio::playing();
        if (!play) floor = e < floor ? floor + (e - floor) * 0.1f : floor + (std::min(e, floor * 3) - floor) * 0.003f;
        floor = std::clamp(floor, 15.0f, 1500.0f);
        bool voiced = vad && e > std::max(floor * 2.2f, 70.0f);
        lvl_in = std::min(1.0f, e / 3500);

        if (wake::feed(r->data, n)) {
            ESP_LOGI(TAG, "слово активації");
            if (play && barge_ok && cfg::num("barge_mode") > 0) { stopped = true; barge_ev = true; }
            wake_ev = true;
        }
        // Перебивання голосом: мовлення має бути помітно гучнішим за залишок власного голосу після AEC.
        // Перші 0,7 с репліки лише вчимося, скільки того залишку, інакше пристрій перебивав би сам себе.
        play_ms = play ? play_ms + ms : 0;
        if (!play) { echo = 0; barge = 0; }
        else if (play_ms < 700) { echo = std::max(echo * 0.98f, e); barge = 0; }
        else {
            float k = 1.6f + (10 - std::clamp(cfg::num("barge_sens"), 0, 10)) * 0.35f;
            bool loud = vad && e > std::max({echo * k, floor * 3, 150.0f});
            if (!loud) echo += (e - echo) * (e > echo ? 0.1f : 0.01f);
            barge = loud ? barge + ms : std::max(0, barge - ms);
            if (barge >= 320 && barge_ok && cfg::num("barge_mode") == 2) {
                ESP_LOGI(TAG, "перебили: %.0f проти ехо %.0f", e, echo);
                stopped = true; barge_ev = true; barge = 0;
            }
        }
        capture_push(r->data, n, voiced, ms);
    }
}

namespace audio {
static bool init_i2s() {
    auto pin = [](const char *k) { return (gpio_num_t)cfg::num(k); };
    i2s_chan_config_t c = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_0, I2S_ROLE_MASTER);
    c.dma_desc_num = 6; c.dma_frame_num = BLK;
    if (i2s_new_channel(&c, nullptr, &rx) != ESP_OK) return false;
    i2s_std_config_t m = {};
    m.clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(RATE);
    m.slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_32BIT, I2S_SLOT_MODE_MONO);
    m.slot_cfg.slot_mask = I2S_STD_SLOT_LEFT;                    // L/R мікрофона запаяно на GND
    m.gpio_cfg.mclk = I2S_GPIO_UNUSED; m.gpio_cfg.dout = I2S_GPIO_UNUSED;
    m.gpio_cfg.bclk = pin("pin_mic_sck"); m.gpio_cfg.ws = pin("pin_mic_ws"); m.gpio_cfg.din = pin("pin_mic_sd");
    if (i2s_channel_init_std_mode(rx, &m) != ESP_OK) return false;

    i2s_chan_config_t c2 = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_1, I2S_ROLE_MASTER);
    c2.dma_desc_num = 6; c2.dma_frame_num = BLK; c2.auto_clear = true;
    if (i2s_new_channel(&c2, &tx, nullptr) != ESP_OK) return false;
    i2s_std_config_t s = {};
    s.clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(RATE);
    s.slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_MONO);
    s.slot_cfg.slot_mask = I2S_STD_SLOT_BOTH;
    s.gpio_cfg.mclk = I2S_GPIO_UNUSED; s.gpio_cfg.din = I2S_GPIO_UNUSED;
    s.gpio_cfg.bclk = pin("pin_spk_bclk"); s.gpio_cfg.ws = pin("pin_spk_lrc"); s.gpio_cfg.dout = pin("pin_spk_din");
    if (i2s_channel_init_std_mode(tx, &s) != ESP_OK) return false;
    return i2s_channel_enable(rx) == ESP_OK && i2s_channel_enable(tx) == ESP_OK;
}

bool init() {
    cap = (int16_t *)heap_caps_malloc(CAP_MAX * 2, MALLOC_CAP_SPIRAM);
    pre = (int16_t *)heap_caps_calloc(PRE, 2, MALLOC_CAP_SPIRAM);
    ring = xStreamBufferCreateWithCaps(PLAY_BYTES, 2, MALLOC_CAP_SPIRAM);
    if (!cap || !pre || !ring) return false;
    if (!init_i2s()) { ESP_LOGE(TAG, "I2S не запустився: перевірте піни"); return false; }
    afe_config_t *a = afe_config_init("MR", nullptr, AFE_TYPE_SR, AFE_MODE_LOW_COST);
    if (!a) return false;
    a->aec_init = true; a->aec_filter_length = 4;
    a->se_init = false; a->ns_init = false; a->wakenet_init = false; a->agc_init = false;
    a->vad_init = true; a->vad_mode = VAD_MODE_2; a->vad_model_name = nullptr;
    a->vad_min_speech_ms = 64; a->vad_min_noise_ms = 200;
    a->memory_alloc_mode = AFE_MEMORY_ALLOC_MORE_PSRAM;
    a->afe_perferred_core = 1; a->afe_perferred_priority = 12;
    afe = esp_afe_handle_from_config(a);
    afe_d = afe ? afe->create_from_config(a) : nullptr;
    afe_config_free(a);
    if (!afe_d) { ESP_LOGE(TAG, "AFE не запустився"); return false; }
    if (!wake::init()) ESP_LOGE(TAG, "слово активації недоступне, працює кнопка BOOT");
    xTaskCreatePinnedToCore(detect_task, "detect", 8192, nullptr, 10, nullptr, 1);
    xTaskCreatePinnedToCore(io_task, "audio", 4096, nullptr, 20, nullptr, 1);
    return true;
}

bool play(const int16_t *p, size_t n) {
    size_t left = n * 2;
    const uint8_t *b = (const uint8_t *)p;
    while (left) {
        if (stopped) return false;
        size_t k = xStreamBufferSend(ring, b, std::min<size_t>(left, 4096), pdMS_TO_TICKS(100)) & ~1u;
        b += k; left -= k;
    }
    last_sound = esp_timer_get_time();
    return !stopped;
}
void tone(int hz, int ms, float vol) {
    std::vector<int16_t> t(RATE * ms / 1000);
    for (size_t i = 0; i < t.size(); i++) {
        float env = std::min({1.0f, i / 80.0f, (t.size() - i) / 240.0f});
        t[i] = 32000 * vol * env * sinf(2 * (float)M_PI * hz * i / RATE);
    }
    play(t.data(), t.size());
}
void stop() { stopped = true; }
void resume() {
    if (stopped) vTaskDelay(pdMS_TO_TICKS(40));                  // io_task встигає спорожнити буфер
    stopped = false;
}
bool playing() { return !stopped && (xStreamBufferBytesAvailable(ring) > 0 || esp_timer_get_time() - last_sound < 150000); }
float out_level() { return lvl_out; }
float in_level() { return lvl_in; }

void capture_begin(bool preroll) {
    std::lock_guard<std::mutex> l(cap_mx);
    cap_n = 0; cap_voiced = 0; cap_silence = 0; cap_state = 0;
    cap_skip = preroll ? 0 : 200;
    if (preroll) {
        for (size_t i = 0; i < pre_n; i++) cap[i] = pre[(pre_pos + PRE - pre_n + i) % PRE];
        cap_n = pre_n;
        cap_state = 1;                                          // людина вже говорить
    }
    capturing = true;
}
Cap capture_state() { return (Cap)cap_state.load(); }
std::vector<int16_t> capture_end() {
    std::lock_guard<std::mutex> l(cap_mx);
    capturing = false;
    return cap_state == 0 ? std::vector<int16_t>() : std::vector<int16_t>(cap, cap + cap_n);
}
bool take_wake() { return wake_ev.exchange(false); }
bool interrupted() { return barge_ev; }
void clear_interrupt() { barge_ev = false; }
void allow_barge(bool on) { barge_ok = on; }

std::string self_test() {
    test_len = RATE;
    test_mic = (int16_t *)heap_caps_malloc(test_len * 2, MALLOC_CAP_SPIRAM);
    test_ref = (int16_t *)heap_caps_malloc(test_len * 2, MALLOC_CAP_SPIRAM);
    if (!test_mic || !test_ref) { free(test_mic); free(test_ref); return "бракує памʼяті"; }
    test_left = test_len;
    for (int i = 0; i < 40 && test_left > 0; i++) vTaskDelay(pdMS_TO_TICKS(50));
    std::string res;
    int skip = 4000;
    float mic = rms(test_mic + skip, test_len - skip);
    if (test_left > 0) { test_left = 0; vTaskDelay(pdMS_TO_TICKS(50)); res = "Мікрофон не віддає дані (I2S мовчить)."; }
    else if (mic < 3) res = "З мікрофона самі нулі: перевірте SD, SCK, WS і живлення мікрофона.";
    else {
        double best = 0; int lag = 0;
        for (int d = 0; d < 3600; d++) {
            double c = 0;
            for (int i = skip; i < test_len; i += 2) c += (double)test_mic[i] * test_ref[i - d];
            if (fabs(c) > fabs(best)) { best = c; lag = d; }
            if (d % 200 == 0) vTaskDelay(1);
        }
        double q = fabs(best) / ((test_len - skip) / 2) / (mic * rms(test_ref + skip, test_len - skip) + 1);
        char b[320];
        if (q < 0.05) snprintf(b, sizeof b, "Мікрофон живий (рівень %.0f), але динаміка він не чує (схожість %.3f). "
                               "Перевірте LRC/BCLK/DIN підсилювача: LRC може бути на GPIO3, а не 46.", mic, q);
        else {
            JsonPtr j(cJSON_CreateObject());
            cJSON_AddNumberToObject(j, "aec_delay", std::max(0, lag - 48));
            cfg::update(j);
            snprintf(b, sizeof b, "Мікрофон і динамік працюють. Схожість %.2f, затримка ехо %.1f мс, збережено.", q, lag / 16.0f);
        }
        res = b;
    }
    free(test_mic); free(test_ref);
    return res;
}
}
