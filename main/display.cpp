#include "display.h"
#include "audio.h"
#include "config.h"
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <driver/i2c_master.h>
#include <esp_log.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <led_strip.h>
#include <mutex>

static const char *TAG = "display";
static Face face;
static std::mutex mx;
static FaceState st = FaceState::Boot;
static i2c_master_dev_handle_t dev;
static led_strip_handle_t strip;
static int leds;
static std::atomic<bool> lit{true};

static bool cmd(std::initializer_list<uint8_t> c) {
    uint8_t b[32] = {0};
    size_t n = 1;
    for (auto x : c) b[n++] = x;
    return i2c_master_transmit(dev, b, n, 50) == ESP_OK;
}

static void oled_init() {
    i2c_master_bus_config_t b = {};
    b.i2c_port = -1; b.sda_io_num = (gpio_num_t)cfg::num("pin_sda"); b.scl_io_num = (gpio_num_t)cfg::num("pin_scl");
    b.clk_source = I2C_CLK_SRC_DEFAULT; b.glitch_ignore_cnt = 7; b.flags.enable_internal_pullup = true;
    i2c_master_bus_handle_t bus;
    if (i2c_new_master_bus(&b, &bus) != ESP_OK) return;
    int addr = i2c_master_probe(bus, 0x3C, 50) == ESP_OK ? 0x3C : i2c_master_probe(bus, 0x3D, 50) == ESP_OK ? 0x3D : 0;
    if (!addr) { ESP_LOGW(TAG, "екран не знайдено на SDA=%d SCL=%d", cfg::num("pin_sda"), cfg::num("pin_scl")); i2c_del_master_bus(bus); return; }
    i2c_device_config_t d = {};
    d.device_address = addr; d.scl_speed_hz = 400000;
    if (i2c_master_bus_add_device(bus, &d, &dev) != ESP_OK) { dev = nullptr; return; }
    bool flip = cfg::num("oled_flip");
    bool ok = cmd({0xAE, 0xD5, 0x80, 0xA8, 0x3F, 0xD3, 0x00, 0x40, 0x8D, 0x14, 0xAD, 0x8B, (uint8_t)(flip ? 0xA0 : 0xA1),
                   (uint8_t)(flip ? 0xC0 : 0xC8), 0xDA, 0x12, 0x81, 0xB0, 0xD9, 0x22, 0xDB, 0x35, 0xA4, 0xA6, 0xAF});
    ESP_LOGI(TAG, "екран 0x%02X %s", addr, ok ? "готовий" : "не приймає команди");
}

static void oled_flush(const uint8_t *fb) {
    int off = cfg::str("oled_type") == "ssd1306" ? 0 : 2;          // у SH1106 памʼять 132 стовпці, видно 2..129
    uint8_t b[Face::W + 1];
    b[0] = 0x40;
    for (int p = 0; p < 8; p++) {
        if (!cmd({(uint8_t)(0xB0 + p), (uint8_t)off, 0x10})) return;
        memcpy(b + 1, fb + p * Face::W, Face::W);
        if (i2c_master_transmit(dev, b, sizeof b, 50) != ESP_OK) return;
    }
}

static void led_frame(FaceState s, float t) {
    if (!strip) return;
    float br = cfg::num("led_brightness") / 100.0f;
    float in = audio::in_level(), out = audio::out_level();
    for (int i = 0; i < leds; i++) {
        float r = 0, g = 0, b = 0, k = 0, mid = fabsf(i - (leds - 1) / 2.0f) / (leds / 2.0f);
        switch (s) {
        case FaceState::Listen: k = 0.15f + (mid < in * 1.4f ? 0.85f : 0); g = 0.7f; b = 1; break;
        case FaceState::Think: { float d = fabsf(i - (sinf(t * 4) + 1) / 2 * (leds - 1)); k = expf(-d * d); r = 0.7f; b = 1; g = 0.1f; break; }
        case FaceState::Speak: k = mid < 0.15f + out * 1.2f ? 1 : 0.05f; r = 1; g = 0.75f; b = 0.05f; break;
        case FaceState::Error: k = 0.5f + 0.5f * sinf(t * 5); r = 1; break;
        case FaceState::Setup: k = 0.5f + 0.5f * sinf(t * 2 + i * 0.6f); r = 1; g = 0.35f; break;
        case FaceState::Update: k = 0.5f + 0.5f * sinf(t * 6 - i); g = 1; break;
        case FaceState::Boot: k = 0.3f; b = 1; r = g = 0.4f; break;
        default: break;                                            // спокій: темно
        }
        k *= br * 255;
        led_strip_set_pixel(strip, i, r * k, g * k, b * k);
    }
    led_strip_refresh(strip);
}

static void task(void *) {
    int64_t last = esp_timer_get_time();
    static uint8_t fb[sizeof(Face::fb)];
    TickType_t wake = xTaskGetTickCount();
    bool shown = true;
    for (;;) {
        int64_t now = esp_timer_get_time();
        FaceState s;
        {
            std::lock_guard<std::mutex> l(mx);
            s = st;
            face.set_level(s == FaceState::Speak ? audio::out_level() : audio::in_level());
            face.render(std::min(0.1f, (now - last) / 1e6f));
            memcpy(fb, face.fb, sizeof fb);
        }
        last = now;
        bool want = lit;
        if (dev && (want || shown)) {
            if (want) oled_flush(fb);
            if (want != shown && cmd({(uint8_t)(want ? 0xAF : 0xAE)})) shown = want;
        }
        led_frame(s, now / 1e6f);
        vTaskDelayUntil(&wake, pdMS_TO_TICKS(40));
    }
}

namespace display {
void init() {
    leds = std::clamp(cfg::num("led_count"), 0, 64);
    if (leds) {
        led_strip_config_t c = {};
        c.strip_gpio_num = cfg::num("pin_led"); c.max_leds = leds; c.led_model = LED_MODEL_WS2812;
        c.color_component_format = LED_STRIP_COLOR_COMPONENT_FMT_GRB;
        led_strip_rmt_config_t r = {};
        r.resolution_hz = 10000000;
        if (led_strip_new_rmt_device(&c, &r, &strip) != ESP_OK) strip = nullptr;
    }
    oled_init();
    xTaskCreatePinnedToCore(task, "face", 4096, nullptr, 4, nullptr, 0);
}
void state(FaceState s) { std::lock_guard<std::mutex> l(mx); st = s; face.set_state(s); }
void mood(const std::string &m) { std::lock_guard<std::mutex> l(mx); face.set_mood(m); }
void caption(const std::string &c) { std::lock_guard<std::mutex> l(mx); face.set_caption(c); }
void footer(const std::string &s) { std::lock_guard<std::mutex> l(mx); face.set_footer(s); }
void power(bool on) { lit = on; }
bool oled_found() { return dev != nullptr; }
void frame(uint8_t *o) { std::lock_guard<std::mutex> l(mx); memcpy(o, face.fb, sizeof face.fb); }
}
