#pragma once
#include <cstdint>
#include <vector>
bool mp3_decode(const uint8_t *d, size_t n, std::vector<int16_t> &out16k);     // дописує в out16k
