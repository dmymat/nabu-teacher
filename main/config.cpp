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
"pin_trig":17,"pin_echo":18,"presence":1,"presence_cm":120,"presence_hold_s":20,"presence_greet":1,"greet_away_min":30,"greet_from":8,"greet_to":22,"screen_off_min":0,
"volume":50,"loudness":2,"spk_max":65,"spk_cut_hz":150,"mic_gain":4,"aec_delay":2024,
"wake_cutoff":97,"barge_mode":2,"barge_sens":5,"silence_ms":900,"followup_s":8,
"user_name":"","gender":"","city":"Київ","area":"","alerts":0,"alert_region":"31","power_group":"","tz":"EET-2EEST,M3.5.0/3,M10.5.0/4","level":"середній","correct":2,"persona":"",
"key_groq":"","key_gemini":"","key_mistral":"","key_openrouter":"",
"key_azure":"","azure_region":"westeurope","key_gcloud":"","key_eleven":"","key_tavily":"",
"local_url":"","local_key":"",
"stt_chain":"groq:whisper-large-v3, groq:whisper-large-v3-turbo, gemini:gemini-flash-lite-latest, gemini:gemini-flash-latest, azure, mistral:voxtral-mini-latest",
"llm_chain":"gemini:gemini-3.5-flash-lite, groq:openai/gpt-oss-120b, gemini:gemini-3.1-flash-lite, groq:openai/gpt-oss-20b, openrouter:openrouter/free, gemini:gemini-flash-latest, mistral:mistral-small-latest, local:default",
"topic_chain":"gemini:gemini-flash-latest, gemini:gemini-3.5-flash-lite, gemini:gemini-3.1-flash-lite, mistral:mistral-small-latest",
"tts_chain":"gemini:gemini-3.8-flash-tts/Charon, gemini:gemini-3.8-flash-lite-tts/Charon, gemini:gemini-3.1-flash-tts-preview/Charon, azure:uk-UA-OstapNeural, eleven:pNInz6obpgDQGcFmaJgB, gcloud:uk-UA-Wavenet-A, gtranslate",
"search_chain":"tavily, groq:openai/gpt-oss-120b, gemini:gemini-flash-latest, wikipedia",
"proactive":2,"proactive_min":120,"proactive_max":3,"presence_confirm_s":20,
"live":1,"live_google":0,"live_chain":"gemini-4-live, gemini-3.8-live, gemini-live-1, gemini-3.1-flash-live-preview, gemini-2.5-flash-native-audio-latest","live_voice":"Charon","live_lang":"uk-UA","live_idle_s":25,
"news":1,"news_sources":"Суспільне, Українська правда, BBC Україна, DW Україна, Економічна правда, Укрінформ Культура, Читомо, nauka.ua","topics":1,"topic_fields":"психологія, стосунки, кохання, сімʼя, долі людей, видатні жінки, суспільство, традиції, країни та звичаї, етикет, економіка, гроші, карʼєра, філософія, мораль, мистецтво, мода, аромати, дизайн, архітектура, фотографія, театр, музика, література, кіно, серіали, гумор, таємниці, детективи, афери, шпигуни, подорожі, місто, Київ, Україна, історія, археологія, міфологія, мова, мозок, сон, тіло і здоровʼя, їжа та напої, біологія, тварини, рослини, океан, клімат, географія, фізика, хімія, астрономія, техніка, штучний інтелект, винаходи, майбутнє, математика, ігри, спорт","closed_topics":"",
"podcasts":"Наука Післязавтра, WAS - Популярна історія, Кіно-Не-Кіно, Області кіно","admin_pass":"","admin_hint":"",
"ota_repo":"dmymat/nabu-teacher","ota_token":"","ota_auto":1,"log_push":1,"log_token":""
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
    return k.rfind("key_", 0) == 0 || k == "wifi_pass" || k == "web_pass" || k == "admin_pass" || k == "ota_token" || k == "log_token" || k == "local_key";
}
bool is_user(const std::string &k) {
    static const char *U[] = {"user_name", "gender", "city", "area", "alerts", "power_group", "level", "correct", "persona", "volume", "live_voice", "proactive", "proactive_min", "proactive_max",
                              "presence_greet", "greet_from", "greet_to", "news", "news_sources", "podcasts", "topics", "topic_fields", "closed_topics"};
    for (auto u : U) if (k == u) return true;
    return false;
}
cJSON *public_json(bool admin) {
    std::lock_guard<std::recursive_mutex> l(mx);
    cJSON *o = cJSON_CreateObject(), *it;
    cJSON_ArrayForEach(it, conf) {
        if (!admin && !is_user(it->string)) continue;
        if (is_secret(it->string)) cJSON_AddBoolToObject(o, it->string, it->valuestring && *it->valuestring);
        else cJSON_AddItemToObject(o, it->string, cJSON_Duplicate(it, true));
    }
    return o;
}
bool update(const cJSON *patch, bool admin) {
    if (!cJSON_IsObject(patch)) return false;
    {
        std::lock_guard<std::recursive_mutex> l(mx);
        const cJSON *it;
        cJSON_ArrayForEach(it, patch) {
            if (!admin && !is_user(it->string)) continue;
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
static bool unsaved;
void tweak(const char *k, const std::string &v) {
    JsonPtr j(cJSON_CreateString(v.c_str()));
    std::lock_guard<std::recursive_mutex> l(mx);
    if (put(k, j)) unsaved = true;
}
void flush() {
    { std::lock_guard<std::recursive_mutex> l(mx); if (!unsaved) return; unsaved = false; }
    save();
}
void set(const char *k, const std::string &v) {
    JsonPtr j(cJSON_CreateString(v.c_str()));
    bool ok;
    { std::lock_guard<std::recursive_mutex> l(mx); ok = put(k, j); }
    if (ok) save();
}
}
