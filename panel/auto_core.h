#pragma once
// 自動: 1コマの絵を調べて、明るさ・コントラスト・色かぶり・鮮やかさを整える値と、その上に重ねる色調を決める (AviUtl2やウィンドウに依存しない部分)
#include <stdint.h>
#include "bake_core.h"
namespace autog {
using bake::V;
struct Stats { bool ok = false; double wr = 0, wb = 0, conf = 0, lo = 0, hi = 1, mid = .4, sd = .2, chroma = .2, dark = 0, bright = 0, green = 0, warm = 0; std::vector<V> px; }; // wr, wb: 緑に対する赤・青のずれ (対数)
enum { BEST, PLAIN, CRISP, VIVID, CINEMA, FILM, WARM, COOL, SOFT, MONO, LOOKS };
static const wchar_t* const kName[LOOKS] = { L"おまかせ", L"補正だけ", L"くっきり", L"鮮やか", L"映画風", L"フィルム風", L"あたたかい", L"すずしい", L"ふんわり", L"白黒" };
inline double pct(std::vector<double> v, double p) { if (v.empty()) return 0; size_t k = std::min(v.size() - 1, (size_t)(v.size() * p)); std::nth_element(v.begin(), v.begin() + k, v.end()); return v[k]; }
inline double chroma(V c) { c = bake::sat3(c); return std::max({ c.r, c.g, c.b }) - std::min({ c.r, c.g, c.b }); }

inline Stats analyze(const uint32_t* pix, int w, int h) { // 0xAARRGGBB
    Stats s; size_t n = (size_t)std::max(0, w) * std::max(0, h), step = std::max<size_t>(1, n / 9000); if (step > 1 && w % step == 0) step++;
    for (size_t i = 0; i < n; i += step) { uint32_t p = pix[i]; if ((p >> 24) < 128) continue; s.px.push_back({ (p >> 16 & 255) / 255.0, (p >> 8 & 255) / 255.0, (p & 255) / 255.0 }); }
    if (s.px.size() < 50) return s; s.ok = true;
    // 色かぶり: 灰色に近い画素の集まりを、範囲を狭めながら探す。鮮やかな物 (空、芝生、看板) には引かれない
    std::vector<std::pair<double, double>> q; for (V c : s.px) { double mx = std::max({ c.r, c.g, c.b }), mn = std::min({ c.r, c.g, c.b }); if (mx < .985 && mn > .04 && mx > .12) q.push_back({ log(c.r / c.g), log(c.b / c.g) }); }
    double a = 0, b = 0; for (double wd : { .3, .2, .14, .1, .1, .1 }) { double sa = 0, sb = 0, sw = 0; for (auto& p : q) { double d = ((p.first - a) * (p.first - a) + (p.second - b) * (p.second - b)) / (wd * wd), k = exp(-d); sa += p.first * k; sb += p.second * k; sw += k; } if (sw < 1e-6) break; a = sa / sw; b = sb / sw; s.conf = sw / s.px.size(); }
    s.wr = a; s.wb = b;
    int g = 0, wm = 0, col = 0; for (V c : s.px) { double d, hu = bake::hue01(c, d) * 360, l = bake::lum(c); s.dark += l < .12; s.bright += l > .93; if (d > .08) { col++; g += hu > 70 && hu < 260; wm += hu < 55 || hu > 330; } } double k = 1.0 / s.px.size(); s.dark *= k; s.bright *= k; if (col) { s.green = (double)g / col; s.warm = (double)wm / col; }
    return s;
}
inline void gain(const Stats& s, double k, double& temp, double& tint) { // 色かぶりを打ち消す色温度とティント
    double c = bake::step3(.04, .3, s.conf) * .75 * k, n = sqrt(s.wr * s.wr + s.wb * s.wb), lim = n > 1e-6 ? std::min(1.0, .16 / n) : 1; double A = exp(-s.wr * c * lim), C = exp(-s.wb * c * lim), ti = (A + C - 2) / (.3 * (1 + A + C)); tint = ti * 100; temp = (A - C) * (1 - .3 * ti) / .6 * 100;
}
struct Rest { double lo, hi, mid, sd, chroma; };
inline Rest measure(const Stats& s, const bake::Fx& f) { std::vector<double> l, m; double a = 0, v = 0, c = 0; for (V p : s.px) { double t; V o = bake::grade(f, p, t); double y = bake::lum(o); l.push_back(y); m.push_back(std::max({ o.r, o.g, o.b }) * .5 + y * .5); a += y; v += y * y; c += chroma(o); } double n = (double)l.size(); a /= n; Rest r; r.lo = pct(l, .005); r.hi = pct(m, .995); r.mid = pct(l, .5) * .5 + a * .5; r.sd = sqrt(std::max(0.0, v / n - a * a)); r.chroma = c / n; return r; }

inline void correct(const Stats& s, double k, double* v) { // 絵に合わせて整える。k は強さ
    using namespace bake; Fx f; f.prepare(); auto put = [&](int i, double x) { v[i] = f.v[i] = x; };
    double t, ti; gain(s, std::min(k, 1.1), t, ti); put(TEMP, t); put(TINT, ti);
    Rest r = measure(s, f); const Rest was = r; const bool night = s.dark > .45; double span = std::max(.02, r.hi - r.lo); // 黒と白を端へ寄せる。霧や暗い絵を壊さないよう上限を設ける
    double b = r.lo > .03 ? r.lo - std::min((r.lo - .03) * .85, .24) * std::min(k, 1.0) : r.lo, w = r.hi < .95 ? r.hi + (.95 - r.hi) * (night ? .35 : .85) * std::min(k, 1.0) : r.hi, a = (w - b) / span; if (a > 1.9) { a = 1.9; w = std::min(w, b + a * span); }
    double o = b - a * r.lo, G = a + o; if (G > .05) { put(GY, G); put(LY, o / G); }
    r = measure(s, f); double want = r.mid + (.42 - r.mid) * (night ? .1 : .4) * k; want = std::clamp(want, .02, .9); if (r.mid > .02 && r.mid < .95) put(MY, std::clamp(-log2(log(want) / log(r.mid)) / 2, -.14, was.mid < .2 ? .09 : .16));
    r = measure(s, f); put(CONT, 1 + std::clamp((.23 - r.sd) * .9, 0.0, .14) * k);
    if (!night && s.dark > .12) put(SHAD, std::min(22.0, (s.dark - .12) * 70) * k); if (r.hi > .9 && s.bright > .04) put(HIGH, -std::min(24.0, (s.bright - .04) * 160) * k);
    r = measure(s, f); if (s.px.size() && r.chroma > .012) { double q = .2 / r.chroma; if (q > 1) { double flat = std::clamp((.8 - span) / .3, 0.0, 1.0); put(SAT, 100 + std::min(4 + 36 * flat, (pow(q, .6) - 1) * 70) * k); put(BOOST, std::min(10 + 12 * flat, (q - 1) * 24) * k); } /* 眠い絵 (ログ撮影など) だけ大きく上げる。もともと色の少ない場面は、少なさを残す */ else put(SAT, 100 - std::min(12.0, (1 - q) * 22) * k); }
}
inline void add_log(double* v, double k, std::initializer_list<double> d) { int i = bake::LSY; for (double x : d) v[i++] += x * k; } // シャドウ、ミッドトーン、ハイライトの Y R G B
inline void look(const Stats& s, int n, double k, double* v) {
    using namespace bake; const bool night = s.dark > .45;
    switch (n) {
    case BEST: v[CONT] += .05 * k; if (night) { add_log(v, k, { 0, -.012, 0, .02, 0, 0, 0, 0, 0, .015, .003, -.012 }); v[BOOST] += 8 * k; } else if (s.green > .55) { v[BOOST] += 14 * k; v[SAT] += 3 * k; add_log(v, k, { 0, -.006, 0, .01, 0, .004, .002, -.004, 0, .01, .004, -.008 }); } else { v[BOOST] += 6 * k; add_log(v, k, { 0, -.008, .001, .012, 0, .006, .001, -.006, 0, .014, .005, -.014 }); } break;
    case CRISP: v[CONT] += .17 * k; v[BOOST] += 8 * k; v[SAT] += 3 * k; break;
    case VIVID: v[CONT] += .06 * k; v[SAT] += 20 * k; v[BOOST] += 26 * k; break;
    case CINEMA: v[CONT] += .1 * k; v[SAT] -= 6 * k; v[MY] -= .02 * k; add_log(v, k, { -.005, -.045, .006, .042, 0, .012, 0, -.012, 0, .04, .008, -.045 }); break;
    case FILM: v[CONT] -= .05 * k; v[SAT] -= 16 * k; add_log(v, k, { .05, -.006, .008, .012, 0, .008, .002, -.008, -.035, .02, .006, -.03 }); break;
    case WARM: v[TEMP] += 24 * k; v[TINT] += 2 * k; add_log(v, k, { 0, .004, 0, -.006, 0, 0, 0, 0, 0, .008, .004, -.006 }); break;
    case COOL: v[TEMP] -= 24 * k; add_log(v, k, { 0, -.01, 0, .016, 0, 0, 0, 0, 0, 0, 0, 0 }); break;
    case SOFT: v[CONT] -= .12 * k; v[MY] += .05 * k; v[SAT] -= 8 * k; add_log(v, k, { .035, .004, 0, .006, .01, 0, 0, 0, -.01, .008, .002, -.004 }); break;
    case MONO: v[XM] = 1; v[CONT] += .14 * k; break; }
}
struct Range { double lo, hi; };
inline bake::Fx make(const Stats& s, int n, double k) { // k: .5=弱 1=標準 1.5=強。設定欄と同じ桁に丸めてあるので、見本と結果は同じ色になる
    using namespace bake; Fx f; if (s.ok) correct(s, k <= 1 ? .4 + .6 * k : 1 + (k - 1) * .3, f.v); look(s, n, k, f.v);
    auto fix = [&](int i, double lo, double hi, double p) { f.v[i] = std::clamp(round(f.v[i] * p) / p, lo, hi) + 0.0; };
    for (int i = LY; i <= OB; i++) i >= GY && i <= GB ? fix(i, 0, 4, 1000) : fix(i, -1, 1, 1000); for (int i : { TEMP, TINT, BOOST, SHAD, HIGH }) fix(i, -100, 100, 10); fix(CONT, 0, 3, 1000); fix(SAT, 0, 200, 10); for (int i = LSY; i <= LHB; i++) fix(i, -1, 1, 1000); f.prepare(); return f;
}
inline void render(const bake::Fx& f, const uint32_t* in, int w, int h, std::vector<uint32_t>& out, int ow, int oh) { // 小さい見本。範囲の平均を取ってから色を変える
    out.assign((size_t)ow * oh, 0); for (int y = 0; y < oh; y++) for (int x = 0; x < ow; x++) {
        int x0 = x * w / ow, x1 = std::max(x0 + 1, (x + 1) * w / ow), y0 = y * h / oh, y1 = std::max(y0 + 1, (y + 1) * h / oh); double r = 0, g = 0, b = 0, a = 0; int n = 0;
        for (int j = y0; j < y1 && j < h; j++) for (int i = x0; i < x1 && i < w; i++) { uint32_t p = in[(size_t)j * w + i]; n++; if (!(p >> 24)) continue; a++; r += p >> 16 & 255; g += p >> 8 & 255; b += p & 255; }
        if (!a) continue; double m; V c = bake::sat3(bake::grade(f, V{ r, g, b } * (1 / (255 * a)), m)); auto u = [&](double v) { return (uint32_t)(v * 255 + .5); }; out[(size_t)y * ow + x] = (uint32_t)(255 * a / n + .5) << 24 | u(c.r) << 16 | u(c.g) << 8 | u(c.b); }
}
}
