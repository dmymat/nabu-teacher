// «Чорна скринька»: місце падіння переживає перезапуск у RTC-памʼяті й потрапляє в журнал на вебсторінці.
// Адреси розшифровує: xtensa-esp32s3-elf-addr2line -pfiaC -e build/ai_teacher.elf <адреси>
#include "crash.h"
#include <cstring>
#include <esp_attr.h>
#include <esp_cpu_utils.h>
#include <esp_debug_helpers.h>
#include <esp_private/panic_internal.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <xtensa_context.h>

struct Box { uint32_t magic, pc[12]; int n; char why[64], task[20]; };
static RTC_NOINIT_ATTR Box box;
static const uint32_t MAGIC = 0x4e414255;

extern "C" void __real_esp_panic_handler(panic_info_t *);
extern "C" void IRAM_ATTR __wrap_esp_panic_handler(panic_info_t *i) {
    auto f = (const XtExcFrame *)i->frame;
    box.magic = MAGIC; box.n = 0; box.why[0] = box.task[0] = 0;
    const char *w = i->description ? i->description : i->reason;
    for (int k = 0; w && k < 63; k++) { box.why[k] = w[k]; box.why[k + 1] = 0; if (!w[k]) break; }
    if (f) {
        esp_backtrace_frame_t b = {(uint32_t)f->pc, (uint32_t)f->a1, (uint32_t)f->a0, f};
        box.pc[box.n++] = esp_cpu_process_stack_pc(b.pc);
        while (box.n < 12 && b.next_pc && esp_backtrace_get_next_frame(&b)) box.pc[box.n++] = esp_cpu_process_stack_pc(b.pc);
    }
    if (TaskHandle_t t = xTaskGetCurrentTaskHandleForCore(i->core)) { const char *n = pcTaskGetName(t); for (int k = 0; k < 19; k++) { box.task[k] = n[k]; box.task[k + 1] = 0; if (!n[k]) break; } }
    __real_esp_panic_handler(i);
}
std::string crash_report() {
    if (box.magic != MAGIC) return "";
    box.magic = 0;
    box.why[63] = box.task[19] = 0;
    std::string s = std::string("задача ") + box.task + ", " + box.why + ":";
    char b[12];
    for (int i = 0; i < box.n && i < 12; i++) { snprintf(b, sizeof b, " %08lx", (unsigned long)box.pc[i]); s += b; }
    return s;
}
