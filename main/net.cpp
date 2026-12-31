#include "net.h"
#include "config.h"
#include "display.h"
#include <atomic>
#include <cstring>
#include <time.h>
#include <esp_crt_bundle.h>
#include <esp_event.h>
#include <esp_http_client.h>
#include <esp_log.h>
#include <esp_netif_sntp.h>
#include <esp_timer.h>
#include <esp_wifi.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <lwip/sockets.h>
#include <mdns.h>
#include <nvs_flash.h>

static const char *TAG = "net";
static std::atomic<bool> up{false}, ap{false};
static std::atomic<int64_t> down_since{0};
static esp_netif_t *sta_if, *ap_if;

using net::Resp;
static void on_event(void *, esp_event_base_t base, int32_t id, void *data) {
    if (base == WIFI_EVENT && id == WIFI_EVENT_STA_START) esp_wifi_connect();
    else if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
        if (up.exchange(false)) down_since = esp_timer_get_time();
    } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        up = true;
        ESP_LOGI(TAG, "адреса %s, http://nabu.local", net::ip().c_str());
    }
}

// Відповідає на всі DNS-запити адресою точки доступу: телефон сам відкриває сторінку налаштувань
static void dns_task(void *) {
    int s = socket(AF_INET, SOCK_DGRAM, 0);
    sockaddr_in a = {};
    a.sin_family = AF_INET; a.sin_port = htons(53); a.sin_addr.s_addr = INADDR_ANY;
    bind(s, (sockaddr *)&a, sizeof a);
    timeval tv = {1, 0};
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
    uint8_t b[300];
    while (ap) {
        sockaddr_in c; socklen_t l = sizeof c;
        int n = recvfrom(s, b, 256, 0, (sockaddr *)&c, &l);
        if (n < 17) continue;
        int q = 12;
        while (q < n && b[q]) q += b[q] + 1;
        q += 5;
        if (q > n) continue;
        b[2] = 0x81; b[3] = 0x80; b[6] = 0; b[7] = 1; memset(b + 8, 0, 4);
        const uint8_t ans[] = {0xC0, 0x0C, 0, 1, 0, 1, 0, 0, 0, 30, 0, 4, 192, 168, 4, 1};
        memcpy(b + q, ans, sizeof ans);
        sendto(s, b, q + sizeof ans, 0, (sockaddr *)&c, l);
    }
    close(s);
    vTaskDelete(nullptr);
}

static void ap_start() {
    if (ap.exchange(true)) return;
    wifi_config_t c = {};
    strcpy((char *)c.ap.ssid, "Nabu-Setup"); strcpy((char *)c.ap.password, "nabu12345");
    c.ap.ssid_len = 10; c.ap.max_connection = 3; c.ap.authmode = WIFI_AUTH_WPA2_PSK;
    esp_wifi_set_mode(WIFI_MODE_APSTA);
    esp_wifi_set_config(WIFI_IF_AP, &c);
    xTaskCreate(dns_task, "dns", 3072, nullptr, 3, nullptr);
    ESP_LOGW(TAG, "точка доступу Nabu-Setup, пароль nabu12345, http://192.168.4.1");
}
static void ap_stop() {
    if (!ap.exchange(false)) return;
    esp_wifi_set_mode(WIFI_MODE_STA);
}

static void watch_task(void *) {
    int ok = 0, tick = 0;
    for (;; tick++) {
        vTaskDelay(pdMS_TO_TICKS(1000));
        bool have = !cfg::str("wifi_ssid").empty();
        display::footer(up ? net::ip() : have && !ap ? "чекаю Wi-Fi..." : "");
        if (up) { if (++ok > 30) ap_stop(); continue; }
        ok = 0;
        if (!have || esp_timer_get_time() - down_since > 60000000) ap_start();
        // з увімкненою точкою пробуємо рідше: пошук каналу обриває з'єднання телефону
        if (have && tick % (ap ? 30 : 5) == 0) esp_wifi_connect();
    }
}

namespace net {
void apply_tz() { setenv("TZ", cfg::str("tz").c_str(), 1); tzset(); }
bool online() { return up; }
bool ap_active() { return ap; }
bool time_ok() { return time(nullptr) > 1750000000; }
int rssi() { int r = 0; if (up) esp_wifi_sta_get_rssi(&r); return r; }
std::string ip() {
    esp_netif_ip_info_t i;
    char b[20] = "";
    if (sta_if && esp_netif_get_ip_info(sta_if, &i) == ESP_OK) snprintf(b, sizeof b, IPSTR, IP2STR(&i.ip));
    return b;
}

void init() {
    esp_err_t e = nvs_flash_init();
    if (e == ESP_ERR_NVS_NO_FREE_PAGES || e == ESP_ERR_NVS_NEW_VERSION_FOUND) { nvs_flash_erase(); nvs_flash_init(); }
    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    sta_if = esp_netif_create_default_wifi_sta();
    ap_if = esp_netif_create_default_wifi_ap();
    esp_netif_set_hostname(sta_if, "nabu");
    wifi_init_config_t w = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&w));
    esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, on_event, nullptr);
    esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, on_event, nullptr);
    esp_wifi_set_storage(WIFI_STORAGE_RAM);
    esp_wifi_set_mode(WIFI_MODE_STA);
    wifi_config_t c = {};
    std::string s = cfg::str("wifi_ssid"), p = cfg::str("wifi_pass");
    memcpy(c.sta.ssid, s.data(), std::min<size_t>(s.size(), 32));
    memcpy(c.sta.password, p.data(), std::min<size_t>(p.size(), 64));
    c.sta.sae_pwe_h2e = WPA3_SAE_PWE_BOTH;
    esp_wifi_set_config(WIFI_IF_STA, &c);
    esp_wifi_start();
    esp_wifi_set_ps(WIFI_PS_NONE);                              // живлення від USB, важливіша затримка
    apply_tz();
    esp_sntp_config_t n = ESP_NETIF_SNTP_DEFAULT_CONFIG("pool.ntp.org");
    esp_netif_sntp_init(&n);
    if (mdns_init() == ESP_OK) {
        mdns_hostname_set("nabu");
        mdns_service_add("Nabu", "_http", "_tcp", 80, nullptr, 0);
    }
    xTaskCreate(watch_task, "wifi_watch", 4096, nullptr, 3, nullptr);
}

std::string scan_json() {
    JsonPtr a(cJSON_CreateArray());
    wifi_scan_config_t c = {};
    if (esp_wifi_scan_start(&c, true) == ESP_OK) {
        uint16_t n = 20;
        std::vector<wifi_ap_record_t> r(n);
        esp_wifi_scan_get_ap_records(&n, r.data());
        for (int i = 0; i < n; i++) {
            cJSON *o = cJSON_CreateObject();
            cJSON_AddStringToObject(o, "ssid", (char *)r[i].ssid);
            cJSON_AddNumberToObject(o, "rssi", r[i].rssi);
            cJSON_AddItemToArray(a, o);
        }
    }
    return json_print(a);
}

static esp_err_t on_http(esp_http_client_event_t *e) {
    if (e->event_id == HTTP_EVENT_ON_HEADER) {
        Resp *r = (Resp *)e->user_data;
        if (!r) return ESP_OK;
        if (!strcasecmp(e->header_key, "location")) r->location = e->header_value;
        if (!strcasecmp(e->header_key, "retry-after")) r->retry_after = atoi(e->header_value);
    }
    return ESP_OK;
}

Resp http(const char *method, const std::string &url, const Headers &h, const std::string &body, int timeout,
          const std::function<bool()> &cancel, size_t max) {
    Resp r;
    if (!up) { r.err = "немає Wi-Fi"; return r; }
    esp_http_client_config_t c = {};
    c.url = url.c_str(); c.timeout_ms = 8000; c.crt_bundle_attach = esp_crt_bundle_attach;
    c.event_handler = on_http; c.user_data = &r; c.buffer_size = 4096; c.buffer_size_tx = 2048;
    c.user_agent = "nabu-teacher"; c.disable_auto_redirect = true;
    c.method = !strcmp(method, "POST") ? HTTP_METHOD_POST : !strcmp(method, "PUT") ? HTTP_METHOD_PUT : HTTP_METHOD_GET;
    auto cl = esp_http_client_init(&c);
    if (!cl) { r.err = "погана адреса"; return r; }
    for (auto &x : h) esp_http_client_set_header(cl, x.first.c_str(), x.second.c_str());
    int64_t until = esp_timer_get_time() + timeout * 1000LL;
    auto stop = [&] {
        if (cancel && cancel()) { r.err = "скасовано"; return true; }
        if (esp_timer_get_time() > until) { r.err = "довго немає відповіді"; return true; }
        return false;
    };
    esp_err_t e = esp_http_client_open(cl, body.size());
    if (e != ESP_OK) r.err = std::string("зʼєднання: ") + esp_err_to_name(e);
    for (size_t p = 0; r.err.empty() && p < body.size();) {
        if (stop()) break;
        int n = esp_http_client_write(cl, body.data() + p, std::min<size_t>(body.size() - p, 8192));
        if (n <= 0) r.err = "запит обірвався"; else p += n;
    }
    if (r.err.empty()) {
        esp_http_client_set_timeout_ms(cl, 500);                // короткі очікування, щоб швидко помітити перебивання
        int64_t n;
        while ((n = esp_http_client_fetch_headers(cl)) == -ESP_ERR_HTTP_EAGAIN) if (stop()) break;
        if (r.err.empty() && n < 0) r.err = "сервер не відповів";
    }
    if (r.err.empty()) {
        int st = esp_http_client_get_status_code(cl);
        int64_t len = esp_http_client_get_content_length(cl);
        if (len > 0) r.body.reserve(std::min<size_t>(len, max));
        std::vector<char> b(4096);
        for (;;) {
            if (stop()) break;
            int n = esp_http_client_read(cl, b.data(), b.size());
            if (n == -ESP_ERR_HTTP_EAGAIN) continue;
            if (n < 0) { r.err = "відповідь обірвалась"; break; }
            if (n == 0) {
                if (esp_http_client_is_complete_data_received(cl)) break;
                if (len <= 0) break;
                r.err = "відповідь неповна"; break;
            }
            if (r.body.size() + n > max) { r.err = "завелика відповідь"; break; }
            r.body.append(b.data(), n);
        }
        if (r.err.empty()) r.status = st;
    }
    esp_http_client_close(cl);
    esp_http_client_cleanup(cl);
    return r;
}

void Stream::close() {
    if (cl) { esp_http_client_close((esp_http_client_handle_t)cl); esp_http_client_cleanup((esp_http_client_handle_t)cl); }
    cl = nullptr;
}
bool Stream::open(std::string url, int64_t from, const std::function<bool()> &cancel) {
    int64_t until = esp_timer_get_time() + 20 * 1000000LL;
    for (int hop = 0; hop < 7; hop++) {
        close();
        if (!up) { err = "немає Wi-Fi"; return false; }
        Resp r;
        esp_http_client_config_t c = {};
        c.url = url.c_str(); c.timeout_ms = 8000; c.crt_bundle_attach = esp_crt_bundle_attach;
        c.event_handler = on_http; c.user_data = &r; c.buffer_size = 4096; c.buffer_size_tx = 4096;
        c.user_agent = "nabu-teacher"; c.disable_auto_redirect = true;
        auto h = esp_http_client_init(&c);
        if (!h) { err = "погана адреса"; return false; }
        cl = h;
        if (from > 0) esp_http_client_set_header(h, "Range", ("bytes=" + std::to_string(from) + "-").c_str());
        esp_err_t e = esp_http_client_open(h, 0);
        if (e != ESP_OK) { err = std::string("зʼєднання: ") + esp_err_to_name(e); close(); return false; }
        esp_http_client_set_timeout_ms(h, 300);
        int64_t n;
        while ((n = esp_http_client_fetch_headers(h)) == -ESP_ERR_HTTP_EAGAIN) if ((cancel && cancel()) || esp_timer_get_time() > until) { err = "немає відповіді"; close(); return false; }
        esp_http_client_set_user_data(h, nullptr);               // r далі не існує
        if (n < 0) { err = "сервер не відповів"; close(); return false; }
        int st = esp_http_client_get_status_code(h);
        if (st >= 300 && st < 400 && !r.location.empty()) {
            size_t p = url.find("//"), q = p == std::string::npos ? p : url.find('/', p + 2);
            url = r.location[0] == '/' ? (r.location.rfind("//", 0) ? url.substr(0, q) : url.substr(0, url.find(':') + 1)) + r.location : r.location;
            continue;
        }
        if (st != 200 && st != 206) { err = "HTTP " + std::to_string(st); close(); return false; }
        start = st == 206 ? from : 0; total = esp_http_client_get_content_length(h); got = 0;
        return true;
    }
    err = "забагато переадресацій"; close();
    return false;
}
int Stream::read(char *d, int n) {
    if (!cl) return -1;
    auto h = (esp_http_client_handle_t)cl;
    int k = esp_http_client_read(h, d, n);
    if (k == -ESP_ERR_HTTP_EAGAIN) return up ? WAIT : -1;
    if (k > 0) { got += k; return k; }
    return k < 0 || (total > 0 && got < total) || (esp_http_client_is_chunked_response(h) && !esp_http_client_is_complete_data_received(h)) ? -1 : 0;
}
std::string fetch_some(const std::string &url, size_t max, int timeout) {
    int64_t until = esp_timer_get_time() + timeout * 1000LL;
    auto late = [&] { return esp_timer_get_time() > until; };
    Stream s;
    std::string o;
    if (!s.open(url, 0, late)) { ESP_LOGW(TAG, "%s: %s", url.substr(0, 60).c_str(), s.err.c_str()); return o; }
    std::vector<char> b(4096);
    while (o.size() < max && !late()) {
        int n = s.read(b.data(), b.size());
        if (n == Stream::WAIT) continue;
        if (n <= 0) break;
        o.append(b.data(), n);
    }
    return o;
}
}
