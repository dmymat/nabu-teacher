#pragma once
#include <cstdint>
#include <vector>
class Mp3Stream {                               // файл приходить шматками
public:
    Mp3Stream();
    ~Mp3Stream();
    bool ok() const { return h; }
    bool feed(const uint8_t *d, size_t n, std::vector<int16_t> &mono);      // дописує в mono із частотою rate; false = шматок зіпсований
    int rate = 0;
private:
    void *h = nullptr;
    std::vector<uint8_t> buf;
};
bool mp3_decode(const uint8_t *d, size_t n, std::vector<int16_t> &out16k);     // дописує в out16k
