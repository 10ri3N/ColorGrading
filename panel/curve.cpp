// カラーカーブ: 「カラーグレーディング」効果のカーブを、点のドラッグで編集する
#include "ui.h"
#include <stdio.h>
#include <memory>
#include "curve_core.h"
using namespace Gdiplus;
using curve::Pt; using curve::Pts;

static const wchar_t* const kName = L"カラーカーブ"; static const int N = 9;
static const wchar_t* const kTab[N] = { L"マスター", L"R", L"G", L"B", L"色相→色相", L"色相→彩度", L"色相→輝度", L"輝度→彩度", L"彩度→彩度" };
static const float kTabW[N] = { 54, 24, 24, 24, 66, 66, 66, 66, 66 };
static const Color kLine[N] = { Color(255, 235, 235, 235), Color(255, 255, 95, 90), Color(255, 95, 220, 95), Color(255, 100, 145, 255), Color(255, 235, 235, 235), Color(255, 235, 235, 235), Color(255, 235, 235, 235), Color(255, 235, 235, 235), Color(255, 235, 235, 235) };
static const UINT_PTR TIMER_FLUSH = 1;
static const DWORD kWriteInterval = 40;

static HWND g_wnd;
static EDIT_HANDLE* g_ed;
static int g_tab = 0, g_drag = -1, g_sel = -1;
static Pts g_pts[N];
static double g_dx, g_dy;             // 掴んでいる点の位置 (丸め・制限の前)
static POINT g_last;
static int64_t g_target = 0;          // ドラッグ開始時の効果
static bool g_dirty = false, g_fail = false;
static DWORD g_time = 0;
static RectF g_area; static RECT g_btn[N], g_reset, g_resetAll, g_add;

static int kind(int t) { return t < 4 ? 0 : t < 7 ? 1 : 2; } // curve_core.h の種類
static bool hue(int t) { return kind(t) == 1; }
static POINT to_px(Pt p) { return { (LONG)lround(g_area.X + p.x * g_area.Width), (LONG)lround(g_area.GetBottom() - p.y * g_area.Height) }; }

static void flush() {
    KillTimer(g_wnd, TIMER_FLUSH); if (!g_dirty) return;
    g_dirty = false; g_time = GetTickCount();
    g_fail = !grade_set_curve(g_target, g_tab, curve::format(g_pts[g_tab], kind(g_tab)));
}
static void schedule() { g_dirty = true; InvalidateRect(g_wnd, nullptr, FALSE); UpdateWindow(g_wnd); DWORD d = GetTickCount() - g_time; if (d >= kWriteInterval) flush(); else SetTimer(g_wnd, TIMER_FLUSH, kWriteInterval - d, nullptr); } // 映像の更新を待たずに、線を先に動かす

void curve_changed() { // パネルが設定値を読み直した時に呼ばれる
    if (!g_wnd || g_drag >= 0) return;
    const GradeLink& l = grade_link();
    if (l.id != g_target) { g_fail = false; g_sel = -1; g_target = l.id; }
    for (int i = 0; i < N; i++) g_pts[i] = curve::parse(l.curve[i], kind(i));
    if (g_sel >= (int)g_pts[g_tab].size()) g_sel = -1;
    InvalidateRect(g_wnd, nullptr, FALSE);
}

static void draw_curve(Graphics& g, int t, Color c, float w) {
    curve::Eval e(g_pts[t], kind(t)); int n = std::max(2, (int)(g_area.Width / 2)); std::vector<PointF> p(n + 1);
    for (int i = 0; i <= n; i++) p[i] = PointF(g_area.X + g_area.Width * i / n, g_area.GetBottom() - g_area.Height * (float)e((double)i / n));
    Pen pen(c, w); g.DrawLines(&pen, p.data(), n + 1);
}
static Color hue_rgb(double h, double v, int a) { BYTE o[3]; for (int i = 0; i < 3; i++) { double t = fabs(fmod(h * 6 - 2 * i + 9, 6) - 3); o[i] = (BYTE)(255 * v * std::clamp(2 - t, 0.0, 1.0)); } return Color((BYTE)a, o[0], o[1], o[2]); }

static std::unique_ptr<Bitmap> g_base; static int g_baseTab = -1; // ドラッグ中に変わらない部分 (ボタン、色の帯、目盛り、他のカーブ) の絵
static void draw_base(Graphics& g, int W, int H) {
    const float s = ui_scale(g_ed), pad = 4 * s, rowh = 20 * s; const GradeLink& l = grade_link(); const bool on = l.id != 0;
    g.Clear(gray(28)); g.SetSmoothingMode(SmoothingModeAntiAlias); g.SetTextRenderingHint(TextRenderingHintClearTypeGridFit);
    Font f(L"Yu Gothic UI", 11 * s, FontStyleRegular, UnitPixel);
    float x = pad, y = 3 * s;
    auto btn = [&](const wchar_t* t, float w, bool act, RECT& rc, Color fg) { // 幅が足りなければ折り返す
        if (x + w > W - pad && x > pad) { x = pad; y += rowh + 2 * s; }
        RectF r(x, y, w, rowh); tab(g, f, t, r, act, true, s, fg);
        rc = { (LONG)r.X, (LONG)r.Y, (LONG)r.GetRight(), (LONG)r.GetBottom() }; x += w + 2 * s;
    };
    for (int i = 0; i < N; i++) btn(kTab[i], kTabW[i] * s, i == g_tab, g_btn[i], !on ? gray(120) : i >= 1 && i <= 3 && i != g_tab ? kLine[i] : l.curve[i].empty() ? gray(190) : Color(255, 255, 215, 120)); // 使用中のカーブは黄色
    x += 6 * s; btn(L"↺", 24 * s, false, g_reset, gray(on ? 220 : 110)); btn(L"全リセット", 60 * s, false, g_resetAll, gray(on ? 220 : 110));
    y += rowh + 4 * s; g_add = {};
    if (!on) { RectF r(pad, y, W - 2 * pad, rowh); if (l.mixer) text(g, f, L"ミキサーにカーブはありません。補正ノードを選んでください", r, Color(255, 235, 170, 80), StringAlignmentNear); else if (l.object) { x = pad; btn(L"＋効果を追加", 84 * s, true, g_add, gray(240)); } else text(g, f, L"タイムラインでオブジェクトを選択してください", r, Color(255, 235, 170, 80), StringAlignmentNear); y += rowh + 2 * s; }
    else if (g_fail) { text(g, f, L"変更できませんでした（再生中・出力中、または選択が変わっています）", RectF(pad, y, W - 2 * pad, rowh), Color(255, 235, 170, 80), StringAlignmentNear); y += rowh; }
    float foot = 18 * s, m = 8 * s; g_area = RectF(m, y + m, W - 2 * m, H - y - foot - 2 * m);
    if (g_area.Width < 20 || g_area.Height < 20) { g_area = RectF(); return; }
    SolidBrush bg(gray(17)); g.FillRectangle(&bg, g_area);
    if (hue(g_tab)) for (int i = 0; i < 90; i++) { float a = g_area.Width / 90; SolidBrush b(hue_rgb((i + 0.5) / 90, 1, 38)), b2(hue_rgb((i + 0.5) / 90, 0.85, 255)); g.FillRectangle(&b, g_area.X + a * i, g_area.Y, a, g_area.Height); g.FillRectangle(&b2, g_area.X + a * i, g_area.GetBottom() + 2 * s, a, 4 * s); }
    if (kind(g_tab) == 2) { RectF r(g_area.X, g_area.GetBottom() + 2 * s, g_area.Width, 4 * s); Color a = g_tab == 7 ? gray(0) : gray(130), b = g_tab == 7 ? gray(255) : Color(255, 235, 60, 50); LinearGradientBrush q(RectF(r.X - 1, r.Y, r.Width + 2, r.Height), a, b, LinearGradientModeHorizontal); g.FillRectangle(&q, r); }
    Pen grid(Color(38, 255, 255, 255), 1), ref(Color(80, 255, 255, 255), 1); int nx = hue(g_tab) ? 6 : 4;
    for (int i = 0; i <= nx; i++) { float a = g_area.X + g_area.Width * i / nx; g.DrawLine(&grid, a, g_area.Y, a, g_area.GetBottom()); }
    for (int i = 0; i <= 4; i++) { float a = g_area.Y + g_area.Height * i / 4; g.DrawLine(&grid, g_area.X, a, g_area.GetRight(), a); }
    if (kind(g_tab)) g.DrawLine(&ref, g_area.X, g_area.Y + g_area.Height / 2, g_area.GetRight(), g_area.Y + g_area.Height / 2); else g.DrawLine(&ref, g_area.X, g_area.GetBottom(), g_area.GetRight(), g_area.Y);
    if (on && !kind(g_tab)) for (int i = 0; i < 4; i++) if (i != g_tab && !l.curve[i].empty()) draw_curve(g, i, Color(110, kLine[i].GetR(), kLine[i].GetG(), kLine[i].GetB()), 1.2f * s);
}
static void draw(Graphics& g, int W, int H) {
    if (g_drag < 0) { g_base.reset(); draw_base(g, W, H); }
    else {
        if (!g_base || g_baseTab != g_tab || (int)g_base->GetWidth() != W || (int)g_base->GetHeight() != H) { g_base = std::make_unique<Bitmap>(W, H, PixelFormat32bppRGB); g_baseTab = g_tab; Graphics b(g_base.get()); draw_base(b, W, H); }
        g.SetCompositingMode(CompositingModeSourceCopy); g.SetInterpolationMode(InterpolationModeNearestNeighbor); g.DrawImage(g_base.get(), 0, 0, W, H); g.SetCompositingMode(CompositingModeSourceOver);
    }
    const float s = ui_scale(g_ed), foot = 18 * s, m = 8 * s; if (!grade_link().id || g_area.Width <= 0) return;
    g.SetSmoothingMode(SmoothingModeAntiAlias); g.SetTextRenderingHint(TextRenderingHintClearTypeGridFit); Font f(L"Yu Gothic UI", 11 * s, FontStyleRegular, UnitPixel);
    draw_curve(g, g_tab, kLine[g_tab], 2 * s);
    for (int i = 0; i < (int)g_pts[g_tab].size(); i++) {
        POINT p = to_px(g_pts[g_tab][i]); float r = (i == g_sel ? 5.5f : 4.2f) * s; SolidBrush b(i == g_sel ? Color(255, 255, 200, 80) : hue(g_tab) ? hue_rgb(g_pts[g_tab][i].x, 1, 255) : kLine[g_tab]); Pen o(gray(0), 1.4f * s);
        g.FillEllipse(&b, p.x - r, p.y - r, 2 * r, 2 * r); g.DrawEllipse(&o, p.x - r, p.y - r, 2 * r, 2 * r);
    }
    wchar_t t[96] = L"クリックで点を追加（Shift: 形を保つ）、右クリックで削除";
    if (g_sel >= 0) { Pt p = g_pts[g_tab][g_sel];
        if (g_tab < 4) swprintf(t, 96, L"入力 %.1f%%  →  出力 %.1f%%", p.x * 100, p.y * 100);
        else if (g_tab == 4) swprintf(t, 96, L"色相 %.0f°  →  %+.1f°", p.x * 360, (p.y - 0.5) * 120);
        else if (g_tab == 5) swprintf(t, 96, L"色相 %.0f°  →  彩度 %.0f%%", p.x * 360, p.y * 200);
        else if (g_tab > 6) swprintf(t, 96, L"%ls %.0f%%  →  彩度 %.0f%%", g_tab == 7 ? L"輝度" : L"彩度", p.x * 100, p.y * 200);
        else swprintf(t, 96, L"色相 %.0f°  →  明るさ %+.2f EV", p.x * 360, (p.y - 0.5) * 4); }
    text(g, f, t, RectF(m, H - foot, W - 2 * m, foot), gray(165), StringAlignmentNear);
}

static int find_point(POINT p) {
    int r = -1; double best = 10 * ui_scale(g_ed); // 近い順
    for (int i = 0; i < (int)g_pts[g_tab].size(); i++) { POINT q = to_px(g_pts[g_tab][i]); double d = hypot(p.x - q.x, p.y - q.y); if (d < best) { best = d; r = i; } }
    return r;
}
static void reset(int a, int b) {
    int keep = g_tab; for (int i = a; i < b; i++) if (!grade_link().curve[i].empty()) { g_tab = i; g_pts[i] = curve::neutral(kind(i)); g_dirty = true; flush(); }
    g_tab = keep; g_sel = -1; InvalidateRect(g_wnd, nullptr, FALSE);
}

static void press(POINT p, bool shift) {
    if (PtInRect(&g_add, p)) { grade_add(); return; }
    for (int i = 0; i < N; i++) if (PtInRect(&g_btn[i], p)) { g_tab = i; g_sel = -1; InvalidateRect(g_wnd, nullptr, FALSE); return; }
    if (!grade_link().id || g_area.Width <= 0) return;
    if (PtInRect(&g_reset, p)) return reset(g_tab, g_tab + 1);
    if (PtInRect(&g_resetAll, p)) return reset(0, N);
    Pts& v = g_pts[g_tab]; int i = find_point(p); bool add = false;
    if (i < 0) {
        double x = (p.x - g_area.X) / g_area.Width; if (x < 0 || x > 1 || (int)v.size() >= curve::MAXPT) return;
        double y = (g_area.GetBottom() - p.y) / g_area.Height; if (y < -0.02 || y > 1.02) return;
        y = shift ? curve::Eval(v, kind(g_tab))(x) : std::clamp(y, 0.0, 1.0); // Shiftなら曲線の形を変えない
        x = round(x * 1e4) / 1e4; y = round(y * 1e4) / 1e4; add = true;
        i = (int)(std::upper_bound(v.begin(), v.end(), x, [](double a, const Pt& b) { return a < b.x; }) - v.begin()); v.insert(v.begin() + i, { x, y });
    }
    g_sel = g_drag = i; g_dx = v[i].x; g_dy = v[i].y; g_last = p; g_target = grade_link().id; SetCapture(g_wnd); live_begin(); if (add) schedule(); InvalidateRect(g_wnd, nullptr, FALSE);
}
static void drag(POINT p, bool fine, bool snap) {
    Pts& v = g_pts[g_tab]; int i = g_drag; double k = fine ? 0.1 : 1, gap = 0.005;
    g_dx += (p.x - g_last.x) * k / g_area.Width; g_dy -= (p.y - g_last.y) * k / g_area.Height; g_last = p;
    double lo = i ? v[i - 1].x + gap : 0, hi = i + 1 < (int)v.size() ? v[i + 1].x - gap : hue(g_tab) ? 1 - gap : 1; // 隣の点は追い越さない
    Pt q{ hi > lo ? std::clamp(g_dx, lo, hi) : v[i].x, std::clamp(g_dy, 0.0, 1.0) };
    if (snap) q.y = kind(g_tab) ? 0.5 : q.x; // Alt+ドラッグで変化なしの線に乗せる
    if (kind(g_tab) && fabs(q.y - 0.5) < 0.006 && !fine) q.y = 0.5; // 変化なしの線に吸着
    q.x = round(q.x * 1e4) / 1e4; q.y = round(q.y * 1e4) / 1e4;
    if (q.x != v[i].x || q.y != v[i].y) { v[i] = q; schedule(); }
}

static LRESULT CALLBACK proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    POINT p{ GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
    switch (msg) {
    case WM_ERASEBKGND: return 1;
    case WM_PRINTCLIENT: case WM_PAINT: paint(hwnd, msg, wp, draw); return 0;
    case WM_SIZE: InvalidateRect(hwnd, nullptr, FALSE); return 0;
    case WM_TIMER: if (wp == TIMER_FLUSH) { flush(); return 0; } break;
    case WM_LBUTTONDOWN: case WM_LBUTTONDBLCLK: SetFocus(hwnd); if (g_drag < 0) press(p, (wp & MK_SHIFT) != 0); return 0;
    case WM_KEYDOWN: case WM_SYSKEYDOWN: case WM_SYSCHAR: case WM_KEYUP: if (node_key(msg, wp, lp, false)) return 0; break;
    case WM_MOUSEMOVE: if (g_drag >= 0) drag(p, (wp & MK_CONTROL) != 0, GetKeyState(VK_MENU) < 0); return 0;
    case WM_LBUTTONUP: if (g_drag >= 0) ReleaseCapture(); return 0;
    case WM_CAPTURECHANGED: if (g_drag >= 0) { flush(); if (!live_end()) g_fail = true; g_drag = -1; bool f = g_fail; int k = g_sel; grade_refresh(); g_fail |= f; if (!f && k < (int)g_pts[g_tab].size()) g_sel = k; InvalidateRect(hwnd, nullptr, FALSE); } return 0;
    case WM_RBUTTONDOWN: {
        int i = g_drag < 0 && grade_link().id ? find_point(p) : -1; Pts& v = g_pts[g_tab];
        if (i >= 0 && (int)v.size() > (kind(g_tab) ? 1 : 2)) { v.erase(v.begin() + i); g_sel = -1; g_target = grade_link().id; g_dirty = true; flush(); InvalidateRect(hwnd, nullptr, FALSE); }
        return 0;
    }
    case WM_RBUTTONUP: case WM_CONTEXTMENU: return 0;
    case WM_DESTROY: g_base.reset(); g_wnd = nullptr; return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

void curve_register(HOST_APP_TABLE* host, EDIT_HANDLE* edit, HINSTANCE inst) {
    g_ed = edit; for (int i = 0; i < N; i++) g_pts[i] = curve::neutral(kind(i));
    WNDCLASSEXW wc{ sizeof(wc) }; wc.style = CS_DBLCLKS; wc.lpszClassName = L"ColorGradeCurve"; wc.lpfnWndProc = proc; wc.hInstance = inst; wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    if (!RegisterClassExW(&wc)) return;
    g_wnd = CreateWindowExW(0, wc.lpszClassName, kName, WS_POPUP, 0, 0, 420, 360, nullptr, nullptr, inst, nullptr);
    if (g_wnd) host->register_window_client(kName, g_wnd);
}
