#include "mp3_shim.h"
#include "text.h"
#include <esp_audio_simple_dec.h>
#include <esp_mp3_dec.h>

static bool registered() { static bool r = esp_mp3_dec_register() == ESP_AUDIO_ERR_OK; return r; }

Mp3Stream::Mp3Stream() : buf(4608) {
    if (!registered()) return;
    esp_audio_simple_dec_cfg_t c = {};
    c.dec_type = ESP_AUDIO_SIMPLE_DEC_TYPE_MP3;
    if (esp_audio_simple_dec_open(&c, &h) != ESP_AUDIO_ERR_OK) h = nullptr;
}
Mp3Stream::~Mp3Stream() { if (h) esp_audio_simple_dec_close(h); }
bool Mp3Stream::feed(const uint8_t *d, size_t n, std::vector<int16_t> &out) {
    esp_audio_simple_dec_raw_t raw = {};
    raw.buffer = (uint8_t *)d; raw.len = n;
    while (raw.len) {
        esp_audio_simple_dec_out_t f = {};
        f.buffer = buf.data(); f.len = buf.size();
        auto e = esp_audio_simple_dec_process(h, &raw, &f);
        if (e == ESP_AUDIO_ERR_BUFF_NOT_ENOUGH && f.needed_size > buf.size()) { buf.resize(f.needed_size); continue; }
        if (e != ESP_AUDIO_ERR_OK) { esp_audio_simple_dec_reset(h); return false; }
        if (f.decoded_size) {
            esp_audio_simple_dec_info_t i = {};
            esp_audio_simple_dec_get_info(h, &i);
            rate = i.sample_rate;
            int ch = i.channel ? i.channel : 1;
            const int16_t *s = (const int16_t *)buf.data();
            for (size_t k = 0; k + ch <= f.decoded_size / 2; k += ch) out.push_back(ch == 2 ? (s[k] + s[k + 1]) / 2 : s[k]);
        } else if (!raw.consumed) break;
        raw.buffer += raw.consumed; raw.len -= raw.consumed;
    }
    return true;
}

bool mp3_decode(const uint8_t *d, size_t n, std::vector<int16_t> &out) {
    if (!registered()) return false;
    esp_audio_simple_dec_cfg_t c = {};
    c.dec_type = ESP_AUDIO_SIMPLE_DEC_TYPE_MP3;
    esp_audio_simple_dec_handle_t h = nullptr;
    if (esp_audio_simple_dec_open(&c, &h) != ESP_AUDIO_ERR_OK) return false;
    std::vector<uint8_t> buf(4608);
    std::vector<int16_t> pcm;
    esp_audio_simple_dec_raw_t raw = {};
    raw.buffer = (uint8_t *)d; raw.len = n; raw.eos = true;
    int rate = 24000, ch = 1;
    while (raw.len) {
        esp_audio_simple_dec_out_t f = {};
        f.buffer = buf.data(); f.len = buf.size();
        auto e = esp_audio_simple_dec_process(h, &raw, &f);
        if (e == ESP_AUDIO_ERR_BUFF_NOT_ENOUGH) { buf.resize(f.needed_size); continue; }
        if (e != ESP_AUDIO_ERR_OK) break;
        if (f.decoded_size) {
            esp_audio_simple_dec_info_t i;
            esp_audio_simple_dec_get_info(h, &i);
            rate = i.sample_rate; ch = i.channel ? i.channel : 1;
            const int16_t *s = (const int16_t *)buf.data();
            for (size_t k = 0; k + ch <= f.decoded_size / 2; k += ch) pcm.push_back(s[k]);
        } else if (!raw.consumed) break;
        raw.buffer += raw.consumed; raw.len -= raw.consumed;
    }
    esp_audio_simple_dec_close(h);
    auto r = resample(pcm.data(), pcm.size(), rate, 16000);
    out.insert(out.end(), r.begin(), r.end());
    return !r.empty();
}
