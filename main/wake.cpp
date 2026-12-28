#include "wake.h"
#include "config.h"
#include <algorithm>
#include <cstring>
#include <esp_heap_caps.h>
#include <esp_log.h>
#include <frontend.h>
#include <frontend_util.h>
#include <tensorflow/lite/micro/micro_interpreter.h>
#include <tensorflow/lite/micro/micro_mutable_op_resolver.h>
#include <tensorflow/lite/micro/micro_resource_variable.h>
#include <tensorflow/lite/micro/schema/schema_generated.h>

extern const uint8_t model_start[] asm("_binary_okay_nabu_tflite_start");
extern const uint8_t model_end[] asm("_binary_okay_nabu_tflite_end");
static const char *TAG = "wake";
static const int FEAT = 40, WINDOW = 5, WARMUP = 74;
static const size_t VAR_ARENA = 1024, ARENA = 48 * 1024;
static FrontendState fe;
static tflite::MicroInterpreter *ip;
static uint8_t probs[WINDOW];
static int idx, step, cool = -WARMUP;
static float last_p;

namespace wake {
bool init() {
    FrontendConfig c;
    memset(&c, 0, sizeof c);
    FrontendFillConfigWithDefaults(&c);
    // Ці числа мають збігатися з тими, на яких тренували модель
    c.window.size_ms = 30; c.window.step_size_ms = 10;
    c.filterbank.num_channels = FEAT;
    c.filterbank.lower_band_limit = 125; c.filterbank.upper_band_limit = 7500;
    c.noise_reduction.smoothing_bits = 10; c.noise_reduction.even_smoothing = 0.025f;
    c.noise_reduction.odd_smoothing = 0.06f; c.noise_reduction.min_signal_remaining = 0.05f;
    c.pcan_gain_control.enable_pcan = 1; c.pcan_gain_control.strength = 0.95f;
    c.pcan_gain_control.offset = 80; c.pcan_gain_control.gain_bits = 21;
    c.log_scale.enable_log = 1; c.log_scale.scale_shift = 6;
    if (!FrontendPopulateState(&c, &fe, 16000)) return false;

    // Модель тримаємо в PSRAM, а не у flash: так інференс не конкурує з кешем коду
    size_t n = model_end - model_start;
    uint8_t *m = (uint8_t *)heap_caps_aligned_alloc(16, n, MALLOC_CAP_SPIRAM);
    uint8_t *va = (uint8_t *)heap_caps_aligned_alloc(16, VAR_ARENA, MALLOC_CAP_SPIRAM);
    uint8_t *ar = (uint8_t *)heap_caps_aligned_alloc(16, ARENA, MALLOC_CAP_SPIRAM);   // внутрішня памʼять потрібна TLS і Wi-Fi
    if (!m || !va || !ar) return false;
    memcpy(m, model_start, n);
    static tflite::MicroMutableOpResolver<20> ops;
    ops.AddCallOnce(); ops.AddVarHandle(); ops.AddReshape(); ops.AddReadVariable(); ops.AddStridedSlice();
    ops.AddConcatenation(); ops.AddAssignVariable(); ops.AddConv2D(); ops.AddMul(); ops.AddAdd(); ops.AddMean();
    ops.AddFullyConnected(); ops.AddLogistic(); ops.AddQuantize(); ops.AddDepthwiseConv2D(); ops.AddAveragePool2D();
    ops.AddMaxPool2D(); ops.AddPad(); ops.AddPack(); ops.AddSplitV();
    auto *ma = tflite::MicroAllocator::Create(va, VAR_ARENA);
    auto *rv = tflite::MicroResourceVariables::Create(ma, 20);
    ip = new tflite::MicroInterpreter(tflite::GetModel(m), ops, ar, ARENA, rv);
    if (ip->AllocateTensors() != kTfLiteOk) { ESP_LOGE(TAG, "модель не завантажилась"); ip = nullptr; return false; }
    ESP_LOGI(TAG, "Okay Nabu готове, арена %u, крок %d", (unsigned)ip->arena_used_bytes(), ip->input(0)->dims->data[1]);
    return true;
}
void reset() { memset(probs, 0, sizeof probs); cool = -WARMUP; }
float last() { return last_p; }

bool feed(const int16_t *pcm, size_t n) {
    if (!ip) return false;
    bool hit = false;
    while (n) {
        size_t used = 0;
        FrontendOutput o = FrontendProcessSamples(&fe, pcm, n, &used);
        pcm += used; n -= used;
        if (!o.size) { if (!used) break; continue; }
        TfLiteTensor *in = ip->input(0);
        int stride = in->dims->data[1];
        int8_t *dst = in->data.int8 + FEAT * step;
        for (size_t i = 0; i < o.size && i < (size_t)FEAT; i++)
            dst[i] = std::clamp<int32_t>((o.values[i] * 256 + 333) / 666 - 128, -128, 127);
        if (++step < stride) continue;
        step = 0;
        if (ip->Invoke() != kTfLiteOk) return false;
        idx = (idx + 1) % WINDOW;
        probs[idx] = ip->output(0)->data.uint8[0];
        last_p = probs[idx] / 255.0f;
        int cut = cfg::num("wake_cutoff") * 255 / 100, sum = 0;
        if (cool < 0) { if (probs[idx] < cut) cool += stride; continue; }
        for (auto p : probs) sum += p;
        if (sum > cut * WINDOW) { hit = true; reset(); }
    }
    return hit;
}
}
