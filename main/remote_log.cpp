#include "remote_log.h"
#include "audio.h"
#include "config.h"
#include "log_filter.h"
#include "net.h"
#include "ota.h"
#include "text.h"
#include <atomic>
#include <ctime>
#include <esp_heap_caps.h>
#include <esp_log.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>

static const char *TAG = "glog";
static const size_t N = 12 * 1024;
static char *buf;
static size_t pos, sent;
static std::atomic<int> errors{0};
static std::atomic<bool> hot{false};
static int64_t next = 0, last_ok = 0;
static portMUX_TYPE mux = portMUX_INITIALIZER_UNLOCKED;

static std::string report(size_t &upto) {
    std::string raw;
    raw.reserve(N);
    portENTER_CRITICAL(&mux); upto = pos; portEXIT_CRITICAL(&mux);
    for (size_t i = std::max(sent, upto > N ? upto - N : 0); buf && i < upto; i++) raw += buf[i % N];
    std::vector<std::string> sec;
    for (auto k : {"wifi_ssid", "wifi_pass", "web_pass", "admin_pass", "admin_hint", "ota_token", "log_token", "user_name", "city", "area", "power_group", "persona", "local_url", "local_key",
                   "key_groq", "key_gemini", "key_mistral", "key_openrouter", "key_azure", "key_gcloud", "key_eleven", "key_tavily"}) sec.push_back(cfg::str(k));
    char h[320];
    time_t t = time(nullptr);
    tm x;
    gmtime_r(&t, &x);
    snprintf(h, sizeof h, "Набу %s, %04d-%02d-%02d %02d:%02d UTC\nпрацює %lld хв, вільно %u КБ (мінімум %u), PSRAM %u КБ, Wi-Fi %d дБм, запинок звуку %d\n\n", ota::version().c_str(), x.tm_year + 1900, x.tm_mon + 1, x.tm_mday, x.tm_hour, x.tm_min,
             esp_timer_get_time() / 60000000, (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024, (unsigned)heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL) / 1024,
             (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM) / 1024, net::rssi(), audio::gaps());
    std::string l = log_public(raw, sec);
    return h + (l.empty() ? "Помилок і попереджень немає.\n" : l);
}

namespace remote_log {
void init() { buf = (char *)heap_caps_calloc(1, N, MALLOC_CAP_SPIRAM); }
void line(const char *b, size_t n) {
    if (!buf || n < 3 || (b[0] != 'E' && b[0] != 'W' && b[0] != 'N') || b[1] != ' ' || b[2] != '(') return;
    portENTER_CRITICAL(&mux);
    for (size_t i = 0; i < n; i++) buf[pos++ % N] = b[i];
    if (b[n - 1] != '\n') buf[pos++ % N] = '\n';
    portEXIT_CRITICAL(&mux);
    if (b[0] == 'E') errors++;
}
void note(const std::string &s) {
    ESP_LOGI("app", "%s", s.c_str());
    std::string l = "N (" + std::to_string(esp_timer_get_time() / 1000) + ") app: " + s + "\n";
    line(l.data(), l.size());
}
void urgent() { hot = true; }
bool time_to_send() {                                            // падіння одразу, помилки раз на годину, просто стан раз на добу
    int64_t now = esp_timer_get_time();
    if (!cfg::num("log_push") || cfg::str("log_token").empty() || cfg::str("ota_repo").empty() || now < next || !net::online() || !net::time_ok()) return false;
    return hot || !last_ok || now - last_ok > (errors ? 3600LL : 86400LL) * 1000000;
}
std::string preview() { size_t u; return report(u); }
std::string send() {
    int64_t now = esp_timer_get_time();
    next = now + 900LL * 1000000;
    if (cfg::str("log_token").empty()) return "Впишіть токен GitHub для журналу.";
    size_t upto;
    std::string text = report(upto);
    int was = errors;
    time_t t = time(nullptr);
    tm x;
    gmtime_r(&t, &x);
    char path[64];
    strftime(path, sizeof path, "logs/%Y-%m-%d/%H%M%S.txt", &x);
    JsonPtr j(cJSON_CreateObject());
    cJSON_AddStringToObject(j, "message", ("Журнал, Набу " + ota::version()).c_str());
    cJSON_AddStringToObject(j, "branch", "log");
    cJSON_AddStringToObject(j, "content", b64_encode((const uint8_t *)text.data(), text.size()).c_str());
    cJSON *c = cJSON_AddObjectToObject(j, "committer");
    cJSON_AddStringToObject(c, "name", "Nabu"); cJSON_AddStringToObject(c, "email", "nabu@nabu.invalid");
    cJSON_AddItemToObject(j, "author", cJSON_Duplicate(c, true));
    auto r = net::http("PUT", "https://api.github.com/repos/" + cfg::str("ota_repo") + "/contents/" + path,
                       {{"Authorization", "Bearer " + cfg::str("log_token")}, {"Accept", "application/vnd.github+json"}, {"Content-Type", "application/json"}, {"X-GitHub-Api-Version", "2022-11-28"}},
                       json_print(j), 20000, nullptr, 64 << 10);
    if (!r.ok()) {
        next = now + (r.status == 401 || r.status == 403 || r.status == 404 ? 6 * 3600LL : 900LL) * 1000000;
        ESP_LOGI(TAG, "журнал не надіслано: %s %d", r.err.c_str(), r.status);
        return r.status == 401 ? "GitHub не прийняв токен: він хибний або прострочений." : r.status == 403 || r.status == 404 ? "Токен не має права писати в цей репозиторій (потрібно Contents: Read and write) або немає гілки log."
             : "Журнал не надіслано: " + (r.status ? "HTTP " + std::to_string(r.status) : r.err);
    }
    sent = upto; hot = false; errors -= was; last_ok = now;
    return std::string("Журнал надіслано: гілка log, ") + path;
}
}
