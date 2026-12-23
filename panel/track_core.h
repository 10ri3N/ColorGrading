#pragma once
// 自動追跡: 図形の中の模様の動きから、位置・大きさ・回転を求める。画面やAviUtl2に依存しない部分
#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <algorithm>
#include <functional>
#include <memory>
#include <random>
#include <string>
#include <vector>
namespace tk {
constexpr double PI = 3.14159265358979323846;
// 画像上の相似変換 p' = 2^s * 回転(r度) * p + (x,y)。画像の中心が原点、高さが1
struct Sim { double x = 0, y = 0, s = 0, r = 0; void at(double& px, double& py) const { double k = exp2(s), a = r * PI / 180, c = k * cos(a), d = k * sin(a), u = px * c - py * d + x; py = px * d + py * c + y; px = u; } };
inline Sim mul(const Sim& a, const Sim& b) { Sim r; r.x = b.x; r.y = b.y; a.at(r.x, r.y); r.s = a.s + b.s; r.r = a.r + b.r; return r; } // 先に b、次に a
inline Sim inverse(const Sim& a) { Sim r; r.s = -a.s; r.r = -a.r; double x = a.x, y = a.y; r.at(x, y); r.x = -x; r.y = -y; return r; }

// ---- 保存形式。1コマ14文字の固定長なので、長い動画でも読みたいコマだけを取り出せる。計算は カラーグレーディング.anm2 と同じにすること
inline const char* digits() { return "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+-"; }
constexpr int LEN = 14, MAXFRAMES = 36000;
struct Track {
    int start = 0; double pos = 0; std::vector<Sim> v; std::vector<int> keys; // start=オブジェクトの先頭からのコマ数、pos=その時の動画の再生位置(秒)、keys=位置が確かなコマ
    bool empty() const { return v.empty(); } int last() const { return start + (int)v.size() - 1; }
    Sim at(int f) const { return v.empty() ? Sim() : v[(size_t)std::clamp(f - start, 0, (int)v.size() - 1)]; }
};
inline Sim snap(const Sim& a) { auto q = [](double v, double k, double m) { return std::clamp(round(v * k), -m, m - 1) / k; }; return { q(a.x, 262144, 8388608), q(a.y, 262144, 8388608), q(a.s, 16384, 131072), q(a.r, 128, 131072) }; }
inline std::string pack(const std::vector<Sim>& v) {
    std::string o; o.reserve(v.size() * LEN); auto put = [&](double a, double k, int n) { int64_t m = (int64_t)1 << (n * 6 - 1), q = std::clamp((int64_t)llround(a * k), -m, m - 1) + m; for (int i = n; i--;) o += digits()[q >> (6 * i) & 63]; };
    for (auto& a : v) { put(a.x, 262144, 4); put(a.y, 262144, 4); put(a.s, 16384, 3); put(a.r, 128, 3); } return o;
}
inline bool unpack(const std::string& s, std::vector<Sim>& v) {
    int8_t inv[256]; memset(inv, -1, 256); for (int i = 0; i < 64; i++) inv[(uint8_t)digits()[i]] = (int8_t)i; v.clear(); if (s.size() % LEN) return false; const char* p = s.c_str(); bool ok = true;
    auto get = [&](double k, int n) { int64_t q = 0; for (int i = 0; i < n; i++) { int d = inv[(uint8_t)*p++]; if (d < 0) ok = false; q = q * 64 + d; } return (q - ((int64_t)1 << (n * 6 - 1))) / k; };
    for (size_t i = 0; i < s.size() / LEN; i++) { Sim a; a.x = get(262144, 4); a.y = get(262144, 4); a.s = get(16384, 3); a.r = get(128, 3); v.push_back(a); } if (!ok) v.clear(); return ok;
}
inline std::string format(const Track& t) { char b[64]; snprintf(b, 64, "%d,%.6f,", t.start, t.pos); return b + pack(t.v); }
inline std::string format_keys(const Track& t) { std::string s; for (int k : t.keys) s += (s.empty() ? "" : " ") + std::to_string(k); return s; }
inline void parse(const std::string& s, Track& t) { size_t a = s.find(','), b = a == s.npos ? a : s.find(',', a + 1); if (b == s.npos) return; t.start = std::clamp(atoi(s.c_str()), -10000000, 10000000); t.pos = atof(s.c_str() + a + 1); unpack(s.substr(b + 1), t.v); if (t.v.size() > MAXFRAMES) t.v.resize(MAXFRAMES); }
inline void parse_keys(const std::string& s, Track& t) { const char* c = s.c_str(); for (;;) { char* e; long k = strtol(c, &e, 10); if (e == c) break; t.keys.push_back((int)k); c = e; } std::sort(t.keys.begin(), t.keys.end()); t.keys.erase(std::unique(t.keys.begin(), t.keys.end()), t.keys.end()); }

inline void add_key(Track& t, int f) { auto i = std::lower_bound(t.keys.begin(), t.keys.end(), f); if (i == t.keys.end() || *i != f) t.keys.insert(i, f); }
inline void cut_after(Track& t, int f) { if (f < t.start) t.v.clear(); else if (f < t.last()) t.v.resize((size_t)(f - t.start + 1)); t.keys.erase(std::remove_if(t.keys.begin(), t.keys.end(), [&](int k) { return k > f; }), t.keys.end()); if (t.v.empty()) t.keys.clear(); }
inline void cut_before(Track& t, int f) { if (f > t.last()) t.v.clear(); else if (f > t.start) { t.v.erase(t.v.begin(), t.v.begin() + (f - t.start)); t.start = f; } t.keys.erase(std::remove_if(t.keys.begin(), t.keys.end(), [&](int k) { return k < f; }), t.keys.end()); if (t.v.empty()) t.keys.clear(); }
inline void cover(Track& t, int f) { // コマ f を含むように、端の値のまま延ばす
    if (t.v.empty()) { t.start = f; t.v.push_back({}); return; } if (f < t.start) { Sim a = t.v.front(); t.v.insert(t.v.begin(), (size_t)(t.start - f), a); t.start = f; } if (f > t.last()) { Sim a = t.v.back(); t.v.resize((size_t)(f - t.start + 1), a); }
}
// コマ f の位置を直す。前後の確かなコマまでは直した量をなめらかに減らし、その先に確かなコマが無ければ同じ量だけ直す
// (cx,cy)=追跡前の図形の中心、d=直す量 (x,y は画像上の移動)
inline void adjust(Track& t, int f, double cx, double cy, const Sim& d) {
    cover(t, f); auto i = std::lower_bound(t.keys.begin(), t.keys.end(), f); bool hp = i != t.keys.begin(); int p = hp ? *(i - 1) : 0; auto j = i; if (j != t.keys.end() && *j == f) ++j; bool hn = j != t.keys.end(); int n = hn ? *j : 0;
    for (int g = t.start; g <= t.last(); g++) {
        double w = g == f ? 1 : g < f ? (hp ? (double)(g - p) / (f - p) : 1) : hn ? (double)(n - g) / (n - f) : 1; if (w <= 0) continue; Sim& a = t.v[(size_t)(g - t.start)]; double x = cx, y = cy; a.at(x, y); Sim b; b.s = a.s + d.s * w; b.r = a.r + d.r * w; double u = cx, v = cy; b.at(u, v); b.x = x + d.x * w - u; b.y = y + d.y * w - v; a = b;
    } add_key(t, f);
}

// ---- 映像から動きを求める
struct Image { int w = 0, h = 0; std::vector<float> p; float px(int x, int y) const { return p[(size_t)std::clamp(y, 0, h - 1) * w + std::clamp(x, 0, w - 1)]; }
    float at(double x, double y) const { x = std::clamp(x, 0.0, w - 1.001); y = std::clamp(y, 0.0, h - 1.001); int i = (int)x, j = (int)y; float a = (float)(x - i), b = (float)(y - j); const float* q = &p[(size_t)j * w + i]; int dx = w > 1, dy = h > 1 ? w : 0; return (q[0] * (1 - a) + q[dx] * a) * (1 - b) + (q[dy] * (1 - a) + q[dy + dx] * a) * b; } };
inline Image blur(const Image& a) { Image t = a, o = a; for (int y = 0; y < a.h; y++) for (int x = 0; x < a.w; x++) t.p[(size_t)y * a.w + x] = a.px(x, y) * .5f + (a.px(x - 1, y) + a.px(x + 1, y)) * .25f; for (int y = 0; y < a.h; y++) for (int x = 0; x < a.w; x++) o.p[(size_t)y * a.w + x] = t.px(x, y) * .5f + (t.px(x, y - 1) + t.px(x, y + 1)) * .25f; return o; }
inline Image half(const Image& a) { Image o; o.w = a.w / 2; o.h = a.h / 2; o.p.resize((size_t)o.w * o.h); for (int y = 0; y < o.h; y++) for (int x = 0; x < o.w; x++) o.p[(size_t)y * o.w + x] = (a.px(2 * x, 2 * y) + a.px(2 * x + 1, 2 * y) + a.px(2 * x, 2 * y + 1) + a.px(2 * x + 1, 2 * y + 1)) * .25f; return o; }
typedef std::vector<Image> Pyr;
inline std::shared_ptr<Pyr> pyramid(Image a) { auto p = std::make_shared<Pyr>(); p->push_back(blur(blur(a))); while (p->size() < 5 && std::min(p->back().w, p->back().h) >= 48) p->push_back(half(p->back())); return p; }
struct P2 { double x = 0, y = 0; };
constexpr int R = 10, NP = (2 * R + 1) * (2 * R + 1);
// a の点 p の周りが、b のどこにあるか。q=最初の見当と結果、M=a→b の見込みの拡大回転、戻り値=似ている度合い (-1=求められない)
inline double match(const Pyr& a, const Pyr& b, P2 p, P2& q, const double M[2][2], int top) {
    double det = M[0][0] * M[1][1] - M[0][1] * M[1][0]; if (fabs(det) < 1e-9) return -1; const double I[2][2] = { { M[1][1] / det, -M[0][1] / det }, { -M[1][0] / det, M[0][0] / det } }; float T[2 * R + 3][2 * R + 3]; double gx[NP], gy[NP], tv[NP], score = -1;
    for (int l = std::min({ top, (int)a.size() - 1, (int)b.size() - 1 }); l >= 0; l--) {
        const Image &A = a[l], &B = b[l]; double k = 1.0 / (1 << l), o = (k - 1) / 2; double px = p.x * k + o, py = p.y * k + o, qx = q.x * k + o, qy = q.y * k + o, m = 0;
        for (int j = -R - 1; j <= R + 1; j++) for (int i = -R - 1; i <= R + 1; i++) T[j + R + 1][i + R + 1] = A.at(px + I[0][0] * i + I[0][1] * j, py + I[1][0] * i + I[1][1] * j);
        double h0 = 0, h1 = 0, h2 = 0, vt = 0; int c = 0; for (int j = 1; j <= 2 * R + 1; j++) for (int i = 1; i <= 2 * R + 1; i++, c++) { gx[c] = (T[j][i + 1] - T[j][i - 1]) / 2; gy[c] = (T[j + 1][i] - T[j - 1][i]) / 2; tv[c] = T[j][i]; m += tv[c]; h0 += gx[c] * gx[c]; h1 += gx[c] * gy[c]; h2 += gy[c] * gy[c]; }
        m /= NP; for (double& t : tv) { t -= m; vt += t * t; } double d = h0 * h2 - h1 * h1; if (d < 1e-12 || d < 1e-4 * (h0 + h2) * (h0 + h2)) { if (l) continue; return -1; }
        for (int it = 0; it < 12; it++) {
            double bv[NP], mb = 0, vb = 0, cr = 0; c = 0; for (int j = -R; j <= R; j++) for (int i = -R; i <= R; i++, c++) mb += bv[c] = B.at(qx + i, qy + j); mb /= NP; for (c = 0; c < NP; c++) { bv[c] -= mb; vb += bv[c] * bv[c]; cr += bv[c] * tv[c]; }
            score = cr / sqrt(std::max(vb * vt, 1e-18)); double g = std::clamp(sqrt(vt / std::max(vb, 1e-12)), 0.3, 3.0), e0 = 0, e1 = 0; for (c = 0; c < NP; c++) { double e = tv[c] - bv[c] * g; e0 += e * gx[c]; e1 += e * gy[c]; } // 明るさとコントラストの変化は無視する
            double dx = (h2 * e0 - h1 * e1) / d, dy = (h0 * e1 - h1 * e0) / d, n = hypot(dx, dy); if (n > R) { dx *= R / n; dy *= R / n; } qx += dx; qy += dy; if (n < 0.01) break;
        }
        q.x = (qx - o) / k; q.y = (qy - o) / k; if (qx < -R || qy < -R || qx > B.w + R || qy > B.h + R) return -1;
    } return score;
}
// 点の組から相似変換を求める (中心からの画素)。zoom/rot が false ならその動きを含めない
inline Sim fit(const std::vector<P2>& a, const std::vector<P2>& b, const std::vector<double>& w, bool zoom, bool rot) {
    double sw = 0, ax = 0, ay = 0, bx = 0, by = 0; for (size_t i = 0; i < a.size(); i++) { sw += w[i]; ax += a[i].x * w[i]; ay += a[i].y * w[i]; bx += b[i].x * w[i]; by += b[i].y * w[i]; } if (sw <= 0) return {}; ax /= sw; ay /= sw; bx /= sw; by /= sw;
    double c = 0, d = 0, n = 0; for (size_t i = 0; i < a.size(); i++) { double x = a[i].x - ax, y = a[i].y - ay, u = b[i].x - bx, v = b[i].y - by; c += w[i] * (x * u + y * v); d += w[i] * (x * v - y * u); n += w[i] * (x * x + y * y); }
    Sim r; if (n > 1e-9) { if (rot) r.r = atan2(d, c) * 180 / PI; if (zoom) { double k = (rot ? hypot(c, d) : c) / n; r.s = std::clamp(log2(std::max(k, 1e-3)), -3.0, 3.0); } } double x = ax, y = ay; r.at(x, y); r.x = bx - x; r.y = by - y; return r;
}

class Tracker {
    struct Pt { P2 key, cur; double w = 1; int miss = 0; }; // key=基準のコマでの位置
    std::vector<Pt> pt; std::shared_ptr<Pyr> ref, prev; Sim refT, total, step; int base = 0, w = 0, h = 0; double size = 1; std::function<bool(double, double)> in; std::mt19937 rng{ 1 };
    P2 c(P2 p) const { return { p.x - (w - 1) / 2.0, p.y - (h - 1) / 2.0 }; } P2 u(P2 p) const { return { p.x + (w - 1) / 2.0, p.y + (h - 1) / 2.0 }; }
    static P2 app(const Sim& s, P2 p) { s.at(p.x, p.y); return p; }
    void detect() { // 図形の中から、動きを測りやすい角や模様を選ぶ
        const Image& a = (*prev)[0]; Sim back = inverse(total); struct C { float v; int x, y; }; std::vector<C> l; int st = std::max(1, (int)(size / 160)); float top = 0; size_t cnt = 0;
        for (int y = R + 1; y < h - R - 1; y += st) for (int x = R + 1; x < w - R - 1; x += st) {
            P2 q = app(back, c({ (double)x, (double)y })); if (!in(q.x, q.y)) continue; cnt++; float g0 = 0, g1 = 0, g2 = 0; for (int j = -3; j <= 3; j++) for (int i = -3; i <= 3; i++) { const float* s = &a.p[(size_t)(y + j) * w + x + i]; float dx = s[1] - s[-1], dy = s[w] - s[-w]; g0 += dx * dx; g1 += dx * dy; g2 += dy * dy; }
            float v = (g0 + g2 - sqrtf((g0 - g2) * (g0 - g2) + 4 * g1 * g1)) / 2; if (v > 0) { l.push_back({ v, x, y }); top = std::max(top, v); } }
        std::sort(l.begin(), l.end(), [](const C& p, const C& q) { return p.v > q.v; }); double gap = std::clamp(sqrt((double)cnt * st * st / 140), 4.0, 40.0); float least = std::max(top * 0.005f, 0.0004f);
        for (auto& p : l) { if (p.v < least || pt.size() >= 160) break; bool ok = true; for (auto& q : pt) if (hypot(q.cur.x - p.x, q.cur.y - p.y) < gap) { ok = false; break; } if (ok) { P2 q{ (double)p.x, (double)p.y }; pt.push_back({ q, q, 1 }); } }
    }
    static constexpr int G = 14; struct Cell { int trust = 0; bool used = false; }; std::vector<Cell> cell; double ox = 0, oy = 0, span = 1, noise = 0, same0 = 0, seen = 1, keyseen = 1; // 図形を升目に分け、手前の物に隠れた升は使わない。trust が 5 の升だけを信用する
    int at(P2 o) const { int x = (int)((o.x - ox) / span * G), y = (int)((o.y - oy) / span * G); return std::clamp(y, 0, G - 1) * G + std::clamp(x, 0, G - 1); }
    void judge(const Pyr& cur, const Sim& M) { // 基準のコマと違う見た目になった升を外す
        int l = smp[1].size() >= 60 && cur.size() > 1 ? 1 : 0; const Image& a = cur[l]; const double k = 1 << l; struct S { double n = 0, a = 0, b = 0, aa = 0, bb = 0, ab = 0; }; std::vector<S> s(G * G); std::vector<float> d; d.reserve(smp[l].size());
        std::vector<std::pair<const Smp*, float>> all; for (auto& z : smp[l]) { P2 q = u(app(M, { z.x, z.y })); double x = (q.x - (k - 1) / 2) / k, y = (q.y - (k - 1) / 2) / k; if (x >= 0 && y >= 0 && x <= a.w - 1 && y <= a.h - 1) all.push_back({ &z, a.at(x, y) }); }
        double gain = 1, bias = 0; for (int it = 0; it < 5; it++) { std::vector<float> m; for (auto& q : all) m.push_back((float)fabs(q.second - gain * q.first->v - bias)); if (m.size() < 60) break; std::nth_element(m.begin(), m.begin() + m.size() / 2, m.end()); double c0 = std::max((double)m[m.size() / 2], .003) * (it ? 4 : 8), n = 0, sx = 0, sy = 0, xx = 0, xy = 0; for (auto& q : all) { double X = q.first->v, Y = q.second; if (fabs(Y - gain * X - bias) > c0) continue; n++; sx += X; sy += Y; xx += X * X; xy += X * Y; } double e = xx - sx * sx / std::max(n, 1.0); if (n < 30 || e < 1e-9) break; gain = std::clamp((xy - sx * sy / n) / e, 0.5, 2.0); bias = (sy - gain * sx) / n; } // 全体の明るさの変化を除く
        for (auto& q0 : all) { const Smp& z = *q0.first; double v = (q0.second - bias) / gain; d.push_back((float)(v - z.v)); int cx = z.c % G, cy = z.c / G; for (int j = std::max(cy - 1, 0); j <= std::min(cy + 1, G - 1); j++) for (int i = std::max(cx - 1, 0); i <= std::min(cx + 1, G - 1); i++) { S& o = s[(size_t)j * G + i]; o.n++; o.a += v; o.b += z.v; o.aa += v * v; o.bb += (double)z.v * z.v; o.ab += v * z.v; } }
        if (d.size() < 60) { seen = 0; return; } std::vector<float> m = d; std::nth_element(m.begin(), m.begin() + m.size() / 2, m.end()); float med = m[m.size() / 2]; for (float& v : m) v = fabsf(v - med); std::nth_element(m.begin(), m.begin() + m.size() / 2, m.end()); double sig = std::max(m[m.size() / 2] * 1.4826, 0.004); noise = noise <= 0 ? sig : std::min(noise * 1.03, sig);
        for (size_t i = 0; i < s.size(); i++) { S& o = s[i]; if (o.n < 8 || cell[i].trust < 5) continue; double va = o.aa - o.a * o.a / o.n, vb = o.bb - o.b * o.b / o.n, ab = o.ab - o.a * o.b / o.n, e = va + vb - 2 * ab, off = fabs(o.a / o.n - o.b / o.n - med); if ((ab < 0.45 * sqrt(std::max(va * vb, 0.0)) && sqrt(std::max(e, 0.0) / o.n) > 2.2 * noise) || off > 8 * noise + 0.04) cell[i].trust = -1; }
        double g = 0, c1 = 0; for (auto& q : cell) if (q.used) { c1++; g += q.trust >= 5; } seen = c1 > 0 ? g / c1 : 0;
    }
    struct Smp { float x, y, v, gx, gy; int c; }; std::vector<Smp> smp[2]; // 図形全体の画素。[0]=元の細かさ [1]=半分
    void sample() {
        Sim back = inverse(total); for (int l = 0; l < 2; l++) { smp[l].clear(); if ((int)ref->size() <= l) continue; const Image& a = (*ref)[l]; double k = 1 << l; int st = std::max(1, (int)(size / k / 60));
            for (int y = 2; y < a.h - 2; y += st) for (int x = 2; x < a.w - 2; x += st) { P2 q = c({ x * k + (k - 1) / 2, y * k + (k - 1) / 2 }), o = app(back, q); if (in(o.x, o.y) && cell[(size_t)at(o)].trust >= 5) smp[l].push_back({ (float)q.x, (float)q.y, a.px(x, y), (a.px(x + 1, y) - a.px(x - 1, y)) / (float)(2 * k), (a.px(x, y + 1) - a.px(x, y - 1)) / (float)(2 * k), at(o) }); } }
    }
    void dense(const Pyr& cur, Sim& M) const { // 図形全体を重ね合わせて仕上げる。ざらついた映像でも安定する
        for (int l = 1; l >= 0; l--) { const auto& S = smp[l]; if (S.size() < 60 || (int)cur.size() <= l) continue; const Image& a = cur[l]; const double k = 1 << l, L = 1 / std::max(size / 2, 1.0); double sig = 0;
            for (int it = 0; it < 12; it++) {
                std::vector<float> e(S.size(), 1e9f), m; double s = exp2(M.s), g = M.r * PI / 180, co = s * cos(g), si = s * sin(g); m.reserve(S.size()); for (size_t i = 0; i < S.size(); i++) { double x = (S[i].x * co - S[i].y * si + M.x + (w - 1) / 2.0 - (k - 1) / 2) / k, y = (S[i].x * si + S[i].y * co + M.y + (h - 1) / 2.0 - (k - 1) / 2) / k; if (x < 1 || y < 1 || x > a.w - 2 || y > a.h - 2) continue; e[i] = a.at(x, y) - S[i].v; m.push_back(e[i]); }
                if (m.size() < 60) return; std::nth_element(m.begin(), m.begin() + m.size() / 2, m.end()); float med = m[m.size() / 2]; for (float& v : m) v = fabsf(v - med); std::nth_element(m.begin(), m.begin() + m.size() / 2, m.end()); sig = std::max(m[m.size() / 2] * 1.4826, 0.002) * 4;
                double H[6][7] = {}; for (size_t i = 0; i < S.size(); i++) { if (e[i] > 1e8f) continue; double q = (e[i] - med) / sig; if (fabs(q) >= 1) continue; q = (1 - q * q) * (1 - q * q); const Smp& z = S[i]; double J[7] = { zoom ? (z.gx * z.x + z.gy * z.y) * L : 0, rot ? (z.gy * z.x - z.gx * z.y) * L : 0, z.gx, z.gy, z.v - .5, 1, e[i] }; for (int u1 = 0; u1 < 6; u1++) for (int v1 = u1; v1 < 7; v1++) H[u1][v1] += q * J[u1] * J[v1]; }
                for (int i = 0; i < 6; i++) { for (int j = 0; j < i; j++) H[i][j] = H[j][i]; } for (int i = 0; i < 6; i++) H[i][i] += H[i][i] * 1e-6 + 1e-9;
                for (int i = 0; i < 6; i++) { double d = H[i][i]; if (d < 1e-12) return; for (int j = i; j < 7; j++) H[i][j] /= d; for (int o = 0; o < 6; o++) if (o != i) { double f = H[o][i]; if (f != 0) for (int j = i; j < 7; j++) H[o][j] -= f * H[i][j]; } }
                double A = 1 + H[0][6] * L, B = H[1][6] * L; Sim d{ H[2][6], H[3][6], log2(std::max(hypot(A, B), .5)), atan2(B, A) * 180 / PI }; if (hypot(d.x, d.y) > size) return; M = mul(M, inverse(d)); if (hypot(d.x, d.y) < 0.005 && fabs(d.s) < 1e-5 && fabs(d.r) < 1e-3) break;
            } }
    }
    double alike(const Pyr& cur, const Sim& M) const { // 図形全体が基準のコマとどれだけ似ているか (-1～1)
        int l = smp[1].size() >= 60 && cur.size() > 1 ? 1 : 0; const auto& S = smp[l]; const Image& a = cur[l]; double k = 1 << l, n = 0, sa = 0, sb = 0, aa = 0, bb = 0, ab = 0;
        for (auto& z : S) { P2 q = u(app(M, { z.x, z.y })); double x = (q.x - (k - 1) / 2) / k, y = (q.y - (k - 1) / 2) / k; if (x < 0 || y < 0 || x > a.w - 1 || y > a.h - 1) continue; double v = a.at(x, y); n++; sa += v; sb += z.v; aa += v * v; bb += z.v * z.v; ab += v * z.v; }
        if (n < 60 || n < S.size() * 0.3) return -1; double d = (aa - sa * sa / n) * (bb - sb * sb / n); return d > 1e-12 ? (ab - sa * sb / n) / sqrt(d) : -1;
    }
    void rekey() { for (auto& p : pt) { p.key = p.cur; p.w = 20; } ref = prev; refT = total; same0 = 0; keyseen = seen; sample(); detect(); base = (int)pt.size(); } // 前から追えている点を、新しく足した点より信用する (手前を横切る物に乗り移らないため)
    void setup() { double x0 = 1e9, y0 = 1e9, x1 = -1e9, y1 = -1e9; for (int y = 0; y < h; y += 2) for (int x = 0; x < w; x += 2) { P2 q = c({ (double)x, (double)y }); if (in(q.x, q.y)) { x0 = std::min(x0, q.x); y0 = std::min(y0, q.y); x1 = std::max(x1, q.x); y1 = std::max(y1, q.y); } } ox = x0; oy = y0; span = std::max({ x1 - x0, y1 - y0, 1.0 }) * 1.001; noise = 0; seen = keyseen = 1; same0 = 0; cell.assign(G * G, {}); for (int y = 0; y < h; y += 2) for (int x = 0; x < w; x += 2) { P2 q = c({ (double)x, (double)y }); if (in(q.x, q.y)) { Cell& e = cell[(size_t)at(q)]; e.used = true; e.trust = 5; } } }
public:
    bool zoom = true, rot = true; double quality = 1, same = 1;
    int points() const { return (int)pt.size(); }
    // inside(x,y): 画像の中心から数えた画素が図形の中か。戻り値=追跡できる模様があるか
    bool begin(Image a, std::function<bool(double, double)> inside) { w = a.w; h = a.h; in = inside; prev = pyramid(std::move(a)); pt.clear(); total = step = refT = {}; double n = 0; for (int y = 0; y < h; y += 2) for (int x = 0; x < w; x += 2) { P2 q = c({ (double)x, (double)y }); n += in(q.x, q.y); } size = std::max(sqrt(n * 4), 1.0); setup(); ref = prev; sample(); detect(); base = (int)pt.size(); return base >= 4; }
    // 次のコマ。out=最初のコマからの動き (画素)。false=見失った
    bool next(Image a, Sim& out) {
        if (a.w != w || a.h != h || smp[0].empty()) return false; auto cur = pyramid(std::move(a)); const double E[2][2] = { { 1, 0 }, { 0, 1 } }; int top = 4; std::vector<Pt> l, miss;
        for (int tries = 0; tries < 2 && l.size() < 4; tries++) { l.clear(); miss.clear(); for (auto p : pt) { miss.push_back(p); P2 q = tries ? p.cur : u(app(step, c(p.cur))); if (match(*prev, *cur, p.cur, q, E, top) < 0.3) continue; if (q.x < 2 || q.y < 2 || q.x > w - 3 || q.y > h - 3) continue; P2 r = p.cur; if (match(*cur, *prev, q, r, E, 1) < 0.3 || hypot(r.x - p.cur.x, r.y - p.cur.y) > 1.5) continue; p.cur = q; l.push_back(p); miss.pop_back(); } }
        size_t n = l.size(); std::vector<P2> A(n), B(n); std::vector<double> W(n); double all = 0; for (size_t i = 0; i < n; i++) { A[i] = c(l[i].key); B[i] = c(l[i].cur); all += l[i].w; }
        const double tol = std::clamp(size * 0.012, 1.2, 5.0); double best = -1; Sim M; auto err = [&](const Sim& s, size_t i) { P2 q = app(s, A[i]); return hypot(q.x - B[i].x, q.y - B[i].y); };
        for (int k = 0; k < 200; k++) { size_t i = rng() % n, j = rng() % n; if (i == j) continue; if (hypot(A[i].x - A[j].x, A[i].y - A[j].y) < size * 0.1) continue; Sim s = fit({ A[i], A[j] }, { B[i], B[j] }, { 1, 1 }, zoom, rot); double v = 0; for (size_t m = 0; m < n; m++) { double e = err(s, m) / tol; if (e < 1) v += l[m].w * (1 - e * e); } if (v > best) { best = v; M = s; } }
        const Sim guess = mul(mul(step, total), inverse(refT)); if (best < 0) M = guess; auto refine = [&](double t) { for (int k = 0; k < 6; k++) { double sw = 0; for (size_t i = 0; i < n; i++) { double e = err(M, i) / t; W[i] = e < 1 ? (1 - e * e) * (1 - e * e) : 0; sw += W[i]; } if (sw < 1) return; M = fit(A, B, W, zoom, rot); } }; refine(tol * 1.5);
        { double k = exp2(M.s), r = M.r * PI / 180; const double D[2][2] = { { k * cos(r), -k * sin(r) }, { k * sin(r), k * cos(r) } }; // 基準のコマの模様と直接合わせて、ずれが積もるのを防ぐ
          for (size_t i = 0; i < n; i++) if (err(M, i) < tol) { P2 q = u(app(M, A[i])); if (match(*ref, *cur, l[i].key, q, D, 1) > 0.5) { P2 z = c(q); if (hypot(z.x - B[i].x, z.y - B[i].y) < tol) { B[i] = z; l[i].cur = q; } } } } refine(tol);
        { P2 mid{}; for (auto& z : smp[0]) { mid.x += z.x / smp[0].size(); mid.y += z.y / smp[0].size(); } double top2 = alike(*cur, M); const Sim from[2] = { M, guess }; for (const Sim& o : from) { Sim D = o; dense(*cur, D); double off4 = 0; for (int i = 0; i < 4; i++) { P2 q = mid; q.x += (i & 1 ? .5 : -.5) * size; q.y += (i & 2 ? .5 : -.5) * size; P2 x = app(o, q), y = app(D, q); off4 = std::max(off4, hypot(x.x - y.x, x.y - y.y)); } double v = alike(*cur, D); if (off4 < std::max(tol * 3, size * .08) && v > top2 - (&o == from ? 0.02 : -0.02)) { M = D; top2 = std::max(v, top2); } } same = top2; }
        const Sim now = mul(M, refT), ob = inverse(now); judge(*cur, M);
        std::vector<Pt> good; std::vector<double> was(n); for (size_t i = 0; i < n; i++) was[i] = l[i].w; double gw = 0; for (size_t i = 0; i < n; i++) if (err(M, i) < tol) { l[i].w = 20; l[i].miss = 0; good.push_back(l[i]); Cell& e = cell[(size_t)at(app(ob, app(M, A[i])))]; if (e.trust < 5) e.trust++; } for (size_t i = 0; i < n; i++) if (err(M, i) >= tol && l[i].w > 1) miss.push_back(l[i]); for (size_t i = 0; i < n; i++) gw += err(M, i) < tol ? was[i] : 0; quality = all > 0 ? gw / all : 0;
        Sim t = mul(M, refT), d = mul(t, inverse(total)); bool few = good.size() < 4 || (double)good.size() < base * 0.12 || quality < 0.25; if ((few && same < 0.85) || seen < 0.35 || fabs(d.s) > 0.4 || fabs(d.r) > 25) return false; // 点が少なくても、全体が似ていれば続ける
        step = d; total = t; prev = cur; pt = good; out = total; for (auto& p : miss) if (++p.miss <= (few ? 1000 : 4)) { P2 q = u(app(M, c(p.key))); if (q.x > 2 && q.y > 2 && q.x < w - 3 && q.y < h - 3) { p.cur = q; pt.push_back(p); } }
        if (pt.size() < 40) { size_t o = pt.size(); detect(); Sim b = inverse(M); for (; o < pt.size(); o++) pt[o].key = u(app(b, c(pt[o].cur))); base = std::max(base / 2, (int)pt.size()); }
        if (same0 == 0) same0 = same; if (same < same0 - 0.08 || seen < 0.95 * keyseen || fabs(M.s) > 0.25 || fabs(M.r) > 15) rekey(); return true;
    }
};
}
