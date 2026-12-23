#pragma once
// カーブの補間と文字列化。同じ計算を カラーグレーディング.anm2 の Lua にも書いてあるので、変える時は両方直すこと
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <algorithm>
#include <string>
#include <vector>
namespace curve {
struct Pt { double x, y; };
typedef std::vector<Pt> Pts;
constexpr int MAXPT = 32;

// 0-3: マスター,R,G,B (初期値は対角線)、4-6: 色相カーブ (横は色相で一周、縦0.5が変化なし)
// 種類: 0=対角線 1=色相(一周する) 2=横一線(輝度→彩度、彩度→彩度)
inline Pts neutral(int kind) { Pts p; if (kind == 2) p = { { 0, 0.5 }, { 1, 0.5 } }; else if (kind) for (int i = 0; i < 6; i++) p.push_back({ i / 6.0, 0.5 }); else p = { { 0, 0 }, { 1, 1 } }; return p; }
inline Pts parse(const std::string& s, int hue) {
    Pts p; const char* q = s.c_str();
    while (*q && (int)p.size() < MAXPT) {
        char* e; double x = strtod(q, &e); if (e == q) break; q = e; double y = strtod(q, &e); if (e == q) break; q = e;
        p.push_back({ std::clamp(x, 0.0, 1.0), std::clamp(y, 0.0, 1.0) }); while (*q == ';' || *q == ' ') q++;
    }
    std::stable_sort(p.begin(), p.end(), [](Pt a, Pt b) { return a.x < b.x; });
    return p.size() < (hue ? 1u : 2u) ? neutral(hue) : p;
}
inline std::string format(const Pts& p, int hue) { // 変化なしなら空文字列
    bool same = hue ? std::all_of(p.begin(), p.end(), [](Pt a) { return a.y == 0.5; }) : p.size() == 2 && p[0].x == 0 && p[0].y == 0 && p[1].x == 1 && p[1].y == 1;
    std::string s; if (same) return s;
    for (auto& a : p) { char t[64]; snprintf(t, sizeof(t), "%s%.4f %.4f", s.empty() ? "" : ";", a.x, a.y); s += t; }
    return s;
}
// 行き過ぎの出ない3次補間 (PCHIP)
struct Eval {
    Pts p; std::vector<double> m;
    Eval(const Pts& a, int kind) {
        if (kind == 1) for (int k = -1; k <= 1; k++) for (auto& q : a) p.push_back({ q.x + k, q.y }); else p = a;
        int n = (int)p.size(); m.assign(n, 0); if (n < 2) return;
        auto h = [&](int i) { return std::max(p[i + 1].x - p[i].x, 1e-6); };
        auto d = [&](int i) { return (p[i + 1].y - p[i].y) / h(i); };
        for (int i = 1; i < n - 1; i++) { double a0 = d(i - 1), a1 = d(i), w1 = 2 * h(i) + h(i - 1), w2 = h(i) + 2 * h(i - 1); m[i] = a0 * a1 <= 0 ? 0 : (w1 + w2) / (w1 / a0 + w2 / a1); }
        auto end = [](double s, double t) { double v = (3 * s - t) / 2; return v * s <= 0 ? 0 : fabs(v) > 3 * fabs(s) ? 3 * s : v; };
        m[0] = n == 2 ? d(0) : end(d(0), m[1]); m[n - 1] = n == 2 ? d(0) : end(d(n - 2), m[n - 2]);
    }
    double operator()(double x) const {
        int n = (int)p.size(); if (x <= p[0].x) return p[0].y; if (x >= p[n - 1].x) return p[n - 1].y;
        int i = 0; while (i < n - 2 && x >= p[i + 1].x) i++;
        double h = std::max(p[i + 1].x - p[i].x, 1e-6), t = (x - p[i].x) / h, u = t * t, v = u * t;
        return std::clamp((2 * v - 3 * u + 1) * p[i].y + (v - 2 * u + t) * h * m[i] + (3 * u - 2 * v) * p[i + 1].y + (v - u) * h * m[i + 1], 0.0, 1.0);
    }
};
}
