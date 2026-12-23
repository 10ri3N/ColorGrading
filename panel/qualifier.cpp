// クオリファイアー: 映像の上をスポイトでなぞり、その色の部分だけを調整範囲にする。
#include "ui.h"
#include <stdio.h>
#include <atomic>
#include "qual_core.h"
using namespace Gdiplus;
static const wchar_t* const kName = L"クオリファイアー";
static const UINT WM_CHANGED = WM_APP + 1, WM_IMAGE = WM_APP + 2; static const UINT_PTR TIMER_FLUSH = 1, TIMER_IMAGE = 2; static const DWORD kWriteInterval = 40;
static const Color WARN(255, 235, 170, 80);
enum Kind { NONE, TOOL, ENABLE, INVERT, RESET, GRAYVIEW, BWVIEW, MENU, USE, NAME, VALUE, BAR, IMAGE, PAN };
struct Hit { Kind k; int i; RECT rc; };
struct Cell { const char* var; const wchar_t* name; int side; }; // side: 0=そのままの値 1=ぼかしの合計
static const Cell kCell[] = { { "qh", L"中心", 0 }, { "qw", L"幅", 0 }, { "fh0", L"左ぼかし", 1 }, { "fh1", L"右ぼかし", 1 }, { "s0", L"下限", 0 }, { "s1", L"上限", 0 }, { "fs0", L"下ぼかし", 1 }, { "fs1", L"上ぼかし", 1 }, { "l0", L"下限", 0 }, { "l1", L"上限", 0 }, { "fl0", L"下ぼかし", 1 }, { "fl1", L"上ぼかし", 1 },
    { "qkb", L"ブラッククリップ", 0 }, { "qkw", L"ホワイトクリップ", 0 }, { "qcb", L"クリーンブラック", 0 }, { "qcw", L"クリーンホワイト", 0 }, { "qkr", L"ぼかし", 0 }, { "qio", L"内側/外側", 0 } };
static const wchar_t* const kTool[5] = { L"スポイト", L"＋色", L"－色", L"＋ぼかし", L"－ぼかし" };
static const char* const kUse[3] = { "qhn", "qsn", "qln" };

static std::atomic<HWND> g_wnd{ nullptr }; static EDIT_HANDLE* g_ed; static std::atomic<bool> g_posted{ false }, g_imgPosted{ false };
static qk::Vals g_v = qk::defaults(), g_v0; static int64_t g_target = 0; static bool g_dirty = false, g_fail = false; static DWORD g_time = 0;
static int g_tool = 0; static std::vector<Hit> g_hits; static RectF g_view, g_side; static int g_scroll = 0, g_content = 0; static float g_zoom = 1; static PointF g_pan;
static Thumb g_img; static int64_t g_imgFx = 0; static DWORD g_event = 0; static int g_tries = 0;
static struct { Kind k = NONE; int i = 0, part = 0; POINT p{}; double v = 0; qk::Key key; } g_drag; static std::vector<qk::Hsl> g_pts; static std::vector<PointF> g_path;

static void redraw() { InvalidateRect(g_wnd, nullptr, FALSE); }
static bool locked(const char* var) { return grade_link().anim.count(var) > 0; }
static void flush() { KillTimer(g_wnd, TIMER_FLUSH); if (!g_dirty) return; g_dirty = false; g_time = GetTickCount(); g_fail = !grade_set_values(g_target, g_v); }
static void changed() { g_dirty = true; DWORD d = GetTickCount() - g_time; if (d >= kWriteInterval) flush(); else SetTimer(g_wnd, TIMER_FLUSH, kWriteInterval - d, nullptr); redraw(); }
static void commit() { g_target = grade_link().id; g_dirty = true; flush(); bool f = g_fail; grade_refresh(); g_fail = f; redraw(); }

// ---- 映像。このノードに入ってくる映像を、スクリプトから受け取る (lut.cpp)
static bool runs() { const ng::Node* a = grade_graph().get(grade_current()); return a && a->on && !a->mixer() && grade_valid() && !grade_graph().bypass && ng::attached(grade_graph(), a->id); }
static bool wanted() { return g_wnd && IsWindowVisible(g_wnd) && host_editing() && grade_link().id; }
static void ask() { pick_enable(wanted() && g_drag.k == NONE ? grade_link().id : 0); }
static void load_image() { Thumb t; int64_t id = grade_link().id; if (id && thumb_get(pick_key(id), t)) { if (g_imgFx != id || t.at != g_img.at) { g_img = std::move(t); g_imgFx = id; } } }
static void event() { g_event = GetTickCount(); g_tries = 0; ask(); if (g_wnd) SetTimer(g_wnd, TIMER_IMAGE, 250, nullptr); }
static void check() { // しばらくしても届かなければ描画を頼む
    KillTimer(g_wnd, TIMER_IMAGE); if (!wanted() || !runs() || g_drag.k != NONE) return; Thumb t; if (thumb_get(pick_key(grade_link().id), t) && (int)(t.at - g_event) >= -200) return; if (g_tries >= 2) return; g_tries++;
    EDIT_INFO info{}; g_ed->get_edit_info(&info, sizeof(info)); g_ed->rendering_scene_video(info.frame, nullptr, [](void*, int, const void*, int, int, int) {}); SetTimer(g_wnd, TIMER_IMAGE, 600, nullptr);
}
void qualifier_image() { HWND h = g_wnd; if (h && !g_imgPosted.exchange(true)) PostMessageW(h, WM_IMAGE, 0, 0); } // どのスレッドからでも呼べる
void qualifier_changed() {
    if (!g_wnd || g_drag.k != NONE || g_dirty) return; const GradeLink& l = grade_link(); if (l.id != g_target) { g_target = l.id; g_fail = false; g_tries = 0; } g_v = qk::defaults(); for (auto& a : l.q) g_v[a.first] = a.second; load_image(); ask(); SetTimer(g_wnd, TIMER_IMAGE, 250, nullptr); redraw();
}
static RectF image_rect() { if (g_img.w <= 0) return RectF(); float k = std::min(g_view.Width / g_img.w, g_view.Height / g_img.h) * 0.97f * g_zoom, w = g_img.w * k, h = g_img.h * k; return RectF(g_view.X + (g_view.Width - w) / 2 + g_pan.X, g_view.Y + (g_view.Height - h) / 2 + g_pan.Y, w, h); }
static bool pick(PointF p, qk::Hsl& o) { // 周り3x3の平均
    RectF r = image_rect(); if (r.Width <= 0 || !r.Contains(p)) return false; int x = (int)((p.X - r.X) / r.Width * g_img.w), y = (int)((p.Y - r.Y) / r.Height * g_img.h); double c[3]{}; int n = 0;
    for (int j = -1; j <= 1; j++) for (int i = -1; i <= 1; i++) { int a = x + i, b = y + j; if (a < 0 || b < 0 || a >= g_img.w || b >= g_img.h) continue; uint32_t q = g_img.pix[(size_t)b * g_img.w + a]; if (!(q >> 24)) continue; n++; for (int k = 0; k < 3; k++) c[k] += (q >> (16 - 8 * k) & 255) / 255.0; }
    if (!n) return false; o = qk::hsl(c[0] / n, c[1] / n, c[2] / n); return true;
}
static void apply() { // 拾った色を、今のスポイトの種類に応じて範囲へ反映する
    if (g_pts.empty()) return; qk::Key k = qk::load(g_v0); if (g_tool == 0) qk::sample(k, g_pts); if (g_tool == 1) qk::add(k, g_pts); if (g_tool == 2) qk::subtract(k, g_pts); if (g_tool == 3) qk::soften(k, g_pts); if (g_tool == 4) qk::harden(k, g_pts); g_v = g_v0; qk::store(k, g_v); g_v["qon"] = 1; changed();
}

// ---- 値
static double lo(const Cell& c) { return c.side ? 0 : qk::find(c.var)->lo; } static double hi(const Cell& c) { return c.side ? 100 : qk::find(c.var)->hi; } static double def(const Cell& c) { return c.side ? g_v["qs"] : qk::find(c.var)->def; }
static double get(const Cell& c) { return c.side ? std::clamp(g_v["qs"] + g_v[c.var], 0.0, 100.0) : g_v[c.var]; }
static void set(const Cell& c, double v) { if (locked(c.var)) return; v = qk::r1(std::clamp(v, lo(c), hi(c))); std::string k = c.var; if (k == "s0") v = std::min(v, g_v["s1"]); if (k == "s1") v = std::max(v, g_v["s0"]); if (k == "l0") v = std::min(v, g_v["l1"]); if (k == "l1") v = std::max(v, g_v["l0"]); if (k == "qkb") v = std::min(v, g_v["qkw"]); if (k == "qkw") v = std::max(v, g_v["qkb"]); double n = c.side ? qk::r1(v - g_v["qs"]) : v; if (n != g_v[c.var]) { g_v[c.var] = n; changed(); } }
static double span(int c) { return c ? 100 : 360; }

// ---- 描画
static void add_hit(Kind k, int i, RectF r) { g_hits.push_back({ k, i, to_rect(r) }); }
static Color bar_color(int c, double t) { double q[3]; if (c == 0) { for (int i = 0; i < 3; i++) q[i] = std::clamp(2 - fabs(fmod(t * 6 - 2 * i + 9, 6) - 3), 0.0, 1.0) * .9; } else if (c == 1) { double h = g_v["qhn"] != 0 ? g_v["qh"] / 360 : 0; for (int i = 0; i < 3; i++) q[i] = (.8 - .8 * t) + .8 * t * std::clamp(2 - fabs(fmod(h * 6 - 2 * i + 9, 6) - 3), 0.0, 1.0); } else q[0] = q[1] = q[2] = t; return Color(255, (BYTE)(q[0] * 255), (BYTE)(q[1] * 255), (BYTE)(q[2] * 255)); }
static double along(const qk::Key& k, int c, double t) { qk::Key q = k; for (int i = 0; i < 3; i++) q.use[i] = i == c; qk::Hsl a{ { 0, 50, 50 } }; a.v[c] = t * span(c); return qk::weight(q, a); }
static void edges(const qk::Key& k, int c, double* e) { e[0] = k.lo[c] - k.s[c][0]; e[1] = k.lo[c]; e[2] = k.hi[c]; e[3] = k.hi[c] + k.s[c][1]; }
static float bar_x(RectF r, int c, double v) { double t = v / span(c); if (!c) t -= floor(t); return r.X + r.Width * (float)std::clamp(t, 0.0, 1.0); }

static void draw(Graphics& g, int W, int H) {
    const float s = ui_scale(g_ed), row = 20 * s, pad = 4 * s; const GradeLink& l = grade_link(); const bool on = l.id != 0, act = on && g_v["qon"] != 0;
    g.Clear(gray(27)); g.SetSmoothingMode(SmoothingModeAntiAlias); g.SetTextRenderingHint(TextRenderingHintClearTypeGridFit); Font f(L"Yu Gothic UI", 11 * s, FontStyleRegular, UnitPixel); g_hits.clear();
    float x = pad, y = 4 * s; struct B { const wchar_t* t; float w; Kind k; int i; bool a; }; std::vector<B> bs; // 上のボタン。入りきらなければ折り返す
    static const float tw[5] = { 58, 34, 34, 52, 52 }; for (int i = 0; i < 5; i++) bs.push_back({ kTool[i], tw[i], TOOL, i, g_tool == i });
    bs.push_back({ L"有効", 34, ENABLE, 0, act }); bs.push_back({ L"反転", 34, INVERT, 0, g_v["qinv"] != 0 }); bs.push_back({ L"灰色表示", 54, GRAYVIEW, 0, l.view == 2 }); bs.push_back({ L"白黒表示", 54, BWVIEW, 0, l.view == 1 }); bs.push_back({ L"↺", 24, RESET, 0, false }); bs.push_back({ L"…", 24, MENU, 0, false });
    std::vector<std::pair<B, RectF>> top; for (auto& b : bs) { if (b.k == ENABLE) x += 6 * s; if (x + b.w * s > W - pad && x > pad) { x = pad; y += row + 2 * s; } top.push_back({ b, RectF(x, y, b.w * s, row) }); x += (b.w + 2) * s; }
    const float bar = y + row + 4 * s; bool wide = W >= 430 * s; float cw = wide ? std::clamp(W * 0.46f, 210 * s, 330 * s) : (float)W, block = 58 * s; g_content = (int)(3 * block + 20 * s + 3 * row + 8 * s);
    float sh = wide ? H - bar : std::min((float)g_content, (H - bar) * 0.5f); g_scroll = std::clamp(g_scroll, 0, std::max(0, g_content - (int)sh)); g_side = RectF(0, wide ? bar : H - sh, cw, sh); g_view = wide ? RectF(cw, bar, W - cw, H - bar) : RectF(0, bar, (float)W, H - bar - sh);
    if (g_view.Width > 20 && g_view.Height > 20) { // 映像
        SolidBrush bg(gray(17)); g.FillRectangle(&bg, g_view); g.SetClip(g_view); bool have = on && g_img.w > 0 && g_imgFx == l.id;
        if (have) { Bitmap b(g_img.w, g_img.h, g_img.w * 4, PixelFormat32bppARGB, (BYTE*)g_img.pix.data()); ImageAttributes ia; ia.SetWrapMode(WrapModeTileFlipXY); g.SetInterpolationMode(InterpolationModeBilinear); g.DrawImage(&b, image_rect(), 0, 0, (float)g_img.w, (float)g_img.h, UnitPixel, &ia); if (runs()) add_hit(IMAGE, 0, g_view); }
        if (g_drag.k == IMAGE && g_path.size() > 1) { Pen a(Color(200, 0, 0, 0), 3 * s), b(g_tool == 2 || g_tool == 4 ? Color(255, 240, 90, 80) : Color(255, 255, 255, 255), 1.4f * s); g.DrawLines(&a, g_path.data(), (int)g_path.size()); g.DrawLines(&b, g_path.data(), (int)g_path.size()); }
        const wchar_t* m = !l.object ? L"タイムラインでオブジェクトを選択してください" : l.mixer ? L"ミキサーにクオリファイアーはありません。補正ノードを選んでください" : !on ? L"ノードがありません。「＋ノード」で足してください" : g_fail ? L"変更できませんでした（再生中・出力中、または選択が変わっています）" : !runs() ? L"このノードは無効か、つながっていないため、映像がありません" : !have ? L"映像を待っています…" : !act ? L"調整したい色の上をクリックするか、なぞってください" : L"";
        if (*m) { RectF r(g_view.X, g_view.GetBottom() - 20 * s, g_view.Width, 20 * s); SolidBrush b(Color(210, 40, 38, 34)); g.FillRectangle(&b, r); text(g, f, m, r, WARN); } g.ResetClip();
    }
    if (sh > 0) { // 色相・彩度・輝度の範囲
        SolidBrush sb(gray(36)); g.FillRectangle(&sb, g_side); g.SetClip(g_side); float y0 = g_side.Y - g_scroll + 2 * s; static const wchar_t* cn[3] = { L"色相", L"彩度", L"輝度" }; qk::Key key = qk::load(g_v); size_t first = g_hits.size();
        auto cell = [&](int i, RectF r, float nw) { const Cell& c = kCell[i]; bool lk = locked(c.var); RectF rn(r.X, r.Y, nw, r.Height), rv(r.X + nw + 2 * s, r.Y + 1.5f * s, r.Width - nw - 4 * s, r.Height - 3 * s); SolidBrush b(gray(24)); g.FillRectangle(&b, rv); const wchar_t* nm = i < 12 && nw < 44 * s ? (c.side ? (i == 2 ? L"左" : i == 3 ? L"右" : i % 2 ? L"上" : L"下") : i > 3 ? (i % 2 ? L"最大" : L"最小") : c.name) : c.name; text(g, f, nm, rn, gray(on ? 160 : 90), StringAlignmentFar); wchar_t t[32]; swprintf(t, 32, rv.Width < 34 * s && get(c) >= 99.95 ? L"%.0f" : L"%.1f", get(c)); text(g, f, t, rv, !on ? gray(90) : lk ? WARN : gray(fabs(get(c) - def(c)) > 1e-9 ? 245 : 185)); if (on && !lk) { add_hit(NAME, i, rn); add_hit(VALUE, i, rv); } };
        for (int c = 0; c < 3; c++) { // 狭い時の「左 右 下 上」は、ぼかしの幅
            float yy = y0 + block * c; bool u = on && g_v[kUse[c]] != 0; RectF ub(pad, yy + 2 * s, 34 * s, 16 * s), br(pad + 42 * s, yy + 2 * s, cw - 2 * pad - 48 * s, 15 * s); tab(g, f, cn[c], ub, u, on, s); if (on) add_hit(USE, c, ub);
            int n = std::max(8, (int)br.Width); std::vector<PointF> ln; for (int i = 0; i < n; i++) { double t = (i + .5) / n, m = along(key, c, t); Color k = bar_color(c, t); double q = !u ? .3 : .22 + .78 * m; SolidBrush b(Color(255, (BYTE)(k.GetR() * q), (BYTE)(k.GetG() * q), (BYTE)(k.GetB() * q))); g.FillRectangle(&b, br.X + i, br.Y, 1.0f, br.Height); ln.push_back(PointF(br.X + i + .5f, br.GetBottom() - 1 - (br.Height - 2) * (float)m)); }
            if (u) { Pen a(Color(150, 0, 0, 0), 2.5f * s), b(gray(250), 1.2f * s); g.DrawLines(&a, ln.data(), n); g.DrawLines(&b, ln.data(), n); double e[4]; edges(key, c, e); if (c || e[2] - e[1] < 359.9) for (int i = 0; i < 4; i++) { float px = bar_x(br, c, e[i]), k = 3.5f * s, py = br.GetBottom() + 1 * s; SolidBrush h(i == 1 || i == 2 ? gray(235) : gray(135)); PointF t[3] = { { px, py }, { px - k, py + 5 * s }, { px + k, py + 5 * s } }; g.FillPolygon(&h, t, 3); } add_hit(BAR, c, RectF(br.X - 4 * s, br.Y, br.Width + 8 * s, br.Height + 7 * s)); }
            float w4 = (cw - 2 * pad) / 4; for (int i = 0; i < 4; i++) cell(c * 4 + i, RectF(pad + w4 * i, yy + 28 * s, w4, row), w4 < 74 * s ? w4 * .46f : std::min(w4 * .56f, 46 * s));
        }
        float yy = y0 + 3 * block; Pen ln(gray(58), 1); g.DrawLine(&ln, pad, yy, cw - pad, yy); text(g, f, L"マットの仕上げ", RectF(pad, yy + 1 * s, cw - 2 * pad, 18 * s), gray(on ? 200 : 95), StringAlignmentNear); yy += 20 * s;
        float w2 = (cw - 2 * pad) / 2; for (int i = 0; i < 6; i++) cell(12 + i, RectF(pad + w2 * (i % 2), yy + row * (i / 2), w2, row), std::min(w2 * .66f, 92 * s));
        g.ResetClip(); for (size_t i = first; i < g_hits.size(); i++) { auto& h = g_hits[i]; h.rc.top = std::max(h.rc.top, (LONG)g_side.Y); h.rc.bottom = std::min(h.rc.bottom, (LONG)g_side.GetBottom()); }
    }
    SolidBrush hb(gray(44)); g.FillRectangle(&hb, 0.0f, 0.0f, (float)W, bar); for (auto& t : top) { bool en = on || t.first.k == TOOL; tab(g, f, t.first.t, t.second, t.first.a, en, s); if (en) g_hits.insert(g_hits.begin(), { t.first.k, t.first.i, to_rect(t.second) }); }
}

// ---- 操作
static const Hit* hit_test(POINT p) { for (auto& h : g_hits) if (PtInRect(&h.rc, p)) return &h; return nullptr; }
static void begin(Kind k, int i, POINT p) { g_target = grade_link().id; g_v0 = g_v; g_drag = {}; g_drag.k = k; g_drag.i = i; g_drag.p = p; g_drag.key = qk::load(g_v); ask(); SetCapture(g_wnd); if (k != PAN) live_begin(); redraw(); }
static void add_path(POINT a, POINT b) { double d = hypot(b.x - a.x, b.y - a.y); int n = std::max(1, (int)(d / 2)); for (int i = 1; i <= n; i++) { PointF p((float)(a.x + (b.x - a.x) * i / (double)n), (float)(a.y + (b.y - a.y) * i / (double)n)); qk::Hsl c; if (g_pts.size() < 20000 && pick(p, c)) g_pts.push_back(c); } g_path.push_back(PointF((float)b.x, (float)b.y)); }
static void preset(int i) { static const double p[7][6] = { { 0, 50, 20, 100, 0, 100 }, { 60, 40, 20, 100, 0, 100 }, { 120, 70, 15, 100, 0, 100 }, { 180, 50, 15, 100, 0, 100 }, { 225, 70, 15, 100, 0, 100 }, { 300, 60, 15, 100, 0, 100 }, { 22, 30, 15, 70, 15, 95 } }; const double* a = p[i]; g_v["qh"] = a[0]; g_v["qw"] = a[1]; g_v["s0"] = a[2]; g_v["s1"] = a[3]; g_v["l0"] = a[4]; g_v["l1"] = a[5]; g_v["qon"] = g_v["qhn"] = g_v["qsn"] = g_v["qln"] = 1; commit(); }
static void menu(POINT p) {
    if (!grade_link().id) return; HMENU m = CreatePopupMenu(), q = CreatePopupMenu(); static const wchar_t* n[7] = { L"赤", L"黄", L"緑", L"シアン", L"青", L"マゼンタ", L"肌の色" }; for (int i = 0; i < 7; i++) AppendMenuW(q, MF_STRING, 10 + i, n[i]); int v = grade_link().view;
    AppendMenuW(m, MF_POPUP, (UINT_PTR)q, L"色を指定して選ぶ"); AppendMenuW(m, MF_SEPARATOR, 0, nullptr); AppendMenuW(m, MF_STRING | (v == 2 ? MF_CHECKED : 0), 1, L"選択範囲を表示（範囲外を灰色）\tShift+H"); AppendMenuW(m, MF_STRING | (v == 1 ? MF_CHECKED : 0), 2, L"選択範囲を白黒で表示\tAlt+Shift+H"); AppendMenuW(m, MF_SEPARATOR, 0, nullptr); AppendMenuW(m, MF_STRING, 3, L"映像を全体表示"); AppendMenuW(m, MF_STRING, 4, L"クオリファイアーをリセット");
    ClientToScreen(g_wnd, &p); int c = TrackPopupMenu(m, TPM_RETURNCMD | TPM_RIGHTBUTTON, p.x, p.y, 0, g_wnd, nullptr); DestroyMenu(m); if (!grade_link().id) return;
    if (c >= 10) preset(c - 10); if (c == 1) grade_set_view(v == 2 ? 0 : 2); if (c == 2) grade_set_view(v == 1 ? 0 : 1); if (c == 3) { g_zoom = 1; g_pan = PointF(); redraw(); } if (c == 4) { g_v = qk::defaults(); commit(); }
}
static void press(POINT p, bool dbl) {
    const Hit* q = hit_test(p); if (!q) return; Hit h = *q; const GradeLink& l = grade_link();
    switch (h.k) {
    case TOOL: g_tool = h.i; redraw(); return;
    case ENABLE: g_v["qon"] = g_v["qon"] == 0; commit(); return;
    case INVERT: g_v["qinv"] = g_v["qinv"] == 0; commit(); return;
    case USE: g_v[kUse[h.i]] = g_v[kUse[h.i]] == 0; commit(); return;
    case RESET: g_v = qk::defaults(); commit(); return;
    case GRAYVIEW: grade_set_view(l.view == 2 ? 0 : 2); return;
    case BWVIEW: grade_set_view(l.view == 1 ? 0 : 1); return;
    case MENU: menu(p); return;
    case NAME: case VALUE: {
        const Cell& c = kCell[h.i]; if (dbl && h.k == NAME) { g_target = l.id; set(c, def(c)); flush(); grade_refresh(); return; }
        if (dbl) { int64_t id = l.id; int i = h.i; wchar_t t[32]; swprintf(t, 32, L"%.1f", get(c)); edit_text(g_wnd, h.rc, t, ui_scale(g_ed), [=](const std::wstring& x) { wchar_t* e; double v = wcstod(x.c_str(), &e); if (e == x.c_str() || !(fabs(v) < 1e9) || grade_link().id != id) return; g_target = id; set(kCell[i], v); flush(); grade_refresh(); }); return; }
        begin(NAME, h.i, p); g_drag.v = get(c); return; }
    case BAR: { // 近い印をつかむ。範囲の中なら全体を動かす
        double e[4], best = 7 * ui_scale(g_ed); qk::Key k = qk::load(g_v); edges(k, h.i, e); float s = ui_scale(g_ed); RectF r(h.rc.left + 4 * s, 0, h.rc.right - h.rc.left - 8 * s, 0); int part = -1; static const int order[4] = { 1, 2, 0, 3 }; if (h.i || e[2] - e[1] < 359.9) for (int i : order) { double d = fabs(p.x - bar_x(r, h.i, e[i])); if (d < best - .5) { best = d; part = i; } } if (part < 0) part = along(k, h.i, (p.x - r.X) / r.Width) > 0 ? 4 : -1; if (part < 0) return; begin(BAR, h.i, p); g_drag.part = part; g_drag.v = r.Width; return; }
    case IMAGE: g_pts.clear(); g_path.clear(); begin(IMAGE, 0, p); add_path(p, p); apply(); return;
    default: return;
    }
}
static void drag(POINT p) {
    float s = ui_scale(g_ed);
    if (g_drag.k == PAN) { g_pan.X += p.x - g_drag.p.x; g_pan.Y += p.y - g_drag.p.y; g_drag.p = p; redraw(); }
    if (g_drag.k == NAME) { const Cell& c = kCell[g_drag.i]; g_drag.v = std::clamp(g_drag.v + (p.x - g_drag.p.x) * (hi(c) - lo(c)) / (360 * s), lo(c), hi(c)); g_drag.p = p; set(c, g_drag.v); }
    if (g_drag.k == IMAGE) { add_path(g_drag.p, p); g_drag.p = p; apply(); }
    if (g_drag.k == BAR) {
        int c = g_drag.i, part = g_drag.part; double d = (p.x - g_drag.p.x) / std::max(g_drag.v, 1.0) * span(c); qk::Key k = g_drag.key; double cap = 100 * qk::kUnit[c]; if (c) d = part == 4 ? std::clamp(d, -k.lo[c], 100 - k.hi[c]) : d;
        if (part == 0) k.s[c][0] = std::clamp(k.s[c][0] - d, 0.0, cap); if (part == 3) k.s[c][1] = std::clamp(k.s[c][1] + d, 0.0, cap); if (part == 1) k.lo[c] = std::clamp(k.lo[c] + d, c ? 0 : k.hi[c] - 360, k.hi[c]); if (part == 2) k.hi[c] = std::clamp(k.hi[c] + d, k.lo[c], c ? 100 : k.lo[c] + 360); if (part == 4) { k.lo[c] += d; k.hi[c] += d; }
        qk::Vals was = g_v; g_v = g_v0; qk::store(k, g_v); if (g_v != was) changed();
    }
}

static LRESULT CALLBACK proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    POINT p{ GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
    switch (msg) {
    case WM_ERASEBKGND: return 1;
    case WM_PRINTCLIENT: case WM_PAINT: paint(hwnd, msg, wp, draw); return 0;
    case WM_SIZE: redraw(); return 0;
    case WM_SHOWWINDOW: case WM_WINDOWPOSCHANGED: if (!g_posted.exchange(true)) PostMessageW(hwnd, WM_CHANGED, 0, 0); break;
    case WM_CHANGED: g_posted = false; event(); return 0;
    case WM_IMAGE: g_imgPosted = false; if (g_drag.k == NONE) { load_image(); redraw(); } return 0;
    case WM_TIMER: if (wp == TIMER_FLUSH) { flush(); return 0; } if (wp == TIMER_IMAGE) { check(); return 0; } break;
    case WM_LBUTTONDOWN: case WM_LBUTTONDBLCLK: SetFocus(hwnd); if (g_drag.k == NONE) press(p, msg == WM_LBUTTONDBLCLK); return 0;
    case WM_MBUTTONDOWN: if (g_drag.k == NONE && g_view.Contains((float)p.x, (float)p.y)) begin(PAN, 0, p); return 0;
    case WM_MOUSEMOVE: if (g_drag.k != NONE) drag(p); return 0;
    case WM_LBUTTONUP: case WM_MBUTTONUP: if (g_drag.k != NONE) ReleaseCapture(); return 0;
    case WM_CAPTURECHANGED: if (g_drag.k != NONE) { bool pan = g_drag.k == PAN; flush(); bool f = !pan && (!live_end() || g_fail); g_drag.k = NONE; grade_refresh(); g_fail = f; ask(); redraw(); } return 0;
    case WM_SETCURSOR: { POINT q; GetCursorPos(&q); ScreenToClient(hwnd, &q); const Hit* h = hit_test(q); if (h && h->k == IMAGE && LOWORD(lp) == HTCLIENT) { SetCursor(LoadCursorW(nullptr, IDC_CROSS)); return TRUE; } break; }
    case WM_RBUTTONDOWN: SetFocus(hwnd); return 0;
    case WM_RBUTTONUP: if (g_drag.k == NONE) menu(p); return 0;
    case WM_CONTEXTMENU: return 0;
    case WM_MOUSEWHEEL: {
        ScreenToClient(hwnd, &p); if (g_drag.k != NONE) return 0; double n = GET_WHEEL_DELTA_WPARAM(wp) / (double)WHEEL_DELTA; const Hit* h = hit_test(p);
        if (h && (h->k == NAME || h->k == VALUE)) { g_target = grade_link().id; const Cell& c = kCell[h->i]; set(c, get(c) + n * (GET_KEYSTATE_WPARAM(wp) & MK_SHIFT ? 0.1 : 1)); }
        else if (g_view.Contains((float)p.x, (float)p.y)) { float z = std::clamp(g_zoom * powf(1.15f, (float)n), 1.0f, 16.0f), k = z / g_zoom, cx = p.x - g_view.X - g_view.Width / 2, cy = p.y - g_view.Y - g_view.Height / 2; g_pan.X = cx - (cx - g_pan.X) * k; g_pan.Y = cy - (cy - g_pan.Y) * k; g_zoom = z; if (z == 1) g_pan = PointF(); redraw(); }
        else { g_scroll -= (int)(n * 44 * ui_scale(g_ed)); redraw(); } return 0; }
    case WM_KEYDOWN: case WM_SYSKEYDOWN: case WM_SYSCHAR: case WM_KEYUP: if (node_key(msg, wp, lp, false)) return 0; break;
    case WM_TESTPOS: { int k = (int)(wp >> 8), i = (int)(wp & 255); if (lp == 1) { RectF r = image_rect(); return MAKELONG((int)(r.X + r.Width * LOWORD(wp) / 1000), (int)(r.Y + r.Height * HIWORD(wp) / 1000)); } for (auto& h : g_hits) if (h.k == k && h.i == i) return MAKELONG((h.rc.left + h.rc.right) / 2, (h.rc.top + h.rc.bottom) / 2); return 0; } // 部品や映像上の位置 (テスト用)
    case WM_DESTROY: g_wnd = nullptr; pick_enable(0); return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}
void qualifier_register(HOST_APP_TABLE* host, EDIT_HANDLE* edit, HINSTANCE inst) {
    g_ed = edit; WNDCLASSEXW wc{ sizeof(wc) }; wc.style = CS_DBLCLKS; wc.lpszClassName = L"ColorGradeQualifier"; wc.lpfnWndProc = proc; wc.hInstance = inst; wc.hCursor = LoadCursorW(nullptr, IDC_ARROW); if (!RegisterClassExW(&wc)) return;
    HWND h = CreateWindowExW(0, wc.lpszClassName, kName, WS_POPUP, 0, 0, 760, 400, nullptr, nullptr, inst, nullptr); if (!h) return; g_wnd = h; host->register_window_client(kName, h);
    for (EVENT_TYPE e : { EVENT_TYPE::UPDATE_OBJECT, EVENT_TYPE::CHANGE_EDIT_FRAME, EVENT_TYPE::CHANGE_EDIT_SCENE, EVENT_TYPE::CHANGE_EDIT_STATE, EVENT_TYPE::CHANGE_FOCUS_OBJECT })
        host->register_event_listener(e, nullptr, [](void*) { HWND h = g_wnd; if (h && !g_posted.exchange(true)) PostMessageW(h, WM_CHANGED, 0, 0); });
}
