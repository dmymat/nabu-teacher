#pragma once
#include <functional>
#include <string>
#include <vector>
namespace net {
void init();                    // Wi-Fi; без мережі піднімає точку «Nabu-Setup» зі сторінкою налаштувань
void apply_tz();
bool online();
bool time_ok();
bool ap_active();
std::string ip();
std::string scan_json();
int rssi();

using Headers = std::vector<std::pair<std::string, std::string>>;
struct Resp {
    int status = 0;             // 0 = мережева помилка
    std::string body, err, location;
    int retry_after = 0;
    bool ok() const { return status >= 200 && status < 300; }
};
// cancel повертає true -> запит кидаємо (користувач перебив)
Resp http(const char *method, const std::string &url, const Headers &h, const std::string &body,
          int timeout_ms = 30000, const std::function<bool()> &cancel = nullptr, size_t max = 4 << 20);

// Довгий файл шматками: сам проходить переадресації, може почати з середини
class Stream {
public:
    static const int WAIT = -2;
    ~Stream() { close(); }
    bool open(std::string url, int64_t from, const std::function<bool()> &cancel);
    int read(char *d, int n);   // >0 байти, 0 кінець, -1 обрив, WAIT даних ще немає
    void close();
    int64_t start = 0, total = -1;      // з якого байта насправді почали; скільки буде до кінця
    std::string err;
private:
    void *cl = nullptr;
    int64_t got = 0;
};
std::string fetch_some(const std::string &url, size_t max, int timeout_ms);      // лише початок відповіді
}
