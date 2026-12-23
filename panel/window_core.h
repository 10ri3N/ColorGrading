#pragma once
// パワーウィンドウの形・保存形式・マスクの計算。ウィンドウやAviUtl2に依存しない部分
// 長さは画像の高さを1とし、画像の中心を(0,0)、下向きを+yとする。計算は カラーグレーディング.anm2 と同じにすること
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <algorithm>
#include <string>
#include <vector>
#include "track_core.h"
namespace pw {
constexpr int MAXWIN = 8, MAXPT = 31, DIV = 16;
struct V { double x = 0, y = 0; };
inline V operator+(V a, V b) { return { a.x + b.x, a.y + b.y }; }
inline V operator-(V a, V b) { return { a.x - b.x, a.y - b.y }; }
inline V operator*(V a, double k) { return { a.x * k, a.y * k }; }
inline double dot(V a, V b) { return a.x * b.x + a.y * b.y; }
inline double cross(V a, V b) { return a.x * b.y - a.y * b.x; }
inline double len(V a) { return hypot(a.x, a.y); }
struct Pt { V p, a, b; bool corner() const { return len(a) < 1e-9 && len(b) < 1e-9; } }; // a,b = 前後のハンドル (点からの差)
struct Motion { double x = 0, y = 0, zoom = 100, rot = 0; };      // 設定ウィンドウのトラックバーによる動き (x,yはピクセル)
struct Win {
    char t = 'c';                        // l=四角 c=円 p=多角形 b=カーブ g=グラデーション
    bool on = true, inv = false, sub = false, closed = true;
    double size = 50, asp = 50, pan = 50, tilt = 50, rot = 0, op = 100, soft[4] = { 2, 2, 2, 2 };
    std::vector<Pt> p; std::string name; tk::Track tk; // tk=自動追跡の結果。図形を (動きも含めて) 決めた後で、さらに動かす
};
inline Win make(char t) {
    Win w; w.t = t; if (t == 'l' || t == 'p') for (V v : { V{ -.25, -.18 }, V{ .25, -.18 }, V{ .25, .18 }, V{ -.25, .18 } }) w.p.push_back({ v, {}, {} });
    if (t == 'b') w.closed = false; if (t == 'g') w.soft[0] = 20; return w;
}
inline std::string esc(const std::string& s) { std::string r; for (unsigned char c : s) if (c == '%' || c == '|' || c == ';' || c == '=' || c == '\\' || c < 32) { char t[4]; snprintf(t, 4, "%%%02X", c); r += t; } else r += (char)c; return r; }
inline std::string unesc(const std::string& s) { std::string r; for (size_t i = 0; i < s.size(); i++) if (s[i] == '%' && i + 2 < s.size()) { r += (char)strtol(s.substr(i + 1, 2).c_str(), nullptr, 16); i += 2; } else r += s[i]; return r; }
inline std::string num(double v) { char t[40]; snprintf(t, 40, "%.4f", v); std::string s = t; while (s.back() == '0') s.pop_back(); if (s.back() == '.') s.pop_back(); return s == "-0" ? "0" : s; }
inline std::string format(const std::vector<Win>& l) {
    std::string s; for (auto& w : l) {
        if (!s.empty()) s += "|"; s += std::string("t=") + w.t; auto put = [&](const char* k, double v) { s += std::string(";") + k + "=" + num(v); };
        if (!w.on) s += ";on=0"; if (w.inv) s += ";inv=1"; if (w.sub) s += ";sub=1"; if (!w.closed) s += ";open=1";
        put("s", w.size); put("a", w.asp); put("x", w.pan); put("y", w.tilt); put("r", w.rot); put("o", w.op); const char* k[4] = { "s1", "s2", "s3", "s4" }; for (int i = 0; i < 4; i++) put(k[i], w.soft[i]);
        if (!w.tk.empty()) { s += ";tk=" + tk::format(w.tk); if (!w.tk.keys.empty()) s += ";tf=" + tk::format_keys(w.tk); }
        if (!w.name.empty()) s += ";n=" + esc(w.name);
        if (!w.p.empty()) { s += ";p="; bool f = true; for (auto& q : w.p) { double v[6] = { q.p.x, q.p.y, q.a.x, q.a.y, q.b.x, q.b.y }; for (int i = 0; i < (w.t == 'b' ? 6 : 2); i++) { if (!f) s += " "; f = false; s += num(v[i]); } } }
    } return s;
}
inline std::vector<Win> parse(const std::string& s) {
    std::vector<Win> r; size_t i = 0;
    while (i < s.size() && (int)r.size() < MAXWIN) {
        size_t e = std::min(s.find('|', i), s.size()); std::string rec = s.substr(i, e - i); i = e + 1; Win w; bool ok = false; w.p.clear(); size_t j = 0;
        while (j < rec.size()) {
            size_t q = std::min(rec.find(';', j), rec.size()), m = rec.find('=', j); if (m == std::string::npos || m > q) { j = q + 1; continue; }
            std::string k = rec.substr(j, m - j), v = rec.substr(m + 1, q - m - 1); j = q + 1; double d = atof(v.c_str());
            if (k == "t") { ok = v.size() == 1 && strchr("lcpbg", v[0]); if (ok) w.t = v[0]; }
            else if (k == "on") w.on = d != 0; else if (k == "inv") w.inv = d != 0; else if (k == "sub") w.sub = d != 0; else if (k == "open") w.closed = d == 0;
            else if (k == "tk") tk::parse(v, w.tk); else if (k == "tf") tk::parse_keys(v, w.tk); else if (k == "s") w.size = d; else if (k == "a") w.asp = d; else if (k == "x") w.pan = d; else if (k == "y") w.tilt = d; else if (k == "r") w.rot = d; else if (k == "o") w.op = d;
            else if (k.size() == 2 && k[0] == 's' && k[1] >= '1' && k[1] <= '4') w.soft[k[1] - '1'] = d; else if (k == "n") w.name = unesc(v);
            else if (k == "p") { std::vector<double> n; const char* c = v.c_str(); for (;;) { char* x; double z = strtod(c, &x); if (x == c) break; n.push_back(z); c = x; } size_t st = w.t == 'b' ? 6 : 2; for (size_t a = 0; a + st <= n.size() && w.p.size() < MAXPT; a += st) { Pt o; o.p = { n[a], n[a + 1] }; if (st == 6) { o.a = { n[a + 2], n[a + 3] }; o.b = { n[a + 4], n[a + 5] }; } w.p.push_back(o); } }
        }
        if (ok && !(w.t == 'l' && w.p.size() != 4) && !(w.t == 'p' && w.p.size() < 3)) r.push_back(w);
    } return r;
}
inline bool usable(const Win& w) { return w.on && !(w.t == 'b' && (!w.closed || w.p.size() < 2)); }

// 動きを含めた変換。aspect = 画像の幅/高さ
struct Xf {
    V c; double sx, sy, co, si, z;
    Xf(const Win& w, const Motion& m, double W, double H) {
        z = std::max(m.zoom, 0.01) / 100; double s = exp2((w.size - 50) / 12.5) * z, q = exp2((w.asp - 50) / 25), r = (w.rot + m.rot) * 3.14159265358979323846 / 180;
        sx = s * q; sy = s / q; co = cos(r); si = sin(r); c = { (w.pan - 50) / 100 * W / H + m.x / H, -(w.tilt - 50) / 100 + m.y / H };
    }
    V rot(V p) const { return { p.x * co - p.y * si, p.x * si + p.y * co }; }
    V unrot(V p) const { return { p.x * co + p.y * si, -p.x * si + p.y * co }; }
    V dir(V p) const { return rot({ p.x * sx, p.y * sy }); }
    V undir(V p) const { V q = unrot(p); return { q.x / sx, q.y / sy }; }
    V operator()(V p) const { return c + dir(p); }
    V inv(V p) const { return undir(p - c); }
};
// 追跡の動き t を加えた、見た目の図形。以後は追跡を考えずに扱える
inline V center(const Win& w, const Motion& m, double W, double H) { return { (w.pan - 50) / 100 * W / H + m.x / H, -(w.tilt - 50) / 100 + m.y / H }; }
inline void set_center(Win& w, const Motion& m, double W, double H, V c) { w.pan = (c.x - m.x / H) * H / W * 100 + 50; w.tilt = 50 - (c.y - m.y / H) * 100; }
inline Win moved(const Win& w, const tk::Sim& t, const Motion& m, double W, double H) { Win e = w; e.tk = {}; if (w.tk.empty()) return e; V c = center(w, m, W, H); t.at(c.x, c.y); set_center(e, m, W, H, c); e.size += t.s * 12.5; e.rot += t.r; for (double& s : e.soft) s *= exp2(t.s); return e; }
// 見た目の図形を e から n へ変えた時に、元の図形 w へ反映する。f<0 なら追跡全体をずらし、そうでなければコマ f の追跡結果を直す
inline void edit(Win& w, const Win& e, const Win& n, const tk::Sim& t, const Motion& m, double W, double H, bool frame, int f) {
    bool mv = n.pan != e.pan || n.tilt != e.tilt; double ds = (n.size - e.size) / 12.5, dr = n.rot - e.rot; w.asp = n.asp; w.op = n.op; w.p = n.p; double k = w.tk.empty() ? 1 : exp2(-t.s); for (int i = 0; i < 4; i++) if (n.soft[i] != e.soft[i]) w.soft[i] = std::clamp(n.soft[i] * k, 0.0, 100.0);
    if (frame) { if (!mv && ds == 0 && dr == 0) return; V c = center(w, m, W, H), a = center(e, m, W, H), b = center(n, m, W, H); tk::adjust(w.tk, f, c.x, c.y, { b.x - a.x, b.y - a.y, ds, dr }); return; }
    if (mv) { V c = center(n, m, W, H); if (!w.tk.empty()) tk::inverse(t).at(c.x, c.y); set_center(w, m, W, H, c); } if (ds != 0) w.size += n.size - e.size; if (dr != 0) w.rot += dr;
}
constexpr double RADIUS = 0.2; // 円の基準の半径
inline V bez(const Pt& a, const Pt& b, double t) { double u = 1 - t; return a.p * (u * u * u + 3 * u * u * t) + a.b * (3 * u * u * t) + b.p * (3 * u * t * t + t * t * t) + b.a * (3 * u * t * t); }
inline std::vector<V> outline(const Win& w, const Xf& x) { // 四角・多角形・カーブの折れ線
    std::vector<V> v; size_t n = w.p.size(); for (size_t i = 0; i < n; i++) {
        const Pt &a = w.p[i], &b = w.p[(i + 1) % n]; v.push_back(x(a.p)); if (i + 1 == n && !w.closed) break;
        if (w.t == 'b' && (len(a.b) > 1e-9 || len(b.a) > 1e-9)) for (int k = 1; k < DIV; k++) v.push_back(x(bez(a, b, k / (double)DIV)));
    } return v;
}
inline double area(const std::vector<V>& v) { double a = 0; for (size_t i = 0; i < v.size(); i++) a += cross(v[i], v[(i + 1) % v.size()]); return a; }
inline bool convex(const std::vector<V>& v) { int p = 0, m = 0; size_t n = v.size(); for (size_t i = 0; i < n; i++) { double c = cross(v[(i + 1) % n] - v[i], v[(i + 2) % n] - v[(i + 1) % n]); (c > 0 ? p : m)++; } return !p || !m; }
inline double smooth(double t) { t = std::clamp(t, 0.0, 1.0); return t * t * (3 - 2 * t); }
inline double sdist(const std::vector<V>& v, V p) { // 外側が正
    double d = 1e9; bool in = false; for (size_t i = 0; i < v.size(); i++) { V a = v[i], b = v[(i + 1) % v.size()], e = b - a, q = p - a; double t = std::clamp(dot(q, e) / std::max(dot(e, e), 1e-12), 0.0, 1.0); d = std::min(d, len(q - e * t)); if ((a.y > p.y) != (b.y > p.y) && p.x < a.x + (p.y - a.y) / (b.y - a.y) * e.x) in = !in; }
    return in ? -d : d;
}
// 1つのウィンドウのマスク (反転と不透明度を含む)
inline double mask(const Win& w, const Motion& m, double W, double H, V p) {
    Xf x(w, m, W, H); double s[4], e = 0.5 / H, r; for (int i = 0; i < 4; i++) s[i] = std::max(w.soft[i] / 200 * x.z, e);
    if (w.t == 'c') { V q = x.unrot(p - x.c); double rx = RADIUS * x.sx, ry = RADIUS * x.sy, k0 = hypot(q.x / rx, q.y / ry), k1 = hypot(q.x / rx / rx, q.y / ry / ry), lo = std::min(rx, ry); double g = lo + (k0 / std::max(k1, 1e-9) - lo) * smooth(k0); r = smooth(0.5 - (k0 - 1) * g / (2 * s[0])); }
    else if (w.t == 'g') r = smooth(0.5 - x.unrot(p - x.c).y / (2 * s[0]));
    else {
        auto v = outline(w, x);
        if (w.t == 'l' && convex(v)) { double o = area(v) < 0 ? -1 : 1; r = 1; for (int i = 0; i < 4; i++) { V d = v[(i + 1) % 4] - v[i]; r *= smooth(0.5 + o * cross(d, p - v[i]) / std::max(len(d), 1e-9) / (2 * s[i])); } }
        else { double a = s[0], b = s[1]; if (w.t == 'l') a = b = (s[0] + s[1] + s[2] + s[3]) / 4; r = smooth((b - sdist(v, p)) / (a + b)); } // 内側, 外側
    }
    return (w.inv ? 1 - r : r) * w.op / 100;
}
inline double combined(const std::vector<Win>& l, const Motion& m, double W, double H, V p) { // 足すウィンドウをまとめた後で、引くウィンドウを除く
    double a = 0, s = 1; bool has = false; for (auto& w : l) if (usable(w)) { double v = mask(w, m, W, H, p); if (w.sub) s *= 1 - v; else { a = std::max(a, v); has = true; } } return (has ? a : 1) * s;
}
// 点 i と i+1 の間の t の位置に、形を変えずに点を足す
inline int split(Win& w, int i, double t) {
    if ((int)w.p.size() >= MAXPT) return -1; int j = (i + 1) % (int)w.p.size(); Pt &a = w.p[i], &b = w.p[j], n;
    if (len(a.b) < 1e-9 && len(b.a) < 1e-9) n.p = a.p + (b.p - a.p) * t;
    else { V p0 = a.p, p1 = a.p + a.b, p2 = b.p + b.a, p3 = b.p; auto L = [&](V u, V v) { return u + (v - u) * t; }; V q0 = L(p0, p1), q1 = L(p1, p2), q2 = L(p2, p3), r0 = L(q0, q1), r1 = L(q1, q2); n.p = L(r0, r1); n.a = r0 - n.p; n.b = r1 - n.p; a.b = q0 - p0; b.a = q2 - p3; }
    w.p.insert(w.p.begin() + i + 1, n); return i + 1;
}
inline void recenter(Win& w, double W, double H) { // 形を変えずに、基準点を外接する枠の中心へ移す
    if (w.p.empty()) return; V lo{ 1e9, 1e9 }, hi{ -1e9, -1e9 }; Win q = w; q.closed = true; for (V v : outline(q, Xf(q, {}, 1, 1))) { V l = Xf(q, {}, 1, 1).inv(v); lo = { std::min(lo.x, l.x), std::min(lo.y, l.y) }; hi = { std::max(hi.x, l.x), std::max(hi.y, l.y) }; }
    V c = (lo + hi) * 0.5, d = Xf(w, {}, W, H).dir(c); for (auto& a : w.p) a.p = a.p - c; w.pan += d.x * H / W * 100; w.tilt -= d.y * 100;
}
inline void to_bezier(Win& w) { // 円・四角・多角形をカーブに変える
    if (w.t == 'g' || w.t == 'b') return; if (w.t == 'c') { double k = RADIUS * 0.5522847498, r = RADIUS; w.p = { { { 0, -r }, { -k, 0 }, { k, 0 } }, { { r, 0 }, { 0, -k }, { 0, k } }, { { 0, r }, { k, 0 }, { -k, 0 } }, { { -r, 0 }, { 0, k }, { 0, -k } } }; w.soft[1] = w.soft[0]; }
    if (w.t == 'l') { double s = (w.soft[0] + w.soft[1] + w.soft[2] + w.soft[3]) / 4; w.soft[0] = w.soft[1] = s; } w.t = 'b'; w.closed = true;
}
}
