// 自動追跡の計算の試験。動きの分かっている映像を作り、求めた動きと比べる
#include <stdio.h>
#include <chrono>
#include "window_core.h"
using namespace tk;
static int fails = 0; static void check(const char* n, bool ok, const char* i = "") { fails += !ok; printf("%s  %s %s\n", ok ? "OK" : "NG", n, i); fflush(stdout); }
static double noise2(int x, int y, int s) { uint32_t h = (uint32_t)(x * 374761393 + y * 668265263 + s * 1442695041); h = (h ^ (h >> 13)) * 1274126177; return ((h ^ (h >> 16)) & 0xffff) / 65535.0; }
static double tex(double x, double y, int s) { double r = 0, a = .5; for (int o = 0; o < 4; o++) { double f = (1 << o) / 40.0, u = x * f, v = y * f; int i = (int)floor(u), j = (int)floor(v); u -= i; v -= j; u = u * u * (3 - 2 * u); v = v * v * (3 - 2 * v); r += a * ((noise2(i, j, s + o) * (1 - u) + noise2(i + 1, j, s + o) * u) * (1 - v) + (noise2(i, j + 1, s + o) * (1 - u) + noise2(i + 1, j + 1, s + o) * u) * v); a *= .6; } return r / 1.1; }
struct Scene { int w = 640, h = 360; double contrast = 1, grain = 0, flick = 0, rad = 70, pole = -1; std::function<Sim(int)> path; // path: 画素
    Image draw(int f) const { Image o; o.w = w; o.h = h; o.p.resize((size_t)w * h); std::mt19937 g((unsigned)f * 77 + 5); std::normal_distribution<double> N(0, 1); Sim b = inverse(path(f)); double k = 1 + flick * sin(f * 1.3);
        for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) { double px = x - (w - 1) / 2., py = y - (h - 1) / 2., u = px, v = py; b.at(u, v); double c = hypot(u, v) < rad ? tex(u + 500, v + 300, 9) : tex(px + f * .8 + 2000, py + 900, 31); if (pole >= 0 && fabs(px - (-300 + f * pole)) < 90) c = tex(px - f * pole + 90, py + 77, 55); c = .3 + (c - .5) * contrast * .6; o.p[(size_t)y * w + x] = (float)std::clamp(c * k + N(g) * grain, 0., 1.); } return o; } };
static double run(const Scene& s, int n, int& got, double* ms = nullptr, bool zoom = true, bool rot = true) { // 図形の縁4点のずれの最大 (画素)
    Tracker t; t.zoom = zoom; t.rot = rot; Sim o = s.path(0), oi = inverse(o); double R0 = s.rad * .9, worst = 0; std::vector<Image> im; for (int f = 0; f <= n; f++) im.push_back(s.draw(f)); got = 0; auto c = [&](double x, double y) { oi.at(x, y); return hypot(x, y) < R0; }; if (!t.begin(im[0], c)) return -1;
    auto t0 = std::chrono::steady_clock::now(); for (int f = 1; f <= n; f++) { Sim r; if (!t.next(im[f], r)) break; got = f; Sim m = mul(s.path(f), oi); for (int k = 0; k < 4; k++) { double x = R0 * cos(k * 1.57), y = R0 * sin(k * 1.57); o.at(x, y); double u = x, v = y; r.at(x, y); m.at(u, v); worst = std::max(worst, hypot(x - u, y - v)); } }
    if (ms) *ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count() / std::max(got, 1); return worst;
}
int main() {
    char b[200]; auto info = [&](double e, int g, double ms) { snprintf(b, 200, "ずれ最大 %.2f画素 %dコマ %.1fms/コマ", e, g, ms); return b; }; int g; double ms, e; Scene s;
    auto wave = [](int f) { return Sim{ -120 + f * 2.5, 40 * sin(f * .07), .35 * sin(f * .04), 12 * sin(f * .05) }; }; s.path = wave;
    e = run(s, 100, g, &ms); check("移動・拡大・回転を追う", g == 100 && e < 1.5, info(e, g, ms));
    s.grain = .03; s.contrast = .35; s.flick = .15; e = run(s, 100, g, &ms); check("暗くざらついた映像と明るさの変化", g == 100 && e < 3, info(e, g, ms));
    s = {}; s.rad = 26; s.path = wave; e = run(s, 100, g, &ms); check("小さい対象", g == 100 && e < 2, info(e, g, ms));
    s = {}; s.path = [](int f) { return Sim{ -150 + f * 14.0, f * 3.0, 0, 0 }; }; e = run(s, 20, g, &ms); check("速い動き (1コマ14画素)", g == 20 && e < 1.5, info(e, g, ms));
    s.path = [](int) { return Sim{ 20, 10, 0, 0 }; }; s.grain = .02; e = run(s, 100, g, &ms); check("止まっている対象は動かない", g == 100 && e < .8, info(e, g, ms));
    s = {}; s.path = [](int f) { return Sim{ -60 + f * 1.0, 0, f * .012, 0 }; }; e = run(s, 100, g, &ms); check("近づいて2倍以上の大きさになる", g == 100 && e < 4, info(e, g, ms));
    s.path = [](int f) { return Sim{ f * 1.0, 0, 0, 0 }; }; e = run(s, 60, g, &ms, false, false); check("位置だけを追う", g == 60 && e < 1, info(e, g, ms));
    s = {}; s.path = [](int) { return Sim{ 60, 0, 0, 0 }; }; s.pole = 6; e = run(s, 100, g, &ms); check("手前を物が横切って隠れたら、乗り移らずに止まる", g > 25 && g < 70 && e < 6, info(e, g, ms));
    { Image a; a.w = 320; a.h = 180; a.p.assign(320 * 180, .4f); Tracker t; check("模様が無ければ始めない", !t.begin(a, [](double, double) { return true; })); }
    std::mt19937 r(3); auto U = [&](double x, double y) { return std::uniform_real_distribution<double>(x, y)(r); }; auto rs = [&] { return Sim{ U(-2, 2), U(-2, 2), U(-1, 1), U(-90, 90) }; }; double worst = 0, w2 = 0; bool fine = true; Track t; t.start = -5; t.pos = 1.25; for (int i = 0; i < 500; i++) { Sim a = rs(), c = rs(); double x = U(-1, 1), y = U(-1, 1), u = x, v = y; mul(a, c).at(x, y); c.at(u, v); a.at(u, v); worst = std::max(worst, hypot(x - u, y - v)); inverse(a).at(u, v); a.at(u, v); worst = std::max(worst, hypot(x - u, y - v)); t.v.push_back(snap(a)); double p = .4, q = .3, p2 = p, q2 = q; a.at(p, q); snap(a).at(p2, q2); w2 = std::max(w2, hypot(p - p2, q - q2)); }
    t.keys = { -5, 40 }; Track k; tk::parse(tk::format(t), k); parse_keys(format_keys(t), k); for (size_t i = 0; i < t.v.size() && i < k.v.size(); i++) fine &= !memcmp(&t.v[i], &k.v[i], sizeof(Sim)); check("変換の合成と逆", worst < 1e-9); check("追跡結果を保存して読み直しても同じ", fine && k.v.size() == 500 && k.start == -5 && k.keys == t.keys && w2 < 3e-4, std::to_string(w2 * 1080).c_str()); { Track z; tk::parse("3,0,abc", z); tk::parse("x", z); tk::parse("1,2,?!?!?!?!?!?!?!", z); check("壊れた追跡結果は無視", z.empty()); }
    { Track a; a.v.assign(101, {}); add_key(a, 0); auto cen = [&](int f) { double x = .2, y = .1; a.at(f).at(x, y); return x; }; adjust(a, 50, .2, .1, { .1, 0, 1, 30 }); double c0 = cen(0), c25 = cen(25), c50 = cen(50), c90 = cen(90); check("途中を直すと、前は徐々に、後ろは同じだけ動く", fabs(c0 - .2) < 1e-9 && fabs(c25 - .25) < 1e-9 && fabs(c50 - .3) < 1e-9 && fabs(c90 - .3) < 1e-9 && fabs(a.at(25).s - .5) < 1e-9); adjust(a, 80, .2, .1, { -.1, 0, 0, 0 }); check("直したコマは、後の修正で動かない", fabs(cen(50) - .3) < 1e-9 && fabs(cen(65) - .25) < 1e-9 && fabs(cen(80) - .2) < 1e-9 && a.keys.size() == 3); cut_after(a, 60); check("後ろを消す", a.last() == 60 && a.keys.size() == 2); cut_before(a, 20); check("前を消す", a.start == 20 && a.v.size() == 41 && a.keys.size() == 1); }
    printf("異常 %d\n", fails); return fails != 0;
}
