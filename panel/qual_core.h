#pragma once
// クオリファイアー: スポイトで拾った色から、色相・彩度・輝度の範囲を決める。画面やAviUtl2に依存しない部分
#include <math.h>
#include <algorithm>
#include <map>
#include <string>
#include <vector>
#include "bake_core.h"
namespace qk {
struct Item { const char* var; const wchar_t* key; double lo, hi, def; };
// 変数名は anm2 と同じ。ぼかしの実際の幅は qs + 追加分
static const Item kItem[] = {
    { "qon", L"有効", 0, 1, 0 }, { "qinv", L"範囲を反転", 0, 1, 0 }, { "qh", L"中心の色相", 0, 360, 120 }, { "qw", L"色相の幅", 0, 360, 60 }, { "qs", L"境界のぼかし", 0, 100, 15 }, { "s0", L"彩度の下限", 0, 100, 10 }, { "s1", L"彩度の上限", 0, 100, 100 }, { "l0", L"輝度の下限", 0, 100, 0 }, { "l1", L"輝度の上限", 0, 100, 100 },
    { "qhn", L"色相で選ぶ", 0, 1, 1 }, { "qsn", L"彩度で選ぶ", 0, 1, 1 }, { "qln", L"輝度で選ぶ", 0, 1, 1 },
    { "fh0", L"ぼかし追加 色相の左", -100, 100, 0 }, { "fh1", L"ぼかし追加 色相の右", -100, 100, 0 }, { "fs0", L"ぼかし追加 彩度の下", -100, 100, 0 }, { "fs1", L"ぼかし追加 彩度の上", -100, 100, 0 }, { "fl0", L"ぼかし追加 輝度の下", -100, 100, 0 }, { "fl1", L"ぼかし追加 輝度の上", -100, 100, 0 },
    { "qkb", L"ブラッククリップ", 0, 100, 0 }, { "qkw", L"ホワイトクリップ", 0, 100, 100 }, { "qcb", L"クリーンブラック", 0, 100, 0 }, { "qcw", L"クリーンホワイト", 0, 100, 0 }, { "qkr", L"マットのぼかし", 0, 100, 0 }, { "qio", L"内側・外側の比率", -100, 100, 0 },
};
typedef std::map<std::string, double> Vals;
inline Vals defaults() { Vals v; for (auto& a : kItem) v[a.var] = a.def; return v; }
inline const Item* find(const std::string& k) { for (auto& a : kItem) if (k == a.var) return &a; return nullptr; }
struct Hsl { double v[3]; }; // 色相(度) 彩度(%) 輝度(%)
inline Hsl hsl(double r, double g, double b) { double d, h = bake::hue01({ r, g, b }, d), m = std::max({ r, g, b }); return { { h * 360, d / std::max(m, 1e-5) * 100, bake::lum({ r, g, b }) * 100 } }; }
inline double turn(double a) { return a - 360 * floor((a + 180) / 360); } // -180～180
struct Key { bool use[3]; double lo[3], hi[3], s[3][2]; }; // 範囲と、左右のぼかしの幅。色相は度、他は%
static const double kUnit[3] = { 1.8, 1, 1 };               // ぼかし1あたりの幅
inline Key load(const Vals& v) {
    auto g = [&](const char* k) { auto i = v.find(k); return i == v.end() ? find(k)->def : i->second; }; Key k; k.use[0] = g("qhn") != 0; k.use[1] = g("qsn") != 0; k.use[2] = g("qln") != 0; k.lo[0] = g("qh") - g("qw") / 2; k.hi[0] = g("qh") + g("qw") / 2; k.lo[1] = g("s0"); k.hi[1] = g("s1"); k.lo[2] = g("l0"); k.hi[2] = g("l1");
    static const char* f[3][2] = { { "fh0", "fh1" }, { "fs0", "fs1" }, { "fl0", "fl1" } }; for (int c = 0; c < 3; c++) for (int i = 0; i < 2; i++) k.s[c][i] = std::max(g("qs") + g(f[c][i]), 0.0) * kUnit[c]; return k;
}
inline double r1(double v) { return round(v * 10) / 10 + 0.0; }
inline void store(const Key& k, Vals& v) {
    double w = std::clamp(k.hi[0] - k.lo[0], 0.0, 360.0), h = (k.lo[0] + k.hi[0]) / 2; h -= 360 * floor(h / 360); v["qh"] = r1(h); v["qw"] = r1(w); v["s0"] = r1(std::clamp(k.lo[1], 0.0, 100.0)); v["s1"] = r1(std::clamp(k.hi[1], 0.0, 100.0)); v["l0"] = r1(std::clamp(k.lo[2], 0.0, 100.0)); v["l1"] = r1(std::clamp(k.hi[2], 0.0, 100.0));
    double qs = v.count("qs") ? v["qs"] : find("qs")->def; static const char* f[3][2] = { { "fh0", "fh1" }, { "fs0", "fs1" }, { "fl0", "fl1" } }; for (int c = 0; c < 3; c++) for (int i = 0; i < 2; i++) v[f[c][i]] = r1(std::clamp(k.s[c][i] / kUnit[c], 0.0, 100.0) - qs); v["qhn"] = k.use[0]; v["qsn"] = k.use[1]; v["qln"] = k.use[2];
}
struct Range { bool ok; double lo, hi; }; // 拾った色の範囲。数が多い時は両端の2%を除く。色相は base からの差
inline double mean_hue(const std::vector<Hsl>& p) { double x = 0, y = 0; for (auto& a : p) if (a.v[1] >= 5 && a.v[2] >= 1) { x += cos(a.v[0] * .0174532925199) * a.v[1]; y += sin(a.v[0] * .0174532925199) * a.v[1]; } return x == 0 && y == 0 ? -1 : atan2(y, x) / .0174532925199; }
inline Range range(const std::vector<Hsl>& p, int c, double base = 0) {
    std::vector<double> q; for (auto& a : p) if (c) q.push_back(a.v[c]); else if (a.v[1] >= 5 && a.v[2] >= 1) q.push_back(turn(a.v[0] - base)); if (q.empty()) return { false, 0, 0 }; std::sort(q.begin(), q.end()); size_t cut = q.size() >= 50 ? q.size() / 50 : 0; return { true, q[cut], q[q.size() - 1 - cut] };
}
inline double center(const Key& k) { return (k.lo[0] + k.hi[0]) / 2; }
inline void sample(Key& k, const std::vector<Hsl>& p) { // 新しく選ぶ
    if (p.empty()) return; static const double pad[3] = { 6, 10, 12 }, soft[3] = { 9, 8, 8 }; double b = mean_hue(p); Range h = range(p, 0, b);
    if (h.ok) { k.lo[0] = b + h.lo - pad[0]; k.hi[0] = b + h.hi + pad[0]; if (k.hi[0] - k.lo[0] >= 360) { k.lo[0] = 0; k.hi[0] = 360; } } else { k.lo[0] = 0; k.hi[0] = 360; } // 灰色には色相がないので、色相では絞らない
    Range rs = range(p, 1); double thin = std::clamp((rs.lo + rs.hi) / 2 / 40, .3, 1.0); // ログ撮影のように色が薄い映像では、彩度の余裕を狭くする
    for (int c = 1; c < 3; c++) { Range r = range(p, c); double w = pad[c] * (c == 1 ? thin : 1); k.lo[c] = std::max(0.0, r.lo - w); k.hi[c] = std::min(100.0, r.hi + w); }
    for (int c = 0; c < 3; c++) { k.use[c] = true; k.s[c][0] = k.s[c][1] = soft[c] * (c == 1 ? thin : 1); }
}
inline void add(Key& k, const std::vector<Hsl>& p) { // 範囲を広げる
    if (p.empty()) return; static const double pad[3] = { 2, 2, 2 };
    for (int c = 0; c < 3; c++) { double b = c ? 0 : center(k); Range r = range(p, c, b); if (!r.ok) continue; if (r.lo + b < k.lo[c]) k.lo[c] = r.lo + b - pad[c]; if (r.hi + b > k.hi[c]) k.hi[c] = r.hi + b + pad[c]; if (c) { k.lo[c] = std::max(k.lo[c], 0.0); k.hi[c] = std::min(k.hi[c], 100.0); } else if (k.hi[0] - k.lo[0] >= 360) { k.lo[0] = 0; k.hi[0] = 360; } }
}
inline double weight(const Key& k, const Hsl& a) { // その色がどれだけ選ばれるか (clip前)
    double m = 1; for (int c = 0; c < 3; c++) if (k.use[c]) { double b = c ? 0 : center(k), v = c ? a.v[c] : b + turn(a.v[0] - b); m *= std::clamp((v - k.lo[c]) / std::max(k.s[c][0], 1e-3) + 1, 0.0, 1.0) * std::clamp((k.hi[c] - v) / std::max(k.s[c][1], 1e-3) + 1, 0.0, 1.0); } return m;
}
inline bool touched(const Key& k, const std::vector<Hsl>& p) { for (auto& a : p) if (weight(k, a) > 0.01) return true; return false; }
inline void subtract(Key& k, const std::vector<Hsl>& p) { // 失う幅が一番小さい側を削って、拾った色を外す
    if (p.empty() || !touched(k, p)) return; static const double gap[3] = { 4, 3, 3 }; double best = 1; int bc = -1, bs = 0; double at = 0;
    for (int c = 0; c < 3; c++) if (k.use[c]) { double b = c ? 0 : center(k), w = std::max(k.hi[c] - k.lo[c], 1e-3); Range r = range(p, c, b); if (!r.ok) continue; double lo = r.hi + b + gap[c], hi = r.lo + b - gap[c], x = std::max(0.0, lo - k.lo[c]) / w, y = std::max(0.0, k.hi[c] - hi) / w; if (x < best) { best = x; bc = c; bs = 0; at = std::max(lo, k.lo[c]); } if (y < best) { best = y; bc = c; bs = 1; at = std::min(hi, k.hi[c]); } }
    if (bc < 0) return; double b = bc ? 0 : center(k); Range r = range(p, bc, b); if (bs == 0) { k.lo[bc] = at; k.s[bc][0] = std::min(k.s[bc][0], std::max(at - (r.hi + b), 0.0) * .7); } else { k.hi[bc] = at; k.s[bc][1] = std::min(k.s[bc][1], std::max(r.lo + b - at, 0.0) * .7); }
}
inline void soften(Key& k, const std::vector<Hsl>& p) { // 拾った色が境界のぼけに入るように、ぼかしを広げる
    for (int c = 0; c < 3; c++) if (k.use[c]) { double b = c ? 0 : center(k); Range r = range(p, c, b); if (!r.ok) continue; double cap = 100 * kUnit[c]; if (r.lo + b < k.lo[c]) k.s[c][0] = std::min(cap, std::max(k.s[c][0], (k.lo[c] - r.lo - b) * 1.5)); if (r.hi + b > k.hi[c]) k.s[c][1] = std::min(cap, std::max(k.s[c][1], (r.hi + b - k.hi[c]) * 1.5)); }
}
inline void harden(Key& k, const std::vector<Hsl>& p) { // 境界のぼけから、拾った色を外す
    if (p.empty() || !touched(k, p)) return; double best = 1e9; int bc = -1, bs = 0; double to = 0;
    for (int c = 0; c < 3; c++) if (k.use[c]) { double b = c ? 0 : center(k); Range r = range(p, c, b); if (!r.ok) continue; double x = k.lo[c] - (r.hi + b), y = (r.lo + b) - k.hi[c]; for (int i = 0; i < 2; i++) { double d = i ? y : x; if (d > 0 && d < k.s[c][i] && (k.s[c][i] - d) / kUnit[c] < best) { best = (k.s[c][i] - d) / kUnit[c]; bc = c; bs = i; to = d * .8; } } }
    if (bc >= 0) k.s[bc][bs] = to;
}
}
