// Reads the picture the scope sends for SCDP: a .bmp file, normally 800 x 480 with 16 bits per pixel.
#pragma once
#include <cstdint>
#include <cstring>
#include <memory>
#include <vector>

struct Picture { int w = 0, h = 0; std::vector<uint32_t> px; }; // 0x00RRGGBB, top row first

struct BmpInfo { size_t start = 0, data = 0, stride = 0, total = 0; int w = 0, h = 0, bits = 0; bool flip = true; uint32_t mask[3] = {}; };

enum BmpState { BMP_MORE, BMP_BAD, BMP_OK };

inline uint32_t le32(const uint8_t* p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }

// Works out the size of the whole answer from its first bytes. A few stray bytes before "BM" are skipped.
inline BmpState bmpHeader(const std::vector<uint8_t>& b, BmpInfo& f) {
    size_t s = 0;
    while (s + 1 < b.size() && s < 64 && !(b[s] == 'B' && b[s + 1] == 'M')) s++;
    if (s >= 64) return BMP_BAD;
    if (b.size() < s + 66) return BMP_MORE;
    const uint8_t* p = &b[s];
    f = BmpInfo();
    f.start = s;
    const uint32_t off = le32(p + 10), comp = le32(p + 30);
    int32_t w = (int32_t)le32(p + 18), h = (int32_t)le32(p + 22);
    f.bits = p[28] | p[29] << 8;
    if (h < 0) { f.flip = false; h = -h; }
    if (w < 16 || w > 4096 || h < 16 || h > 4096 || (f.bits != 16 && f.bits != 24 && f.bits != 32)) return BMP_BAD;
    if (off < 26 || off > 4096 || (comp != 0 && comp != 3)) return BMP_BAD;
    f.w = w; f.h = h;
    f.data = s + off;
    f.stride = ((size_t)w * f.bits + 31) / 32 * 4;
    f.total = f.data + f.stride * h;
    if (comp == 3 && off >= 66) for (int i = 0; i < 3; i++) f.mask[i] = le32(p + 54 + i * 4);
    else if (f.bits == 16) { f.mask[0] = 0x7C00; f.mask[1] = 0x3E0; f.mask[2] = 0x1F; }
    else { f.mask[0] = 0xFF0000; f.mask[1] = 0xFF00; f.mask[2] = 0xFF; }
    for (uint32_t m : f.mask) if (!m) return BMP_BAD;
    return BMP_OK;
}

inline std::shared_ptr<Picture> bmpDecode(const std::vector<uint8_t>& b, const BmpInfo& f) {
    if (b.size() < f.total) return nullptr;
    auto pic = std::make_shared<Picture>();
    pic->w = f.w; pic->h = f.h;
    pic->px.resize((size_t)f.w * f.h);
    int shift[3];
    uint32_t top[3];
    for (int i = 0; i < 3; i++) { shift[i] = __builtin_ctz(f.mask[i]); top[i] = f.mask[i] >> shift[i]; }
    const int bytes = f.bits / 8;
    for (int y = 0; y < f.h; y++) {
        const uint8_t* s = &b[f.data + f.stride * (f.flip ? f.h - 1 - y : y)];
        uint32_t* d = &pic->px[(size_t)y * f.w];
        for (int x = 0; x < f.w; x++, s += bytes) {
            uint32_t v = s[0] | s[1] << 8, o = 0;
            if (bytes > 2) v |= s[2] << 16;
            if (bytes > 3) v |= (uint32_t)s[3] << 24;
            for (int i = 0; i < 3; i++) o = o << 8 | (uint32_t)((uint64_t)((v & f.mask[i]) >> shift[i]) * 255 / top[i]);
            d[x] = o;
        }
    }
    return pic;
}
