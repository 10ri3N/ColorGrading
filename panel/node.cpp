// ノードエディター: 「カラーグレーディング」効果どうしのつながりを表示・編集する。
#include "ui.h"
#include "fx_core.h"
#include <stdio.h>
#include <atomic>
using namespace Gdiplus;
static const wchar_t* const kName = L"ノードエディター";
static const wchar_t* const kMode[13] = { L"ノーマル", L"加算", L"減算", L"乗算", L"スクリーン", L"オーバーレイ", L"ソフトライト", L"ハードライト", L"比較 (暗)", L"比較 (明)", L"差の絶対値", L"カラー", L"輝度" };
static const Color ORANGE(255, 240, 140, 50), GREEN(255, 90, 190, 110), BLUE(255, 90, 140, 230);
struct Port { int node = 0, slot = 0; bool out = false; bool key() const { return slot < 0; } }; // node=0: 出力なら映像のソース、入力なら最終出力
struct Link { int src, dst, slot; };
enum Mode { IDLE, MOVE, WIRE, BOX, PAN, DROP };

static HWND g_wnd; static EDIT_HANDLE* g_ed;
static float g_zoom = 1; static PointF g_pan; static int64_t g_fitted = 0; static bool g_fit = true;
static std::set<int> g_sel; static bool g_linkSel = false; static Link g_link;
static Mode g_mode = IDLE; static POINT g_start, g_last; static Port g_from; static ng::Graph g_edit; static bool g_moved = false, g_keepSel = false;
static RECT g_btn[6]; static RECT g_notice; static bool g_lib = false; static int g_libHot = -1, g_libDrag = -1, g_libScroll = 0; static RECT g_libRc, g_libItem[fx::KINDS]; // 右のエフェクト一覧
static bool g_pick = false, g_pickInv = false, g_cut = false; static Link g_picked; // つかんで外しているリンク
enum { MOVE_SRC = -10, MOVE_OUT = -11 }; // ソース・出力の移動

static float S() { return ui_scale(g_ed) * g_zoom; }
static const ng::Graph& G() { return g_mode == MOVE ? g_edit : grade_graph(); }
static PointF at(double x, double y) { float s = S(); return PointF(g_pan.X + (float)x * 140 * s, g_pan.Y + (float)y * 124 * s); }
static RectF box(const ng::Node& a) { float s = S(), w = (a.mixer() ? 46 : 96) * s, h = a.mixer() ? std::max(58.0f, 20.0f * a.in.size() + 14) * s : 76 * s; PointF p = at(a.x, a.y); return RectF(p.X + (96 * s - w) / 2, p.Y, w, h); }
static void bounds(double& x0, double& x1, double& y0, double& y1) { ng::bounds(G(), x0, x1, y0, y1); }
static PointF port(const Port& p) {
    float s = S(); if (!p.node) { const ng::Graph& g = G(); PointF q = p.out ? at(g.sx, g.sy) : at(g.ox, g.oy); return PointF(q.X + (p.out ? -44 : 96 + 44) * s, q.Y + 29 * s); }
    const ng::Node* a = G().get(p.node); if (!a) return PointF(-9999, -9999); RectF r = box(*a); if (p.out) return PointF(r.GetRight(), r.Y + (p.key() ? 64 : a->mixer() ? 20 : 29) * s);
    return PointF(r.X, r.Y + (a->mixer() ? 14 + 20 * p.slot : p.key() ? 64 : 29) * s);
}
static std::vector<Link> links() { std::vector<Link> v; const ng::Graph& g = G(); for (auto& a : g.n) { for (size_t i = 0; i < a.in.size(); i++) if (a.in[i] != ng::NONE) v.push_back({ a.in[i], a.id, (int)i }); if (a.key != ng::NONE) v.push_back({ a.key, a.id, -1 }); } if (g.out != ng::NONE) v.push_back({ g.out, 0, 0 }); return v; }
static void curve(PointF a, PointF b, PointF* p) { float d = std::max(18 * S(), fabsf(b.X - a.X) * 0.45f); p[0] = a; p[1] = PointF(a.X + d, a.Y); p[2] = PointF(b.X - d, b.Y); p[3] = b; }

static void fit(int W, int H) {
    double x0, x1, y0, y1; bounds(x0, x1, y0, y1); { auto& e = G(); if (e.ends && !e.n.empty()) { x0 = std::min({ x0, e.sx, e.ox }); x1 = std::max({ x1, e.ox, e.sx }); y0 = std::min({ y0, e.sy, e.oy }); y1 = std::max({ y1, e.sy, e.oy }); } } float u = ui_scale(g_ed); double w = (x1 - x0) * 140 + 96 + 130, h = (y1 - y0) * 124 + 128;
    g_zoom = (float)std::clamp(std::min(W / (w * u), (H - 26 * u) / (h * u)), 0.25, 1.25); float s = S(); g_pan = PointF((float)(W - ((x0 + x1) * 140 + 96) * s) / 2, 26 * u + (float)(H - 26 * u - ((y0 + y1) * 124 + 76) * s) / 2 + 6 * s);
}

// ---- ノードの中の映像。各ノードの処理結果はスクリプトから届く (lut.cpp)。無効なノードは入ってきた映像をそのまま見せる
static const UINT WM_THUMB = WM_APP + 1, WM_EVENT = WM_APP + 2; static const UINT_PTR TIMER_THUMB = 1;
static const int64_t SRC = -1; // ソースの映像の番号
static std::atomic<bool> g_thumbPosted{ false }, g_eventPosted{ false }; static DWORD g_event = 0; static int g_tries = 0; static int64_t g_srcObj = 0; static int g_srcFrame = -1;
void thumbs_changed() { HWND h = g_wnd; if (h && !g_thumbPosted.exchange(true)) PostMessageW(h, WM_THUMB, 0, 0); }
static RectF screen(const RectF& r) { float s = r.Width / 96; return RectF(r.X + 5 * s, r.Y + 5 * s, r.Width - 10 * s, 48 * s); }
static int64_t image_id(int id) { // そのノードに見せる映像。0=なし
    const ng::Graph& g = grade_graph(); for (int k = 0; k < 100; k++) { if (id == ng::SOURCE) return SRC; const ng::Node* a = g.get(id); if (!a) return 0; if (a->on && !g.bypass && grade_valid() && ng::attached(g, id)) return a->fx; id = a->in[0]; } return 0;
}
static bool image(int id, Thumb& t) { int64_t k = image_id(id); return k && (k != SRC || g_srcObj == grade_object()) && thumb_get(k, t); }
static void show(Graphics& g, Thumb& t, RectF q, bool on) {
    Bitmap b(t.w, t.h, t.w * 4, PixelFormat32bppRGB, (BYTE*)t.pix.data()); float k = std::min(q.Width / t.w, q.Height / t.h), w = t.w * k, h = t.h * k; ImageAttributes ia; ia.SetWrapMode(WrapModeTileFlipXY);
    if (!on) { ColorMatrix m = { { { .45f, 0, 0, 0, 0 }, { 0, .45f, 0, 0, 0 }, { 0, 0, .45f, 0, 0 }, { 0, 0, 0, 1, 0 }, { 0, 0, 0, 0, 1 } } }; ia.SetColorMatrix(&m); }
    SolidBrush bk(gray(12)); g.FillRectangle(&bk, q); g.SetInterpolationMode(InterpolationModeHighQualityBicubic); g.SetPixelOffsetMode(PixelOffsetModeHalf); g.DrawImage(&b, RectF(q.X + (q.Width - w) / 2, q.Y + (q.Height - h) / 2, w, h), 0, 0, (float)t.w, (float)t.h, UnitPixel, &ia); g.SetPixelOffsetMode(PixelOffsetModeDefault);
}
static bool hit_port(POINT p, Port& o, bool any = false); static bool hit_link(POINT p, Link& o, int skip = 0); static float g_hitT; static bool g_over = false; static Link g_overLink; // 線のどのあたりか / マウスが乗っている線
static bool drop_port(POINT p, Port& q) { return hit_port(p, q, true) && q.out != g_from.out && q.key() == g_from.key(); }
static RectF end_label(bool out) { PointF p = port({ 0, 0, out }); float s = S(); return RectF(p.X - 30 * s, p.Y - 23 * s, 60 * s, 16 * s); }
static bool editing() { return host_editing(); }
static void check_thumbs() { // 映像が変わった後しばらくしても届いていないノードがあれば、描画を頼む
    if (!g_wnd || !IsWindowVisible(g_wnd) || !editing() || !grade_object() || grade_graph().n.empty()) return;
    EDIT_INFO info{}; g_ed->get_edit_info(&info, sizeof(info)); bool miss = false, src = false; Thumb t;
    for (auto& a : grade_graph().n) { if (a.mixer()) continue; int64_t k = image_id(a.id); if (k == SRC) src = true; else if (k && (!thumb_get(k, t) || (int)(t.at - g_event) < -200)) miss = true; }
    if (src && (g_srcObj != grade_object() || g_srcFrame != info.frame)) { // ソースは効果をかける前の映像
        g_srcObj = grade_object(); g_srcFrame = info.frame; struct P { int frame; } p{ info.frame };
        g_ed->call_read_section_param(&p, [](void* q, EDIT_SECTION* e) { if (OBJECT_HANDLE o = e->get_focus_object()) g_ed->rendering_object_video(o, ((P*)q)->frame, false, nullptr, [](void*, int, const void* buf, int w, int h, int pitch) {
            if (!buf || w <= 0 || h <= 0) return; int tw, th; thumb_size(w, h, tw, th); std::vector<uint8_t> o((size_t)tw * th * 4);
            for (int y = 0; y < th; y++) for (int x = 0; x < tw; x++) { int c[3] = {}; for (int j = 0; j < 4; j++) for (int i = 0; i < 4; i++) { const uint8_t* s = (const uint8_t*)buf + (ptrdiff_t)((y * 8 + j * 2 + 1) * (int64_t)h / (th * 8)) * pitch + (size_t)((x * 8 + i * 2 + 1) * (int64_t)w / (tw * 8)) * 4; for (int k = 0; k < 3; k++) c[k] += s[k] * s[3] / 255; } for (int k = 0; k < 3; k++) o[((size_t)y * tw + x) * 4 + k] = (uint8_t)(c[k] / 16); }
            thumb_put(SRC, o.data(), tw, th); thumbs_changed(); }); });
    }
    if (miss && g_tries < 2) { g_tries++; g_ed->rendering_scene_video(info.frame, nullptr, [](void*, int, const void*, int, int, int) {}); SetTimer(g_wnd, TIMER_THUMB, 600, nullptr); }
}
static void event() { g_event = GetTickCount(); g_tries = 0; thumb_enable(g_wnd && IsWindowVisible(g_wnd) && editing()); if (g_wnd) SetTimer(g_wnd, TIMER_THUMB, 250, nullptr); }

static PointF g_plus; static const ng::Node* hit_node(POINT p, int skip = 0);
static float lib_width(int W) { float u = ui_scale(g_ed); return g_lib ? std::min(150 * u, W * .5f) : 0; }
static void library(Graphics& g, const Font& f, int W, int H, float u, bool on) { // エフェクトの一覧。クリックで新しいノード、ドラッグで既存のノードに付ける
    std::fill(g_libItem, g_libItem + fx::KINDS, RECT{}); g_libRc = {}; if (!g_lib) return; const float w = lib_width(W), x = W - w, top = 26 * u; SolidBrush b(gray(34)), it(gray(46)), hot(gray(66)); Pen line(gray(18), 1); RectF all(x, top, w, H - top); g.FillRectangle(&b, all); g.DrawLine(&line, x, top, x, (float)H); g_libRc = to_rect(all);
    float need = 41 * u; for (int k = 0; k < fx::KINDS; k++) need += (k && fx::kKind[k].group == fx::kKind[k - 1].group ? 0 : 18 * u) + 20 * u; g_libScroll = std::clamp(g_libScroll, 0, std::max(0, (int)(need - all.Height))); g.SetClip(all); float y = top + 3 * u - g_libScroll;
    for (int k = 0; k < fx::KINDS; k++) { if (!k || fx::kKind[k].group != fx::kKind[k - 1].group) { text(g, f, fx::kKind[k].group, RectF(x + 8 * u, y, w - 12 * u, 18 * u), gray(140), StringAlignmentNear); y += 18 * u; }
        RectF r(x + 6 * u, y, w - 12 * u, 19 * u); g.FillRectangle(g_libHot == k && on ? &hot : &it, r); SolidBrush m(on ? Color(255, 235, 190, 90) : gray(80)); g.FillEllipse(&m, r.X + 7 * u, r.Y + 6 * u, 7 * u, 7 * u); text(g, f, fx::kKind[k].name, RectF(r.X + 20 * u, r.Y, r.Width - 22 * u, r.Height), gray(on ? 220 : 95), StringAlignmentNear); RectF c; RectF::Intersect(c, r, all); if (c.Height > 0) g_libItem[k] = to_rect(c); y += 20 * u; }
    text(g, f, L"クリック：新しいノード", RectF(x + 8 * u, y, w - 10 * u, 18 * u), gray(125), StringAlignmentNear); text(g, f, L"ドラッグ：ノードに付ける", RectF(x + 8 * u, y + 17 * u, w - 10 * u, 18 * u), gray(125), StringAlignmentNear); g.ResetClip(); if (need > all.Height) { SolidBrush k(gray(95)); float h = all.Height * all.Height / need; g.FillRectangle(&k, (float)W - 4 * u, top + g_libScroll * all.Height / need, 3 * u, h); } // 続きがある印
}
static int lib_at(POINT p) { for (int k = 0; k < fx::KINDS; k++) if (PtInRect(&g_libItem[k], p)) return k; return -1; }
static void lib_new(int k) { // 選択中のノードの後ろに、エフェクト付きのノードを足す (取り消しは1回)
    if (!grade_object()) return; ng::Graph g = grade_graph(); int cur = grade_current(), id = g.n.empty() || !g.get(cur) ? ng::append(g) : ng::add_serial(g, cur); if (!id) return; g_sel.clear(); g_fit = true; if (grade_commit(g, id, fx::format(fx::make(k)))) { panel_page_fx(); if (!strcmp(fx::kKind[k].id, "remove")) window_new('c'); } // 消す場所を囲む円も一緒に出す
}
static void draw(Graphics& g, int W, int H) {
    const float u = ui_scale(g_ed); const ng::Graph& gr = G(); g_plus = PointF(-9999, 0);
    if (g_fitted != grade_object()) { g_fitted = grade_object(); g_fit = true; g_sel.clear(); }
    if (g_fit && g_mode == IDLE) { fit(W - (int)lib_width(W), H); g_fit = false; }
    const float s = S(); g.Clear(gray(27)); g.SetSmoothingMode(SmoothingModeAntiAlias); g.SetTextRenderingHint(TextRenderingHintClearTypeGridFit);
    { SolidBrush dot(gray(42)); float step = 28 * s; if (step > 7) for (float y = fmodf(g_pan.Y, step); y < H; y += step) for (float x = fmodf(g_pan.X, step); x < W; x += step) g.FillRectangle(&dot, x, y, 1.0f, 1.0f); }
    Font f(L"Yu Gothic UI", std::max(7.0f, 11 * s), FontStyleRegular, UnitPixel), uf(L"Yu Gothic UI", 11 * u, FontStyleRegular, UnitPixel); const bool live = grade_valid() && !gr.bypass;
    if (!gr.n.empty()) {
        // 離した時に置き換わる接続と、切り離したノードが入る接続は、先にオレンジで示す
        Link mark{ 0, -1, 0 }; Port to; bool plus = false; if (g_mode == WIRE && g_moved && drop_port(g_last, to)) { Port d = g_from.out ? to : g_from; mark = { 0, d.node, d.slot }; }
        if (g_mode == MOVE && g_moved && g_from.node > 0 && !ng::attached(gr, g_from.node) && !hit_node(g_last, g_from.node) && gr.get(g_from.node) && !gr.get(g_from.node)->mixer()) { Link t; if (hit_link(g_last, t, g_from.node) && t.slot >= 0) { mark = t; plus = true; } }
        for (auto& l : links()) { if (g_mode == WIRE && g_pick && l.dst == g_picked.dst && l.slot == g_picked.slot) continue; bool sel = (g_linkSel && l.dst == g_link.dst && l.slot == g_link.slot) || (l.dst == mark.dst && l.slot == mark.slot); PointF p[4]; curve(port({ l.src, l.slot < 0 ? -1 : 0, true }), port({ l.dst, l.slot, false }), p); bool over = g_over && g_mode == IDLE && l.dst == g_overLink.dst && l.slot == g_overLink.slot; Pen pen(sel ? ORANGE : over ? Color(255, 120, 190, 255) : !live ? gray(80) : l.slot < 0 ? BLUE : gray(165), (sel || over ? 2.6f : 1.6f) * s); g.DrawBezier(&pen, p[0], p[1], p[2], p[3]);
            if (plus && sel && l.dst == mark.dst) { PointF c((p[0].X + 3 * p[1].X + 3 * p[2].X + p[3].X) / 8, (p[0].Y + 3 * p[1].Y + 3 * p[2].Y + p[3].Y) / 8); g_plus = c; } }
        for (bool out : { true, false }) { PointF p = port({ 0, 0, out }); float r = 6 * s; SolidBrush b(GREEN); g.FillEllipse(&b, p.X - r, p.Y - r, 2 * r, 2 * r); if (s > 0.5) text(g, f, out ? L"ソース" : L"出力", end_label(out), gray(140)); }
        for (auto& a : gr.n) {
            RectF r = box(a); bool cur = a.id == grade_current(), sel = g_sel.count(a.id) > 0; int v = a.on ? 62 : 40; SolidBrush b(gray(v)), in(gray(a.on ? 48 : 34)); Pen o(cur ? ACCENT : sel ? Color(255, 200, 120, 110) : gray(92), (cur || sel ? 2.0f : 1.0f) * s);
            g.FillRectangle(&b, r); if (!a.mixer()) { RectF q = screen(r); g.FillRectangle(&in, q); Thumb t; if (image(a.id, t)) show(g, t, q, a.on && live); } g.DrawRectangle(&o, r); Color fc = gray(a.on ? 225 : 110);
            const int fk = a.used & 64 ? (int)(a.used >> 8) : -1; if (!a.label.empty() || fk >= 0) text(g, f, a.label.empty() ? fx::kKind[std::min(fk, fx::KINDS - 1)].name : widen(a.label).c_str(), RectF(r.X - 20 * s, r.Y - 19 * s, r.Width + 40 * s, 17 * s), a.label.empty() ? Color(255, 215, 180, 105) : gray(205));
            if (g_mode == DROP && g_moved && !a.mixer()) if (auto* h = hit_node(g_last); h && h->id == a.id) { Pen hp(ORANGE, 3 * s); g.DrawRectangle(&hp, r); }
            if (a.mixer()) { text(g, f, a.type == 'p' ? L"P" : L"L", r, fc); if (s > 0.5) text(g, f, a.type == 'p' ? L"パラレル" : a.mode ? kMode[a.mode] : L"レイヤー", RectF(r.X - 25 * s, r.GetBottom() + 1 * s, r.Width + 50 * s, 16 * s), gray(150)); }
            else {
                wchar_t t[16]; swprintf(t, 16, L"%02d", gr.number(a.id)); text(g, f, t, RectF(r.X + 7 * s, r.Y + 56 * s, std::max(22 * s, 16 * u), 17 * s), a.on ? Color(255, 240, 240, 240) : Color(255, 200, 90, 80));
                static const wchar_t* bn[7] = { L"◉", L"∿", L"⌖", L"▦", L"◌", L"◯", L"★" }; float x = r.X + 33 * s; for (int i = 0; i < 7; i++) if (a.used >> i & 1) { text(g, f, bn[i], RectF(x, r.Y + 56 * s, 13 * s, 17 * s), a.on ? Color(255, 150, 190, 235) : gray(100)); x += 11 * s; }
                if (a.key != ng::NONE && a.inv) { RectF q(r.GetRight() - 34 * s, r.Y + 7 * s, 27 * s, 14 * s); SolidBrush bk(Color(170, 20, 22, 30)); g.FillRectangle(&bk, q); text(g, f, L"反転", q, Color(255, 160, 190, 250)); }
                if (!a.on) { Pen x2(Color(255, 170, 70, 60), 1.4f * s); RectF q = screen(r); g.DrawLine(&x2, q.X, q.GetBottom(), q.GetRight(), q.Y); }
            }
            auto dot = [&](Port p) { PointF c = port(p); float k = 4 * s; if (p.key()) { SolidBrush q(BLUE); PointF t[3] = { { c.X - k, c.Y - k }, { c.X + k, c.Y }, { c.X - k, c.Y + k } }; g.FillPolygon(&q, t, 3); } else { SolidBrush q(GREEN); g.FillRectangle(&q, c.X - k, c.Y - k, 2 * k, 2 * k); } };
            for (int i = 0; i < (int)a.in.size(); i++) dot({ a.id, i, false }); dot({ a.id, 0, true }); if (!a.mixer()) { dot({ a.id, -1, false }); dot({ a.id, -1, true }); }
        }
    }
    if (g_plus.X > -9000) { float k = 9 * s; SolidBrush b(ORANGE); Pen w(gray(20), 2 * s); g.FillEllipse(&b, g_plus.X - k, g_plus.Y - k, 2 * k, 2 * k); g.DrawLine(&w, g_plus.X - k * .55f, g_plus.Y, g_plus.X + k * .55f, g_plus.Y); g.DrawLine(&w, g_plus.X, g_plus.Y - k * .55f, g_plus.X, g_plus.Y + k * .55f); }
    if (g_mode == DROP && g_moved) { float u2 = u; RectF r(g_last.x + 10 * u2, g_last.y + 6 * u2, 104 * u2, 20 * u2); SolidBrush b(Color(225, 70, 66, 50)); g.FillRectangle(&b, r); text(g, uf, fx::kKind[g_libDrag].name, r, gray(240)); }
    if (g_mode == WIRE) { PointF a = port(g_from), b((float)g_last.x, (float)g_last.y), p[4]; if (!g_from.out) std::swap(a, b); curve(a, b, p); Pen pen(g_from.key() ? BLUE : GREEN, 2 * s); g.DrawBezier(&pen, p[0], p[1], p[2], p[3]); }
    if (g_mode == BOX) { RectF r((float)std::min(g_start.x, g_last.x), (float)std::min(g_start.y, g_last.y), (float)abs(g_last.x - g_start.x), (float)abs(g_last.y - g_start.y)); SolidBrush b(Color(40, 255, 255, 255)); Pen p(gray(150), 1); g.FillRectangle(&b, r); g.DrawRectangle(&p, r); }
    SolidBrush bar(gray(40)); g.FillRectangle(&bar, 0.0f, 0.0f, (float)W, 26 * u); bool on = !gr.n.empty(); float x = 4 * u; library(g, uf, W, H, u, grade_object() != 0); const wchar_t* t[6] = { gr.bypass ? L"グレード オフ" : L"グレード オン", L"＋ノード", L"整列", L"全体表示", page_color() ? L"編集画面へ戻る" : L"カラグレ画面", L"エフェクト" }; float w[6] = { 76, 58, 38, 56, 84, 62 };
    if (W < 400 * u) { t[0] = gr.bypass ? L"オフ" : L"オン"; t[1] = L"＋"; t[3] = L"全体"; t[4] = page_color() ? L"戻る" : L"カラグレ"; const float n[6] = { 32, 22, 34, 34, 50, 58 }; std::copy(n, n + 6, w); } // 狭い時は短く
    for (int i = 0; i < 6; i++) { RectF r(x, 3 * u, w[i] * u, 20 * u); tab(g, uf, t[i], r, i == 5 ? g_lib : i == 0 && on && !gr.bypass, i >= 4 || (i == 1 ? grade_object() != 0 : on), u); g_btn[i] = to_rect(r); x += r.Width + 3 * u; }
    wchar_t z[16]; swprintf(z, 16, L"%d%%", (int)(g_zoom * 100 + .5f)); if (W - x > 50 * u) text(g, uf, z, RectF(W - 50 * u, 0, 44 * u, 26 * u), gray(140), StringAlignmentFar);
    const wchar_t* msg = !grade_object() ? L"タイムラインでオブジェクトを選択してください" : !on ? L"「＋ノード」で調整を始めます" : grade_failed() ? L"変更できませんでした（再生中・出力中、または選択が変わっています）" : grade_stale() ? L"設定ウィンドウで効果が変更されました。ここをクリックすると接続を更新します" : !grade_valid() ? L"接続が途切れているため、グレード全体が無効になっています" : std::any_of(gr.n.begin(), gr.n.end(), [](auto& a) { return a.on && effect_short(-a.fx); }) ? L"映像が大きい（4Kなど）ため、枝分かれの色が正しく出ません。直列につなぐか、フルHDの動画で使ってください" : L"";
    g_notice = {}; if (*msg) { RectF r(0, 26 * u, (float)W, 19 * u); SolidBrush b(Color(225, 40, 38, 34)); g.FillRectangle(&b, r); text(g, uf, msg, RectF(6 * u, r.Y, W - 12 * u, r.Height), Color(255, 235, 170, 80), StringAlignmentNear); if (on && grade_stale()) g_notice = to_rect(r); }
}

static bool hit_port(POINT p, Port& o, bool any) {
    float best = 9 * S(); bool r = false; auto t = [&](Port q) { PointF c = port(q); float d = hypotf(p.x - c.X, p.y - c.Y); if (d < best) { best = d; o = q; r = true; } };
    if (any) best *= 1.6f; t({ 0, 0, true }); t({ 0, 0, false }); for (auto& a : G().n) { for (int i = 0; i < (int)a.in.size(); i++) t({ a.id, i, false }); t({ a.id, 0, true }); if (!a.mixer()) { t({ a.id, -1, false }); t({ a.id, -1, true }); } } return r;
}
static const ng::Node* hit_node(POINT p, int skip) { auto& n = G().n; for (size_t i = n.size(); i--;) if (n[i].id != skip && box(n[i]).Contains((float)p.x, (float)p.y)) return &n[i]; return nullptr; }
static bool hit_link(POINT p, Link& o, int skip) {
    for (auto& l : links()) { if (skip && (l.src == skip || l.dst == skip)) continue; PointF c[4]; curve(port({ l.src, l.slot < 0 ? -1 : 0, true }), port({ l.dst, l.slot, false }), c); for (int i = 0; i <= 40; i++) { float t = i / 40.f, q = 1 - t, a = q * q * q, b = 3 * q * q * t, d = 3 * q * t * t, e = t * t * t; if (hypotf(a * c[0].X + b * c[1].X + d * c[2].X + e * c[3].X - p.x, a * c[0].Y + b * c[1].Y + d * c[2].Y + e * c[3].Y - p.y) < (skip ? 26 : 6) * S()) { o = l; g_hitT = t; return true; } } }
    return false;
}

static void label(int id) {
    const ng::Node* a = grade_graph().get(id); if (!a) return; RectF r = box(*a); float u = ui_scale(g_ed); RECT q = to_rect(RectF(r.X - 10 * u, std::max(28 * u, r.Y - 22 * u), std::max(110 * u, r.Width + 20 * u), 20 * u)); int64_t fx = a->fx;
    edit_text(g_wnd, q, widen(a->label), u, [fx](const std::wstring& t) { ng::Graph g = grade_graph(); for (auto& n : g.n) if (n.fx == fx) { n.label = narrow(t); grade_commit(g, grade_current()); return; } });
}

enum Cmd { SERIAL = 1, BEFORE, PARALLEL, LAYER, OUTSIDE, APPEND, CORRECTOR, TOGGLE, TOGGLE_ALL, BYPASS_ALL, RESET, RESET_KEEP, RESET_ALL, DEL, EXTRACT, LABEL, CLEAN, ADD_INPUT, MORPH, PREV, NEXT, KEYINV, FIT, UNLINK, ADD_CIRCLE, ADD_LINEAR, ADD_POLYGON, ADD_CURVE, ADD_GRADIENT, VIEW, VIEW_BW, COPY, PASTE, PASTE_NEW, COPY_ALL, PASTE_ALL, MODE0 = 100 };
void node_command(int cmd) {
    if (cmd >= ADD_CIRCLE && cmd <= ADD_GRADIENT) { size_t n = grade_graph().n.size(); node_command(SERIAL); if (grade_graph().n.size() > n) window_new("clpbg"[cmd - ADD_CIRCLE]); return; }
    if (cmd == VIEW || cmd == VIEW_BW) { int v = cmd == VIEW ? 2 : 1; if (grade_link().id) grade_set_view(grade_link().view == v ? 0 : v); return; }
    if (!grade_object()) return; ng::Graph g = grade_graph(); int cur = grade_current(), sel = cur; ng::Node* a = g.get(cur); auto many = [&] { std::set<int> v = g_sel; v.insert(cur); return v; };
    if (cmd == COPY_ALL) return clip_copy(); if (cmd == PASTE_ALL) { g_sel.clear(); g_fit = true; return clip_paste(); }
    if (cmd == COPY || cmd == PASTE) { std::set<int> v = g_sel; if (!v.count(cur)) v = { cur }; if (cmd == COPY) return nodeclip_copy(v); size_t n = g.n.size(); nodeclip_paste(v, cur); if (grade_graph().n.size() != n) { g_sel.clear(); g_fit = true; } return; }
    if (cmd == PASTE_NEW) { g_sel.clear(); g_fit = true; return nodeclip_add(cur); }
    if (g.n.empty()) { if (cmd >= SERIAL && cmd <= CORRECTOR && cmd != PARALLEL && cmd != LAYER && cmd != OUTSIDE) { sel = ng::append(g); grade_commit(g, sel); } return; }
    if (cmd >= MODE0) { if (a && a->type == 'l') { a->mode = std::clamp(cmd - MODE0, 0, 12); grade_commit(g, cur); } return; }
    if (!a && cmd != APPEND && cmd != CORRECTOR && cmd != TOGGLE_ALL && cmd != BYPASS_ALL && cmd != RESET_ALL && cmd != RESET_KEEP && cmd != CLEAN && cmd != FIT) return;
    switch (cmd) {
    case SERIAL: sel = ng::add_serial(g, cur); break;
    case BEFORE: sel = ng::add_before(g, cur); break;
    case PARALLEL: sel = ng::add_mix(g, cur, 'p'); break;
    case LAYER: sel = ng::add_mix(g, cur, 'l'); break;
    case OUTSIDE: sel = ng::add_outside(g, cur); break;
    case APPEND: sel = ng::append(g); break;
    case CORRECTOR: { double x0, x1, y0, y1; bounds(x0, x1, y0, y1); ng::Node n = ng::make(g, 'c', x0, y1 + 1); g.n.push_back(n); sel = n.id; break; }
    case TOGGLE: { bool v = !a->on; for (int i : many()) if (ng::Node* n = g.get(i); n && (i == cur || g_sel.count(cur))) n->on = v; break; }
    case TOGGLE_ALL: { bool any = false; for (auto& n : g.n) any |= n.on; for (auto& n : g.n) n.on = !any; break; }
    case BYPASS_ALL: g.bypass = !g.bypass; break;
    case RESET: if (a->mixer()) return; a->fx = 0; break; // 初期値の効果に作り直す
    case RESET_KEEP: for (auto& n : g.n) if (!n.mixer()) n.fx = 0; break;
    case RESET_ALL: g = ng::Graph(); sel = ng::append(g); break;
    case DEL: if (g_linkSel) { ng::disconnect(g, g_link.dst, g_link.slot); g_linkSel = false; } else { const ng::Node* p = g.get(a->in[0]); sel = p ? p->id : 0; for (int i : many()) ng::remove(g, i); if (!g.get(sel)) sel = g.get(g.out) ? g.out : g.n.empty() ? 0 : g.n[0].id; int64_t keep = g.get(sel) ? g.get(sel)->fx : 0; ng::renumber(g); for (auto& n : g.n) if (n.fx == keep) sel = n.id; } break;
    case EXTRACT: { double x0, x1, y0, y1; bounds(x0, x1, y0, y1); ng::detach(g, cur); if (ng::Node* n = g.get(cur)) n->y = y1 + 1; break; }
    case LABEL: label(cur); return;
    case CLEAN: ng::cleanup(g); g_fit = true; break;
    case ADD_INPUT: if (!a->mixer() || (int)a->in.size() >= ng::MAXIN) return; a->in.push_back(ng::NONE); break;
    case MORPH: if (!a->mixer()) return; a->type = a->type == 'p' ? 'l' : 'p'; a->mode = 0; break;
    case PREV: case NEXT: { std::vector<int> v; for (auto& n : g.n) if (!n.mixer()) v.push_back(n.id); if (v.empty()) return; std::sort(v.begin(), v.end()); int k = (int)(std::find(v.begin(), v.end(), cur) - v.begin()), n = (int)v.size(); g_sel.clear(); grade_select(v[(k == n ? 0 : k + (cmd == NEXT ? 1 : n - 1)) % n]); return; }
    case KEYINV: if (a->key == ng::NONE) return; a->inv = !a->inv; break;
    case FIT: g_fit = true; InvalidateRect(g_wnd, nullptr, FALSE); return;
    default: return;
    }
    if (cmd <= CORRECTOR && !sel) return;
    if (cmd <= CORRECTOR || (cmd == DEL && g.n.size() != grade_graph().n.size()) || cmd == RESET_ALL) { g_sel.clear(); g_fit = true; }
    grade_commit(g, sel);
}

bool node_key(UINT msg, WPARAM vk, LPARAM lp, bool editor) {
    if (msg == WM_SYSCHAR) return vk == 'H' || vk == 'h' || vk == 's' || vk == 'p' || vk == 'l' || vk == 'o' || vk == 'k' || vk == 'd' || vk == 'c' || vk == 'q' || vk == 'g' || vk == 'b' || vk == ';' || vk == ':' || vk == '+' || vk == '*' || vk == '"' || vk == '\'';
    HWND host = g_ed->get_host_app_window ? g_ed->get_host_app_window() : nullptr; auto pass = [&] { if (!host || vk == VK_DELETE || vk == VK_BACK) return false; PostMessageW(host, msg, vk, lp); return true; }; // 使わないキーは本体へ (再生、フレーム移動、元に戻すなど)。削除キーは誤操作を防ぐため渡さない
    if (msg == WM_KEYUP) return pass();
    if (msg != WM_KEYDOWN && msg != WM_SYSKEYDOWN) return false;
    bool alt = msg == WM_SYSKEYDOWN && (lp >> 29 & 1), ctrl = GetKeyState(VK_CONTROL) < 0, shift = GetKeyState(VK_SHIFT) < 0; int c = 0; UINT scan = lp >> 16 & 0xff;
    if (alt && !ctrl && !shift) c = vk == 'S' ? SERIAL : vk == 'P' ? PARALLEL : vk == 'L' ? LAYER : vk == 'O' ? OUTSIDE : vk == 'K' ? APPEND : vk == 'D' ? TOGGLE_ALL : vk == 'C' ? ADD_CIRCLE : vk == 'Q' ? ADD_LINEAR : vk == 'G' ? ADD_POLYGON : vk == 'B' ? ADD_CURVE : 0;
    else if (alt && shift && !ctrl) c = scan == 0x27 ? PREV : scan == 0x28 ? NEXT : vk == 'H' ? VIEW_BW : 0; // ; キーとその右隣
    else if (!alt && shift && !ctrl) c = vk == 'S' ? BEFORE : vk == 'D' ? BYPASS_ALL : vk == 'H' ? VIEW : vk == VK_HOME ? RESET : 0;
    else if (!alt && ctrl) c = editor && vk == 'C' && !shift ? COPY : editor && vk == 'V' ? (shift ? PASTE_NEW : PASTE) : vk == 'D' && !shift ? TOGGLE : vk == VK_HOME ? (shift ? RESET_KEEP : RESET_ALL) : 0;
    else if (!alt && editor) c = vk == 'E' ? EXTRACT : vk == VK_DELETE || vk == VK_BACK ? DEL : 0;
    if (c) { node_command(c); return true; }
    return msg == WM_KEYDOWN && pass();
}

static int menu(POINT p) {
    HMENU m = CreatePopupMenu(), add = CreatePopupMenu(), cm = CreatePopupMenu(); auto I = [](HMENU h, int id, const wchar_t* t, bool on = true, bool ck = false) { AppendMenuW(h, MF_STRING | (on ? 0 : MF_GRAYED) | (ck ? MF_CHECKED : 0), id, t); }; auto L = [](HMENU h) { AppendMenuW(h, MF_SEPARATOR, 0, nullptr); };
    const ng::Graph& g = grade_graph(); const ng::Node* a = hit_node(p); Link l; bool on = !g.n.empty();
    if (a) {
        grade_select(a->id); if (!g_sel.count(a->id)) g_sel.clear(); a = g.get(grade_current()); g_linkSel = false; InvalidateRect(g_wnd, nullptr, FALSE); if (!a) return 0;
        I(add, SERIAL, L"シリアルノード\tAlt+S"); I(add, BEFORE, L"前にシリアルノード\tShift+S"); I(add, PARALLEL, L"パラレルノード\tAlt+P", !a->mixer()); I(add, LAYER, L"レイヤーノード\tAlt+L", !a->mixer()); I(add, OUTSIDE, L"アウトサイドノード\tAlt+O", !a->mixer()); I(add, APPEND, L"末尾に追加\tAlt+K"); L(add); I(add, ADD_CIRCLE, L"シリアルノード＋円ウィンドウ\tAlt+C"); I(add, ADD_LINEAR, L"シリアルノード＋四角ウィンドウ\tAlt+Q"); I(add, ADD_POLYGON, L"シリアルノード＋多角形ウィンドウ\tAlt+G"); I(add, ADD_CURVE, L"シリアルノード＋カーブウィンドウ\tAlt+B"); I(add, ADD_GRADIENT, L"シリアルノード＋グラデーション"); AppendMenuW(m, MF_POPUP, (UINT_PTR)add, L"ノードを追加"); L(m);
        I(m, COPY, L"コピー\tCtrl+C", !a->mixer() || g_sel.size() > 1); I(m, PASTE, L"貼り付け\tCtrl+V", nodeclip_ready()); I(m, PASTE_NEW, L"新しいノードとして貼り付け\tCtrl+Shift+V", nodeclip_ready()); L(m);
        I(m, LABEL, L"ノードラベル..."); I(m, TOGGLE, L"ノードを有効\tCtrl+D", true, a->on); if (a->key != ng::NONE) I(m, KEYINV, L"キー入力を反転", true, a->inv);
        if (a->mixer()) { L(m); I(m, ADD_INPUT, L"入力を追加", (int)a->in.size() < ng::MAXIN); I(m, MORPH, a->type == 'p' ? L"レイヤーミキサーノードに変更" : L"パラレルミキサーノードに変更"); if (a->type == 'l') { for (int i = 0; i < 13; i++) I(cm, MODE0 + i, kMode[i], true, a->mode == i); AppendMenuW(m, MF_POPUP, (UINT_PTR)cm, L"合成モード"); } }
        L(m); if (!a->mixer()) { I(m, RESET, L"ノードグレードをリセット\tShift+Home"); I(m, EXTRACT, L"ノードを抽出\tE"); } I(m, DEL, L"ノードを削除\tDelete");
    } else if (hit_link(p, l)) { g_link = l; g_linkSel = true; InvalidateRect(g_wnd, nullptr, FALSE); I(m, DEL, L"リンクを削除\tDelete"); }
    else { I(add, CORRECTOR, L"補正"); I(add, APPEND, L"末尾に追加\tAlt+K"); AppendMenuW(m, MF_POPUP, (UINT_PTR)add, L"ノードを追加"); I(m, PASTE_NEW, L"ノードを貼り付け\tCtrl+Shift+V", nodeclip_ready()); L(m); I(m, COPY_ALL, L"カラグレ全体をコピー", on); I(m, PASTE_ALL, L"カラグレ全体を貼り付け", clip_ready()); L(m); I(m, CLEAN, L"ノードグラフを整列", on); I(m, FIT, L"全体を表示", on); L(m); I(m, TOGGLE_ALL, L"すべてのノードを有効/無効\tAlt+D", on); I(m, BYPASS_ALL, L"すべてのグレードをバイパス\tShift+D", on, g.bypass); L(m); I(m, RESET_KEEP, L"グレードをリセットしてノードを維持\tCtrl+Shift+Home", on); I(m, RESET_ALL, L"すべてのグレードとノードをリセット\tCtrl+Home", on); }
    POINT q = p; ClientToScreen(g_wnd, &q); int r = TrackPopupMenu(m, TPM_RETURNCMD | TPM_RIGHTBUTTON, q.x, q.y, 0, g_wnd, nullptr); DestroyMenu(m); if (!a) DestroyMenu(cm); return r;
}

static void take(const Link& l) { g_pick = true; g_cut = false; g_picked = l; const ng::Node* d = G().get(l.dst); g_pickInv = d && d->inv; g_from = { l.src, l.slot < 0 ? -1 : 0, true }; }
static void press(POINT p, bool dbl, bool ctrl) {
    if (PtInRect(&g_notice, p)) { grade_commit(grade_graph(), grade_current()); return; }
    if (PtInRect(&g_btn[4], p)) { page_toggle(); return; }
    if (PtInRect(&g_btn[5], p)) { g_lib = !g_lib; g_libHot = -1; g_fit = true; InvalidateRect(g_wnd, nullptr, FALSE); return; }
    if (g_lib && PtInRect(&g_libRc, p)) { int k = lib_at(p); if (k >= 0 && grade_object() && !dbl) { g_libDrag = k; g_start = g_last = p; g_moved = false; g_mode = DROP; SetCapture(g_wnd); } return; }
    for (int i = 0; i < 4; i++) if (PtInRect(&g_btn[i], p)) { static const int c[4] = { BYPASS_ALL, SERIAL, CLEAN, FIT }; node_command(c[i]); return; }
    if (p.y < g_btn[0].bottom || grade_graph().n.empty()) return;
    g_start = g_last = p; g_moved = false; float s = S(); Port q; const ng::Node* a = hit_node(p); g_linkSel = false;
    if (!dbl && hit_port(p, q)) {
        g_from = q; g_mode = WIRE; g_pick = false; if (!q.out) for (auto& l : links()) if (l.dst == q.node && l.slot == q.slot) { take(l); break; } // つながっている入力をつかんだら、その端を外して動かす
        SetCapture(g_wnd); return; }
    if (!a) for (bool out : { true, false }) if (end_label(out).Contains((float)p.x, (float)p.y)) { g_edit = grade_graph(); g_from = { out ? MOVE_SRC : MOVE_OUT, 0, true }; g_mode = MOVE; SetCapture(g_wnd); return; } // 「ソース」「出力」の文字をつかむと、その位置を動かせる
    if (!a) for (auto& n : grade_graph().n) { RectF r = box(n); if (dbl && !n.label.empty() && RectF(r.X, r.Y - 19 * s, r.Width, 19 * s).Contains((float)p.x, (float)p.y)) { label(n.id); return; } }
    if (a) {
        int id = a->id; RectF r = box(*a);
        if (!a->mixer() && RectF(r.X + 5 * s, r.Y + 55 * s, 26 * s, 20 * s).Contains((float)p.x, (float)p.y)) { ng::Graph g = grade_graph(); g.get(id)->on ^= 1; grade_commit(g, grade_current()); return; } // 番号のクリックで有効/無効
        g_keepSel = ctrl; if (!ctrl && !g_sel.count(id)) g_sel.clear(); if (!ctrl) { g_sel.insert(id); grade_select(id); }
        g_edit = grade_graph(); g_from = { id, 0, true }; g_mode = MOVE; SetCapture(g_wnd); InvalidateRect(g_wnd, nullptr, FALSE); return;
    }
    Link l; if (hit_link(p, l)) { g_link = l; g_linkSel = true; InvalidateRect(g_wnd, nullptr, FALSE); if (g_hitT >= 0.5f && !dbl) { take(l); g_cut = true; g_mode = WIRE; SetCapture(g_wnd); } return; } // 線の右半分は、クリックで切断、ドラッグでつなぎ替え。左半分は選ぶだけ
    if (!ctrl) g_sel.clear(); g_mode = BOX; SetCapture(g_wnd); InvalidateRect(g_wnd, nullptr, FALSE);
}
static void move(POINT p, bool ctrl) {
    if (!g_moved && hypot(p.x - g_start.x, p.y - g_start.y) < 4) return; g_moved = true; float s = S();
    if (g_mode == PAN) { g_pan.X += p.x - g_last.x; g_pan.Y += p.y - g_last.y; }
    if (g_mode == MOVE) { double dx = (p.x - g_last.x) / (140.0 * s), dy = (p.y - g_last.y) / (124.0 * s); if (g_from.node == MOVE_SRC) { g_edit.sx += dx; g_edit.sy += dy; } else if (g_from.node == MOVE_OUT) { g_edit.ox += dx; g_edit.oy += dy; } else for (auto& a : g_edit.n) if (a.id == g_from.node || (!ctrl && g_sel.count(a.id))) { a.x += dx; a.y += dy; } }
    g_last = p; InvalidateRect(g_wnd, nullptr, FALSE);
}
static void release(POINT p, bool ctrl, bool alt) {
    if (g_mode == DROP) { int k = g_libDrag; g_mode = IDLE; InvalidateRect(g_wnd, nullptr, FALSE); bool in = PtInRect(&g_libRc, p) != 0; const ng::Node* a = in ? nullptr : hit_node(p); if (g_moved && in) return; if (g_moved && p.y < g_btn[0].bottom) return; if (g_moved && a) { if (!a->mixer() && grade_set_fx(a->id, k)) panel_page_fx(); } else lib_new(k); return; } // 何もない所で離した時とクリックは、新しいノード
    Mode m = g_mode; if (m == IDLE) return; ng::Graph g = grade_graph(); int cur = grade_current(), id = g_from.node;
    if (m == MOVE && id < 0) { ng::Graph e = g_edit; g_mode = IDLE; if (g_moved) grade_commit(e, cur); }
    else if (m == MOVE) {
        const ng::Node* over = g_moved ? hit_node(p, id) : nullptr; int to = over ? over->id : 0; Link l{}; bool ins = g_moved && !to && !ng::attached(g, id) && hit_link(p, l, id); ng::Graph e = g_edit; g_mode = IDLE;
        if (!g_moved) { if (g_keepSel) { if (!g_sel.erase(id)) g_sel.insert(id); } else { g_sel = { id }; } }
        else if (to && ctrl) { if (ng::swap(g, id, to)) grade_commit(g, to); }
        else if (to && alt) grade_copy(id, to);
        else { if (ins && ng::insert(e, id, l.dst, l.slot)) { ng::cleanup(e); g_fit = true; } grade_commit(e, cur); }
    } else g_mode = IDLE;
    if (m == WIRE && g_pick) { // 入力側の端を外した。別の入力ならつなぎ替え、何もない所なら切断
        Port q; g_pick = false; if (!g_moved && g_cut) { g_linkSel = false; ng::disconnect(g, g_picked.dst, g_picked.slot); grade_commit(g, cur); } else if (!g_moved) { g_link = g_picked; g_linkSel = true; } else { bool on = drop_port(p, q), same = on && q.node == g_picked.dst && q.slot == g_picked.slot; if (!same) { ng::disconnect(g, g_picked.dst, g_picked.slot); if (!on || ng::connect(g, g_picked.src, q.node, q.slot)) { if (on && q.key()) g.get(q.node)->inv = g_pickInv; grade_commit(g, cur); } } }
    } else if (m == WIRE && g_moved) { Port q; if (drop_port(p, q)) { Port a = g_from.out ? g_from : q, b = g_from.out ? q : g_from; if (ng::connect(g, a.node, b.node, b.slot)) grade_commit(g, cur); } }
    if (m == BOX) { RectF r((float)std::min(g_start.x, p.x), (float)std::min(g_start.y, p.y), (float)abs(p.x - g_start.x), (float)abs(p.y - g_start.y)); for (auto& a : g.n) if (g_moved && box(a).IntersectsWith(r)) g_sel.insert(a.id); }
    InvalidateRect(g_wnd, nullptr, FALSE);
}

static LRESULT CALLBACK proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    POINT p{ GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
    switch (msg) {
    case WM_ERASEBKGND: return 1;
    case WM_PRINTCLIENT: case WM_PAINT: paint(hwnd, msg, wp, draw); return 0;
    case WM_THUMB: g_thumbPosted = false; InvalidateRect(hwnd, nullptr, FALSE); return 0;
    case WM_EVENT: g_eventPosted = false; event(); return 0;
    case WM_TIMER: if (wp == TIMER_THUMB) { KillTimer(hwnd, TIMER_THUMB); check_thumbs(); return 0; } break;
    case WM_SHOWWINDOW: case WM_WINDOWPOSCHANGED: if (!g_eventPosted.exchange(true)) PostMessageW(hwnd, WM_EVENT, 0, 0); break;
    case WM_SIZE: g_fit = true; InvalidateRect(hwnd, nullptr, FALSE); return 0;
    case WM_LBUTTONDOWN: case WM_LBUTTONDBLCLK: SetFocus(hwnd); if (g_mode == IDLE) press(p, msg == WM_LBUTTONDBLCLK, (wp & MK_CONTROL) != 0); return 0;
    case WM_MBUTTONDOWN: if (g_mode == IDLE) { g_mode = PAN; g_start = g_last = p; g_moved = false; SetCapture(hwnd); } return 0;
    case WM_MOUSEMOVE: if (int k = g_lib ? lib_at(p) : -1; g_mode == IDLE && k != g_libHot) { g_libHot = k; InvalidateRect(hwnd, nullptr, FALSE); } if (g_mode == IDLE && g_lib && PtInRect(&g_libRc, p)) return 0; if (g_mode != IDLE) move(p, (wp & MK_CONTROL) != 0); else { Link l{}; Port q; bool o = !grade_graph().n.empty() && !hit_node(p) && !hit_port(p, q) && hit_link(p, l) && g_hitT >= 0.5f; if (o != g_over || (o && (l.dst != g_overLink.dst || l.slot != g_overLink.slot))) { g_over = o; g_overLink = l; InvalidateRect(hwnd, nullptr, FALSE); } } return 0;
    case WM_LBUTTONUP: case WM_MBUTTONUP: if (g_mode != IDLE) { release(p, (wp & MK_CONTROL) != 0, GetKeyState(VK_MENU) < 0); ReleaseCapture(); } return 0;
    case WM_CAPTURECHANGED: g_mode = IDLE; g_pick = false; InvalidateRect(hwnd, nullptr, FALSE); return 0;
    case WM_RBUTTONUP: if (g_lib && PtInRect(&g_libRc, p)) return 0; if (g_mode == IDLE && grade_object()) { if (int c = menu(p)) node_command(c); } return 0;
    case WM_RBUTTONDOWN: SetFocus(hwnd); return 0;
    case WM_CONTEXTMENU: return 0;
    case WM_MOUSEWHEEL: { ScreenToClient(hwnd, &p); if (g_lib && PtInRect(&g_libRc, p)) { g_libScroll -= GET_WHEEL_DELTA_WPARAM(wp) * 46 / WHEEL_DELTA; InvalidateRect(hwnd, nullptr, FALSE); return 0; } float z = std::clamp(g_zoom * powf(1.15f, GET_WHEEL_DELTA_WPARAM(wp) / (float)WHEEL_DELTA), 0.2f, 3.0f), k = z / g_zoom; g_pan.X = p.x - (p.x - g_pan.X) * k; g_pan.Y = p.y - (p.y - g_pan.Y) * k; g_zoom = z; InvalidateRect(hwnd, nullptr, FALSE); return 0; }
    case WM_KEYDOWN: case WM_SYSKEYDOWN: case WM_SYSCHAR: case WM_KEYUP: if (node_key(msg, wp, lp, true)) return 0; break;
    case WM_TESTPOS: { PointF c(0, 0); int id = (int)wp; if (lp == 5) { RECT r = id < 0 ? g_btn[5] : g_libItem[id]; return MAKELONG((r.left + r.right) / 2, (r.top + r.bottom) / 2); } if (lp == 3 || lp == 4) { RectF r = end_label(lp == 3); c = PointF(r.X + r.Width / 2, r.Y + r.Height / 2); } else if (lp >= 100) { c = port({ id, (int)(lp % 100) - 10, lp >= 200 }); } else if (auto* a = grade_graph().get(id)) { RectF r = box(*a); c = lp == 1 ? PointF(r.X + 16 * S(), r.Y + 65 * S()) : PointF(r.X + r.Width / 2, r.Y + 29 * S()); } return MAKELONG((int)c.X, (int)c.Y); } // 部品の位置 (テスト用)
    case WM_DESTROY: g_wnd = nullptr; thumb_enable(false); return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}
void nodes_changed() { if (!g_wnd) return; for (auto i = g_sel.begin(); i != g_sel.end();) i = grade_graph().get(*i) ? std::next(i) : g_sel.erase(i); InvalidateRect(g_wnd, nullptr, FALSE); if (!g_eventPosted.exchange(true)) PostMessageW(g_wnd, WM_EVENT, 0, 0); }
void node_register(HOST_APP_TABLE* host, EDIT_HANDLE* edit, HINSTANCE inst) {
    g_ed = edit; WNDCLASSEXW wc{ sizeof(wc) }; wc.style = CS_DBLCLKS; wc.lpszClassName = L"ColorGradeNode"; wc.lpfnWndProc = proc; wc.hInstance = inst; wc.hCursor = LoadCursorW(nullptr, IDC_ARROW); if (!RegisterClassExW(&wc)) return;
    g_wnd = CreateWindowExW(0, wc.lpszClassName, kName, WS_POPUP, 0, 0, 640, 300, nullptr, nullptr, inst, nullptr); if (!g_wnd) return; host->register_window_client(kName, g_wnd);
    for (EVENT_TYPE t : { EVENT_TYPE::UPDATE_OBJECT, EVENT_TYPE::CHANGE_EDIT_FRAME, EVENT_TYPE::CHANGE_EDIT_SCENE, EVENT_TYPE::CHANGE_EDIT_STATE }) host->register_event_listener(t, nullptr, [](void*) { HWND h = g_wnd; if (h && !g_eventPosted.exchange(true)) PostMessageW(h, WM_EVENT, 0, 0); });
}
