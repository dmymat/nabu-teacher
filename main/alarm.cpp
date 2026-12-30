#include "alarm.h"
#include "alarm_logic.h"
#include "config.h"
#include "info.h"
#include "net.h"
#include "news.h"
#include <atomic>
#include <cJSON.h>
#include <esp_heap_caps.h>
#include <esp_log.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/idf_additions.h>
#include <freertos/task.h>

static const char *TAG = "alarm";
static std::atomic<int> ev{0}, st{0};

// 1 = тривога, 0 = немає, -1 = не вдалося дізнатися
static int ask(int src, const std::string &region) {
    auto r = net::http("GET", src ? "https://ubilling.net.ua/aerialalerts/" : "https://siren.pp.ua/api/v3/alerts/" + region, {}, "", 10000, nullptr, 64 << 10);
    if (!r.ok()) { ESP_LOGW(TAG, "джерело %d: %s %d", src, r.err.c_str(), r.status); return -1; }
    JsonPtr j(cJSON_Parse(r.body.c_str()));
    if (src) {
        cJSON *a = cJSON_GetObjectItem(cJSON_GetObjectItem(cJSON_GetObjectItem(j, "states"), "м. Київ"), "alertnow");
        return cJSON_IsBool(a) ? cJSON_IsTrue(a) : -1;
    }
    cJSON *x = cJSON_GetArrayItem(j, 0), *l = cJSON_GetObjectItem(x, "activeAlerts"), *it;
    if (jstr(x, "regionId") != region || !cJSON_IsArray(l)) return -1;
    cJSON_ArrayForEach(it, l) if (jstr(it, "type") == "AIR") return 1;
    return 0;
}
static void task(void *) {
    AlarmLogic logic;
    std::string region;
    for (int n = 0;; n++) {
        vTaskDelay(pdMS_TO_TICKS(n ? 15000 : 4000));
        info::tick(); news::tick();                                            // погода й світло в тій самій задачі, рідко
        std::string want = cfg::str("alert_region");
        if (!cfg::num("alerts") || want.empty()) { logic = {}; st = 0; ev = 0; continue; }
        if (want != region) { logic = {}; region = want; }
        double t = esp_timer_get_time() / 1e6;
        int src = region == "31" ? n & 1 : 0;                    // запасне джерело тут знає лише Київ
        int a = net::online() ? ask(src, region) : -1;
        if (a >= 0) if (int e = logic.update(src, a, esp_timer_get_time() / 1e6)) {
            ESP_LOGW(TAG, "%s (джерело %d)", e > 0 ? "повітряна тривога" : "відбій", src);
            ev = e;
        }
        st = (int)(logic.on ? siren::St::Active : logic.known(t) ? siren::St::Clear : siren::St::Unknown);
    }
}

namespace siren {
void init() { xTaskCreatePinnedToCoreWithCaps(task, "alarm", 10240, nullptr, 2, nullptr, 0, MALLOC_CAP_SPIRAM); }
St state() { return (St)st.load(); }
bool urgent() { return ev == 1; }
int take() { return ev.exchange(0); }
std::string text() {
    std::string c = cfg::str("city");
    switch (state()) {
        case St::Active: return c + ": зараз повітряна тривога.";
        case St::Clear: return c + ": тривоги немає.";
        case St::Unknown: return "Дані про тривогу зараз недоступні, краще глянути в застосунку «Повітряна тривога».";
        default: return "Сповіщення про тривоги вимкнені.";
    }
}
}
