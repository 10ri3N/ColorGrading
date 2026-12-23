// パワーウィンドウ: 選択中のノードの調整範囲を、映像の上で図形を動かして決める。
#include "ui.h"
#include <stdio.h>
#include <atomic>
#include <mutex>
#include <map>
#include "window_core.h"
using namespace Gdiplus;
using pw::V; using pw::Win; using pw::Xf;
static const wchar_t* const kName = L"パワーウィンドウ";
static const char kTypes[] = "lcpbg";
static const wchar_t* type_name(char t) { return t == 'l' ? L"四角" : t == 'c' ? L"円" : t == 'p' ? L"多角形" : t == 'b' ? L"カーブ" : L"グラデーション"; }
static const UINT WM_CHANGED = WM_APP + 1, WM_DATA = WM_APP + 2, WM_TRACK = WM_APP + 3;
static const UINT_PTR TIMER_FLUSH = 1, TIMER_IMAGE = 2, TIMER_TRACK = 3;
static const DWORD kWriteInterval = 40, kInterval = 60, kLost = 3000;
static const Color BLUE(255, 90, 150, 255), GREEN(255, 90, 215, 110), MAGENTA(255, 235, 80, 220), WARN(255, 235, 170, 80);

// 部品: 画面のボタンと、映像の上の操作点
enum Kind { NONE, ADD, VIEW, OUTLINE, MENU, ROW, ICON, INVERT, MASK, NAME, VALUE, EFFECT, TRACK, TOPT, TMENU, TBAR, CORNER = 20, SIDE, ROTATE, SOFT, POINT_, EDGE, HIN, HOUT, CENTER, MOVE, PAN };
struct Hit { Kind k; int i; RECT rc; };
struct Handle { Kind k; int i; V p; };
struct Param { const wchar_t* name; double lo, hi, def; };

static std::atomic<HWND> g_wnd{ nullptr }; static EDIT_HANDLE* g_ed;
static std::vector<Win> g_win; static pw::Motion g_mo; static int g_sel = 0; static int64_t g_target = 0; static std::string g_text;
static bool g_dirty = false, g_fail = false, g_outline = true; static DWORD g_time = 0; static Win g_copy; static bool g_hasCopy = false;
static std::vector<Hit> g_hits; static RectF g_view; static int g_scroll = 0, g_content = 0; static RectF g_side;
static float g_zoom = 1; static PointF g_pan;
static struct { Kind k = NONE; int i = 0; V m0, last, off; Win w0, e0; double v = 0; POINT p{}; bool ctrl = false, alt = false, moved = false; } g_drag;
// 映像
static std::mutex g_lock; static std::vector<uint32_t> g_back, g_img; static int g_bw, g_bh, g_bW, g_bH, g_iw = 0, g_ih = 0, g_iW = 0, g_iH = 0; // 縮小後と元の大きさ
static std::atomic<bool> g_posted{ false }; static bool g_need = true, g_busy = false; static DWORD g_start = 0; static int64_t g_imgObj = 0;

static Win* cur() { return g_sel >= 0 && g_sel < (int)g_win.size() ? &g_win[g_sel] : nullptr; }
static void redraw() { InvalidateRect(g_wnd, nullptr, FALSE); }
static void frame_size(double& W, double& H) { int w, h; if (effect_size(grade_link().id, w, h) || (w = g_iW, h = g_iH, w > 0)) { W = w; H = h; } else { EDIT_INFO i{}; if (host_ready()) g_ed->get_edit_info(&i, sizeof(i)); W = i.width > 0 ? i.width : 1920; H = i.height > 0 ? i.height : 1080; } }
static double unit() { double W, H; frame_size(W, H); double iw = g_iW ? g_iW : W, ih = g_iH ? g_iH : H; return std::min(g_view.Width / iw, g_view.Height / ih) * 0.92 * g_zoom * H; } // 画像の高さ1が画面で何ピクセルか
static PointF scr(V p) { double k = unit(); return PointF((float)(g_view.X + g_view.Width / 2 + g_pan.X + p.x * k), (float)(g_view.Y + g_view.Height / 2 + g_pan.Y + p.y * k)); }
static V img(POINT p) { double k = std::max(unit(), 1e-6); return { (p.x - g_view.X - g_view.Width / 2 - g_pan.X) / k, (p.y - g_view.Y - g_view.Height / 2 - g_pan.Y) / k }; }
// 自動追跡。図形は g_win の元の形に追跡の動きを足して見せる (seen)。編集は見た目の形に対して行い、put で元の形か追跡結果へ戻す
static bool g_frameMode = false, g_tzoom = true, g_trot = true; static std::wstring g_note;
struct Shot { tk::Image im; std::vector<uint32_t> pix; int w = 0, h = 0; };
static struct { bool on = false, both = false, started = false; int dir = 1, f = 0, f0 = 0, want = 0, asked = 0, sel = 0, k = 2; int64_t id = 0; DWORD at = 0; Win before; tk::Sim t0; tk::Tracker t; } g_job; static std::atomic<int> g_serial{ 0 }, g_jobK{ 2 }; static std::map<int, Shot> g_shots;
static int shown_frame() { return g_job.on ? g_job.f : grade_link().frame; }
static double shift(const Win& w) { const GradeLink& l = grade_link(); return -l.start + (w.tk.empty() || l.speed == 0 ? 0 : (l.pos - w.tk.pos) * l.fps * 100 / l.speed); }
static int stored(const Win& w, int f) { return (int)floor(f + shift(w) + 0.5); } // タイムラインのコマ → 追跡結果のコマ
static tk::Sim sim(const Win& w) { return w.tk.empty() ? tk::Sim() : w.tk.at(stored(w, shown_frame())); }
static Win seen(const Win& w) { double W, H; frame_size(W, H); return pw::moved(w, sim(w), g_mo, W, H); }
static void clamp_all(Win& w);
static void put(Win& w, const Win& e, const Win& n) { double W, H; frame_size(W, H); tk::Sim t = sim(w); if (w.tk.empty()) w.tk.pos = grade_link().pos; pw::edit(w, e, n, t, g_mo, W, H, g_frameMode, stored(w, shown_frame())); clamp_all(w); }
static Xf xf(const Win& w) { double W, H; frame_size(W, H); return Xf(w, g_mo, W, H); }

// ---- 読み書き
static void flush() {
    KillTimer(g_wnd, TIMER_FLUSH); if (!g_dirty) return; g_dirty = false; g_time = GetTickCount(); std::string s = pw::format(g_win); g_fail = !grade_set_window(g_target, s); if (!g_fail) g_text = s;
}
static void changed() { g_dirty = true; DWORD d = GetTickCount() - g_time; if (d >= kWriteInterval) flush(); else SetTimer(g_wnd, TIMER_FLUSH, kWriteInterval - d, nullptr); redraw(); }
static void commit() { g_dirty = true; flush(); bool f = g_fail; if (f) { g_text = grade_link().win; g_win = pw::parse(g_text); } redraw(); }
void window_changed() {
    if (g_job.on) { const GradeLink& l = grade_link(); if (l.id == g_job.id && l.win == g_text) return; g_job.on = false; g_serial++; KillTimer(g_wnd, TIMER_TRACK); g_text = "?"; g_need = true; g_note = L"選択や設定が変わったため、追跡をやめました"; }
    if (!g_wnd || g_drag.k != NONE || g_dirty) return; const GradeLink& l = grade_link(); if (l.id != g_target) { g_target = l.id; g_sel = 0; g_fail = false; g_text.clear(); g_win.clear(); }
    if (l.win != g_text) { g_text = l.win; g_win = pw::parse(l.win); } g_sel = std::clamp(g_sel, 0, std::max(0, (int)g_win.size() - 1)); g_mo = { l.move[0], l.move[1], l.move[2], l.move[3] }; redraw();
}
void window_new(char t) {
    if (!g_wnd || g_job.on || !grade_link().id || (int)g_win.size() >= pw::MAXWIN) return; g_target = grade_link().id; Win w = pw::make(t); g_win.push_back(w); g_sel = (int)g_win.size() - 1; commit();
}

// ---- 映像の取得 (スコープと同じく、見えている時だけ)
static void retry(DWORD ms) { SetTimer(g_wnd, TIMER_IMAGE, std::max<DWORD>(ms, 10), nullptr); }
static void receive(void*, int, const void* buf, int w, int h, int pitch) { // 別スレッドで呼ばれる
    HWND wnd = g_wnd; if (!wnd) return;
    if (buf && w > 0 && h > 0) {
        int k = std::max(1, (std::max(w, h) + 1279) / 1280), bw = std::max(1, w / k), bh = std::max(1, h / k), kx = std::min(k, w), ky = std::min(k, h); std::lock_guard<std::mutex> l(g_lock); g_back.resize((size_t)bw * bh);
        for (int y = 0; y < bh; y++) for (int x = 0; x < bw; x++) { unsigned c[3]{}, n = 0; for (int j = 0; j < ky; j++) { const uint8_t* q = (const uint8_t*)buf + (size_t)(y * k + j) * pitch + (size_t)x * k * 4; for (int i = 0; i < kx; i++, q += 4) { n++; for (int m = 0; m < 3; m++) c[m] += (q[m] * q[3] + 34 * (255 - q[3])) / 255; } } g_back[(size_t)y * bw + x] = (c[0] / n) << 16 | (c[1] / n) << 8 | c[2] / n; }
        g_bw = bw; g_bh = bh; g_bW = w; g_bH = h;
    }
    PostMessageW(wnd, WM_DATA, 0, 0);
}
static void request() {
    HWND h = g_wnd; if (g_job.on || !g_need || !h || !IsWindowVisible(h) || !grade_object()) return; if (!host_editing()) return;
    DWORD t = GetTickCount() - g_start; if (g_busy && t < kLost) return retry(kLost - t); if (!g_busy && t < kInterval) return retry(kInterval - t);
    EDIT_INFO info{}; g_ed->get_edit_info(&info, sizeof(info)); g_start = GetTickCount(); g_need = false; g_busy = true; struct P { int frame; bool ok; } p{ info.frame, false };
    g_ed->call_read_section_param(&p, [](void* q, EDIT_SECTION* e) { P& p = *(P*)q; if (OBJECT_HANDLE o = e->get_focus_object()) p.ok = g_ed->rendering_object_video(o, p.frame, false, nullptr, receive); }); // 効果をかける前の映像。効果込み(true)は、スクリプトが obj.copybuffer を使うとAviUtl2(2.1.23)の中で例外になる
    if (!p.ok) { int w, hh; if (effect_size(grade_link().id, w, hh) && w == info.width && hh == info.height) p.ok = g_ed->rendering_scene_video(info.frame, nullptr, receive); } // フィルタオブジェクトは画面全体が対象
    if (!p.ok) g_busy = false; // 再生位置がオブジェクトの外など。次の変化を待つ
}

// ---- 自動追跡の進行。1コマずつ映像を求め、届いた順に動きを計算する
static void track_receive(void* q, int f, const void* buf, int w, int h, int pitch) { // 別スレッドで呼ばれる
    int serial = (int)(intptr_t)q; if (serial != g_serial) return; Shot s;
    if (buf && w > 0 && h > 0) {
        int k = g_jobK, bw = std::max(1, w / k), bh = std::max(1, h / k); s.w = w; s.h = h; s.im.w = bw; s.im.h = bh; s.im.p.resize((size_t)bw * bh); s.pix.resize((size_t)bw * bh); int kx = std::min(k, w), ky = std::min(k, h), n = kx * ky;
        for (int y = 0; y < bh; y++) for (int x = 0; x < bw; x++) { unsigned c[3]{}; for (int j = 0; j < ky; j++) { const uint8_t* p = (const uint8_t*)buf + (size_t)(y * k + j) * pitch + (size_t)x * k * 4; for (int i = 0; i < kx; i++, p += 4) for (int m = 0; m < 3; m++) c[m] += p[3] == 255 ? p[m] : (p[m] * p[3] + 34 * (255 - p[3])) / 255; } size_t o = (size_t)y * bw + x; s.im.p[o] = (c[0] * .2126f + c[1] * .7152f + c[2] * .0722f) / (255.f * n); s.pix[o] = (c[0] / n) << 16 | (c[1] / n) << 8 | c[2] / n; }
    }
    { std::lock_guard<std::mutex> l(g_lock); if (serial != g_serial) return; g_shots[f] = std::move(s); } if (HWND wnd = g_wnd) PostMessageW(wnd, WM_TRACK, 0, 0);
}
static bool track_render(int f) {
    struct P { int f; bool ok; } p{ f, false }; g_ed->call_read_section_param(&p, [](void* q, EDIT_SECTION* e) { P& p = *(P*)q; if (OBJECT_HANDLE o = e->get_focus_object()) p.ok = g_ed->rendering_object_video(o, p.f, false, (void*)(intptr_t)(int)g_serial, track_receive); });
    if (!p.ok) { EDIT_INFO i{}; g_ed->get_edit_info(&i, sizeof(i)); int w, h; if (effect_size(grade_link().id, w, h) && w == i.width && h == i.height) p.ok = g_ed->rendering_scene_video(f, (void*)(intptr_t)(int)g_serial, track_receive); } return p.ok;
}
static void seek(int f) { g_ed->call_edit_section_param(&f, [](void* q, EDIT_SECTION* e) { EDIT_INFO i{}; g_ed->get_edit_info(&i, sizeof(i)); e->set_cursor_layer_frame(i.layer, *(int*)q); }); }
static void track_clear() { g_serial++; std::lock_guard<std::mutex> l(g_lock); g_shots.clear(); }
static void track_end(const wchar_t* note, bool write, bool lost = false) {
    if (!g_job.on) return; g_job.on = false; track_clear(); KillTimer(g_wnd, TIMER_TRACK); g_need = true; int at = g_job.both && !lost ? g_job.f0 : g_job.f; bool ok = true;
    if (write) { g_target = g_job.id; commit(); ok = !g_fail; } else if (g_job.sel < (int)g_win.size()) g_win[g_job.sel] = g_job.before;
    g_note = ok ? note : L""; if (ok && write) { if (lost) g_frameMode = true; seek(at); } bool f = g_fail; grade_refresh(); g_fail = f; redraw(); request();
}
static bool track_ask() { while (g_job.asked < 3) { int f = g_job.want + g_job.dir * g_job.asked; if (f < grade_link().start || f > grade_link().end) break; if (!track_render(f)) return false; g_job.asked++; } return true; }
static void track_begin(int dir) { track_clear(); g_job.dir = dir; g_job.f = g_job.want = g_job.f0; g_job.asked = 0; g_job.started = false; g_job.at = GetTickCount(); if (!track_ask()) track_end(L"このオブジェクトの映像を取得できないため、追跡できません", dir < 0 && g_job.both); }
static void track_start(int dir, bool both) {
    Win* w = cur(); const GradeLink& l = grade_link(); g_note.clear(); if (g_job.on || g_drag.k != NONE || !w || !l.id) return; flush(); if (!pw::usable(*w)) { g_note = L"有効な図形を選んでから追跡してください"; redraw(); return; }
    if (!host_editing()) { g_note = L"再生や出力を止めてから追跡してください"; redraw(); return; } if (l.frame < l.start || l.frame > l.end) { g_note = L"再生位置を、このオブジェクトの上に移してください"; redraw(); return; }
    if (l.end - l.start >= tk::MAXFRAMES) { g_note = L"オブジェクトが長すぎます。分割してから追跡してください"; redraw(); return; } if (both && l.frame == l.end) { both = false; dir = -1; } if (both && l.frame == l.start) both = false; if (dir > 0 ? l.frame == l.end : l.frame == l.start) { g_note = L"この先にコマがありません"; redraw(); return; }
    double W, H; frame_size(W, H); Win e = seen(*w); e.inv = false; e.op = 100; int n = 0; for (int y = 0; y < 90; y++) for (int x = 0; x < 160; x++) n += pw::mask(e, g_mo, W, H, { ((x + .5) / 160 - .5) * W / H, (y + .5) / 90 - .5 }) > .5; double side = sqrt(n * W * H / 14400.0); int k = std::max(1, (int)ceil(std::max(W, H) / 960)); while (k > 1 && side / k < 110) k = (k + 1) / 2 < k ? (k + 1) / 2 : k - 1; // 小さい図形は細かい映像で調べる
    g_job.t0 = sim(*w); g_job.before = *w; g_job.f = l.frame; g_job.on = true; g_job.both = both; g_job.sel = g_sel; g_job.id = l.id; g_jobK = g_job.k = k; g_job.f0 = l.frame; if (w->tk.empty()) w->tk.pos = l.pos; g_job.t.zoom = g_tzoom; g_job.t.rot = g_trot; SetTimer(g_wnd, TIMER_TRACK, 500, nullptr); track_begin(dir); redraw();
}
static void track_step() { // 届いたコマを1つ処理する
    if (!g_job.on) return; Shot s; bool more; { std::lock_guard<std::mutex> l(g_lock); auto i = g_shots.find(g_job.want); if (i == g_shots.end()) return; s = std::move(i->second); g_shots.erase(i); more = g_shots.count(g_job.want + g_job.dir) > 0; }
    g_job.at = GetTickCount(); if (s.im.p.empty()) return track_end(L"映像を取得できなかったため、途中で止めました", g_job.started); Win& w = g_win[g_job.sel]; double W, H; frame_size(W, H); const double k = g_job.k / H; const int f = g_job.want;
    if (!g_job.started) {
        g_job.f = f; Win e = seen(w); e.inv = false; e.op = 100; const int bw = s.im.w, bh = s.im.h; auto in = std::make_shared<std::vector<uint8_t>>((size_t)bw * bh); for (int y = 0; y < bh; y += 2) for (int x = 0; x < bw; x += 2) { uint8_t v = e.t == 'g' || pw::mask(e, g_mo, W, H, { (x - (bw - 1) / 2.0) * k, (y - (bh - 1) / 2.0) * k }) > .5; for (int j = y; j < std::min(y + 2, bh); j++) for (int i = x; i < std::min(x + 2, bw); i++) (*in)[(size_t)j * bw + i] = v; }
        if (!g_job.t.begin(s.im, [in, bw, bh](double x, double y) { int i = (int)lround(x + (bw - 1) / 2.0), j = (int)lround(y + (bh - 1) / 2.0); return i >= 0 && j >= 0 && i < bw && j < bh && (*in)[(size_t)j * bw + i]; })) return track_end(L"図形の中に、目印になる模様が見つかりません", g_job.both && g_job.dir < 0);
        int q = stored(w, f); if (w.tk.empty()) w.tk.pos = grade_link().pos; if (g_job.dir > 0) tk::cut_after(w.tk, q); else tk::cut_before(w.tk, q); if (w.tk.empty()) w.tk.pos = grade_link().pos; q = w.tk.empty() ? f - grade_link().start : stored(w, f); tk::cover(w.tk, q); w.tk.v[(size_t)(q - w.tk.start)] = g_job.t0 = tk::snap(g_job.t0); tk::add_key(w.tk, q); g_job.started = true;
    } else {
        tk::Sim t; if (!g_job.t.next(s.im, t)) return track_end(L"ここで見失いました。図形を正しい位置へ直してから、続きを追跡してください", true, true);
        t.x *= k; t.y *= k; t = tk::snap(tk::mul(t, g_job.t0)); if (g_job.dir > 0) w.tk.v.push_back(t); else { w.tk.v.insert(w.tk.v.begin(), t); w.tk.start--; } g_job.f = f;
    }
    g_img = std::move(s.pix); g_iw = s.im.w; g_ih = s.im.h; g_iW = s.w; g_iH = s.h; g_imgObj = grade_object(); redraw(); g_job.want += g_job.dir; g_job.asked--;
    if (g_job.want < grade_link().start || g_job.want > grade_link().end) { if (g_job.both && g_job.dir > 0) return track_begin(-1); return track_end(L"追跡が終わりました", true); }
    if (!track_ask()) return track_end(L"映像を取得できなかったため、途中で止めました", true); if (more) PostMessageW(g_wnd, WM_TRACK, 0, 0);
}
static void track_check() { if (!g_job.on) { KillTimer(g_wnd, TIMER_TRACK); return; } if (!host_editing() || GetTickCount() - g_job.at > 10000) track_end(L"映像が届かないため、途中で止めました", g_job.started); }

// ---- 映像の上の操作点
static V bound(const Win& w, V& lo) { if (w.t == 'c') { lo = { -pw::RADIUS, -pw::RADIUS }; return { pw::RADIUS, pw::RADIUS }; } lo = { 1e9, 1e9 }; V hi{ -1e9, -1e9 }; for (auto& a : w.p) { lo = { std::min(lo.x, a.p.x), std::min(lo.y, a.p.y) }; hi = { std::max(hi.x, a.p.x), std::max(hi.y, a.p.y) }; } return hi; }
static double soft(const Win& w, int i, const Xf& x) { return w.soft[i] / 200 * x.z; }
struct Ray { V base, n; }; // 境界の点と外向きの向き。境界の幅の操作点に使う
static Ray soft_ray(const Win& w, int i, const Xf& x) {
    if (w.t == 'c') { V d{ sqrt(.5), sqrt(.5) }, n{ d.x / x.sx, d.y / x.sy }; n = x.rot(n); return { x(d * pw::RADIUS), n * (1 / len(n)) }; }
    if (w.t == 'g') return { x.c + x.rot({ 0.12, 0 }), x.rot({ 0, 1 }) };
    V a = x(w.p[i].p), b = x(w.p[(i + 1) % 4].p), e = b - a; double o = pw::area(pw::outline(w, x)) < 0 ? -1 : 1, l = std::max(len(e), 1e-9); return { a + e * 0.25, V{ e.y, -e.x } * (o / l) };
}
static std::vector<Handle> handles(const Win& w) { // 先にあるものほど優先
    std::vector<Handle> r; Xf x = xf(w); V lo, hi = bound(w, lo);
    if (w.t == 'g') { r.push_back({ SOFT, 0, soft_ray(w, 0, x).base + soft_ray(w, 0, x).n * soft(w, 0, x) }); r.push_back({ ROTATE, 0, x.c + x.rot({ 0, -0.15 }) }); r.push_back({ CENTER, 0, x.c }); return r; }
    if (w.t == 'c' || w.t == 'l') for (int i = 0; i < (w.t == 'c' ? 1 : 4); i++) { Ray q = soft_ray(w, i, x); r.push_back({ SOFT, i, q.base + q.n * soft(w, i, x) }); }
    int n = (int)w.p.size(); if (w.t == 'b') for (int i = 0; i < n; i++) { if (len(w.p[i].a) > 1e-9) r.push_back({ HIN, i, x(w.p[i].p + w.p[i].a) }); if (len(w.p[i].b) > 1e-9) r.push_back({ HOUT, i, x(w.p[i].p + w.p[i].b) }); }
    for (int i = 0; i < n; i++) r.push_back({ POINT_, i, x(w.p[i].p) }); if (w.t == 'l') for (int i = 0; i < 4; i++) r.push_back({ EDGE, i, x((w.p[i].p + w.p[(i + 1) % 4].p) * 0.5) });
    if (w.t == 'c') { for (int i = 0; i < 4; i++) r.push_back({ CORNER, i, x({ i == 1 || i == 2 ? hi.x : lo.x, i > 1 ? hi.y : lo.y }) }); for (int i = 0; i < 4; i++) r.push_back({ SIDE, i, x({ i == 1 ? hi.x : i == 3 ? lo.x : 0, i == 0 ? lo.y : i == 2 ? hi.y : 0 }) }); }
    if (w.closed && n != 1) r.push_back({ ROTATE, 0, x({ 0, lo.y * 0.5 }) }); return r;
}
static bool hit_handle(POINT p, Handle& o, int only = 0) { Win* c = cur(); if (!c || !c->on) return false; Win e = seen(*c), *w = &e; double best = 9 * ui_scale(g_ed); bool r = false; for (auto& h : handles(*w)) { if (only && h.k != only) continue; PointF q = scr(h.p); double d = hypot(p.x - q.X, p.y - q.Y); if (d < best - 0.5) { best = d; o = h; r = true; } } return r; }
static bool inside(const Win& w, V m, double tol) { // 「図形の中かすぐ外」
    if (w.t == 'g') return false; Win q = seen(w); q.inv = false; q.op = 100; for (double& s : q.soft) s = 0; q.closed = true; if (w.t == 'b' && w.p.size() < 3) return false; double W, H; frame_size(W, H); if (pw::mask(q, g_mo, W, H, m) > 0.5) return true;
    for (int i = 0; tol > 0 && i < 8; i++) if (pw::mask(q, g_mo, W, H, m + V{ cos(i * .785398) * tol, sin(i * .785398) * tol }) > 0.5) return true; return false;
}
static bool hit_edge(const Win& w, POINT p, int& at, double& t) { // 線の上なら、どの点の後ろか
    if (w.t != 'p' && w.t != 'b') return false; Xf x = xf(seen(w)); int n = (int)w.p.size(); double best = 7 * ui_scale(g_ed); bool r = false; if (n >= pw::MAXPT) return false;
    for (int i = 0; i < n; i++) for (int k = 0; k <= 64; k++) { double u = k / 64.0; const pw::Pt &a = w.p[i], &b = w.p[(i + 1) % n]; V v = len(a.b) < 1e-9 && len(b.a) < 1e-9 ? a.p + (b.p - a.p) * u : pw::bez(a, b, u); PointF q = scr(x(v)); double d = hypot(p.x - q.X, p.y - q.Y); if (d < best) { best = d; at = i; t = std::clamp(u, 0.02, 0.98); r = true; } } return r;
}

// ---- 描画
static void icon(Graphics& g, char t, RectF r, Color c, float s) {
    Pen p(c, 1.4f * s); RectF q(r.X + r.Width / 2 - 7 * s, r.Y + r.Height / 2 - 5 * s, 14 * s, 10 * s); float x = q.X, y = q.Y, w = q.Width, h = q.Height;
    if (t == 'l') g.DrawRectangle(&p, q); if (t == 'c') g.DrawEllipse(&p, q); if (t == 'p') { PointF v[5] = { { x, y + h * .4f }, { x + w * .45f, y }, { x + w, y + h * .3f }, { x + w * .8f, y + h }, { x + w * .15f, y + h } }; g.DrawPolygon(&p, v, 5); }
    if (t == 'b') g.DrawBezier(&p, x, y + h, x + w * .1f, y - h * .6f, x + w * .8f, y + h * 1.4f, x + w, y); if (t == 'g') { LinearGradientBrush b(RectF(x, y - 1, w, h + 2), c, Color(0, c.GetR(), c.GetG(), c.GetB()), LinearGradientModeVertical); g.FillRectangle(&b, q); g.DrawRectangle(&p, q); }
}
static std::vector<int> param_ids(const Win& w) { std::vector<int> v{ 0, 1, 2, 3, 4, 5, 6 }; if (w.t == 'g') v = { 2, 3, 4, 5, 6 }; if (w.t == 'l') v.insert(v.end(), { 7, 8, 9 }); if (w.t == 'p' || w.t == 'b') v.push_back(7); return v; }
static Param param(const Win& w, int i) {
    static const Param p[6] = { { L"サイズ", 0, 120, 50 }, { L"縦横比", 0, 100, 50 }, { L"パン", -100, 200, 50 }, { L"チルト", -100, 200, 50 }, { L"回転", -360, 360, 0 }, { L"不透明度", 0, 100, 100 } }; if (i < 6) return p[i]; bool io = w.t == 'p' || w.t == 'b';
    static const wchar_t* sn[4] = { L"ソフト 上", L"ソフト 右", L"ソフト 下", L"ソフト 左" }; return { io ? (i == 6 ? L"ソフト 内側" : L"ソフト 外側") : w.t == 'l' ? sn[i - 6] : L"ソフト", 0, 100, pw::make(w.t).soft[0] };
}
static double& pval(Win& w, int i) { double* p[6] = { &w.size, &w.asp, &w.pan, &w.tilt, &w.rot, &w.op }; return i < 6 ? *p[i] : w.soft[i - 6]; }
static void hit(Kind k, int i, RectF r) { g_hits.push_back({ k, i, to_rect(r) }); }

static void draw_shape(Graphics& g, const Win& w, bool sel, float s) {
    Xf x = xf(w); Pen main(sel ? gray(250) : Color(150, 200, 200, 200), (sel ? 1.6f : 1.1f) * s), sub(Color(170, 160, 160, 160), 1.0f * s); if (!w.on) return;
    auto poly = [&](const std::vector<V>& v, Pen& p, bool close) { std::vector<PointF> q; for (V a : v) q.push_back(scr(a)); if (q.size() > 1) { if (close) g.DrawPolygon(&p, q.data(), (int)q.size()); else g.DrawLines(&p, q.data(), (int)q.size()); } };
    auto oval = [&](double d) { std::vector<V> v; for (int i = 0; i < 96; i++) { double a = i * 6.283185307 / 96; V u{ cos(a), sin(a) }, n = x.rot({ u.x / x.sx, u.y / x.sy }); v.push_back(x(u * pw::RADIUS) + n * (d / len(n))); } return v; };
    if (w.t == 'c') { double d = soft(w, 0, x); if (sel) { double m = std::min(d, pw::RADIUS * std::min(x.sx, x.sy) * .95); poly(oval(-m), sub, true); poly(oval(d), sub, true); } poly(oval(0), main, true); return; }
    if (w.t == 'g') { double d = soft(w, 0, x); auto line = [&](double y, Pen& p) { poly({ x.c + x.rot({ -9, y }), x.c + x.rot({ 9, y }) }, p, false); }; if (sel) { line(-d, sub); line(d, sub); } line(0, main); if (sel) { Pen a(BLUE, 1.6f * s); a.SetEndCap(LineCapArrowAnchor); g.DrawLine(&a, scr(x.c), scr(x.c + x.rot({ 0, -0.15 }))); } return; }
    auto v = pw::outline(w, x); bool quad = w.t == 'l' && pw::convex(v); 
    if (sel && w.closed && v.size() > 2) for (int k = 0; k < 2; k++) { // 境界の幅を示す線
        double o = pw::area(v) < 0 ? -1 : 1; int n = (int)v.size(); std::vector<V> q; for (int i = 0; i < n; i++) { int h = (i + n - 1) % n; V e0 = v[i] - v[h], e1 = v[(i + 1) % n] - v[i]; if (len(e0) < 1e-9 || len(e1) < 1e-9) continue; V n0 = V{ e0.y, -e0.x } * (o / len(e0)), n1 = V{ e1.y, -e1.x } * (o / len(e1)); double c = std::max(0.25, 1 + dot(n0, n1)), d0 = quad ? soft(w, h, x) : w.t == 'l' ? (soft(w, 0, x) + soft(w, 1, x) + soft(w, 2, x) + soft(w, 3, x)) / 4 : soft(w, k, x), d1 = quad ? soft(w, i, x) : d0; if (!k) { d0 = -d0; d1 = -d1; }
            double cr = cross(n0, n1); q.push_back(fabs(cr) > 0.05 && quad ? v[i] + V{ (d0 * n1.y - d1 * n0.y) / cr, (d1 * n0.x - d0 * n1.x) / cr } : v[i] + (n0 + n1) * (d0 / c)); } poly(q, sub, true); }
    poly(v, main, w.closed);
}
static void draw_handles(Graphics& g, const Win& w, float s) {
    if (!w.on) return; Xf x = xf(w); auto hs = handles(w); for (auto& h : hs) if (h.k == HIN || h.k == HOUT) { Pen p(Color(200, 200, 200, 200), 1); g.DrawLine(&p, scr(x(w.p[h.i].p)), scr(h.p)); }
    if (w.t != 'g' && w.closed) for (auto& h : hs) if (h.k == ROTATE) { Pen p(Color(150, 90, 150, 255), 1); g.DrawLine(&p, scr(x.c), scr(h.p)); PointF c = scr(x.c); SolidBrush b(BLUE); g.FillEllipse(&b, c.X - 2 * s, c.Y - 2 * s, 4 * s, 4 * s); }
    for (size_t k = hs.size(); k--;) { auto& h = hs[k]; if (h.k == ROTATE && w.t == 'g') continue; PointF c = scr(h.p); bool first = !w.closed && h.k == POINT_ && !h.i; float r = (h.k == HIN || h.k == HOUT ? 3.0f : first ? 5.5f : 4.0f) * s; SolidBrush b(h.k == SOFT ? MAGENTA : h.k == POINT_ || h.k == EDGE ? GREEN : h.k == HIN || h.k == HOUT ? gray(235) : BLUE); Pen o(Color(200, 0, 0, 0), 1); g.FillEllipse(&b, c.X - r, c.Y - r, 2 * r, 2 * r); g.DrawEllipse(&o, c.X - r, c.Y - r, 2 * r, 2 * r); }
}

static void draw_track(Graphics& g, const Font& f, RectF r, float s, bool on) { // 下の帯: 追跡の操作と、追跡済みの範囲
    SolidBrush bg(gray(44)), dark(gray(24)), done(Color(255, 80, 150, 95)), white(gray(240)), key(Color(255, 255, 215, 120)); g.FillRectangle(&bg, r); const GradeLink& l = grade_link(); Win* w = cur(); bool en = on && w && w->on && !(w->t == 'b' && !w->closed); float x = r.X + 4 * s, y = r.Y + 3 * s;
    auto btn = [&](const wchar_t* t, float bw, Kind k, int i, bool act, bool e) { if (x + bw * s > r.GetRight() - 2 * s && x > r.X + 5 * s) { x = r.X + 4 * s; y += 22 * s; } RectF q(x, y, bw * s, 20 * s); tab(g, f, t, q, act, e, s); if (e) hit(k, i, q); x += (bw + 2) * s; };
    if (g_job.on) btn(L"■ 追跡を止める", 134, TRACK, 3, true, true); else { btn(L"◀ 追跡", 48, TRACK, 0, false, en); btn(L"◀▶", 34, TRACK, 1, false, en); btn(L"追跡 ▶", 48, TRACK, 2, false, en); }
    bool e2 = en && !g_job.on; x += 6 * s; btn(L"大きさ", 42, TOPT, 0, g_tzoom, e2); btn(L"回転", 34, TOPT, 1, g_trot, e2); x += 6 * s; btn(L"クリップ", 48, TOPT, 2, !g_frameMode, e2); btn(L"フレーム", 48, TOPT, 3, g_frameMode, e2); btn(L"消去…", 40, TMENU, 0, false, e2 && !w->tk.empty());
    RectF b(r.X + 6 * s, r.GetBottom() - 9 * s, r.Width - 12 * s, 6 * s); g.FillRectangle(&dark, b); if (!on || l.end < l.start) return; auto at = [&](double q) { return b.X + b.Width * (float)std::clamp((q - l.start) / std::max(l.end - l.start + 1, 1), 0.0, 1.0); };
    if (w && !w->tk.empty()) { double d = shift(*w); float a = at(w->tk.start - d), z = at(w->tk.last() - d + 1); g.FillRectangle(&done, a, b.Y, std::max(z - a, 1.0f), b.Height); for (int q : w->tk.keys) { float p = at(q - d + .5); if (q - d >= l.start - .5 && q - d <= l.end + .5) g.FillEllipse(&key, p - 2.5f * s, b.Y + .5f * s, 5 * s, 5 * s); } }
    float c = at(shown_frame() + .5); g.FillRectangle(&white, c - .8f * s, b.Y - 2 * s, 1.6f * s, b.Height + 4 * s); if (!g_job.on) hit(TBAR, 0, RectF(b.X, b.Y - 2 * s, b.Width, b.Height + 4 * s));
}
static void draw(Graphics& g, int W, int H) {
    const float s = ui_scale(g_ed), row = 22 * s, pad = 4 * s; const GradeLink& l = grade_link(); const int H0 = H; const float strip = H < 170 * s ? 0 : W < 200 * s ? 78 * s : W < 372 * s ? 56 * s : 34 * s; H -= (int)strip; const bool on = l.id != 0, full = (int)g_win.size() >= pw::MAXWIN;
    g.Clear(gray(27)); g.SetSmoothingMode(SmoothingModeAntiAlias); g.SetTextRenderingHint(TextRenderingHintClearTypeGridFit); Font f(L"Yu Gothic UI", 11 * s, FontStyleRegular, UnitPixel); g_hits.clear();
    // 左 (狭い時は上) に一覧と数値、残りに映像
    const float bar = 28 * s; bool wide = W >= 430 * s || W > H * 1.4f; float sw = wide ? std::min(196 * s, W * 0.5f) : (float)W; Win* w = cur(); auto ids = w ? param_ids(*w) : std::vector<int>(); int cols = wide ? 1 : std::max(1, (int)(W / (120 * s)));
    g_content = (int)(row * (std::max<size_t>(g_win.size(), 1)) + 6 * s + (ids.size() + cols - 1) / cols * row + 6 * s); float sh = wide ? H - bar : std::min((float)g_content, (H - bar) * 0.45f); g_scroll = std::clamp(g_scroll, 0, std::max(0, g_content - (int)sh)); g_side = RectF(0, bar, sw, sh);
    g_view = wide ? RectF(sw, bar, W - sw, H - bar) : RectF(0, bar + sh, (float)W, H - bar - sh);
    // 映像と図形
    if (g_view.Width > 20 && g_view.Height > 20) {
        SolidBrush bg(gray(17)); g.FillRectangle(&bg, g_view); g.SetClip(g_view); double fw, fh; frame_size(fw, fh);
        if (!g_img.empty() && g_imgObj == grade_object() && grade_object()) { Bitmap b(g_iw, g_ih, g_iw * 4, PixelFormat32bppRGB, (BYTE*)g_img.data()); double k = unit() / fh; PointF c = scr({ 0, 0 }); float iw = (float)(g_iW * k), ih = (float)(g_iH * k); ImageAttributes ia; ia.SetWrapMode(WrapModeTileFlipXY); g.SetInterpolationMode(InterpolationModeBilinear); g.DrawImage(&b, RectF(c.X - iw / 2, c.Y - ih / 2, iw, ih), 0, 0, (float)g_iw, (float)g_ih, UnitPixel, &ia); }
        if (on && g_outline) { for (int i = 0; i < (int)g_win.size(); i++) if (i != g_sel) draw_shape(g, seen(g_win[i]), false, s); if (w) { Win e = seen(*w); draw_shape(g, e, true, s); if (!g_job.on) draw_handles(g, e, s); } }
        wchar_t pr[80]; swprintf(pr, 80, L"追跡中…  %d / %d コマ（Escで停止）", g_job.f - l.start + 1, l.end - l.start + 1);
        const wchar_t* m = g_job.on ? pr : !grade_object() ? L"タイムラインでオブジェクトを選択してください" : l.mixer ? L"ミキサーにウィンドウはありません。補正ノードを選んでください" : g_fail ? L"変更できませんでした（再生中・出力中、または選択が変わっています）" : !on ? L"上のボタンで図形を足すと、その範囲だけを調整できます" : g_win.empty() ? L"上のボタンで図形を足すと、その範囲だけを調整できます" : w && w->t == 'b' && !w->closed ? L"クリックで点を追加（ドラッグで曲線）。最初の点をクリックすると閉じます" : !g_note.empty() ? g_note.c_str() : w && g_frameMode && w->t ? L"フレーム: 図形を動かすと、このコマの位置だけを直します" : L"";
        if (*m) { RectF r(g_view.X, g_view.GetBottom() - 20 * s, g_view.Width, 20 * s); SolidBrush b(Color(210, 40, 38, 34)); g.FillRectangle(&b, r); text(g, f, m, r, WARN); } g.ResetClip();
    }
    // 一覧
    if (sh > 0) {
        SolidBrush sb(gray(36)); g.FillRectangle(&sb, g_side); g.SetClip(g_side); float y = bar - g_scroll + 2 * s;
        for (int i = 0; i < (int)g_win.size(); i++, y += row) {
            Win& a = g_win[i]; bool sel = i == g_sel; RectF r(pad, y, sw - 2 * pad, row - 2 * s); SolidBrush b(gray(sel ? 60 : 44)); g.FillRectangle(&b, r); if (sel) { SolidBrush k(ACCENT); g.FillRectangle(&k, r.X, r.Y, 2 * s, r.Height); }
            RectF ic(r.X + 4 * s, r.Y, 26 * s, r.Height), mk(r.GetRight() - 24 * s, r.Y + 1 * s, 22 * s, r.Height - 2 * s), iv(mk.X - 32 * s, mk.Y, 30 * s, mk.Height), nm(ic.GetRight() + 2 * s, r.Y, iv.X - ic.GetRight() - 4 * s, r.Height);
            icon(g, a.t, ic, a.on ? ACCENT : gray(105), s); std::wstring n = a.name.empty() ? std::wstring(type_name(a.t)) + L" " + std::to_wstring(i + 1) : widen(a.name); if (!a.tk.empty()) n = L"⌖ " + n; text(g, f, n.c_str(), nm, gray(a.on ? 220 : 120), StringAlignmentNear);
            tab(g, f, L"反転", iv, a.inv, true, s); tab(g, f, a.sub ? L"－" : L"＋", mk, a.sub, true, s); hit(ICON, i, ic); hit(INVERT, i, iv); hit(MASK, i, mk); hit(ROW, i, r);
        }
        if (g_win.empty()) { text(g, f, L"ウィンドウなし", RectF(pad, y, sw - 2 * pad, row), gray(120)); y += row; } y += 6 * s;
        Win ev; if (w) ev = seen(*w);
        for (size_t k = 0; w && k < ids.size(); k++) { Param p = param(*w, ids[k]); double v = pval(ev, ids[k]); float cw = (sw - 2 * pad) / cols, cx = pad + cw * (k % cols), cy = y + row * (k / cols), vw = 52 * s; RectF rn(cx, cy, cw - vw - 6 * s, row), rv(cx + cw - vw - 2 * s, cy + 2 * s, vw, row - 4 * s); SolidBrush b(gray(24)); g.FillRectangle(&b, rv); text(g, f, p.name, rn, gray(165), StringAlignmentFar); wchar_t t[32]; swprintf(t, 32, L"%.2f", v); text(g, f, t, rv, gray(fabs(v - p.def) > 1e-9 ? 245 : 185)); hit(NAME, ids[k], rn); hit(VALUE, ids[k], rv); }
        g.ResetClip(); for (auto& h : g_hits) { h.rc.top = std::max(h.rc.top, (LONG)bar); h.rc.bottom = std::min(h.rc.bottom, (LONG)(bar + sh)); }
    }
    // 上のボタン
    SolidBrush hb(gray(44)); g.FillRectangle(&hb, 0.0f, 0.0f, (float)W, bar); float x = pad, by = 4 * s, bh = 20 * s; size_t body = g_hits.size(); bool can = grade_object() && !l.mixer && !full;
    for (int i = 0; i < 5; i++) { RectF r(x, by, 30 * s, bh); SolidBrush b(gray(can ? 58 : 48)); g.FillRectangle(&b, r); icon(g, kTypes[i], r, gray(can ? 220 : 95), s); if (can) hit(ADD, i, r); x += 32 * s; } x += 6 * s;
    auto btn = [&](const wchar_t* t, float bw, Kind k, bool act, bool en) { RectF r(x, by, bw * s, bh); tab(g, f, t, r, act, en, s); if (en) hit(k, 0, r); x += (bw + 2) * s; };
    btn(L"範囲表示", 54, VIEW, l.view != 0, on); btn(L"枠線", 34, OUTLINE, g_outline, on); btn(L"…", 24, MENU, false, on); if (strip > 0) draw_track(g, f, RectF(0, (float)H, (float)W, (float)(H0 - H)), s, on); std::rotate(g_hits.begin(), g_hits.begin() + body, g_hits.end());
}

// ---- 操作
static const Hit* hit_test(POINT p) { for (auto& h : g_hits) if (PtInRect(&h.rc, p)) return &h; return nullptr; }
static void set_param(int i, double v) { Win* w = cur(); if (!w) return; Param p = param(*w, i); v = std::clamp(round(v * 100) / 100, p.lo, p.hi) + 0.0; Win e = seen(*w), n = e; if (fabs(v - pval(e, i)) > 1e-9) { pval(n, i) = v; put(*w, e, n); changed(); } }
static void begin(Kind k, int i, POINT p, bool ctrl, bool alt) {
    Win* w = cur(); g_target = grade_link().id; g_drag = {}; g_drag.k = k; g_drag.i = i; g_drag.p = p; g_drag.m0 = g_drag.last = img(p); g_drag.ctrl = ctrl; g_drag.alt = alt; g_note.clear(); if (w) { g_drag.w0 = *w; g_drag.e0 = seen(*w); }
    if (w && k >= CORNER && k < MOVE) for (auto& h : handles(g_drag.e0)) if (h.k == k && h.i == i) g_drag.off = h.p - g_drag.m0; SetCapture(g_wnd); live_begin(); redraw();
}
static void clamp_all(Win& w) { w.size = std::clamp(w.size, 0.0, 120.0); w.asp = std::clamp(w.asp, 0.0, 100.0); w.pan = std::clamp(w.pan, -100.0, 200.0); w.tilt = std::clamp(w.tilt, -100.0, 200.0); }
static void drag(POINT p, bool alt) {
    if (g_drag.k == NONE) return; if (!g_drag.moved && hypot(p.x - g_drag.p.x, p.y - g_drag.p.y) < 3) return; float s = ui_scale(g_ed); Win* w = cur(); if (g_drag.k == PAN) { g_pan.X += p.x - g_drag.p.x; g_pan.Y += p.y - g_drag.p.y; g_drag.p = p; g_drag.moved = true; redraw(); return; } if (!w) return;
    if (g_drag.k == NAME) { if (!g_drag.moved) g_drag.v = pval(g_drag.e0, g_drag.i); Param q = param(*w, g_drag.i); g_drag.v = std::clamp(g_drag.v + (p.x - g_drag.p.x) * (g_drag.i == 4 ? 0.5 : 0.2) / s, q.lo, q.hi); g_drag.p = p; g_drag.moved = true; set_param(g_drag.i, g_drag.v); return; }
    g_drag.moved = true; const Win& o = g_drag.e0; Xf x = xf(o); V m = img(p) + g_drag.off, c0 = g_drag.m0 + g_drag.off, lm = x.inv(m), l0 = x.inv(c0); int i = g_drag.i, n = (int)o.p.size(); double W, H; frame_size(W, H); Win r = o; auto ratio = [](double a, double b) { return fabs(b) < 1e-6 ? 1.0 : std::clamp(a / b, 1e-3, 1e3); };
    switch (g_drag.k) {
    case MOVE: case CENTER: r.pan += (m.x - c0.x) * H / W * 100; r.tilt -= (m.y - c0.y) * 100; break;
    case CORNER: r.size += 12.5 * log2(ratio(len(m - x.c), len(c0 - x.c))); break;
    case SIDE: { bool h = i & 1; double q = log2(h ? ratio(lm.x, l0.x) : ratio(lm.y, l0.y)) * 12.5; r.size += q / 2; r.asp += h ? q : -q; break; }
    case ROTATE: { V a = c0 - x.c, b = m - x.c; r.rot += atan2(cross(a, b), dot(a, b)) * 180 / 3.14159265358979; r.rot = remainder(r.rot, 360); break; }
    case SOFT: { Ray q = soft_ray(o, i, x); r.soft[i] = std::clamp(dot(m - q.base, q.n) * 200 / x.z, 0.0, 100.0); break; }
    case POINT_: if (g_drag.ctrl) { double a = ratio(lm.x, l0.x), b = ratio(lm.y, l0.y); for (auto& q : r.p) for (V* v : { &q.p, &q.a, &q.b }) { v->x *= a; v->y *= b; } } else r.p[i].p = o.p[i].p + (lm - l0); break;
    case EDGE: for (int k : { i, (i + 1) % n }) r.p[k].p = o.p[k].p + (lm - l0); break;
    case HIN: case HOUT: {
        pw::Pt &q = r.p[i]; const pw::Pt& z = o.p[i]; bool out = g_drag.k == HOUT; V v = lm - z.p, u = out ? z.b : z.a, t = out ? z.a : z.b; if (g_drag.ctrl) v = lm - z.p; (out ? q.b : q.a) = v; if (alt) break; V& other = out ? q.a : q.b;
        if (len(u) < 1e-9 || len(u + t) < 1e-6) other = v * -1; else if (len(t) > 1e-9 && len(v) > 1e-9) { double a = atan2(cross(u, v), dot(u, v)); other = { t.x * cos(a) - t.y * sin(a), t.x * sin(a) + t.y * cos(a) }; } break; } // 対称なら反対側も対称に、非対称なら角度を保って一緒に回す
    default: return;
    }
    *w = g_drag.w0; put(*w, o, r); changed();
}
static void remove_point(int i) { Win* w = cur(); if (!w || (w->t != 'p' && w->t != 'b')) return; int least = w->closed ? 3 : 1; if ((int)w->p.size() <= least) return; g_target = grade_link().id; w->p.erase(w->p.begin() + i); commit(); }
static void remove_window() { if (!cur() || g_job.on) return; g_target = grade_link().id; g_win.erase(g_win.begin() + g_sel); g_sel = std::clamp(g_sel, 0, std::max(0, (int)g_win.size() - 1)); commit(); }
static void rename(int i, RECT r) { int64_t id = grade_link().id; edit_text(g_wnd, r, widen(g_win[i].name), ui_scale(g_ed), [i, id](const std::wstring& t) { if (id != grade_link().id || i >= (int)g_win.size()) return; g_target = id; g_win[i].name = narrow(t); commit(); }); }
static void close_curve(Win& w) { double W, H; frame_size(W, H); w.closed = true; pw::recenter(w, W, H); }

enum Cmd { C_VIEW = 1, C_RESET, C_RESETALL, C_DEL, C_COPY, C_PASTE, C_BEZIER, C_POINT, C_CORNER, C_FIT };
static void menu(POINT p, bool canvas) {
    const GradeLink& l = grade_link(); if (!l.id || g_job.on) return; Win* w = cur(); Handle h{}; bool pt = canvas && hit_handle(p, h, POINT_) && w && (w->t == 'p' || w->t == 'b'); HMENU m = CreatePopupMenu(); auto I = [&](int id, const wchar_t* t, bool on = true, bool ck = false) { AppendMenuW(m, MF_STRING | (on ? 0 : MF_GRAYED) | (ck ? MF_CHECKED : 0), id, t); };
    if (pt) { I(C_POINT, L"この点を削除\t中クリック", (int)w->p.size() > 3); if (w->t == 'b') I(C_CORNER, L"角にする\tAlt+ダブルクリック", !w->p[h.i].corner()); AppendMenuW(m, MF_SEPARATOR, 0, nullptr); }
    I(C_RESET, L"選択したウィンドウをリセット", w); I(C_RESETALL, L"すべてのウィンドウを削除", w); I(C_DEL, L"選択したウィンドウを削除\tDelete", w); AppendMenuW(m, MF_SEPARATOR, 0, nullptr); I(C_COPY, L"ウィンドウをコピー", w); I(C_PASTE, L"ウィンドウを貼り付け", g_hasCopy && (int)g_win.size() < pw::MAXWIN); I(C_BEZIER, L"ベジェカーブに変換", w && (w->t == 'c' || w->t == 'l' || w->t == 'p')); AppendMenuW(m, MF_SEPARATOR, 0, nullptr); I(C_VIEW, L"範囲を白黒で表示\tAlt+Shift+H", true, l.view == 1); I(C_FIT, L"映像を全体表示");
    ClientToScreen(g_wnd, &p); int c = TrackPopupMenu(m, TPM_RETURNCMD | TPM_RIGHTBUTTON, p.x, p.y, 0, g_wnd, nullptr); DestroyMenu(m); w = cur(); g_target = grade_link().id; if (!g_target) return;
    switch (c) {
    case C_VIEW: grade_set_view(grade_link().view == 1 ? 0 : 1); break;
    case C_FIT: g_zoom = 1; g_pan = PointF(); redraw(); break;
    case C_RESET: if (w) { Win n = pw::make(w->t); n.name = w->name; *w = n; commit(); } break;
    case C_RESETALL: g_win.clear(); g_sel = 0; commit(); break;
    case C_DEL: remove_window(); break;
    case C_COPY: if (w) { g_copy = *w; g_hasCopy = true; } break;
    case C_PASTE: if ((int)g_win.size() < pw::MAXWIN) { g_win.push_back(g_copy); g_sel = (int)g_win.size() - 1; commit(); } break;
    case C_BEZIER: if (w) { pw::to_bezier(*w); commit(); } break;
    case C_POINT: remove_point(h.i); break;
    case C_CORNER: if (w && h.i < (int)w->p.size()) { w->p[h.i].a = w->p[h.i].b = {}; commit(); } break;
    }
}

static void track_menu(POINT p) {
    Win* w = cur(); if (!w || w->tk.empty()) return; HMENU m = CreatePopupMenu(); AppendMenuW(m, MF_STRING, 1, L"このコマより後ろの追跡を消す"); AppendMenuW(m, MF_STRING, 2, L"このコマより前の追跡を消す"); AppendMenuW(m, MF_SEPARATOR, 0, nullptr); AppendMenuW(m, MF_STRING, 3, L"追跡をすべて消す（図形は今の位置に残す）"); ClientToScreen(g_wnd, &p); int c = TrackPopupMenu(m, TPM_RETURNCMD | TPM_RIGHTBUTTON, p.x, p.y, 0, g_wnd, nullptr); DestroyMenu(m); w = cur(); if (!c || !w || w->tk.empty() || !grade_link().id) return;
    g_target = grade_link().id; g_note.clear(); int f = stored(*w, shown_frame()); if (c == 1) tk::cut_after(w->tk, f); if (c == 2) tk::cut_before(w->tk, f); if (c == 3) { Win e = seen(*w); clamp_all(e); *w = e; } commit();
}
static void press(POINT p, bool dbl, bool ctrl, bool alt) {
    if (g_job.on) { const Hit* q = hit_test(p); if (q && q->k == TRACK) track_end(L"追跡を止めました", true); return; } if (g_view.Contains((float)p.x, (float)p.y)) g_note.clear();
    if (const Hit* q = hit_test(p)) {
        Hit h = *q; g_target = grade_link().id;
        switch (h.k) {
        case TRACK: track_start(h.i ? 1 : -1, h.i == 1); return;
        case TOPT: if (h.i == 0) g_tzoom = !g_tzoom; if (h.i == 1) g_trot = !g_trot; if (h.i >= 2) g_frameMode = h.i == 3; g_note.clear(); redraw(); return;
        case TMENU: track_menu({ h.rc.left, h.rc.top }); return;
        case TBAR: { const GradeLink& l = grade_link(); g_note.clear(); seek(std::clamp(l.start + (int)((double)(p.x - h.rc.left) / std::max<LONG>(h.rc.right - h.rc.left, 1) * (l.end - l.start + 1)), l.start, l.end)); grade_refresh(); return; }
        case ADD: if (!g_target) { grade_add(); if (!grade_link().id) return; } window_new(kTypes[h.i]); return;
        case VIEW: grade_set_view(grade_link().view ? 0 : 1); return;
        case OUTLINE: g_outline = !g_outline; redraw(); return;
        case MENU: menu(p, false); return;
        case ICON: g_sel = h.i; g_win[h.i].on = !g_win[h.i].on; commit(); return;
        case INVERT: g_sel = h.i; g_win[h.i].inv = !g_win[h.i].inv; commit(); return;
        case MASK: g_sel = h.i; g_win[h.i].sub = !g_win[h.i].sub; commit(); return;
        case ROW: g_sel = h.i; redraw(); if (dbl) rename(h.i, h.rc); return;
        case NAME: case VALUE:
            if (dbl && h.k == NAME) { Win* w = cur(); set_param(h.i, param(*w, h.i).def); flush(); return; }
            if (dbl) { int64_t id = g_target; int sel = g_sel, i = h.i; wchar_t t[32]; swprintf(t, 32, L"%.2f", pval(*std::make_unique<Win>(seen(*cur())), i)); edit_text(g_wnd, h.rc, t, ui_scale(g_ed), [=](const std::wstring& x) { wchar_t* e; double v = wcstod(x.c_str(), &e); if (e == x.c_str() || !(fabs(v) < 1e9) || grade_link().id != id || g_sel != sel) return; g_target = id; set_param(i, v); flush(); }); return; }
            begin(NAME, h.i, p, ctrl, alt); return;
        default: return;
        }
    }
    if (!g_view.Contains((float)p.x, (float)p.y) || !grade_link().id || !g_outline) return; Win* w = cur(); Handle h{}; V m = img(p);
    if (w && w->on && w->t == 'b' && !w->closed) { // カーブを描いている途中
        if (hit_handle(p, h, POINT_) && !h.i && w->p.size() >= 3) { close_curve(*w); begin(HOUT, 0, p, false, false); g_drag.off = {}; changed(); return; }
        if ((int)w->p.size() < pw::MAXPT) { w->p.push_back({ xf(seen(*w)).inv(m), {}, {} }); begin(HOUT, (int)w->p.size() - 1, p, false, false); g_drag.off = {}; changed(); } return;
    }
    if (w && hit_handle(p, h)) {
        if (h.k == POINT_ && w->t == 'b' && alt) { if (dbl) { w->p[h.i].a = w->p[h.i].b = {}; g_target = grade_link().id; commit(); return; } if (w->p[h.i].corner()) { begin(HOUT, h.i, p, false, false); g_drag.off = {}; return; } } // 角から曲線を引き出す
        begin(h.k, h.i, p, ctrl, alt); return;
    }
    int at; double t; if (w && w->on && hit_edge(*w, p, at, t)) { int i = pw::split(*w, at, t); if (i >= 0) { begin(POINT_, i, p, false, false); changed(); return; } }
    double tol = 6 * ui_scale(g_ed) / std::max(unit(), 1e-6); if (w && w->on && inside(*w, m, tol)) { begin(MOVE, 0, p, ctrl, alt); return; }
    for (int i = (int)g_win.size(); i--;) if (i != g_sel && g_win[i].on && inside(g_win[i], m, tol)) { g_sel = i; begin(MOVE, 0, p, ctrl, alt); return; }
    for (int i = (int)g_win.size(); i--;) if (i != g_sel && g_win[i].on && g_win[i].t == 'g') { PointF c = scr(xf(seen(g_win[i])).c); if (hypot(p.x - c.X, p.y - c.Y) < 12 * ui_scale(g_ed)) { g_sel = i; begin(CENTER, 0, p, ctrl, alt); return; } }
}

static LRESULT CALLBACK proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    POINT p{ GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
    switch (msg) {
    case WM_ERASEBKGND: return 1;
    case WM_PRINTCLIENT: case WM_PAINT: paint(hwnd, msg, wp, draw); request(); return 0;
    case WM_SIZE: redraw(); return 0;
    case WM_CHANGED: g_posted = false; g_need = true; request(); return 0;
    case WM_DATA: { g_busy = false; { std::lock_guard<std::mutex> l(g_lock); if (!g_back.empty() && !g_job.on) { std::swap(g_back, g_img); g_iw = g_bw; g_ih = g_bh; g_iW = g_bW; g_iH = g_bH; g_imgObj = grade_object(); g_back.clear(); } } redraw(); request(); return 0; }
    case WM_TRACK: track_step(); return 0;
    case WM_TIMER: if (wp == TIMER_TRACK) { track_check(); return 0; } if (wp == TIMER_FLUSH) { flush(); return 0; } if (wp == TIMER_IMAGE) { KillTimer(hwnd, TIMER_IMAGE); request(); return 0; } break;
    case WM_LBUTTONDOWN: case WM_LBUTTONDBLCLK: SetFocus(hwnd); if (g_drag.k == NONE) press(p, msg == WM_LBUTTONDBLCLK, (wp & MK_CONTROL) != 0, GetKeyState(VK_MENU) < 0); return 0;
    case WM_MBUTTONDOWN: { SetFocus(hwnd); if (g_job.on || g_drag.k != NONE || !g_view.Contains((float)p.x, (float)p.y)) return 0; Handle h{}; if (g_outline && grade_link().id && hit_handle(p, h, POINT_)) remove_point(h.i); else begin(PAN, 0, p, false, false); return 0; }
    case WM_MOUSEMOVE: if (g_drag.k != NONE) drag(p, GetKeyState(VK_MENU) < 0); return 0;
    case WM_LBUTTONUP: case WM_MBUTTONUP: if (g_drag.k != NONE) ReleaseCapture(); return 0;
    case WM_CAPTURECHANGED: if (g_drag.k != NONE) { bool f; flush(); f = !live_end() || g_fail; g_drag.k = NONE; if (f) g_text = "?"; grade_refresh(); g_fail = f; redraw(); } return 0;
    case WM_RBUTTONDOWN: SetFocus(hwnd); return 0;
    case WM_RBUTTONUP: if (g_drag.k == NONE) { for (auto& h : g_hits) if (h.k == ROW && PtInRect(&h.rc, p)) { g_sel = h.i; redraw(); } menu(p, g_view.Contains((float)p.x, (float)p.y) != 0); } return 0;
    case WM_CONTEXTMENU: return 0;
    case WM_MOUSEWHEEL: {
        ScreenToClient(hwnd, &p); if (g_drag.k != NONE || g_job.on) return 0; double n = GET_WHEEL_DELTA_WPARAM(wp) / (double)WHEEL_DELTA; const Hit* h = hit_test(p);
        if (h && (h->k == NAME || h->k == VALUE)) { g_target = grade_link().id; Win e = seen(*cur()); set_param(h->i, pval(e, h->i) + n * (GET_KEYSTATE_WPARAM(wp) & MK_SHIFT ? 0.1 : 1)); }
        else if (g_view.Contains((float)p.x, (float)p.y)) { float z = std::clamp(g_zoom * powf(1.15f, (float)n), 0.2f, 16.0f), k = z / g_zoom, cx = p.x - g_view.X - g_view.Width / 2, cy = p.y - g_view.Y - g_view.Height / 2; g_pan.X = cx - (cx - g_pan.X) * k; g_pan.Y = cy - (cy - g_pan.Y) * k; g_zoom = z; redraw(); }
        else { g_scroll -= (int)(n * 44 * ui_scale(g_ed)); redraw(); } return 0; }
    case WM_KEYDOWN: if (g_job.on) { if (wp == VK_ESCAPE) track_end(L"追跡を止めました", true); return 0; } if (wp == 'T' && GetKeyState(VK_CONTROL) < 0) { track_start(1, false); return 0; } if ((wp == VK_DELETE || wp == VK_BACK) && g_drag.k == NONE) { remove_window(); return 0; } [[fallthrough]];
    case WM_SYSKEYDOWN: case WM_SYSCHAR: case WM_KEYUP: if (g_job.on) return 0; if (msg == WM_SYSKEYDOWN && wp == 'T') { track_start(-1, false); return 0; } if (node_key(msg, wp, lp, false)) return 0; break;
    case WM_TESTPOS: { int k = (int)(wp >> 8), i = (int)(wp & 255); if (lp == 1) { PointF c = scr({ (short)LOWORD(wp) / 1000.0, (short)HIWORD(wp) / 1000.0 }); return MAKELONG(lroundf(c.X), lroundf(c.Y)); } if (k >= CORNER) { if (cur()) for (auto& h : handles(seen(*cur()))) if (h.k == k && h.i == i) { PointF c = scr(h.p); return MAKELONG(lroundf(c.X), lroundf(c.Y)); } return 0; } for (auto& h : g_hits) if (h.k == k && h.i == i) return MAKELONG((h.rc.left + h.rc.right) / 2, (h.rc.top + h.rc.bottom) / 2); return 0; } // 部品や画像上の位置 (テスト用)
    case WM_DESTROY: g_wnd = nullptr; return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

void window_register(HOST_APP_TABLE* host, EDIT_HANDLE* edit, HINSTANCE inst) {
    g_ed = edit; g_start = GetTickCount() - kLost; WNDCLASSEXW wc{ sizeof(wc) }; wc.style = CS_DBLCLKS; wc.lpszClassName = L"ColorGradeWindow"; wc.lpfnWndProc = proc; wc.hInstance = inst; wc.hCursor = LoadCursorW(nullptr, IDC_ARROW); if (!RegisterClassExW(&wc)) return;
    HWND h = CreateWindowExW(0, wc.lpszClassName, kName, WS_POPUP, 0, 0, 760, 400, nullptr, nullptr, inst, nullptr); if (!h) return; g_wnd = h; host->register_window_client(kName, h);
    for (EVENT_TYPE e : { EVENT_TYPE::UPDATE_OBJECT, EVENT_TYPE::CHANGE_EDIT_FRAME, EVENT_TYPE::CHANGE_EDIT_SCENE, EVENT_TYPE::CHANGE_EDIT_STATE, EVENT_TYPE::CHANGE_FOCUS_OBJECT })
        host->register_event_listener(e, nullptr, [](void*) { HWND h = g_wnd; if (h && !g_posted.exchange(true)) PostMessageW(h, WM_CHANGED, 0, 0); });
}
