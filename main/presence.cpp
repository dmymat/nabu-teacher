#include "presence.h"
#include "config.h"
#include "presence_logic.h"
#include <atomic>
#include <driver/gpio.h>
#include <esp_attr.h>
#include <esp_log.h>
#include <esp_rom_sys.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

static const char *TAG = "presence";
static gpio_num_t trig, echo;
static TaskHandle_t th;
static std::atomic<bool> ok{false}, here{false}, mute{false};
static std::atomic<int> dist{-1}, arrived{-1}, steady{0};

static void IRAM_ATTR on_echo(void *) {                           // тривалість імпульсу Echo = час польоту звуку
    static int64_t rise;
    int64_t t = esp_timer_get_time();
    if (gpio_get_level(echo)) { rise = t; return; }
    if (!rise) return;
    BaseType_t w = pdFALSE;
    xTaskNotifyFromISR(th, (uint32_t)(t - rise), eSetValueWithOverwrite, &w);
    rise = 0;
    portYIELD_FROM_ISR(w);
}

static void task(void *) {
    PresenceLogic logic;
    bool on = false;
    int misses = 0;
    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(180));
        float t = esp_timer_get_time() / 1e6f;
        if (!cfg::num("presence")) { on = ok = here = false; steady = 0; dist = arrived = -1; continue; }
        if (!on) { on = true; misses = 0; logic.reset(t); }
        if (mute) { logic.keep(t); continue; }

        uint32_t us = 0;
        xTaskNotifyStateClear(nullptr);
        gpio_set_level(trig, 1); esp_rom_delay_us(20); gpio_set_level(trig, 0);
        bool got = xTaskNotifyWait(0, UINT32_MAX, &us, pdMS_TO_TICKS(90)) == pdTRUE;
        if (mute) { logic.keep(t); continue; }
        // Дехто з цих модулів, коли нічого не бачить, узагалі не дає імпульсу, тож мовчання одразу поломкою не вважаємо
        misses = got ? 0 : misses + 1;
        bool alive = misses < 200 && (got || ok);                 // ~1 хв без жодного імпульсу
        if (alive != ok) { ok = alive; ESP_LOGI(TAG, "%s", alive ? "датчик відповідає" : "датчик мовчить"); }
        float cm = got ? us / 58.0f : PresenceLogic::FAR;
        if (cm < 2 || cm > 500) cm = PresenceLogic::FAR;

        auto e = logic.step(cm, t, cfg::num("presence_cm"), cfg::num("presence_hold_s"));
        here = logic.present();
        steady = (int)logic.steady(t);
        dist = logic.cm() < PresenceLogic::FAR ? (int)logic.cm() : -1;
        if (e == PresenceLogic::Event::Arrived) { arrived = (int)logic.away(); ESP_LOGI(TAG, "хтось підійшов, %d см", (int)dist); }
        if (e == PresenceLogic::Event::Left) { arrived = -1; ESP_LOGI(TAG, "нікого немає"); }
    }
}

namespace presence {
void init() {
    trig = (gpio_num_t)cfg::num("pin_trig"); echo = (gpio_num_t)cfg::num("pin_echo");
    if (!GPIO_IS_VALID_OUTPUT_GPIO(trig) || !GPIO_IS_VALID_GPIO(echo) || trig == echo) { ESP_LOGW(TAG, "хибні піни датчика"); return; }
    gpio_config_t g = {};
    g.pin_bit_mask = 1ULL << trig; g.mode = GPIO_MODE_OUTPUT;
    gpio_config(&g);
    gpio_set_level(trig, 0);
    g.pin_bit_mask = 1ULL << echo; g.mode = GPIO_MODE_INPUT; g.pull_down_en = GPIO_PULLDOWN_ENABLE; g.intr_type = GPIO_INTR_ANYEDGE;
    if (xTaskCreatePinnedToCore(task, "presence", 4096, nullptr, 3, &th, 0) != pdPASS) return;
    gpio_config(&g);
    esp_err_t e = gpio_install_isr_service(0);
    if ((e == ESP_OK || e == ESP_ERR_INVALID_STATE) && gpio_isr_handler_add(echo, on_echo, nullptr) == ESP_OK) return;
    ESP_LOGE(TAG, "переривання датчика не запустилося");
}
bool working() { return ok; }
bool present() { return ok && here; }
int steady_s() { return ok ? (int)steady : 0; }
int cm() { return dist; }
bool take_arrival(int &s) { int a = arrived.exchange(-1); if (a < 0) return false; s = a; return true; }
void quiet(bool on) { mute = on; }
}
