#pragma once
#include <math.h>
#include <algorithm>
// カラーホイール上の位置とRGBのずれの変換。向きはベクトルスコープと同じ (赤が103度、反時計回りに黄・緑・シアン・青・マゼンタ)
namespace wheel {
constexpr double PI = 3.14159265358979323846, RED = 103 * PI / 180;
inline void to_rgb(double x, double y, double scale, double* d) { // 合計は常に0 = 色味だけを変える
    for (int i = 0; i < 3; i++) { double a = RED + i * 2 * PI / 3; d[i] = scale * (x * cos(a) + y * sin(a)); }
}
inline void from_rgb(const double* d, double scale, double& x, double& y) { // 共通成分は無視される
    x = y = 0;
    for (int i = 0; i < 3; i++) { double a = RED + i * 2 * PI / 3; x += d[i] * cos(a) * 2 / 3 / scale; y += d[i] * sin(a) * 2 / 3 / scale; }
}
inline void hue_color(double x, double y, double* c) {
    double h = fmod((atan2(y, x) - RED) / (PI / 3) + 12, 6);
    for (int i = 0; i < 3; i++) { double t = fabs(fmod(h - 2 * i + 9, 6) - 3); c[i] = std::clamp(2 - t, 0.0, 1.0); }
}
}
