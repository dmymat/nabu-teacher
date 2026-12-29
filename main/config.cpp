#include "config.h"
#include "text.h"
#include <cstring>
#include <esp_littlefs.h>
#include <esp_log.h>
#include <mutex>
#include <sys/stat.h>

static const char *TAG = "cfg";
static std::recursive_mutex mx;
static cJSON *conf;

// Числа й рядки розрізняються за типом у цьому JSON
static const char DEFAULTS[] = R"({
"wifi_ssid":"","wifi_pass":"","web_pass":"",
"pin_mic_ws":6,"pin_mic_sck":7,"pin_mic_sd":4,
"pin_spk_lrc":46,"pin_spk_bclk":9,"pin_spk_din":8,
"pin_led":16,"led_count":8,"led_brightness":40,
"pin_sda":41,"pin_scl":42,"oled_type":"sh1106","oled_flip":0,
"pin_trig":17,"pin_echo":18,"presence":1,"presence_cm":120,"presence_hold_s":20,"presence_greet":1,"greet_away_min":30,"greet_from":8,"greet_to":22,"screen_off_min":5,
"volume":60,"mic_gain":4,"aec_delay":640,
"wake_cutoff":97,"barge_mode":2,"barge_sens":5,"silence_ms":900,"followup_s":8,
"user_name":"","city":"Київ","tz":"EET-2EEST,M3.5.0/3,M10.5.0/4","level":"середній","correct":2,"persona":"",
"key_groq":"","key_gemini":"","key_mistral":"","key_openrouter":"",
"key_azure":"","azure_region":"westeurope","key_gcloud":"","key_eleven":"","key_tavily":"",
"local_url":"","local_key":"",
"stt_chain":"groq:whisper-large-v3, groq:whisper-large-v3-turbo, gemini:gemini-flash-latest, azure, mistral:voxtral-mini-latest",
"llm_chain":"gemini:gemini-flash-latest, groq:openai/gpt-oss-120b, mistral:mistral-small-latest, openrouter:openrouter/free, groq:openai/gpt-oss-20b, local:default",
"tts_chain":"azure:uk-UA-OstapNeural, gemini:gemini-3.8-flash-tts/Charon, gcloud:uk-UA-Wavenet-A, eleven:pNInz6obpgDQGcFmaJgB, gtranslate",
"search_chain":"gemini:gemini-flash-latest, groq:openai/gpt-oss-20b, tavily, wikipedia",
"ota_repo":"dmymat/nabu-teacher","ota_token":"","ota_auto":1
})";

std::string file_read(const char *path) {
    std::string s;
    FILE *f = fopen(path, "rb");
    if (!f) return s;
    char b[512];
    size_t n;
    while ((n = fread(b, 1, sizeof b, f)) > 0) s.append(b, n);
    fclose(f);
    return s;
}
bool file_write(const char *path, const std::string &d) {
    std::string tmp = std::string(path) + ".tmp";
    FILE *f = fopen(tmp.c_str(), "wb");
    if (!f) return false;
    bool ok = fwrite(d.data(), 1, d.size(), f) == d.size();
    ok = fclose(f) == 0 && ok;
    if (ok) ok = rename(tmp.c_str(), path) == 0;
    if (!ok) { ESP_LOGE(TAG, "запис %s не вдався", path); remove(tmp.c_str()); }
    return ok;
}
std::string json_print(const cJSON *j) {
    char *s = cJSON_PrintUnformatted(j);
    std::string o = s ? s : "";
    cJSON_free(s);
    return o;
}
std::string jstr(const cJSON *o, const char *k) {
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(o, k);
    return cJSON_IsString(v) ? v->valuestring : "";
}

namespace cfg {
// Flash пишемо поза замком налаштувань: його щоразу бере аудіозадача, їй чекати не можна
static void save() {
    static std::mutex wr;
    std::lock_guard<std::mutex> w(wr);
    std::string s;
    { std::lock_guard<std::recursive_mutex> l(mx); s = json_print(conf); }
    file_write("/data/config.json", s);
}

static bool put(const char *key, const cJSON *v) {
    cJSON *old = cJSON_GetObjectItemCaseSensitive(conf, key);
    if (!old || !v) return false;
    if (cJSON_IsNumber(old)) {
        int n = cJSON_IsNumber(v) ? v->valueint : cJSON_IsString(v) ? atoi(v->valuestring) : cJSON_IsTrue(v);
        cJSON_ReplaceItemInObjectCaseSensitive(conf, key, cJSON_CreateNumber(n));
    } else {
        if (!cJSON_IsString(v)) return false;
        cJSON_ReplaceItemInObjectCaseSensitive(conf, key, cJSON_CreateString(trim(v->valuestring).c_str()));
    }
    return true;
}

void init() {
    esp_vfs_littlefs_conf_t c = {};
    c.base_path = "/data"; c.partition_label = "storage"; c.format_if_mount_failed = true;
    esp_err_t e = esp_vfs_littlefs_register(&c);
    if (e != ESP_OK) ESP_LOGE(TAG, "LittleFS: %s", esp_err_to_name(e));
    conf = cJSON_Parse(DEFAULTS);
    assert(conf);
    JsonPtr j(cJSON_Parse(file_read("/data/config.json").c_str()));
    cJSON *it;
    cJSON_ArrayForEach(it, j.p) put(it->string, it);
}
std::string str(const char *k) { std::lock_guard<std::recursive_mutex> l(mx); return jstr(conf, k); }
int num(const char *k) {
    std::lock_guard<std::recursive_mutex> l(mx);
    cJSON *v = cJSON_GetObjectItemCaseSensitive(conf, k);
    return cJSON_IsNumber(v) ? v->valueint : 0;
}
std::vector<std::string> list(const char *k) {
    std::vector<std::string> out;
    std::string s = str(k), cur;
    for (char c : s + ",") {
        if (c == ',' || c == '\n') { cur = trim(cur); if (!cur.empty()) out.push_back(cur); cur.clear(); }
        else cur += c;
    }
    return out;
}
bool is_secret(const std::string &k) {
    return k.rfind("key_", 0) == 0 || k == "wifi_pass" || k == "web_pass" || k == "ota_token" || k == "local_key";
}
cJSON *public_json() {
    std::lock_guard<std::recursive_mutex> l(mx);
    cJSON *o = cJSON_CreateObject(), *it;
    cJSON_ArrayForEach(it, conf) {
        if (is_secret(it->string)) cJSON_AddBoolToObject(o, it->string, it->valuestring && *it->valuestring);
        else cJSON_AddItemToObject(o, it->string, cJSON_Duplicate(it, true));
    }
    return o;
}
bool update(const cJSON *patch) {
    if (!cJSON_IsObject(patch)) return false;
    {
        std::lock_guard<std::recursive_mutex> l(mx);
        const cJSON *it;
        cJSON_ArrayForEach(it, patch) {
            if (is_secret(it->string)) {
                if (!cJSON_IsString(it) || !*it->valuestring) continue;
                if (!strcmp(it->valuestring, "-")) { JsonPtr e(cJSON_CreateString("")); put(it->string, e); continue; }
            }
            put(it->string, it);
        }
    }
    save();
    return true;
}
void set(const char *k, const std::string &v) {
    JsonPtr j(cJSON_CreateString(v.c_str()));
    bool ok;
    { std::lock_guard<std::recursive_mutex> l(mx); ok = put(k, j); }
    if (ok) save();
}
}
