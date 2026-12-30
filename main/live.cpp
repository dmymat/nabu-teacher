#include "live.h"
#include "audio.h"
#include "config.h"
#include "skills.h"
#include "text.h"
#include <algorithm>
#include <atomic>
#include <cstring>
#include <esp_crt_bundle.h>
#include <esp_log.h>
#include <esp_timer.h>
#include <esp_websocket_client.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>

static const char *TAG = "live";
static const size_t CHUNK = 1600;                                // 100 мс
static int64_t now_ms() { return esp_timer_get_time() / 1000; }

struct Msg { bool closed; std::string s; };
struct Link {                                                    // задача WebSocket лише складає повідомлення докупи
    QueueHandle_t q = nullptr;
    std::string part;
    std::atomic<bool> closing{false}, up{false};
    void push(bool closed, std::string &&s) {
        Msg *m = new Msg{closed, std::move(s)};
        while (xQueueSend(q, &m, pdMS_TO_TICKS(50)) != pdTRUE) if (closing) { delete m; return; }
    }
};

static void on_ws(void *arg, esp_event_base_t, int32_t id, void *data) {
    Link &l = *(Link *)arg;
    auto *d = (esp_websocket_event_data_t *)data;
    if (l.closing) return;
    if (id == WEBSOCKET_EVENT_CONNECTED) l.up = true;
    else if (id == WEBSOCKET_EVENT_DATA) {
        if (d->op_code == 8) {                                   // код і причина закриття
            std::string why = "сервер закрив зʼєднання";
            if (d->data_len >= 2) why += " " + std::to_string((uint8_t)d->data_ptr[0] << 8 | (uint8_t)d->data_ptr[1]) + ": " +
                                         std::string(d->data_ptr + 2, d->data_len - 2);
            l.push(true, std::move(why));
        } else if (d->op_code <= 2) {
            if (d->op_code && !d->payload_offset) l.part.clear();
            if (l.part.empty() && d->payload_len > d->data_len) l.part.reserve(d->payload_len);
            l.part.append(d->data_ptr, d->data_len);
            if (d->fin && d->payload_offset + d->data_len >= d->payload_len) { l.push(false, std::move(l.part)); l.part = std::string(); }
        }
    } else if (id == WEBSOCKET_EVENT_ERROR) {
        int st = d->error_handle.esp_ws_handshake_status_code;
        l.push(true, st ? "HTTP " + std::to_string(st) : std::string("немає звʼязку"));
    } else if (id == WEBSOCKET_EVENT_DISCONNECTED || id == WEBSOCKET_EVENT_CLOSED) l.push(true, "зʼєднання обірвалося");
}

static std::string setup_json(const live::Session &s) {
    JsonPtr j(cJSON_CreateObject());
    cJSON *u = cJSON_AddObjectToObject(j, "setup"), *g, *x;
    cJSON_AddStringToObject(u, "model", ("models/" + s.model).c_str());
    g = cJSON_AddObjectToObject(u, "generationConfig");
    cJSON_AddItemToArray(cJSON_AddArrayToObject(g, "responseModalities"), cJSON_CreateString("AUDIO"));
    x = cJSON_AddObjectToObject(g, "speechConfig");
    if (!s.lang.empty()) cJSON_AddStringToObject(x, "languageCode", s.lang.c_str());
    cJSON_AddStringToObject(cJSON_AddObjectToObject(cJSON_AddObjectToObject(x, "voiceConfig"), "prebuiltVoiceConfig"), "voiceName", s.voice.c_str());
    x = cJSON_CreateObject();
    cJSON_AddStringToObject(x, "text", s.prompt.c_str());
    cJSON_AddItemToArray(cJSON_AddArrayToObject(cJSON_AddObjectToObject(u, "systemInstruction"), "parts"), x);
    // Людина, що вчить мову, шукає слова: не поспішаємо вважати паузу кінцем фрази
    cJSON_AddItemToObject(u, "realtimeInputConfig", cJSON_Parse(
        R"({"automaticActivityDetection":{"startOfSpeechSensitivity":"START_SENSITIVITY_HIGH","endOfSpeechSensitivity":"END_SENSITIVITY_LOW","prefixPaddingMs":200}})"));
    cJSON_AddNumberToObject(cJSON_GetObjectItem(cJSON_GetObjectItem(u, "realtimeInputConfig"), "automaticActivityDetection"),
                            "silenceDurationMs", std::clamp(cfg::num("silence_ms"), 300, 3000));
    cJSON_AddItemToObject(u, "inputAudioTranscription", cJSON_Parse(R"({"languageCodes":["uk"]})"));
    cJSON_AddObjectToObject(u, "outputAudioTranscription");
    cJSON_AddItemToObject(u, "contextWindowCompression", cJSON_Parse(R"({"triggerTokens":"25600","slidingWindow":{"targetTokens":"12800"}})"));
    cJSON *decl = cJSON_CreateObject();
    cJSON_AddItemToObject(decl, "functionDeclarations", skills::for_live());
    cJSON_AddItemToArray(cJSON_AddArrayToObject(u, "tools"), decl);
    if (s.google) {
        cJSON *t = cJSON_CreateObject();
        cJSON_AddObjectToObject(t, "googleSearch");
        cJSON_AddItemToArray(cJSON_GetObjectItem(u, "tools"), t);
    }
    return json_print(j);
}

namespace live {
End run(Session &s) {
    Link link;
    link.q = xQueueCreate(64, sizeof(Msg *));
    if (!link.q) { s.err = "бракує памʼяті"; return End::Failed; }
    std::string head = "x-goog-api-key: " + cfg::str("key_gemini") + "\r\n";
    esp_websocket_client_config_t c = {};
    c.uri = "wss://generativelanguage.googleapis.com/ws/google.ai.generativelanguage.v1beta.GenerativeService.BidiGenerateContent";
    c.headers = head.c_str();                                    // ключ у заголовку, щоб не потрапив у журнал разом з адресою
    c.crt_bundle_attach = esp_crt_bundle_attach;
    c.disable_auto_reconnect = true;
    c.buffer_size = 8192; c.task_stack = 8192; c.task_prio = 6;
    c.network_timeout_ms = 8000; c.ping_interval_sec = 15; c.pingpong_timeout_sec = 40;
    auto ws = esp_websocket_client_init(&c);
    if (!ws) { vQueueDelete(link.q); s.err = "WebSocket не створено"; return End::Failed; }
    esp_websocket_register_events(ws, WEBSOCKET_EVENT_ANY, on_ws, &link);

    const int gaps0 = audio::gaps();
    const int64_t t0 = now_ms();
    int64_t last = t0, heard = 0, test_end = 0, done_at = 0, end_at = 0;
    bool tool_wait = false, sent_setup = false, ready = false, model_turn = false, drop = false, ending = false, go_away = false, answered = true, spoke = false;
    std::string in, out;
    size_t test_pos = 0;
    std::vector<int16_t> said;
    int64_t test_from = t0;
    int64_t test_t = 0;
    Down24to16 rs;
    std::vector<int16_t> pcm, mic(CHUNK);
    End res = End::Done;
    auto send = [&](const std::string &j) { return esp_websocket_client_send_text(ws, j.data(), j.size(), pdMS_TO_TICKS(4000)) >= 0; };
    bool nudged = false, lull_tried = false, asked = false;
    int lulls = 0;                                               // скільки разів поспіль вели далі без людини
    // Ця модель може вирішити, що звертаються не до неї, і промовчати. Нагадуємо раз на репліку
    auto nudge = [&](const std::string &said) {
        if (nudged) return true;
        nudged = true;
        ESP_LOGW(TAG, "модель промовчала, перепитую");
        JsonPtr o(cJSON_CreateObject());
        cJSON_AddStringToObject(cJSON_AddObjectToObject(o, "realtimeInput"), "text",
            ("(Людина звернулася до тебе й чекає на відповідь" + (said.empty() ? "" : ": «" + said + "»") + ". Відповідай їй зараз, українською.)").c_str());
        return send(json_print(o));
    };
    auto commit = [&](bool cut) {
        std::string u = trim(in), a = trim(out);
        in.clear(); out.clear();
        if (u.empty() && a.empty()) return;
        s.turns++; lull_tried = false;
        if (!a.empty()) asked = a.find('?', a.size() > 60 ? a.size() - 60 : 0) != std::string::npos;
        ESP_LOGI(TAG, "людина: %s", utf8_cut(u, 160).c_str());
        ESP_LOGI(TAG, "набу%s: %s", cut ? " (перебили)" : "", utf8_cut(a, 160).c_str());
        if (s.on_turn) s.on_turn(u, a, cut);
    };
    auto fail = [&](const std::string &e) { s.err = e; res = ready ? End::Dropped : End::Failed; };

    if (esp_websocket_client_start(ws) != ESP_OK) { fail("WebSocket не запустився"); goto out; }
    for (;;) {
        int64_t now = now_ms();
        if (s.urgent && s.urgent()) { audio::stop(); audio::resume(); break; }
        if (link.up && !sent_setup) { sent_setup = true; if (!send(setup_json(s))) { fail("налаштування не надіслалося"); break; } }
        if (!ready && now - t0 > 9000) { fail("сервер не відповів за 9 с"); break; }

        // --- мікрофон
        if (ready) {
            bool have = false;
            if (s.test) {                                        // запис у темпі живого мовлення, далі тиша
                if (now >= test_t) {
                    std::fill(mic.begin(), mic.end(), 0);
                    if (test_pos < s.test->size()) {
                        size_t n = std::min(CHUNK, s.test->size() - test_pos);
                        memcpy(mic.data(), s.test->data() + test_pos, n * 2);
                        if ((test_pos += n) >= s.test->size()) test_end = now;
                    }
                    test_t = std::max(test_t + 100, now - 300);
                    have = true;
                }
            } else have = audio::mic_read(mic.data(), CHUNK);
            if (have && !send("{\"realtimeInput\":{\"audio\":{\"mimeType\":\"audio/pcm;rate=16000\",\"data\":\"" +
                              b64_encode((const uint8_t *)mic.data(), CHUNK * 2) + "\"}}}")) { fail("звук не надсилається"); break; }
        }

        // --- перебили: detect_task уже зупинив звук
        if (!s.test) {
            bool btn = s.button && s.button(), playing = audio::playing();
            if (btn && !playing && !audio::interrupted()) break; // кнопка під час слухання завершує розмову
            if (btn || audio::interrupted()) {
                audio::stop(); audio::resume(); audio::clear_interrupt();
                drop = model_turn; last = now; rs.reset();
            }
            if (audio::take_wake() && ready && !audio::playing()) { audio::tone(660, 60); audio::tone(990, 80); last = now; }   // «я тут»
        }

        // --- відповіді сервера
        Msg *m = nullptr;
        bool closed = false;
        for (TickType_t w = pdMS_TO_TICKS(15); xQueueReceive(link.q, &m, w) == pdTRUE; w = 0) {
            std::string body = std::move(m->s);
            closed = m->closed;
            delete m;
            if (closed) { fail(utf8_cut(body, 200)); break; }
            JsonPtr j(cJSON_Parse(body.c_str()));
            body = std::string();
            if (!j.p) continue;
            if (cJSON_GetObjectItem(j, "setupComplete")) {
                ready = true; last = now_ms(); test_t = last;
                ESP_LOGI(TAG, "%s готова за %d мс", s.model.c_str(), (int)(last - t0));
                if (s.on_ready) s.on_ready();
                if (!s.opener.empty()) {
                    JsonPtr o(cJSON_CreateObject());
                    cJSON_AddStringToObject(cJSON_AddObjectToObject(o, "realtimeInput"), "text", s.opener.c_str());
                    if (!send(json_print(o))) { fail("подія не надіслалася"); closed = true; break; }
                    if (s.test && s.test->empty()) test_end = last;
                }
            }
            if (cJSON_GetObjectItem(j, "goAway")) go_away = true;
            cJSON *it, *sc = cJSON_GetObjectItem(j, "serverContent");
            if (cJSON *gm = cJSON_GetObjectItem(sc, "groundingMetadata")) {
                std::string q, src;
                cJSON_ArrayForEach(it, cJSON_GetObjectItem(gm, "webSearchQueries")) if (cJSON_IsString(it)) q += (q.empty() ? "" : "; ") + std::string(it->valuestring);
                cJSON_ArrayForEach(it, cJSON_GetObjectItem(gm, "groundingChunks")) src += " " + jstr(cJSON_GetObjectItem(it, "web"), "title");
                if (!q.empty() || !src.empty()) { s.sources += "\n[Google: " + q + " →" + src + "]"; ESP_LOGI(TAG, "Google: %s →%s", q.c_str(), utf8_cut(src, 140).c_str()); }
            }
            std::string t = jstr(cJSON_GetObjectItem(sc, "inputTranscription"), "text");
            if (!t.empty()) { if (answered) nudged = false; in += t; heard = last = now_ms(); answered = false; spoke = true; lulls = 0; lull_tried = false; }
            if (cJSON_IsTrue(cJSON_GetObjectItem(sc, "interrupted"))) {
                if (!s.test && audio::playing()) { audio::stop(); audio::resume(); }
                commit(true);
                model_turn = drop = false; rs.reset();
            }
            t = jstr(cJSON_GetObjectItem(sc, "outputTranscription"), "text");
            if (!t.empty()) { if (!drop) out += t; model_turn = true; last = now_ms(); }
            cJSON_ArrayForEach(it, cJSON_GetObjectItem(cJSON_GetObjectItem(sc, "modelTurn"), "parts")) {
                cJSON *d = cJSON_GetObjectItem(cJSON_GetObjectItem(it, "inlineData"), "data");
                if (!cJSON_IsString(d)) continue;
                model_turn = answered = true; last = now_ms(); tool_wait = false;
                if (drop) continue;
                auto b = b64_decode(d->valuestring, strlen(d->valuestring));
                if (s.first_audio_ms < 0 && test_end) s.first_audio_ms = last - test_end;
                s.audio_s += b.size() / 48000.0f;
                if (s.test) continue;
                pcm.clear();
                rs.push((const int16_t *)b.data(), b.size() / 2, pcm);
                audio::play(pcm.data(), pcm.size());
            }
            if (cJSON_IsTrue(cJSON_GetObjectItem(sc, "turnComplete"))) {
                std::string said = trim(in);
                bool silent = !said.empty() && trim(out).empty() && !model_turn && !tool_wait && !ending && !is_stop_phrase(said);
                commit(drop);
                model_turn = drop = false; done_at = last = now_ms();
                answered = !(silent && !nudged);
                if (!answered) { nudge(utf8_cut(said, 300)); heard = last; done_at = 0; }
            }
            cJSON *calls = cJSON_GetObjectItem(cJSON_GetObjectItem(j, "toolCall"), "functionCalls");
            if (cJSON_GetArraySize(calls)) {
                JsonPtr r(cJSON_CreateObject());
                cJSON *a = cJSON_AddArrayToObject(cJSON_AddObjectToObject(r, "toolResponse"), "functionResponses");
                cJSON_ArrayForEach(it, calls) {
                    std::string n = jstr(it, "name");
                    skills::Result tr;
                    if (n == "end_conversation") { ending = true; end_at = now_ms(); }
                    if (s.on_tool) {
                        if ((n == "web_search" || n == "podcast") && !s.test && !audio::playing() && s.on_state) s.on_state(State::Think);
                        tr = s.on_tool(n, cJSON_GetObjectItem(it, "args"));
                    }
                    if (tr.end) { ending = true; end_at = now_ms(); }
                    cJSON *o = cJSON_CreateObject();
                    cJSON_AddStringToObject(o, "id", jstr(it, "id").c_str()); cJSON_AddStringToObject(o, "name", n.c_str());
                    cJSON_AddStringToObject(cJSON_AddObjectToObject(o, "response"), "result", tr.text.c_str());
                    if (!tr.silent) tool_wait = true;
                    if (tr.silent) cJSON_AddStringToObject(o, "scheduling", "SILENT");       // пошук і погода блокують: модель чекає даних, а не вигадує
                    cJSON_AddItemToArray(a, o);
                }
                if (!send(json_print(r))) { fail("відповідь інструмента не надіслалася"); closed = true; break; }
                last = now_ms();
            }
        }
        if (closed) break;
        if (!ready) continue;
        now = now_ms();

        if (s.test) {
            if (done_at && test_end && done_at > test_end && now - last > (tool_wait ? 12000 : s.next.empty() ? 3500 : 1500)) {
                if (s.next.empty()) break;
                said.swap(s.next.front()); s.next.erase(s.next.begin());
                s.test = &said; test_pos = 0; test_end = done_at = 0; test_from = now;
            }
            if (now - test_from > 60000) { s.err = "модель не завершила відповідь за хвилину"; break; }
            continue;
        }
        bool playing = audio::playing();
        if (!answered && !model_turn && !tool_wait && !ending && !nudged && now - heard > 6000 && audio::since_voice_ms() > 1500 && !is_stop_phrase(trim(in)))
            nudge(utf8_cut(trim(in), 300));
        if (playing) last = now;
        // «Стоп», «досить» спрацьовують одразу, не чекаючи, що вирішить модель
        if (heard && !answered && now - heard > 500 && is_stop_phrase(trim(in))) break;
        if (ending && !playing && (!model_turn || now - last > 3000) && now - end_at > 1200 && (!tool_wait || now - end_at > 6000)) break;
        if (go_away && !playing && !model_turn) { s.err = "сервер просить перепідʼєднатися"; res = End::Dropped; break; }
        if (s.on_state) s.on_state(playing ? State::Speak : tool_wait || (!answered && now - heard > 700) ? State::Think : State::Listen);
        if (s.event && !playing && !model_turn && !tool_wait && !ending && audio::since_voice_ms() > 700)
            if (std::string t = s.event(); !t.empty()) {
                JsonPtr o(cJSON_CreateObject());
                cJSON_AddStringToObject(cJSON_AddObjectToObject(o, "realtimeInput"), "text", t.c_str());
                if (!send(json_print(o))) { fail("подія не надіслалася"); break; }
                last = now_ms();
            }
        // Людина мовчить: ведемо розмову далі самі, щонайбільше тричі поспіль. Після запитання чекаємо довше
        int wait = !spoke && !s.turns ? 5000 : asked ? 11000 : 6000;
        if (s.lull && !lull_tried && lulls < 3 && answered && !playing && !model_turn && !tool_wait && !ending && now - last > wait && audio::since_voice_ms() > std::min(wait, 9000)) {
            lull_tried = true;
            if (std::string t = s.lull(s.turns, spoke); !t.empty()) {
                lulls++;
                JsonPtr o(cJSON_CreateObject());
                cJSON_AddStringToObject(cJSON_AddObjectToObject(o, "realtimeInput"), "text", t.c_str());
                if (!send(json_print(o))) { fail("подія не надіслалася"); break; }
                last = now;
            }
        }
        // Поки людина говорить, чекаємо, але шум без розпізнаних слів тримає щонайбільше зайві 15 с
        int64_t act = std::max(last, std::min(now - audio::since_voice_ms(), last + (spoke ? 15000 : 0)));
        if (now - act > (spoke || s.resumed || s.patient ? s.idle_s : std::min(s.idle_s, 10)) * 1000LL) break;
    }
out:
    commit(false);
    ESP_LOGI(TAG, "запинок звуку: %d", audio::gaps() - gaps0);
    link.closing = true;
    esp_websocket_client_stop(ws);
    esp_websocket_client_destroy(ws);
    Msg *m;
    while (xQueueReceive(link.q, &m, 0) == pdTRUE) delete m;
    vQueueDelete(link.q);
    if (!s.err.empty()) ESP_LOGW(TAG, "%s: %s", s.model.c_str(), s.err.c_str());
    return res;
}
}
