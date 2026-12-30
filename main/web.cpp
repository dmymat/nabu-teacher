#include "web.h"
#include "ai.h"
#include "app.h"
#include "audio.h"
#include "config.h"
#include "display.h"
#include "info.h"
#include "memory.h"
#include "net.h"
#include "news.h"
#include "ota.h"
#include "reminders.h"
#include "remote_log.h"
#include "presence.h"
#include "text.h"
#include "topics.h"
#include "wake.h"
#include <cstring>
#include <esp_heap_caps.h>
#include <esp_http_server.h>
#include <esp_log.h>
#include <esp_ota_ops.h>
#include <esp_timer.h>

extern const char page_start[] asm("_binary_index_html_start");
extern const char page_end[] asm("_binary_index_html_end");
extern const char admin_start[] asm("_binary_admin_html_start");
extern const char admin_end[] asm("_binary_admin_html_end");

static esp_err_t send(httpd_req_t *r, const std::string &s, const char *type = "application/json") {
    httpd_resp_set_type(r, type);
    httpd_resp_set_hdr(r, "Cache-Control", "no-store");
    return httpd_resp_send(r, s.data(), s.size());
}
static esp_err_t fail(httpd_req_t *r, const char *st, const char *m) {
    httpd_resp_set_status(r, st);
    return send(r, m, "text/plain; charset=utf-8");
}
static std::string header(httpd_req_t *r, const char *n) {
    size_t l = httpd_req_get_hdr_value_len(r, n);
    if (!l || l > 512) return "";
    std::string s(l + 1, 0);
    httpd_req_get_hdr_value_str(r, n, &s[0], l + 1);
    s.resize(l);
    return s;
}
static bool same(const std::string &a, const std::string &b) {     // час не підказує, скільки символів збіглося
    uint8_t d = a.size() != b.size();
    for (size_t i = 0; i < a.size() && i < b.size(); i++) d |= a[i] ^ b[i];
    return !d;
}
// Адмінське меню: пароль іде в заголовку X-Nabu-Admin (base64). Немає пароля в налаштуваннях = відкрито.
// Після 5 помилок поспіль пів хвилини не приймаємо нікого, щоб пароль не підбирали
static int wrong;
static int64_t locked_until;
static bool is_admin(httpd_req_t *r) {
    std::string p = cfg::str("admin_pass");
    if (p.empty()) return true;
    std::string got = header(r, "X-Nabu-Admin");
    if (got.empty() || esp_timer_get_time() < locked_until) return false;
    if (same(b64_encode((const uint8_t *)p.data(), p.size()), got)) { wrong = 0; return true; }
    if (++wrong >= 5) { wrong = 0; locked_until = esp_timer_get_time() + 30 * 1000000LL; ESP_LOGW("web", "забагато хибних паролів, пауза 30 с"); }
    return false;
}
// Пароль сторінки (якщо заданий) і захист від чужих сайтів: вони не можуть додати свій заголовок без CORS
static bool allowed(httpd_req_t *r, bool write) {
    std::string p = cfg::str("web_pass");
    if (!p.empty()) {
        std::string u = "nabu:" + p, want = "Basic " + b64_encode((const uint8_t *)u.data(), u.size());
        if (!same(want, header(r, "Authorization"))) {
            httpd_resp_set_hdr(r, "WWW-Authenticate", "Basic realm=\"nabu\"");
            fail(r, "401 Unauthorized", "Потрібен пароль (користувач nabu)");
            return false;
        }
    }
    if (write && header(r, "X-Nabu").empty()) { fail(r, "403 Forbidden", "Немає заголовка X-Nabu"); return false; }
    return true;
}
static bool admin_only(httpd_req_t *r, bool write) {
    if (!allowed(r, write)) return false;
    if (is_admin(r)) return true;
    fail(r, "403 Forbidden", "Це адмінське меню: потрібен пароль адміністратора");
    return false;
}
static bool body(httpd_req_t *r, std::string &s, size_t max = 65536) {
    if (r->content_len > max) { fail(r, "413 Payload Too Large", "Завеликий запит"); return false; }
    s.resize(r->content_len);
    for (size_t p = 0; p < s.size();) {
        int n = httpd_req_recv(r, &s[p], s.size() - p);
        if (n == HTTPD_SOCK_ERR_TIMEOUT) continue;
        if (n <= 0) return false;
        p += n;
    }
    return true;
}

static esp_err_t h_page(httpd_req_t *r) {
    if (!allowed(r, false)) return ESP_OK;
    httpd_resp_set_type(r, "text/html; charset=utf-8");
    httpd_resp_set_hdr(r, "Cache-Control", "no-cache");        // після оновлення прошивки стара сторінка не потрібна
    return httpd_resp_send(r, page_start, page_end - page_start - 1);
}
static esp_err_t h_admin_page(httpd_req_t *r) {                 // сама сторінка секретів не містить, пароль питає вона ж
    if (!allowed(r, false)) return ESP_OK;
    httpd_resp_set_type(r, "text/html; charset=utf-8");
    httpd_resp_set_hdr(r, "Cache-Control", "no-cache");        // після оновлення прошивки стара сторінка не потрібна
    return httpd_resp_send(r, admin_start, admin_end - admin_start - 1);
}
static esp_err_t h_admin(httpd_req_t *r) {                      // чи підходить пароль; якщо ні, підказка
    if (!allowed(r, false)) return ESP_OK;
    JsonPtr o(cJSON_CreateObject());
    cJSON_AddBoolToObject(o, "ok", is_admin(r));
    cJSON_AddBoolToObject(o, "set", !cfg::str("admin_pass").empty());
    cJSON_AddNumberToObject(o, "wait", std::max<int64_t>(0, (locked_until - esp_timer_get_time()) / 1000000));
    cJSON_AddStringToObject(o, "hint", cfg::str("admin_hint").c_str());
    return send(r, json_print(o));
}
static esp_err_t h_topics(httpd_req_t *r) { return allowed(r, false) ? send(r, topics::to_json()) : ESP_OK; }
static esp_err_t h_news(httpd_req_t *r) { return allowed(r, false) ? send(r, news::json()) : ESP_OK; }
static esp_err_t h_info(httpd_req_t *r) { return allowed(r, false) ? send(r, info::json()) : ESP_OK; }
static esp_err_t h_reminders(httpd_req_t *r) {
    if (!allowed(r, r->method == HTTP_POST)) return ESP_OK;
    if (r->method == HTTP_POST) {
        std::string s;
        if (!body(r, s, 4096)) return ESP_FAIL;
        JsonPtr j(cJSON_Parse(s.c_str()));
        if (!reminders::edit(j)) return fail(r, "400 Bad Request", "Впишіть, про що нагадати, і час, який ще не минув");
    }
    return send(r, reminders::json());
}
static esp_err_t h_state(httpd_req_t *r) {
    if (!allowed(r, false)) return ESP_OK;
    JsonPtr o(cJSON_CreateObject());
    cJSON_AddStringToObject(o, "phase", app::phase()); cJSON_AddStringToObject(o, "result", app::result().c_str());
    cJSON_AddStringToObject(o, "version", ota::version().c_str()); cJSON_AddStringToObject(o, "latest", ota::latest().c_str());
    cJSON_AddNumberToObject(o, "ota", ota::progress());
    cJSON_AddStringToObject(o, "ip", net::ip().c_str()); cJSON_AddNumberToObject(o, "rssi", net::rssi());
    cJSON_AddBoolToObject(o, "online", net::online()); cJSON_AddBoolToObject(o, "ap", net::ap_active());
    cJSON_AddBoolToObject(o, "oled", display::oled_found());
    cJSON_AddBoolToObject(o, "sonar", presence::working()); cJSON_AddBoolToObject(o, "present", presence::present());
    cJSON_AddNumberToObject(o, "cm", presence::cm());
    cJSON_AddNumberToObject(o, "mic", audio::in_level()); cJSON_AddNumberToObject(o, "wake", wake::last());
    cJSON_AddNumberToObject(o, "heap", heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024);
    cJSON_AddNumberToObject(o, "psram", heap_caps_get_free_size(MALLOC_CAP_SPIRAM) / 1024);
    cJSON_AddNumberToObject(o, "uptime", esp_timer_get_time() / 1000000);
    uint8_t f[1024];
    display::frame(f);
    cJSON_AddStringToObject(o, "face", b64_encode(f, sizeof f).c_str());
    return send(r, json_print(o));
}
static esp_err_t h_config(httpd_req_t *r) {                     // без пароля видно й міняється лише користувацьке
    if (!allowed(r, r->method == HTTP_POST)) return ESP_OK;
    bool admin = is_admin(r);
    if (r->method == HTTP_POST) {
        std::string s;
        if (!body(r, s)) return ESP_FAIL;
        JsonPtr j(cJSON_Parse(s.c_str()));
        if (!cJSON_IsObject(j.p)) return fail(r, "400 Bad Request", "Погані дані");
        if (!admin) {
            const cJSON *it;
            cJSON_ArrayForEach(it, j.p) {
                bool wifi = net::ap_active() && (!strcmp(it->string, "wifi_ssid") || !strcmp(it->string, "wifi_pass"));    // перше налаштування
                if (wifi) cfg::set(it->string, cJSON_IsString(it) ? it->valuestring : "");
                else if (!cfg::is_user(it->string)) return fail(r, "403 Forbidden", "Це налаштування лише для адміністратора");
            }
        }
        cfg::update(j, admin);
        net::apply_tz();
    }
    JsonPtr o(cfg::public_json(admin));
    return send(r, json_print(o));
}
static esp_err_t h_memory(httpd_req_t *r) {
    if (!allowed(r, r->method == HTTP_POST)) return ESP_OK;
    if (r->method == HTTP_POST) {
        std::string s;
        if (!body(r, s, 200000)) return ESP_FAIL;
        if (!memory::from_json(s)) return fail(r, "400 Bad Request", "Погані дані");
        memory::save();
    }
    return send(r, memory::to_json());
}
static esp_err_t h_ai(httpd_req_t *r) { return admin_only(r, false) ? send(r, ai::status_json()) : ESP_OK; }
static esp_err_t h_log(httpd_req_t *r) { return admin_only(r, false) ? send(r, app::log_text(), "text/plain; charset=utf-8") : ESP_OK; }
static esp_err_t h_glog(httpd_req_t *r) { return admin_only(r, false) ? send(r, remote_log::preview(), "text/plain; charset=utf-8") : ESP_OK; }
static esp_err_t h_rec(httpd_req_t *r) { return admin_only(r, false) ? send(r, audio::recording(), "audio/wav") : ESP_OK; }
static esp_err_t h_scan(httpd_req_t *r) { return (net::ap_active() ? allowed(r, false) : admin_only(r, false)) ? send(r, net::scan_json()) : ESP_OK; }
static esp_err_t h_action(httpd_req_t *r) {
    if (!allowed(r, true)) return ESP_OK;
    std::string s;
    if (!body(r, s)) return ESP_FAIL;
    JsonPtr j(cJSON_Parse(s.c_str()));
    std::string a = jstr(j, "a");
    if (a.empty()) return fail(r, "400 Bad Request", "Немає дії");
    bool user = a == "listen" || a == "ask" || a == "topic" || a == "podcast" || a == "refill" || a == "forget" || (a == "reboot" && net::ap_active());
    if (!user && !is_admin(r)) return fail(r, "403 Forbidden", "Це адмінське меню: потрібен пароль адміністратора");
    app::post(a, jstr(j, "arg"));
    return send(r, "{\"ok\":true}");
}
static esp_err_t h_upload(httpd_req_t *r) {                       // прошивка файлом із браузера
    if (!admin_only(r, true)) return ESP_OK;
    const esp_partition_t *p = esp_ota_get_next_update_partition(nullptr);
    esp_ota_handle_t h;
    if (!p || r->content_len < 100000 || r->content_len > p->size) return fail(r, "400 Bad Request", "Це не схоже на прошивку");
    if (esp_ota_begin(p, r->content_len, &h) != ESP_OK) return fail(r, "500 Internal Server Error", "Не вдалося почати запис");
    std::vector<char> b(4096);
    size_t left = r->content_len;
    bool ok = true;
    while (left && ok) {
        int n = httpd_req_recv(r, b.data(), std::min(left, b.size()));
        if (n == HTTPD_SOCK_ERR_TIMEOUT) continue;
        ok = n > 0 && esp_ota_write(h, b.data(), n) == ESP_OK;
        if (n > 0) left -= n;
    }
    if (!ok) esp_ota_abort(h);
    if (!ok || esp_ota_end(h) != ESP_OK || esp_ota_set_boot_partition(p) != ESP_OK)
        return fail(r, "500 Internal Server Error", "Файл пошкоджений або не від цієї плати");
    send(r, "{\"ok\":true}");
    app::post("reboot");
    return ESP_OK;
}
static esp_err_t h_404(httpd_req_t *r, httpd_err_code_t) {       // портал налаштувань на телефоні
    if (!net::ap_active()) return fail(r, "404 Not Found", "Немає такої сторінки");
    httpd_resp_set_status(r, "302 Found");
    httpd_resp_set_hdr(r, "Location", "http://192.168.4.1/");
    return httpd_resp_send(r, nullptr, 0);
}

namespace web {
void init() {
    httpd_config_t c = HTTPD_DEFAULT_CONFIG();
    c.stack_size = 10240; c.max_uri_handlers = 28; c.lru_purge_enable = true; c.core_id = 0; c.recv_wait_timeout = 10;
    httpd_handle_t s;
    if (httpd_start(&s, &c) != ESP_OK) return;
    auto on = [&](const char *u, httpd_method_t m, esp_err_t (*f)(httpd_req_t *)) {
        httpd_uri_t x = {};
        x.uri = u; x.method = m; x.handler = f;
        httpd_register_uri_handler(s, &x);
    };
    on("/", HTTP_GET, h_page); on("/admin", HTTP_GET, h_admin_page); on("/api/admin", HTTP_GET, h_admin); on("/api/topics", HTTP_GET, h_topics); on("/api/info", HTTP_GET, h_info); on("/api/news", HTTP_GET, h_news); on("/api/reminders", HTTP_GET, h_reminders); on("/api/reminders", HTTP_POST, h_reminders); on("/api/state", HTTP_GET, h_state);
    on("/api/config", HTTP_GET, h_config); on("/api/config", HTTP_POST, h_config);
    on("/api/memory", HTTP_GET, h_memory); on("/api/memory", HTTP_POST, h_memory);
    on("/api/ai", HTTP_GET, h_ai); on("/api/log", HTTP_GET, h_log); on("/api/glog", HTTP_GET, h_glog); on("/api/rec", HTTP_GET, h_rec); on("/api/scan", HTTP_GET, h_scan);
    on("/api/action", HTTP_POST, h_action); on("/api/upload", HTTP_POST, h_upload);
    httpd_register_err_handler(s, HTTPD_404_NOT_FOUND, h_404);
}
}
