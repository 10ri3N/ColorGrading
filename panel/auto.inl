// 自動のページ (panel.cpp から読み込む)。今のコマに色調をかけた見本を並べ、押したものをノードの値として書き込む
#include "auto_core.h"
static const std::string kAutoTag = narrow(L"自動"); static const wchar_t* const kAutoK[3] = { L"弱め", L"標準", L"強め" }; static const double kAutoAmt[3] = { .5, 1, 1.5 };
struct AutoPic { int w = 0, h = 0; std::vector<uint32_t> pix; };
static AutoPic g_autoIn; static std::vector<uint32_t> g_autoOut[autog::LOOKS]; static autog::Stats g_autoStat; // 今のコマと見本
static int64_t g_autoFx = 0; static std::string g_autoKey; static int g_autoLv = 1, g_autoTry = 0; static DWORD g_autoEvent = 0; static std::atomic<bool> g_autoPosted{ false };

static const ng::Node* auto_node() { return g_graph.get(grade_current()); }
static bool auto_tagged() { const ng::Node* a = auto_node(); return a && a->label.compare(0, kAutoTag.size(), kAutoTag) == 0; }
static bool auto_blank() { // まだ何も調整していないノードか
    for (int i = 0; i < kItems; i++) if (g_item[i].anim || (i != 26 && fabs(g_item[i].v - g_item[i].def) > 1e-9)) return false; for (auto& c : g_link.curve) if (!c.empty()) return false; auto q = g_link.q.find("qon"); return g_link.win.empty() && g_lut.empty() && g_fx.kind < 0 && (q == g_link.q.end() || q->second == 0);
}
static bool auto_own() { return auto_tagged() || auto_blank(); } // このノードに直接書いてよいか。手で調整したノードは変えず、後ろに新しいノードを足す
static int auto_look() { if (!auto_tagged() || auto_blank()) return -1; std::wstring l = widen(auto_node()->label); for (int i = 0; i < autog::LOOKS; i++) if (l == widen(kAutoTag) + L" " + autog::kName[i]) return i; return -1; }
static bool auto_live() { return g_hwnd && g_page == 6 && g_effect && !g_mixer && IsWindowVisible(g_hwnd) && host_editing(); }
static bool auto_runs() { const ng::Node* a = auto_node(); return a && a->on && g_valid && !g_graph.bypass && ng::attached(g_graph, a->id); }
void auto_image() { HWND h = g_hwnd; if (h && !g_autoPosted.exchange(true)) PostMessageW(h, WM_AUTO, 0, 0); } // どのスレッドからでも呼べる

static void auto_build() { // 届いた映像から見本を作る
    Thumb t; if (!auto_live() || !thumb_get(pick_key(g_effect), t) || t.w <= 0) return; AutoPic p; double k = std::min(1.0, 220.0 / std::max(t.w, t.h)); p.w = std::max(1, (int)(t.w * k + .5)); p.h = std::max(1, (int)(t.h * k + .5));
    bake::Fx id; id.prepare(); autog::render(id, t.pix.data(), t.w, t.h, p.pix, p.w, p.h);
    if (!auto_own()) { // このノードの結果が、新しいノードの元になる
        Bake b = bake_read(); int n = g_graph.number(grade_current()); for (size_t i = 0; i < b.fx.size(); i++) if (b.num[i] == n && !b.fx[i].window) for (auto& c : p.pix) { if (!(c >> 24)) continue; bake::V o{ (c >> 16 & 255) / 255.0, (c >> 8 & 255) / 255.0, (c & 255) / 255.0 }, r; double m; r = bake::grade(b.fx[i], o, m); r = bake::sat3(o + (r - o) * m); auto u = [](double v) { return (uint32_t)(v * 255 + .5); }; c = (c & 0xff000000u) | u(r.r) << 16 | u(r.g) << 8 | u(r.b); }
    }
    std::string key = std::to_string(g_autoLv); if (g_autoFx == g_effect && key == g_autoKey && p.w == g_autoIn.w && p.pix == g_autoIn.pix) return;
    g_autoIn = std::move(p); g_autoFx = g_effect; g_autoKey = key; g_autoStat = autog::analyze(g_autoIn.pix.data(), g_autoIn.w, g_autoIn.h);
    for (int n = 0; n < autog::LOOKS; n++) autog::render(autog::make(g_autoStat, n, kAutoAmt[g_autoLv]), g_autoIn.pix.data(), g_autoIn.w, g_autoIn.h, g_autoOut[n], g_autoIn.w, g_autoIn.h);
    InvalidateRect(g_hwnd, nullptr, FALSE);
}
static void auto_changed() { bool on = auto_live(); pick_enable(on ? g_effect : 0, 1); if (!g_hwnd) return; if (!on) { KillTimer(g_hwnd, TIMER_AUTO); return; } g_autoEvent = GetTickCount(); g_autoTry = 0; SetTimer(g_hwnd, TIMER_AUTO, 200, nullptr); } // コマを続けて動かしている間は作らない
static void auto_timer() { // しばらくしても届かなければ描画を頼む
    KillTimer(g_hwnd, TIMER_AUTO); if (!auto_live() || g_live) return; Thumb t; if (thumb_get(pick_key(g_effect), t) && ((int)(t.at - g_autoEvent) >= -250 || g_autoTry >= 2)) { auto_build(); return; }
    if (!auto_runs() || g_autoTry >= 2) return; g_autoTry++; EDIT_INFO i{}; g_edit->get_edit_info(&i, sizeof(i)); g_edit->rendering_scene_video(i.frame, nullptr, [](void*, int, const void*, int, int, int) {}); SetTimer(g_hwnd, TIMER_AUTO, 600, nullptr);
}

static int auto_item(int i) { for (int k = 0; k < bake::ITEMS; k++) if (!wcscmp(bake::kItem[k].key, g_item[i].key)) return k; return -1; }
static bool auto_target(int i) { return i < 26 || (i >= LOG0 && i < LOWR) || i == MONO; } // 自動が書く項目: ホイール、上下の値、ログホイール、モノクロ
static void auto_apply(int n) {
    if (g_autoFx != g_effect || !g_autoStat.ok || !host_editing()) return; bake::Fx x = autog::make(g_autoStat, n, kAutoAmt[g_autoLv]); const std::string label = kAutoTag + narrow(std::wstring(L" ") + autog::kName[n]);
    auto put = [&](EDIT_SECTION* e, EFFECT_HANDLE h, bool fresh) { bool ok = true; for (int i = 0; i < kItems; i++) { int k = auto_target(i) ? auto_item(i) : -1; if (k < 0 || (!fresh && g_item[i].anim)) continue; char t[32]; snprintf(t, 32, "%.*f", g_item[i].dec, x.v[k]); LPCSTR s = e->get_effect_item_value(h, g_item[i].key); if (!s || strcmp(s, t)) ok &= e->set_effect_item_value(h, g_item[i].key, t); } return ok; };
    if (auto_own()) { edit([&](EDIT_SECTION* e, OBJECT_HANDLE, EFFECT_HANDLE f) { return f && put(e, f, false) && e->set_effect_item_value(f, kNodeKey[2], label.c_str()); }); std::wstring err = g_error; refresh(); if (!err.empty()) { g_error = err; InvalidateRect(g_hwnd, nullptr, FALSE); } return; } // まとめて編集1回 = 取り消し1回
    ng::Graph g = g_graph; int id = ng::add_serial(g, grade_current()); ng::Node* a = g.get(id); if (!a) return; a->label = label; g_fill = [&](EDIT_SECTION* e, OBJECT_HANDLE, EFFECT_HANDLE h, int) { return put(e, h, true); }; grade_commit(g, id); g_fill = nullptr;
}
static void auto_press(const Hit& h) {
    if (h.kind == AUTONEW) { g_page = 6; g_scroll = 0; grade_add(); InvalidateRect(g_hwnd, nullptr, FALSE); return; }
    if (h.kind == AUTOLV) { int n = auto_look(); g_autoLv = h.i; auto_build(); if (n >= 0) auto_apply(n); InvalidateRect(g_hwnd, nullptr, FALSE); return; } // 適用済みなら、その色調のまま強さだけ変える
    auto_apply(h.i);
}
static float auto_page(Graphics& g, const Font& f, float x, float y, float w, bool on, float s) {
    const bool ready = on && g_autoFx == g_effect && !g_autoIn.pix.empty(); const int cur = auto_look(); y += 4 * s; float bx = x;
    text(g, f, L"強さ", RectF(bx, y, 28 * s, 20 * s), gray(on ? 170 : 90)); bx += 32 * s; for (int i = 0; i < 3; i++) { button(g, f, kAutoK[i], RectF(bx, y, 40 * s, 20 * s), AUTOLV, i, on, g_autoLv == i); bx += 42 * s; }
    const wchar_t* note = !on ? L"補正ノードを選んでください" : !auto_runs() ? L"このノードは映像に使われていません。有効にするか、つないでください" : !ready ? L"今のコマを調べています…" : !g_autoStat.ok ? L"このコマには絵がありません。絵が映っている所へ動かしてください" : auto_own() ? L"今のコマに合わせた見本です。押すとこのノードに入ります" : L"今のコマに合わせた見本です。押すと新しいノードを足します"; text(g, f, note, RectF(bx + 8 * s, y, std::max(0.f, x + w - bx - 8 * s), 20 * s), gray(on ? 150 : 90), StringAlignmentNear); y += 26 * s;
    const double r = ready ? (double)g_autoIn.h / g_autoIn.w : 9 / 16.0; const float gap = 6 * s, name = 18 * s; int cols = 2; float tw = 0, th = 0; const float room = std::max(60 * s, g_viewH - y - 30 * s); // 全部が見える中で一番大きく並べる。狭ければスクロール
    for (int c : { 10, 5, 4, 3, 2 }) { float a = (w - gap * (c - 1)) / c; int rows = (autog::LOOKS + c - 1) / c; float hh = std::min((float)(a * r), room / rows - name - gap), b = (float)std::min((double)a, hh / r); if (b > tw && b >= 40 * s) { tw = b; th = (float)(b * r); cols = c; } }
    if (tw < 88 * s) { cols = std::max(1, std::min(5, (int)((w + gap) / (120 * s)))); tw = (w - gap * (cols - 1)) / cols; th = (float)std::min(tw * r, 150.0 * s); }
    const float cw = (w + gap) / cols; for (int n = 0; n < autog::LOOKS; n++) {
        RectF c(x + cw * (n % cols), y + (th + name + gap) * (n / cols), cw - gap, th + name), p(c.X + (c.Width - tw) / 2, c.Y, tw, th); SolidBrush b(gray(24)); g.FillRectangle(&b, p);
        if (ready) { Bitmap m(g_autoIn.w, g_autoIn.h, g_autoIn.w * 4, PixelFormat32bppARGB, (BYTE*)g_autoOut[n].data()); float k = std::min(tw / g_autoIn.w, th / g_autoIn.h), iw = g_autoIn.w * k, ih = g_autoIn.h * k; g.SetInterpolationMode(InterpolationModeHighQualityBilinear); g.SetPixelOffsetMode(PixelOffsetModeHalf); g.DrawImage(&m, RectF(p.X + (tw - iw) / 2, p.Y + (th - ih) / 2, iw, ih)); g.SetPixelOffsetMode(PixelOffsetModeDefault); }
        Pen o(n == cur ? ACCENT : gray(70), n == cur ? 2 * s : 1); g.DrawRectangle(&o, p); text(g, f, autog::kName[n], RectF(c.X, p.GetBottom(), c.Width, name), gray(!on ? 90 : n == cur ? 245 : 185)); if (ready && g_autoStat.ok) add_hit(AUTO, n, RectF(p.X, p.Y, tw, th + name));
    }
    return y + (th + name + gap) * ((autog::LOOKS + cols - 1) / cols);
}
