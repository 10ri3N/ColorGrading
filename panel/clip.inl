// カラグレをコピー / 貼り付け: 1つのオブジェクトの全ノードを、別のオブジェクト (複数可) へ写す。panel.cpp に取り込む
#include "window_core.h"
struct ClipItem { std::wstring key; std::string v, still; }; // still=移動設定のある値を、コピーした時点の値で止めたもの
struct ClipNode { bool on = true; std::vector<ClipItem> v; };
static std::vector<ClipNode> g_clip; static int g_clipSections = 1;
bool clip_ready() { return !g_clip.empty(); }
static int clip_count() { std::vector<ng::Raw> r; for (auto& n : g_clip) { ng::Raw a{ "", n.on, "", 0, 0 }; for (auto& i : n.v) if (i.key == kNodeKey[0]) a.graph = i.v; r.push_back(a); } int k = 0; for (auto& a : ng::load(r).n) k += !a.mixer(); return k; }

// 結果を知らせる小さい札。操作の邪魔をしないよう、数秒で消える
static void clip_say(const std::wstring& s) {
    static HWND w = nullptr; static std::wstring t; t = s; static const wchar_t* cls = L"ColorGradeTip";
    if (!w) {
        WNDCLASSEXW wc{ sizeof(wc) }; wc.lpszClassName = cls; wc.hInstance = g_inst;
        wc.lpfnWndProc = [](HWND h, UINT m, WPARAM a, LPARAM b) -> LRESULT {
            if (m == WM_PAINT || m == WM_PRINTCLIENT) { paint(h, m, a, [](Graphics& g, int W, int H) { float u = ui_scale(g_edit); g.Clear(gray(44)); Pen p(gray(90)); g.DrawRectangle(&p, 0, 0, W - 1, H - 1); g.SetTextRenderingHint(TextRenderingHintClearTypeGridFit); Font f(L"Yu Gothic UI", 13 * u, FontStyleRegular, UnitPixel); text(g, f, t.c_str(), RectF(0, 0, (float)W, (float)H), gray(235)); }); return 0; }
            if (m == WM_TIMER) { KillTimer(h, 1); ShowWindow(h, SW_HIDE); return 0; } if (m == WM_NCHITTEST) return HTTRANSPARENT; if (m == WM_DESTROY) w = nullptr; return DefWindowProcW(h, m, a, b); };
        RegisterClassExW(&wc); w = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_TOPMOST, cls, L"", WS_POPUP, 0, 0, 0, 0, g_edit->get_host_app_window ? g_edit->get_host_app_window() : nullptr, nullptr, g_inst, nullptr); if (!w) return;
    }
    float u = ui_scale(g_edit); RectF r; { HDC dc = GetDC(w); { Graphics g(dc); Font f(L"Yu Gothic UI", 13 * u, FontStyleRegular, UnitPixel); g.MeasureString(t.c_str(), -1, &f, PointF(0, 0), &r); } ReleaseDC(w, dc); }
    POINT p; if (!GetCursorPos(&p)) return; int W = (int)(r.Width + 28 * u), H = (int)(32 * u); MONITORINFO mi{ sizeof(mi) }; GetMonitorInfoW(MonitorFromPoint(p, MONITOR_DEFAULTTONEAREST), &mi);
    int x = std::clamp((int)p.x + 14, (int)mi.rcWork.left, std::max((int)mi.rcWork.left, (int)mi.rcWork.right - W)), y = std::clamp((int)p.y + 14, (int)mi.rcWork.top, std::max((int)mi.rcWork.top, (int)mi.rcWork.bottom - H));
    SetWindowPos(w, HWND_TOPMOST, x, y, W, H, SWP_NOACTIVATE); DWORD pid = 0; GetWindowThreadProcessId(GetForegroundWindow(), &pid); if (pid != GetCurrentProcessId()) return; // 他のソフトの上には出さない
    ShowWindow(w, SW_SHOWNOACTIVATE); InvalidateRect(w, nullptr, FALSE); SetTimer(w, 1, 2600, nullptr);
}

// 対象: 設定ウィンドウに出ている物 (右クリックした物) を先頭に、それが選択に含まれていれば選択中の全部
static std::vector<OBJECT_HANDLE> clip_targets(EDIT_SECTION* e) {
    std::vector<OBJECT_HANDLE> r, s; OBJECT_HANDLE f = e->get_focus_object(); int n = e->get_selected_object_num ? e->get_selected_object_num() : 0;
    for (int i = 0; i < n; i++) if (OBJECT_HANDLE o = e->get_selected_object(i)) s.push_back(o);
    if (f) r.push_back(f); if (!f || std::find(s.begin(), s.end(), f) != s.end()) for (auto o : s) if (o != f) r.push_back(o); return r;
}
static std::string clip_window(const std::string& s) { auto l = pw::parse(s); bool any = false; for (auto& w : l) if (!w.tk.empty()) { w.tk = {}; any = true; } return any ? pw::format(l) : s; } // 追跡の動きは元の動画に合わせた物なので写さない
typedef std::vector<std::pair<std::wstring, int>> ClipKeys;
static ClipKeys clip_keys() { ClipKeys k; g_edit->enum_effect_item(kEffect, &k, [](void* p, LPCWSTR n, int t) { if (n) ((ClipKeys*)p)->push_back({ n, t }); }); return k; }
static ClipNode clip_read(EDIT_SECTION* e, EFFECT_HANDLE f, const ClipKeys& keys, int at) {
    ClipNode n; n.on = e->get_effect_enable(f);
    for (auto& k : keys) if (LPCSTR s = e->get_effect_item_value(f, k.first.c_str())) {
        ClipItem i{ k.first, s, "" }; i.still = i.v; double v;
        if (k.second == EDIT_HANDLE::EFFECT_ITEM_TYPE_NUMBER && i.v.find(',') != std::string::npos && e->get_effect_track_value(f, k.first.c_str(), at, &v)) { char b[64]; snprintf(b, 64, "%.4f", v); i.still = b; }
        n.v.push_back(std::move(i));
    }
    return n;
}
static bool clip_write(EDIT_SECTION* e, EFFECT_HANDLE h, const ClipNode& n, bool same, bool track, bool wires) { // same=中間点の数が同じ、track=追跡の動きも写す、wires=ノードのつながりも写す
    bool good = true; for (auto& i : n.v) {
        if (!wires && std::any_of(kNodeKey, kNodeKey + 3, [&](auto k) { return i.key == k; })) continue; std::string v = same ? i.v : i.still; if (!track && i.key == kWinKey) v = clip_window(v);
        LPCSTR c = e->get_effect_item_value(h, i.key.c_str()); if ((c ? c : "") != v && !e->set_effect_item_value(h, i.key.c_str(), v.c_str())) good = false; }
    return good;
}
void clip_copy() {
    if (!host_editing()) return clip_say(L"再生中や出力中はコピーできません");
    ClipKeys keys = clip_keys();
    EDIT_INFO info{}; g_edit->get_edit_info(&info, sizeof(info)); struct P { ClipKeys* k; int frame, sec = 1; std::vector<ClipNode> r; } p{ &keys, info.frame };
    bool ok = g_edit->call_read_section_param(&p, [](void* q, EDIT_SECTION* e) {
        P& p = *(P*)q; for (OBJECT_HANDLE o : clip_targets(e)) {
            auto fx = find_effects(e, o); if (fx.empty()) continue; OBJECT_LAYER_FRAME lf = e->get_object_layer_frame(o); int at = std::clamp(p.frame, lf.start, std::max(lf.start, lf.end)); p.sec = e->get_object_section_num ? e->get_object_section_num(o) : 1;
            for (EFFECT_HANDLE f : fx) p.r.push_back(clip_read(e, f, *p.k, at));
            return;
        } });
    if (!ok || p.r.empty()) return clip_say(ok ? L"カラーグレーディングの付いた物を選んでからコピーしてください" : L"コピーできませんでした"); // 前にコピーした物は残す
    g_clip = std::move(p.r); g_clipSections = p.sec; clip_say(L"カラグレをコピーしました（ノード " + std::to_wstring(clip_count()) + L"個）");
}
void clip_paste() {
    if (g_clip.empty()) return clip_say(L"先に、元にする動画で「カラグレをコピー」を選んでください"); if (!host_editing()) return clip_say(L"再生中や出力中は貼り付けられません");
    struct P { int done = 0, bad = 0; } p;
    bool ok = g_edit->call_edit_section_param(&p, [](void* q, EDIT_SECTION* e) { // 全部まとめて編集1回 = 取り消し1回
        P& p = *(P*)q; for (OBJECT_HANDLE o : clip_targets(e)) {
            bool sound = false; { int n = e->get_effect_list(o, nullptr, 0); std::vector<EFFECT_HANDLE> l(std::max(0, n)); if (n > 0) e->get_effect_list(o, l.data(), n); for (auto h : l) { LPCWSTR s = e->get_effect_name(h); sound |= s && !wcscmp(s, L"音声再生"); } } if (sound) { p.bad++; continue; } // 音声に足そうとすると、本体の記録にエラーが残る
            auto ids = [&] { int n = e->get_effect_list(o, nullptr, 0); std::vector<EFFECT_HANDLE> l(std::max(0, n)); if (n > 0) e->get_effect_list(o, l.data(), n); std::vector<int64_t> r; for (auto h : l) r.push_back(e->get_effect_id(h)); return r; };
            auto find = [&](int64_t id) -> EFFECT_HANDLE { for (EFFECT_HANDLE h : find_effects(e, o)) if (e->get_effect_id(h) == id) return h; return nullptr; };
            std::vector<int64_t> old, now; for (EFFECT_HANDLE h : find_effects(e, o)) old.push_back(e->get_effect_id(h)); bool good = true, same = !e->get_object_section_num || e->get_object_section_num(o) == g_clipSections;
            for (auto& n : g_clip) { // 先に新しいノードを全部作り、できなければ元のまま残す
                EFFECT_HANDLE h = e->create_effect(o, kEffect); if (!h) { good = false; break; } now.push_back(e->get_effect_id(h));
                good &= clip_write(e, h, n, same, false, true); // 中間点の数が違う相手には、動きではなくコピー時の値を入れる
                if (e->get_effect_enable(h) != n.on) e->set_effect_enable(h, n.on);
            }
            if (!good) { for (int64_t id : now) if (EFFECT_HANDLE h = find(id)) e->delete_effect(o, h); p.bad++; continue; }
            if (!old.empty()) { // 前のノードがあった場所へ入れ替える
                auto l = ids(); int at = (int)(std::find(l.begin(), l.end(), old[0]) - l.begin()); for (int64_t id : old) if (EFFECT_HANDLE h = find(id)) e->delete_effect(o, h);
                for (size_t i = 0; i < now.size(); i++) if (EFFECT_HANDLE h = find(now[i])) e->move_effect(o, h, at + (int)i);
            }
            p.done++;
        } });
    if (ok && p.done) clip_say(L"カラグレを貼り付けました" + (p.done > 1 ? L"（" + std::to_wstring(p.done) + L"個）" : std::wstring())); // 音声など、付けられない物が混ざっていても知らせない
    else clip_say(ok && p.bad ? L"ここには貼り付けられません（動画や画像を選んでください）" : ok ? L"貼り付ける動画を選んでください" : L"貼り付けられませんでした"); refresh();
}

// ノードエディターのコピー / 貼り付け。別の動画のノードエディターへも貼れる
struct ClipCopy { ng::Node n; ClipNode v; };
static std::vector<ClipCopy> g_nclip; static int g_nclipSections = 1; static int64_t g_nclipObj = 0;
bool nodeclip_ready() { return !g_nclip.empty(); }
void nodeclip_copy(const std::set<int>& ids) {
    if (!host_editing()) return clip_say(L"再生中や出力中はコピーできません"); ClipKeys keys = clip_keys(); EDIT_INFO info{}; g_edit->get_edit_info(&info, sizeof(info));
    struct P { ClipKeys* k; const std::set<int>* ids; int frame, sec = 1; std::vector<ClipCopy> r; } p{ &keys, &ids, info.frame };
    bool ok = g_edit->call_read_section_param(&p, [](void* q, EDIT_SECTION* e) {
        P& p = *(P*)q; OBJECT_HANDLE o = e->get_focus_object(); if (!o || e->get_object_id(o) != g_object) return; OBJECT_LAYER_FRAME lf = e->get_object_layer_frame(o); int at = std::clamp(p.frame, lf.start, std::max(lf.start, lf.end)); p.sec = e->get_object_section_num ? e->get_object_section_num(o) : 1; auto fx = find_effects(e, o);
        for (int id : *p.ids) if (const ng::Node* a = g_graph.get(id)) for (EFFECT_HANDLE f : fx) if (e->get_effect_id(f) == a->fx) p.r.push_back({ *a, clip_read(e, f, *p.k, at) }); });
    if (p.r.size() == 1 && p.r[0].n.mixer()) return clip_say(L"ミキサーだけはコピーできません。前のノードも一緒に選んでください");
    if (!ok || p.r.empty()) return clip_say(L"コピーするノードを選んでください");
    g_nclip = std::move(p.r); g_nclipSections = p.sec; g_nclipObj = g_object; clip_say(g_nclip.size() > 1 ? L"ノードを" + std::to_wstring(g_nclip.size()) + L"個コピーしました" : L"ノードをコピーしました");
}
static bool nclip_same(EDIT_SECTION* e, OBJECT_HANDLE o) { return !e->get_object_section_num || e->get_object_section_num(o) == g_nclipSections; }
void nodeclip_add(int cur) { // 新しいノードとして cur の後ろに足す。中のつながりは保つ
    if (g_nclip.empty()) return clip_say(L"先にノードをコピーしてください"); if (!g_object) return clip_say(L"貼り付ける動画を選んでください"); if (!host_editing()) return clip_say(L"再生中や出力中は貼り付けられません");
    ng::Graph g = g_graph; std::map<int, int> id; std::map<int, const ClipCopy*> from; if (!g.get(cur)) cur = g.get(g.out) ? g.out : 0; if (!cur && !g.n.empty()) return clip_say(L"つなぐノードを選んでください");
    std::vector<int> ends; for (auto& c : g_nclip) if (std::none_of(g_nclip.begin(), g_nclip.end(), [&](auto& d) { return d.n.key == c.n.id || std::count(d.n.in.begin(), d.n.in.end(), c.n.id); })) ends.push_back(c.n.id);
    bool tree = ends.size() == 1; std::vector<const ClipCopy*> use; for (auto& c : g_nclip) if (tree || !c.n.mixer()) use.push_back(&c); // 出口が1つにまとまらない時は、1列に並べる
    if (use.empty()) return; double x0 = 1e9, y0 = 1e9; for (auto* c : use) x0 = std::min(x0, c->n.x); for (auto* c : use) if (c->n.x < x0 + 0.01) y0 = std::min(y0, c->n.y);
    const ng::Node* b = g.get(cur); double bx = b ? b->x + 1 : 0, by = b ? b->y : 0; int next = g.fresh(); for (auto* c : use) id[c->n.id] = next++; int last = tree ? id[ends[0]] : id[use.back()->n.id];
    std::vector<ng::Node> made; int prev = cur; double k = 0;
    for (auto* c : use) {
        ng::Node a = c->n; a.id = id[c->n.id]; a.fx = 0; a.pos = 1 << 20; from[a.id] = c;
        if (tree) { for (int& v : a.in) if (v != ng::NONE || !a.mixer()) v = id.count(v) ? id[v] : cur; a.key = id.count(a.key) ? id[a.key] : ng::NONE; a.x += bx - x0; a.y += by - y0; }
        else { a.in = { prev }; a.key = ng::NONE; a.x = bx + k++; a.y = by; prev = a.id; } if (a.key == ng::NONE) a.inv = false; made.push_back(a);
    }
    for (auto& a : made) ng::make_room(g, a.x, a.y); if (cur) ng::replace(g, cur, last); else g.out = last; for (auto& a : made) g.n.push_back(a); ng::push(g, last);
    g_fill = [&](EDIT_SECTION* e, OBJECT_HANDLE o, EFFECT_HANDLE h, int i) { return clip_write(e, h, from[i]->v, nclip_same(e, o), g_nclipObj == g_object, false); };
    bool ok = grade_commit(g, last); g_fill = nullptr; clip_say(ok ? L"ノードを貼り付けました" : L"貼り付けられませんでした");
}
void nodeclip_paste(const std::set<int>& to, int cur) { // 1つだけコピーした時は、選んでいるノードの調整を置き換える。つながりと名前は変えない
    if (g_nclip.size() != 1 || g_graph.n.empty()) return nodeclip_add(cur); if (!host_editing()) return clip_say(L"再生中や出力中は貼り付けられません");
    std::set<int64_t> ids; for (int i : to) if (const ng::Node* a = g_graph.get(i)) if (!a->mixer()) ids.insert(a->fx); if (ids.empty()) return clip_say(L"貼り付けるノードを選んでください（ミキサーには貼れません）");
    bool ok = edit([&](EDIT_SECTION* e, OBJECT_HANDLE o, EFFECT_HANDLE) { bool r = true; for (EFFECT_HANDLE h : find_effects(e, o)) if (ids.count(e->get_effect_id(h))) r &= clip_write(e, h, g_nclip[0].v, nclip_same(e, o), g_nclipObj == g_object, false); return r; });
    refresh(); clip_say(ok ? L"ノードの調整を貼り付けました" : L"貼り付けられませんでした");
}
