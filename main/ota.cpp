#include "ota.h"
#include "config.h"
#include "display.h"
#include "net.h"
#include "text.h"
#include <atomic>
#include <esp_app_desc.h>
#include <esp_crt_bundle.h>
#include <esp_https_ota.h>
#include <esp_log.h>
#include <esp_ota_ops.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <mutex>

static std::mutex mx;
static std::string new_tag, asset_api, asset_web;
static std::atomic<int> prog{-1};

namespace ota {
void init() {}
std::string version() { return esp_app_get_description()->version; }
std::string latest() { std::lock_guard<std::mutex> l(mx); return new_tag; }
int progress() { return prog; }
void confirm() {
    static bool done;
    if (done) return;
    done = true;
    esp_ota_mark_app_valid_cancel_rollback();
}
static net::Headers auth(const char *accept) {
    net::Headers h = {{"Accept", accept}, {"X-GitHub-Api-Version", "2022-11-28"}};
    std::string t = cfg::str("ota_token");
    if (!t.empty()) h.push_back({"Authorization", "Bearer " + t});
    return h;
}
std::string check() {
    std::string repo = cfg::str("ota_repo");
    if (repo.empty()) return "Репозиторій не вказано.";
    net::Resp r = net::http("GET", "https://api.github.com/repos/" + repo + "/releases/latest", auth("application/vnd.github+json"), "", 15000);
    if (r.status == 404) return "Релізів немає, або репозиторій приватний і потрібен токен.";
    if (!r.ok()) return "GitHub: " + (r.status ? "HTTP " + std::to_string(r.status) : r.err);
    JsonPtr j(cJSON_Parse(r.body.c_str()));
    std::string tag = jstr(j, "tag_name"), api, web;
    cJSON *it;
    cJSON_ArrayForEach(it, cJSON_GetObjectItem(j, "assets"))
        if (jstr(it, "name") == "ai_teacher.bin") { api = jstr(it, "url"); web = jstr(it, "browser_download_url"); }
    if (tag.empty()) return "Незрозуміла відповідь GitHub.";
    std::lock_guard<std::mutex> l(mx);
    new_tag.clear();
    if (version_cmp(tag, version()) <= 0) return "Встановлено найновішу версію (" + version() + ").";
    if (api.empty()) return "У релізі " + tag + " немає файлу ai_teacher.bin.";
    new_tag = tag; asset_api = api; asset_web = web;
    return "Є нова версія " + tag + ".";
}
bool update(std::string &msg) {
    std::string api, web;
    { std::lock_guard<std::mutex> l(mx); api = asset_api; web = asset_web; if (new_tag.empty()) { msg = "Нової версії немає."; return false; } }
    // GitHub віддає тимчасове посилання на файл; токен туди не передаємо
    net::Resp r = net::http("GET", api, auth("application/octet-stream"), "", 15000, nullptr, 1024);
    std::string url = r.location.empty() ? web : r.location;
    display::state(FaceState::Update);
    prog = 0;
    esp_http_client_config_t h = {};
    h.url = url.c_str(); h.crt_bundle_attach = esp_crt_bundle_attach; h.timeout_ms = 15000;
    h.buffer_size = 8192; h.buffer_size_tx = 4096; h.keep_alive_enable = true;
    esp_https_ota_config_t c = {};
    c.http_config = &h;
    esp_https_ota_handle_t o = nullptr;
    esp_err_t e = esp_https_ota_begin(&c, &o);
    if (e == ESP_OK) {
        esp_app_desc_t d;
        e = esp_https_ota_get_img_desc(o, &d);
        if (e == ESP_OK && std::string(d.project_name) != esp_app_get_description()->project_name) e = ESP_ERR_INVALID_ARG;
        int total = esp_https_ota_get_image_size(o);
        if (e == ESP_OK) while ((e = esp_https_ota_perform(o)) == ESP_ERR_HTTPS_OTA_IN_PROGRESS) {
            int p = total > 0 ? esp_https_ota_get_image_len_read(o) * 100LL / total : 0;
            if (p != prog) { prog = p; display::caption("UPDATE " + std::to_string(p) + "%"); }
        }
        if (e == ESP_OK && !esp_https_ota_is_complete_data_received(o)) e = ESP_FAIL;
        if (e == ESP_OK) e = esp_https_ota_finish(o); else esp_https_ota_abort(o);
    }
    prog = -1;
    display::caption("");
    if (e != ESP_OK) { msg = std::string("Оновлення не вдалося: ") + esp_err_to_name(e); display::state(FaceState::Idle); return false; }
    msg = "Готово, перезавантажуюсь.";
    vTaskDelay(pdMS_TO_TICKS(1500));
    esp_restart();
    return true;
}
}
