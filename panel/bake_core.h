#pragma once
// 調整した色を .cube のLUTにする。カラーグレーディング.anm2 の grade / mix シェーダーと同じ計算を1色ずつ行うので、変える時は両方直すこと
#include <math.h>
#include <algorithm>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>
#include "curve_core.h"
#include "lut_core.h"
namespace bake {
struct Item { const wchar_t* key; double def; };
enum { LY, LR, LG, LB, MY, MR, MG, MB, GY, GR, GG, GB, OY, OR, OG, OB, TEMP, TINT, EXPO, CONT, PIVOT, SAT, BOOST, HUE, SHAD, HIGH, LUTMIX, MIXV, QON, QINV, QH, QW, QS, S0, S1, L0, L1, DH, DS, DL, VIG,
    LSY, LSR, LSG, LSB, LMY, LMR, LMG, LMB, LHY, LHR, LHG, LHB, LR0, LR1, X11, X12, X13, X21, X22, X23, X31, X32, X33, XM, XMR, XMG, XMB, XPL, SCH, SCS, SCL, SCT, QHN, QSN, QLN, FH0, FH1, FS0, FS1, FL0, FL1, QKB, QKW, QIO,
    BS, MD, QCB, QCW, QKR, ITEMS }; // BS以降は周りの画素を使うので、LUTには入らない
static const Item kItem[ITEMS] = {
    { L"リフト Y", 0 }, { L"リフト R", 0 }, { L"リフト G", 0 }, { L"リフト B", 0 }, { L"ガンマ Y", 0 }, { L"ガンマ R", 0 }, { L"ガンマ G", 0 }, { L"ガンマ B", 0 },
    { L"ゲイン Y", 1 }, { L"ゲイン R", 1 }, { L"ゲイン G", 1 }, { L"ゲイン B", 1 }, { L"オフセット Y", 0 }, { L"オフセット R", 0 }, { L"オフセット G", 0 }, { L"オフセット B", 0 },
    { L"色温度", 0 }, { L"ティント", 0 }, { L"露出(EV)", 0 }, { L"コントラスト", 1 }, { L"ピボット", .435 }, { L"彩度", 100 }, { L"カラーブースト", 0 }, { L"色相", 0 }, { L"シャドウ", 0 }, { L"ハイライト", 0 }, { L"LUT適用度", 100 }, { L"適用度", 100 },
    { L"有効", 0 }, { L"範囲を反転", 0 }, { L"中心の色相", 120 }, { L"色相の幅", 60 }, { L"境界のぼかし", 15 }, { L"彩度の下限", 10 }, { L"彩度の上限", 100 }, { L"輝度の下限", 0 }, { L"輝度の上限", 100 }, { L"範囲の色相", 0 }, { L"範囲の彩度", 100 }, { L"範囲の明るさ", 0 }, { L"ビネット量", 0 },
    { L"ログ シャドウ Y", 0 }, { L"ログ シャドウ R", 0 }, { L"ログ シャドウ G", 0 }, { L"ログ シャドウ B", 0 }, { L"ログ ミッドトーン Y", 0 }, { L"ログ ミッドトーン R", 0 }, { L"ログ ミッドトーン G", 0 }, { L"ログ ミッドトーン B", 0 }, { L"ログ ハイライト Y", 0 }, { L"ログ ハイライト R", 0 }, { L"ログ ハイライト G", 0 }, { L"ログ ハイライト B", 0 }, { L"ローレンジ", .333 }, { L"ハイレンジ", .55 },
    { L"R出力 R", 1 }, { L"R出力 G", 0 }, { L"R出力 B", 0 }, { L"G出力 R", 0 }, { L"G出力 G", 1 }, { L"G出力 B", 0 }, { L"B出力 R", 0 }, { L"B出力 G", 0 }, { L"B出力 B", 1 }, { L"モノクロ", 0 }, { L"モノクロ R", .213 }, { L"モノクロ G", .715 }, { L"モノクロ B", .072 }, { L"輝度を維持", 0 },
    { L"クリップ 上限", 100 }, { L"上限の柔らかさ", 0 }, { L"クリップ 下限", 0 }, { L"下限の柔らかさ", 0 }, { L"色相で選ぶ", 1 }, { L"彩度で選ぶ", 1 }, { L"輝度で選ぶ", 1 },
    { L"ぼかし追加 色相の左", 0 }, { L"ぼかし追加 色相の右", 0 }, { L"ぼかし追加 彩度の下", 0 }, { L"ぼかし追加 彩度の上", 0 }, { L"ぼかし追加 輝度の下", 0 }, { L"ぼかし追加 輝度の上", 0 }, { L"ブラッククリップ", 0 }, { L"ホワイトクリップ", 100 }, { L"内側・外側の比率", 0 },
    { L"ぼかし・シャープ", 0 }, { L"ミッドトーンディテール", 0 }, { L"クリーンブラック", 0 }, { L"クリーンホワイト", 0 }, { L"マットのぼかし", 0 } };
struct V { double r, g, b; };
inline V operator+(V a, V b) { return { a.r + b.r, a.g + b.g, a.b + b.b }; } inline V operator-(V a, V b) { return { a.r - b.r, a.g - b.g, a.b - b.b }; } inline V operator*(V a, V b) { return { a.r * b.r, a.g * b.g, a.b * b.b }; }
inline V operator*(V a, double k) { return { a.r * k, a.g * k, a.b * k }; } inline V operator+(V a, double k) { return { a.r + k, a.g + k, a.b + k }; }
inline double sat1(double v) { return std::clamp(v, 0.0, 1.0); } inline V sat3(V a) { return { sat1(a.r), sat1(a.g), sat1(a.b) }; } inline double lum(V a) { return .2126 * a.r + .7152 * a.g + .0722 * a.b; } inline double fr(double v) { return v - floor(v); }
inline double step3(double a, double b, double v) { double t = sat1((v - a) / (b - a)); return t * t * (3 - 2 * t); }
struct Fx { // 1つの効果
    double v[ITEMS]; std::string exec, curve[9]; std::shared_ptr<const lut::Lut> lut; bool window = false; // window: 場所で変わる調整
    std::vector<double> tone[4], hue[3], sat[2]; std::map<std::string, std::string> ex;
    Fx() { for (int i = 0; i < ITEMS; i++) v[i] = kItem[i].def; }
    void prepare() {
        for (size_t p = 0; p < exec.size();) { size_t e = std::min(exec.find(';', p), exec.size()), q = exec.find('=', p); if (q < e) ex[exec.substr(p, q - p)] = exec.substr(q + 1, e - q - 1); p = e + 1; }
        for (int i = 0; i < 7; i++) { bool h = i > 3; curve::Eval f(curve::parse(curve[i], h), h); auto& o = h ? hue[i - 4] : tone[i]; int n = h ? 96 : 128; for (int k = 0; k < n; k++) o.push_back(curve[i].empty() ? (h ? .5 : k / 127.0) : f(h ? k / 96.0 : k / 127.0)); }
        for (int i = 0; i < 2; i++) { curve::Eval f(curve::parse(curve[7 + i], 2), 2); for (int k = 0; k < 64; k++) sat[i].push_back(f(k / 63.0)); }
    }
    double sc(int i, double v) const { double x = sat1(v) * 63; int k = std::min((int)x, 62); return sat[i][k] + (sat[i][k + 1] - sat[i][k]) * (x - k); }
    static double at(const std::vector<double>& t, double v) { double x = sat1(v) * 127; int i = std::min((int)x, 126); return t[i] + (t[i + 1] - t[i]) * (x - i) + (v - sat1(v)); }
};
inline V rot(V c, double deg) { double a = deg * 3.14159265358979 / 180, s = sin(a), k = cos(a), u = .57735027; V x{ u * (c.b - c.g), u * (c.r - c.b), u * (c.g - c.r) }; double d = u * (c.r + c.g + c.b); V r = c * k + x * s + u * d * (1 - k); return r + lum(c - r); }
inline double hue01(V c, double& d) { double mx = std::max({ c.r, c.g, c.b }), h = 0; d = mx - std::min({ c.r, c.g, c.b }); if (d > 1e-5) h = mx == c.r ? (c.g - c.b) / d : mx == c.g ? (c.b - c.r) / d + 2 : (c.r - c.g) / d + 4; return fr(h / 6 + 1); }
inline V lut_at(const lut::Lut& l, size_t i) { uint32_t a = l.pix[2 * i], b = l.pix[2 * i + 1]; auto f = [&](int s) { return ((a >> s & 255) * 256.0 + (b >> s & 255)) / 65535 * l.param[3] + l.param[2]; }; return { f(0), f(8), f(16) }; }
inline V apply_lut(const lut::Lut& l, V c) {
    int n = l.n3, m = l.n1; const double* p = l.param; double q[3] = { c.r, c.g, c.b };
    if (m > 1) { size_t o = (size_t)n * n * n; for (int k = 0; k < 3; k++) { double t = sat1((q[k] - p[12 + k]) / (p[16 + k] - p[12 + k])) * (m - 1); int i = std::min((int)t, m - 2); V a = lut_at(l, o + i), b = lut_at(l, o + i + 1); double x = k == 0 ? a.r : k == 1 ? a.g : a.b, y = k == 0 ? b.r : k == 1 ? b.g : b.b; q[k] = x + (y - x) * (t - i); } }
    if (n > 1) {
        double f[3]; size_t i[3], s[3] = { 1, (size_t)n, (size_t)n * n }; for (int k = 0; k < 3; k++) { double t = sat1((q[k] - p[4 + k]) / (p[8 + k] - p[4 + k])) * (n - 1); i[k] = std::min((int)t, n - 2); f[k] = t - i[k]; }
        int o[3] = { 0, 1, 2 }; std::stable_sort(o, o + 3, [&](int a, int b) { return f[a] > f[b]; }); size_t z = i[0] + i[1] * s[1] + i[2] * s[2], a = z + s[o[0]], b = a + s[o[1]], e = b + s[o[2]];
        return lut_at(l, z) * (1 - f[o[0]]) + lut_at(l, a) * (f[o[0]] - f[o[1]]) + lut_at(l, b) * (f[o[1]] - f[o[2]]) + lut_at(l, e) * f[o[2]];
    }
    return { q[0], q[1], q[2] };
}
inline double clip1(const double* v, double x) {
    double H = v[SCH] / 100, L = v[SCL] / 100, w = std::max(H - L, 1e-3) * .5, k = v[SCS] / 100 * w, j = v[SCT] / 100 * w; if (k > 1e-4) { double t = H - k; if (x > t) x = t + k * (1 - exp(-(x - t) / k)); } else x = std::min(x, H);
    if (j > 1e-4) { double t = L + j; if (x < t) x = t - j * (1 - exp(-(t - x) / j)); } else x = std::max(x, L); return x;
}
inline double qualify(const double* v, V o) { // 選択範囲。クオリファイアーの画面でも使う
    V q = sat3(o); double d, h = hue01(q, d), hd = (fr(h - v[QH] / 360 + .5) - .5) * 360, m = 1; auto s = [&](int i) { return std::max((v[QS] + v[i]) / 100, .001); }; auto band = [&](double a, double lo, double hi, int i) { return sat1((a - lo) / s(i) + 1) * sat1((hi - a) / s(i + 1) + 1); };
    if (v[QHN] != 0) m = d <= 1e-5 && v[QW] < 360 ? 0 : sat1((v[QW] * .5 - fabs(hd)) / (s(hd < 0 ? FH0 : FH1) * 180) + 1); if (v[QSN] != 0) m *= band(d / std::max({ q.r, q.g, q.b, 1e-5 }), v[S0] / 100, v[S1] / 100, FS0); if (v[QLN] != 0) m *= band(lum(q), v[L0] / 100, v[L1] / 100, FL0);
    return sat1((m - v[QKB] / 100) / std::max((v[QKW] - v[QKB]) / 100, 1e-3));
}
inline double finish(const double* v, double m) { double lo = std::max(0.0, -v[QIO] / 100) * .5, hi = 1 - std::max(0.0, v[QIO] / 100) * .5; m = sat1((m - lo) / (hi - lo)); return v[QINV] != 0 ? 1 - m : m; }
inline V grade(const Fx& x, V o, double& m) { // 範囲を限定する前の色と、範囲(m)
    const double* v = x.v; V c = o * pow(2, v[EXPO]); double t = v[TEMP] / 100, ti = v[TINT] / 100;
    c = c * (V{ t + ti * .5, -ti, -t + ti * .5 } * .3 + 1); V lf = V{ v[LR], v[LG], v[LB] } + v[LY]; c = c + lf * (c * -1 + 1); c = c * V{ v[GR], v[GG], v[GB] } * v[GY];
    auto pw = [&](double a, double g) { return (a < 0 ? -1 : a > 0 ? 1 : 0) * pow(fabs(a), pow(2, -2 * (g + v[MY]))); }; c = { pw(c.r, v[MR]), pw(c.g, v[MG]), pw(c.b, v[MB]) };
    c = c + V{ v[OR], v[OG], v[OB] } + v[OY];
    bool lg = false; for (int i = LSY; i <= LHB; i++) lg |= v[i] != 0;
    if (lg) { double y = sat1(lum(c)), h1 = std::max(v[LR0], v[LR1]), a = 1 - step3(v[LR0] - .2, v[LR0] + .2, y), b = step3(h1 - .2, h1 + .2, y); auto w = [&](int i) { return V{ v[i + 1], v[i + 2], v[i + 3] } + v[i]; }; c = c + w(LSY) * a + w(LHY) * b + w(LMY) * std::max(0.0, 1 - a - b); }
    c = (c + -v[PIVOT]) * v[CONT] + v[PIVOT]; double l = sat1(lum(c)); c = c + (v[SHAD] / 100 * 1.5 * l * (1 - l) * (1 - l) + v[HIGH] / 100 * .35 * step3(.3, 1, l));
    if (v[HUE] != 0) c = rot(c, v[HUE]); l = lum(c); double k = v[SAT] / 100 * (1 + v[BOOST] / 100 * (1 - sat1(std::max({ c.r, c.g, c.b }) - std::min({ c.r, c.g, c.b })))); c = (c + -l) * k + l;
    if (v[XM] != 0) { double y = c.r * v[XMR] + c.g * v[XMG] + c.b * v[XMB]; c = { y, y, y }; }
    else { bool mx = false; for (int i = X11; i <= X33; i++) mx |= v[i] != kItem[i].def; if (mx) { l = lum(c); auto row = [&](int i) { return c.r * v[i] + c.g * v[i + 1] + c.b * v[i + 2]; }; c = { row(X11), row(X21), row(X31) }; double y = lum(c); if (v[XPL] != 0 && y > 1e-4) c = c * std::clamp(l / y, 0.0, 4.0); } }
    bool cv = false, hv = false; for (int i = 0; i < 7; i++) (i < 4 ? cv : hv) |= !x.curve[i].empty();
    if (cv) { c = { Fx::at(x.tone[1], c.r), Fx::at(x.tone[2], c.g), Fx::at(x.tone[3], c.b) }; c = { Fx::at(x.tone[0], c.r), Fx::at(x.tone[0], c.g), Fx::at(x.tone[0], c.b) }; }
    if (hv) { double d, h = hue01(sat3(c), d) * 96; int i = (int)h; auto f = [&](int a) { double p = x.hue[a][i % 96], q = x.hue[a][(i + 1) % 96]; return p + (q - p) * (h - i); }; c = rot(c, (f(0) - .5) * 120); l = lum(c); c = ((c + -l) * (f(1) * 2) + l) * pow(2, (f(2) - .5) * 4 * step3(0, .15, d)); }
    if (!x.curve[7].empty() || !x.curve[8].empty()) { V q = sat3(c); double a = std::max({ q.r, q.g, q.b }), b = std::min({ q.r, q.g, q.b }); l = lum(c); c = (c + -l) * (x.sc(0, l) * 2 * x.sc(1, (a - b) / std::max(a, 1e-5)) * 2) + l; }
    if (v[SCH] != 100 || v[SCS] != 0 || v[SCL] != 0 || v[SCT] != 0) c = { clip1(v, c.r), clip1(v, c.g), clip1(v, c.b) };
    if (v[QON] != 0) { c = rot(c, v[DH]); l = lum(c); c = ((c + -l) * (v[DS] / 100) + l) * pow(2, v[DL] / 100 * 2); }
    if (x.lut && v[LUTMIX] > 0) c = c + (apply_lut(*x.lut, c) - c) * (v[LUTMIX] / 100);
    c = sat3(o + (c - o) * (v[MIXV] / 100)); m = 1;
    if (v[QON] != 0) m = finish(v, qualify(v, o));
    return c;
}
inline double blend1(double a, double b, int m) { switch (m) { case 1: return a + b; case 2: return a - b; case 3: return a * b; case 4: return 1 - (1 - a) * (1 - b); case 5: return a < .5 ? 2 * a * b : 1 - 2 * (1 - a) * (1 - b); case 6: return (1 - 2 * b) * a * a + 2 * b * a; case 7: return b < .5 ? 2 * a * b : 1 - 2 * (1 - a) * (1 - b); case 8: return std::min(a, b); case 9: return std::max(a, b); case 10: return fabs(a - b); } return b; }
inline V blend(V a, V b, int m) { if (m == 11) return b + (lum(a) - lum(b)); if (m == 12) return a + (lum(b) - lum(a)); return { blend1(a.r, b.r, m), blend1(a.g, b.g, m), blend1(a.b, b.b, m) }; }
struct Buf { V c; double a; bool spatial; };
// 効果を順に実行する。場所で変わる範囲 (ウィンドウと、それを使うキー) の調整は含めない
inline V run(const std::vector<Fx>& fx, V c, std::vector<char>* skipped = nullptr) {
    std::map<std::string, Buf> b;
    for (size_t n = 0; n < fx.size(); n++) {
        const Fx& x = fx[n]; auto get = [&](const char* k) { auto i = x.ex.find(k); return i == x.ex.end() ? std::string() : i->second; }; std::string op = get("op"); if (op == "skip") continue; if (x.ex.count("s0")) b["0"] = { c, 1, false };
        if (op == "mix") {
            std::string s = get("in"); std::vector<Buf> img, key; std::vector<bool> has; for (size_t p = 0; p < s.size() && img.size() < 8;) { size_t e = std::min(s.find(',', p), s.size()), q = s.find(':', p); std::string a = s.substr(p, q - p), k = s.substr(q + 1, e - q - 1); img.push_back(a == "@" ? Buf{ c, 1, false } : b[a]); has.push_back(!k.empty()); key.push_back(k.empty() ? img.back() : b["k" + k]); p = e + 1; }
            if (img.empty()) continue; V acc = img[0].c, sum{}, avg{}; double w = 0; bool layer = get("t") == "l"; int mode = atoi(get("m").c_str());
            for (size_t i = 0; i < img.size(); i++) { double k = has[i] ? key[i].a : 1; if (!layer) { sum = sum + img[i].c * k; avg = avg + img[i].c; w += k; } else if (i) acc = acc + (sat3(blend(acc, has[i] ? key[i].c : img[i].c, mode)) - acc) * k; }
            if (!layer) acc = w > 1e-3 ? sum * (1 / w) : avg * (1.0 / img.size()); c = sat3(acc);
        } else {
            if (x.ex.count("in")) c = b[get("in")].c; double m; V g = grade(x, c, m); bool sp = x.window; std::string key = get("key");
            if (!key.empty()) { Buf k = key == "full" ? Buf{ c, 1, false } : b["k" + key]; sp |= k.spatial; m *= x.ex.count("inv") ? 1 - k.a : k.a; }
            if (sp) { m = 0; if (skipped) (*skipped)[n] = 1; } if (x.ex.count("k")) b["k" + get("k")] = { g, m, sp }; V o = sat3(c); c = sat3(o + (g - o) * m);
        }
        if (x.ex.count("s")) b[get("s")] = { c, 1, false };
    }
    return c;
}
inline std::string cube(const std::vector<Fx>& fx, int n, const std::string& title) {
    std::string s = "TITLE \"" + title + "\"\nLUT_3D_SIZE " + std::to_string(n) + "\nDOMAIN_MIN 0.0 0.0 0.0\nDOMAIN_MAX 1.0 1.0 1.0\n"; s.reserve((size_t)n * n * n * 27 + 200); char t[96]; double k = 1.0 / (n - 1);
    for (int b = 0; b < n; b++) for (int g = 0; g < n; g++) for (int r = 0; r < n; r++) { V c = run(fx, { r * k, g * k, b * k }); int m = snprintf(t, 96, "%.6f %.6f %.6f\n", c.r, c.g, c.b); s.append(t, m); } return s;
}
}
