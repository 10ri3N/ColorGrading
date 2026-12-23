#pragma once
// スコープの集計と画像化 (AviUtl2やウィンドウに依存しない部分)
#include <math.h>
#include <stdint.h>
#include <algorithm>
#include <vector>
namespace scope {
constexpr int COLS = 512, LEVELS = 256, VEC = 256;
struct Bins {
    std::vector<uint32_t> wave, vec; // wave[ch][level][col], vec[y][x] (yは下から上)
    uint32_t hist[3][LEVELS] = {}; uint32_t cols[COLS] = {}; uint32_t total = 0;
    void clear() { wave.assign(3 * LEVELS * COLS, 0); vec.assign(VEC * VEC, 0); std::fill(&hist[0][0], &hist[0][0] + 3 * LEVELS, 0u); std::fill(cols, cols + COLS, 0u); total = 0; }
};
// BT.709 の色差。x=Cb, y=Cr (-0.5～0.5)
inline void chroma(double r, double g, double b, double& x, double& y) { double l = .2126 * r + .7152 * g + .0722 * b; x = (b - l) / 1.8556; y = (r - l) / 1.5748; }

inline void accumulate(Bins& o, const void* buf, int w, int h, int pitch) {
    o.clear(); if (!buf || w <= 0 || h <= 0) return;
    const int sy = std::max(1, h / 720), sx = std::max(1, w / 1280); // 大きい映像は間引く
    std::vector<int> col(w); for (int x = 0; x < w; x++) col[x] = (int)((int64_t)x * COLS / w);
    uint32_t* W = o.wave.data();
    for (int y = 0; y < h; y += sy) {
        const uint8_t* p = (const uint8_t*)buf + (ptrdiff_t)y * pitch;
        for (int x = (y / sy) % sx; x < w; x += sx) {
            const uint8_t* q = p + x * 4; int r = q[0], g = q[1], b = q[2], c = col[x];
            W[r * COLS + c]++; W[(LEVELS + g) * COLS + c]++; W[(2 * LEVELS + b) * COLS + c]++;
            o.hist[0][r]++; o.hist[1][g]++; o.hist[2][b]++; o.cols[c]++; o.total++;
            // chroma() の整数版 (255倍、16bit固定小数)
            int cb = (-7509 * r - 25260 * g + 32768 * b + (128 << 16) + 32768) >> 16, cr = (32768 * r - 29763 * g - 3005 * b + (128 << 16) + 32768) >> 16;
            o.vec[(size_t)std::clamp(cr, 0, VEC - 1) * VEC + std::clamp(cb, 0, VEC - 1)]++;
        }
    }
}
inline double glow(double density, double gain) { return 1 - exp(-density * gain); }
inline uint32_t argb(double r, double g, double b) { auto c = [](double v) { return (uint32_t)(std::clamp(v, 0.0, 1.0) * 255 + 0.5); }; return 0xff000000u | c(r) << 16 | c(g) << 8 | c(b); }

// 波形。ch=-1 はRGBの重ね合わせ、0-2 は単独。out は COLS x LEVELS (上が100%)
inline void wave_image(const Bins& b, int ch, double gain, std::vector<uint32_t>& out) {
    out.resize(COLS * LEVELS);
    for (int l = 0; l < LEVELS; l++) for (int x = 0; x < COLS; x++) {
        double v[3] = {}; if (b.cols[x]) for (int c = 0; c < 3; c++) if (ch < 0 || ch == c) v[c] = glow((double)b.wave[(size_t)(c * LEVELS + l) * COLS + x] * LEVELS / b.cols[x], gain * 0.12);
        if (ch >= 0) { double k = v[ch], a = k * (ch == 2 ? 0.28 : 0.13) + k * k * k * k * 0.42; for (int c = 0; c < 3; c++) if (c != ch) v[c] = a; } // 薄い所は純色、集まった所は白に近づく。青は暗く見えるので補う
        out[(size_t)(LEVELS - 1 - l) * COLS + x] = argb(0.02 + v[0] * 0.98, 0.02 + v[1] * 0.98, 0.02 + v[2] * 0.98);
    }
}
inline void vector_image(const Bins& b, double gain, std::vector<uint32_t>& out) {
    out.resize(VEC * VEC); double k = b.total ? (double)VEC * VEC / b.total * gain * 0.06 : 0;
    for (int y = 0; y < VEC; y++) for (int x = 0; x < VEC; x++) {
        double v = glow(b.vec[(size_t)y * VEC + x] * k, 1), cb = (x - 127.5) / 255, cr = (y - 127.5) / 255, l = 0.6;
        double r = l + 1.5748 * cr, B = l + 1.8556 * cb, g = (l - .2126 * r - .0722 * B) / .7152;
        out[(size_t)(VEC - 1 - y) * VEC + x] = argb(0.02 + v * r, 0.02 + v * g, 0.02 + v * B);
    }
}
}
