#pragma once
// .cube の解析と、シェーダーへ渡す画像への詰め込み (ウィンドウやAviUtl2に依存しない部分)
#include <cmath>
#include <stdint.h>
#include <string.h>
#include <algorithm>
#include <charconv>
#include <string>
#include <vector>
namespace lut {
constexpr int WIDTH = 1024, MAX3D = 128, MAX1D = 65536;
struct Lut {
    std::string error, title; int n3 = 0, n1 = 0;
    std::vector<uint32_t> pix; int w = 0, h = 0;  // 1要素 = 2画素 (上位8bit, 下位8bit)。3D, 1D の順
    double param[24] = {};                        // シェーダー定数 L[6] と同じ並び
};
inline Lut fail(const char* m) { Lut l; l.error = m; return l; }

inline Lut parse(const char* p, const char* end) {
    Lut l; std::vector<float> v; double lo[3] = { 0, 0, 0 }, hi[3] = { 1, 1, 1 }, r1[2] = { 0, 1 }, r3[2] = { 0, 1 }; bool domain = false, range1 = false, range3 = false;
    if (end - p >= 3 && !memcmp(p, "\xef\xbb\xbf", 3)) p += 3;
    auto nums = [](const char* a, const char* e, double* o, int n) { int k = 0;
        while (k < n) { while (a < e && (*a == ' ' || *a == '\t' || *a == ',')) a++; if (a < e && *a == '+') a++; auto r = std::from_chars(a, e, o[k]); if (r.ec != std::errc() || !std::isfinite(o[k])) break; a = r.ptr; k++; } return k; };
    while (p < end) {
        const char* e = p; while (e < end && *e != '\n' && *e != '\r') e++;
        const char* a = p; p = e < end ? e + 1 : e; while (a < e && (*a == ' ' || *a == '\t')) a++;
        if (a == e || *a == '#') continue;
        double d[3];
        if ((*a >= '0' && *a <= '9') || *a == '-' || *a == '+' || *a == '.') {
            if (nums(a, e, d, 3) != 3) return fail("数値の行を読み取れません");
            if (v.size() >= 3 * ((size_t)MAX3D * MAX3D * MAX3D + MAX1D)) return fail("データが多すぎます");
            for (double x : d) v.push_back((float)std::clamp(x, -1000.0, 1000.0)); continue;
        }
        const char* k = a; while (k < e && *k != ' ' && *k != '\t') k++; std::string key(a, k); for (char& c : key) if (c >= 'a' && c <= 'z') c -= 32;
        if (key == "TITLE") { const char* q = std::find(k, e, '"'), *z = q < e ? std::find(q + 1, e, '"') : e; if (z < e) l.title.assign(q + 1, z); }
        else if (key == "LUT_3D_SIZE") { if (nums(k, e, d, 1) != 1 || d[0] < 2 || d[0] > MAX3D) return fail("対応していない3D LUTのサイズです（2～128）"); l.n3 = (int)d[0]; }
        else if (key == "LUT_1D_SIZE") { if (nums(k, e, d, 1) != 1 || d[0] < 2 || d[0] > MAX1D) return fail("対応していない1D LUTのサイズです（2～65536）"); l.n1 = (int)d[0]; }
        else if (key == "DOMAIN_MIN") { if (nums(k, e, lo, 3) != 3) return fail("DOMAIN_MINを読み取れません"); domain = true; }
        else if (key == "DOMAIN_MAX") { if (nums(k, e, hi, 3) != 3) return fail("DOMAIN_MAXを読み取れません"); domain = true; }
        else if (key == "LUT_1D_INPUT_RANGE") { if (nums(k, e, r1, 2) != 2) return fail("LUT_1D_INPUT_RANGEを読み取れません"); range1 = true; }
        else if (key == "LUT_3D_INPUT_RANGE") { if (nums(k, e, r3, 2) != 2) return fail("LUT_3D_INPUT_RANGEを読み取れません"); range3 = true; }
    }
    size_t c3 = (size_t)l.n3 * l.n3 * l.n3, c1 = l.n1, all = c3 + c1;
    if (!all) return fail(".cube形式のLUTではありません");
    if (v.size() != all * 3) return fail("データの数がLUTのサイズと合いません");
    float mn = *std::min_element(v.begin(), v.end()), mx = *std::max_element(v.begin(), v.end()); double sc = std::max((double)mx - mn, 1e-9);
    l.w = WIDTH; l.h = (int)((all * 2 + WIDTH - 1) / WIDTH); l.pix.assign((size_t)l.w * l.h, 0xff000000u);
    for (size_t i = 0; i < all; i++) { // ファイルでは 1D, 3D の順
        const float* s = &v[3 * (i < c3 ? c1 + i : i - c3)]; uint32_t a = 0xff000000u, b = a;
        for (int c = 0; c < 3; c++) { uint32_t q = (uint32_t)((s[c] - mn) / sc * 65535 + 0.5); q = std::min(q, 65535u); a |= (q >> 8) << (8 * c); b |= (q & 255) << (8 * c); }
        l.pix[2 * i] = a; l.pix[2 * i + 1] = b;
    }
    double* o = l.param; o[0] = l.n3; o[1] = l.n1; o[2] = mn; o[3] = sc;
    for (int c = 0; c < 3; c++) {
        bool d3 = domain && !range3, d1 = domain && !range1 && !l.n3; // 併用時の DOMAIN は3D側に使う
        o[4 + c] = d3 ? lo[c] : r3[0]; o[8 + c] = d3 ? hi[c] : r3[1]; o[12 + c] = d1 ? lo[c] : r1[0]; o[16 + c] = d1 ? hi[c] : r1[1];
        if (!(o[8 + c] > o[4 + c]) || !(o[16 + c] > o[12 + c])) return fail("入力範囲の指定が正しくありません");
    }
    return l;
}
}
