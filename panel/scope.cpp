// カラースコープ: 現在のフレームをAviUtl2に描画させて集計し、波形・パレード・ベクトルスコープ・ヒストグラムを表示する
#include "ui.h"
#include <stdio.h>
#include <atomic>
#include <mutex>
#include <string>
#include "scope_core.h"
using namespace Gdiplus;
using scope::Bins;

static const wchar_t* const kName = L"カラースコープ";
static const UINT WM_CHANGED = WM_APP + 1, WM_DATA = WM_APP + 2;
static const UINT_PTR TIMER_RETRY = 1;
static const DWORD kInterval = 60, kLost = 3000; // 更新の最短間隔、応答なしとみなす時間(ms)
enum { WAVE, PARADE, VECTOR, HIST, MODES };
static const wchar_t* const kMode[MODES] = { L"波形", L"パレード", L"ベクトル", L"ヒストグラム" };

static std::atomic<HWND> g_wnd{ nullptr };
static EDIT_HANDLE* g_ed;
static std::atomic<bool> g_changed{ false };
static bool g_busy = false, g_dirty = true, g_has = false;
static DWORD g_start = 0;
static std::mutex g_lock;       // g_back を保護 (集計は別スレッド)
static Bins g_back, g_front;
static unsigned g_mode = 1 << PARADE | 1 << VECTOR;
static double g_gain = 1;
static std::vector<uint32_t> g_pix[6]; // 波形, R, G, B, ベクトル
static RECT g_btn[MODES];
static std::wstring g_ini;

static void retry(DWORD ms) { SetTimer(g_wnd, TIMER_RETRY, std::max<DWORD>(ms, 10), nullptr); }

static void request() {
    HWND h = g_wnd;
    if (!g_dirty || !h || !IsWindowVisible(h) || !g_mode) return; // 見えていない間は描画させない
    if (!host_editing()) return; // 再生・出力中は負荷をかけない
    DWORD t = GetTickCount() - g_start;
    if (g_busy && t < kLost) return retry(kLost - t);
    const DWORD gap = live_on() ? 150 : kInterval; if (!g_busy && t < gap) return retry(gap - t); // ドラッグ中は、プレビューの描画を優先する
    EDIT_INFO info{}; g_ed->get_edit_info(&info, sizeof(info));
    g_start = GetTickCount(); g_dirty = false; g_busy = true;
    bool ok = g_ed->rendering_scene_video(info.frame, nullptr, [](void*, int, const void* buf, int w, int hh, int pitch) {
        HWND h = g_wnd; if (!h) return;
        { std::lock_guard<std::mutex> l(g_lock); scope::accumulate(g_back, buf, w, hh, pitch); }
        PostMessageW(h, WM_DATA, 0, 0);
    });
    if (!ok) { g_busy = false; g_dirty = true; retry(500); }
}

static void build() {
    if (!g_has) return;
    if (g_mode & 1 << WAVE) scope::wave_image(g_front, -1, g_gain, g_pix[0]);
    if (g_mode & 1 << PARADE) for (int c = 0; c < 3; c++) scope::wave_image(g_front, c, g_gain, g_pix[1 + c]);
    if (g_mode & 1 << VECTOR) scope::vector_image(g_front, g_gain, g_pix[4]);
}

static void blit(Graphics& g, std::vector<uint32_t>& p, int w, int h, RectF r) {
    if (p.empty()) return;
    Bitmap b(w, h, w * 4, PixelFormat32bppRGB, (BYTE*)p.data());
    ImageAttributes ia; ia.SetWrapMode(WrapModeTileFlipXY); // 端がにじまないように
    g.SetInterpolationMode(InterpolationModeHighQualityBilinear); g.SetPixelOffsetMode(PixelOffsetModeHalf);
    g.DrawImage(&b, r, 0, 0, (float)w, (float)h, UnitPixel, &ia); g.SetPixelOffsetMode(PixelOffsetModeDefault);
}

static void draw_mode(Graphics& g, int m, RectF r, float s) {
    Font f(L"Yu Gothic UI", 10 * s, FontStyleRegular, UnitPixel);
    Pen line(Color(70, 255, 255, 255), 1); 
    if (m == VECTOR) {
        float d = std::min(r.Width, r.Height) - 4 * s; if (d < 20) return;
        RectF q(r.X + (r.Width - d) / 2, r.Y + (r.Height - d) / 2, d, d); blit(g, g_pix[4], scope::VEC, scope::VEC, q);
        float cx = q.X + d / 2, cy = q.Y + d / 2; g.DrawEllipse(&line, q); g.DrawLine(&line, cx, q.Y, cx, q.GetBottom()); g.DrawLine(&line, q.X, cy, q.GetRight(), cy);
        static const wchar_t* n[6] = { L"R", L"Y", L"G", L"C", L"B", L"M" }; static const int c[6][3] = { {1,0,0},{1,1,0},{0,1,0},{0,1,1},{0,0,1},{1,0,1} };
        for (int i = 0; i < 6; i++) { // 75%カラーバーの位置
            double x, y; scope::chroma(c[i][0] * .75, c[i][1] * .75, c[i][2] * .75, x, y); float px = cx + (float)x * d, py = cy - (float)y * d, k = 4 * s;
            Color col(255, (BYTE)(90 + 150 * c[i][0]), (BYTE)(90 + 150 * c[i][1]), (BYTE)(90 + 150 * c[i][2])); Pen p(col, 1);
            g.DrawRectangle(&p, px - k, py - k, 2 * k, 2 * k); text(g, f, n[i], RectF(px + k, py - 7 * s, 12 * s, 14 * s), col);
        }
        double a = 123 * 3.14159265 / 180; Pen skin(Color(150, 255, 200, 150), 1); g.DrawLine(&skin, cx, cy, cx + (float)cos(a) * d / 2, cy - (float)sin(a) * d / 2); // 肌色の目安
        return;
    }
    float lw = 30 * s; RectF q(r.X + lw, r.Y + 7 * s, r.Width - lw - 4 * s, r.Height - 14 * s); if (q.Width < 10 || q.Height < 10) return;
    SolidBrush bg(Color(255, 5, 5, 5)); g.FillRectangle(&bg, q);
    if (m == HIST) {
        if (!g_has) return;
        double mx = 1; for (auto& c : g_front.hist) for (int i = 2; i < 254; i++) mx = std::max(mx, (double)c[i]); // 白飛び・黒つぶれの山で縮まないよう端を除く
        static const Color fc[3] = { Color(110, 255, 60, 60), Color(110, 60, 230, 60), Color(110, 80, 120, 255) }, lc[3] = { Color(255, 255, 110, 110), Color(255, 110, 230, 110), Color(255, 120, 160, 255) };
        for (int c = 0; c < 3; c++) {
            PointF p[scope::LEVELS + 2]; for (int i = 0; i < 256; i++) p[i] = PointF(q.X + q.Width * i / 255, q.GetBottom() - q.Height * (float)std::min(1.0, sqrt(g_front.hist[c][i] / mx * std::max(g_gain, 0.05))));
            p[256] = PointF(q.GetRight(), q.GetBottom()); p[257] = PointF(q.X, q.GetBottom());
            SolidBrush b(fc[c]); Pen l(lc[c], 1); g.FillPolygon(&b, p, 258); g.DrawLines(&l, p, 256);
        }
        for (int i = 0; i <= 4; i++) { float x = q.X + q.Width * i / 4; g.DrawLine(&line, x, q.Y, x, q.GetBottom()); }
        return;
    }
    if (m == WAVE) blit(g, g_pix[0], scope::COLS, scope::LEVELS, q);
    else { float gap = 5 * s, w = (q.Width - 2 * gap) / 3; for (int c = 0; c < 3; c++) blit(g, g_pix[1 + c], scope::COLS, scope::LEVELS, RectF(q.X + (w + gap) * c, q.Y, w, q.Height)); }
    // 目盛りは10bitの値 (0～1023) と金色の線
    const Color gold(255, 196, 158, 48); Pen gl(Color(150, 150, 118, 34), 1), tick(Color(200, 150, 118, 34), 1); int step = q.Height < 70 * s ? 4 : q.Height < 130 * s ? 2 : 1; g.SetSmoothingMode(SmoothingModeNone);
    float gap = m == PARADE ? 5 * s : 0; int panes = m == PARADE ? 3 : 1; float pw = (q.Width - gap * (panes - 1)) / panes;
    for (int i = 0; i <= 8; i++) {
        int v = std::min(i * 128, 1023); float y = q.GetBottom() - q.Height * v / 1023;
        if (i % step == 0) { for (int k = 0; k < panes; k++) g.DrawLine(&gl, q.X + (pw + gap) * k, y, q.X + (pw + gap) * k + pw, y); wchar_t t[8]; swprintf(t, 8, L"%d", v); text(g, f, t, RectF(r.X, y - 7 * s, lw - 3 * s, 14 * s), gold, StringAlignmentFar); }
        if (i < 8 && step == 1) for (int k = 1; k < 4; k++) { float z = y - q.Height * 32 * k / 1023; g.DrawLine(&tick, q.X, z, q.X + (k == 2 ? 5 : 3) * s, z); }
    }
    g.SetSmoothingMode(SmoothingModeAntiAlias);
}

static void draw(Graphics& g, int W, int H) {
    const float s = ui_scale(g_ed), top = 26 * s, pad = 4 * s;
    g.Clear(gray(26)); g.SetSmoothingMode(SmoothingModeAntiAlias); g.SetTextRenderingHint(TextRenderingHintClearTypeGridFit);
    Font f(L"Yu Gothic UI", 11 * s, FontStyleRegular, UnitPixel);
    float x = pad, bw = std::min(66 * s, (W - pad) / MODES - 2 * s); int n = 0;
    for (int m = 0; m < MODES; m++) {
        bool on = g_mode >> m & 1; n += on; RectF r(x, 3 * s, bw, top - 6 * s); 
        tab(g, f, kMode[m], r, on, true, s); g_btn[m] = { (LONG)r.X, 0, (LONG)r.GetRight(), (LONG)top }; x += bw + 2 * s;
    }
    if (g_gain != 1) { wchar_t t[32]; swprintf(t, 32, L"明るさ %.2f", g_gain); text(g, f, t, RectF(x + pad, 0, 90 * s, top), gray(150), StringAlignmentNear); }
    RectF a(0, top, (float)W, H - top); if (a.Height < 20) return;
    if (!n || !g_has) { text(g, f, n ? L"映像を待っています" : L"上のボタンで表示するスコープを選んでください", a, gray(130)); return; }
    // 1つ1つが 3:2 に近くなる列数を選ぶ
    int bc = 1; double be = 1e9; for (int c = 1; c <= n; c++) { int rows = (n + c - 1) / c; double e = fabs(log((a.Width / c) / (a.Height / rows) / 1.5)) + (c * rows - n) * 0.4; if (e < be) { be = e; bc = c; } }
    int rows = (n + bc - 1) / bc, i = 0;
    for (int m = 0; m < MODES; m++) if (g_mode >> m & 1) {
        RectF r(a.X + a.Width * (i % bc) / bc, a.Y + a.Height * (i / bc) / rows, a.Width / bc, a.Height / rows); i++;
        g.SetClip(r); draw_mode(g, m, r, s); g.ResetClip();
    }
}

static void save() {
    wchar_t t[32]; swprintf(t, 32, L"%u", g_mode); WritePrivateProfileStringW(L"Scope", L"mode", t, g_ini.c_str());
    swprintf(t, 32, L"%.3f", g_gain); WritePrivateProfileStringW(L"Scope", L"gain", t, g_ini.c_str());
}

static LRESULT CALLBACK proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_ERASEBKGND: return 1;
    case WM_PRINTCLIENT: case WM_PAINT: paint(hwnd, msg, wp, draw); request(); return 0; // 表示された時もここで更新が始まる
    case WM_SIZE: InvalidateRect(hwnd, nullptr, FALSE); return 0;
    case WM_CHANGED: g_changed = false; g_dirty = true; request(); return 0;
    case WM_TIMER: if (wp == TIMER_RETRY) { KillTimer(hwnd, TIMER_RETRY); request(); return 0; } break;
    case WM_DATA:
        { std::lock_guard<std::mutex> l(g_lock); std::swap(g_back, g_front); }
        if (g_front.wave.empty()) return 0;
        g_busy = false; g_has = true; build(); InvalidateRect(hwnd, nullptr, FALSE); request(); return 0;
    case WM_LBUTTONDOWN: case WM_LBUTTONDBLCLK: {
        POINT p{ GET_X_LPARAM(lp), GET_Y_LPARAM(lp) }; bool hit = false;
        for (int m = 0; m < MODES; m++) if (PtInRect(&g_btn[m], p)) { g_mode ^= 1u << m; hit = true; }
        if (!hit && msg == WM_LBUTTONDBLCLK) { g_gain = 1; hit = true; }
        if (hit) { build(); save(); InvalidateRect(hwnd, nullptr, FALSE); }
        return 0;
    }
    case WM_MOUSEWHEEL: g_gain = std::clamp(g_gain * pow(1.2, GET_WHEEL_DELTA_WPARAM(wp) / (double)WHEEL_DELTA), 0.1, 20.0); if (fabs(g_gain - 1) < 0.02) g_gain = 1;
        build(); save(); InvalidateRect(hwnd, nullptr, FALSE); return 0;
    case WM_DESTROY: g_wnd = nullptr; return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

void scope_register(HOST_APP_TABLE* host, EDIT_HANDLE* edit, HINSTANCE inst) {
    g_ed = edit; g_start = GetTickCount() - kLost;
    wchar_t path[1024]; DWORD n = GetModuleFileNameW(inst, path, 1024); g_ini.assign(path, n); g_ini = g_ini.substr(0, g_ini.rfind(L'.')) + L".ini";
    g_mode = GetPrivateProfileIntW(L"Scope", L"mode", g_mode, g_ini.c_str()) & ((1 << MODES) - 1);
    wchar_t t[32]; GetPrivateProfileStringW(L"Scope", L"gain", L"1", t, 32, g_ini.c_str()); g_gain = std::clamp(_wtof(t), 0.1, 20.0);
    WNDCLASSEXW wc{ sizeof(wc) }; wc.style = CS_DBLCLKS; wc.lpszClassName = L"ColorGradeScope"; wc.lpfnWndProc = proc; wc.hInstance = inst; wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    if (!RegisterClassExW(&wc)) return;
    HWND h = CreateWindowExW(0, wc.lpszClassName, kName, WS_POPUP, 0, 0, 640, 300, nullptr, nullptr, inst, nullptr); if (!h) return;
    g_wnd = h; host->register_window_client(kName, h);
    for (EVENT_TYPE e : { EVENT_TYPE::UPDATE_OBJECT, EVENT_TYPE::CHANGE_EDIT_FRAME, EVENT_TYPE::CHANGE_EDIT_SCENE, EVENT_TYPE::CHANGE_EDIT_STATE })
        host->register_event_listener(e, nullptr, [](void*) { HWND h = g_wnd; if (h && !g_changed.exchange(true)) PostMessageW(h, WM_CHANGED, 0, 0); });
}
