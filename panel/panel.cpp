// カラーグレーディング パネル (AviUtl ExEdit2 汎用プラグイン)
// 選択中オブジェクトの「カラーグレーディング」効果の設定値を、カラーホイールで操作する。
// 色の処理そのものは カラーグレーディング.anm2 が行い、このDLLは設定値の読み書きだけをする。
#include "ui.h"
#include <commdlg.h>
#include <shlwapi.h>
#include <cmath>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <algorithm>
#include <atomic>
#include <string>
#include <utility>
#include <vector>
#include "wheel.h"
#include "lut_core.h"
#include "bake_core.h"
#include "qual_core.h"
#include "fx_core.h"
using namespace Gdiplus;

static const wchar_t* const kEffect = L"カラーグレーディング";
static const wchar_t* const kTitle = L"カラーグレーディング";
static const UINT WM_REFRESH = WM_APP + 1, WM_AUTO = WM_APP + 2;
static const UINT_PTR TIMER_FLUSH = 1, TIMER_LIVE = 2, TIMER_AUTO = 3;
static const DWORD kWriteInterval = 40; // ドラッグ中の書き込み間隔(ms)

struct Item { const wchar_t* key; double lo, hi, def; int dec; double v; bool anim; };
enum { LOG0 = 27, LOWR = 39, HIGHR, MIX0, MONO = 50, MONO0, KEEP = 54, BLUR, DETAIL, CLIP0, VIGN = 61, NRN, NRT, NRM = NRT + 2, NRTB, NRR, NRS, NRSB = NRS + 2, NRV };
// 0-15: ホイール (各 Y,R,G,B)、16-: スライダー。範囲と初期値は anm2 と一致させること
static Item g_item[] = {
    { L"リフト Y", -1, 1, 0, 3 }, { L"リフト R", -1, 1, 0, 3 }, { L"リフト G", -1, 1, 0, 3 }, { L"リフト B", -1, 1, 0, 3 },
    { L"ガンマ Y", -1, 1, 0, 3 }, { L"ガンマ R", -1, 1, 0, 3 }, { L"ガンマ G", -1, 1, 0, 3 }, { L"ガンマ B", -1, 1, 0, 3 },
    { L"ゲイン Y", 0, 4, 1, 3 }, { L"ゲイン R", 0, 4, 1, 3 }, { L"ゲイン G", 0, 4, 1, 3 }, { L"ゲイン B", 0, 4, 1, 3 },
    { L"オフセット Y", -1, 1, 0, 3 }, { L"オフセット R", -1, 1, 0, 3 }, { L"オフセット G", -1, 1, 0, 3 }, { L"オフセット B", -1, 1, 0, 3 },
    { L"色温度", -100, 100, 0, 1 }, { L"ティント", -100, 100, 0, 1 }, { L"露出(EV)", -5, 5, 0, 2 }, { L"コントラスト", 0, 3, 1, 3 },
    { L"ピボット", 0, 1, 0.435, 3 }, { L"彩度", 0, 200, 100, 1 }, { L"カラーブースト", -100, 100, 0, 1 }, { L"色相", -180, 180, 0, 1 },
    { L"シャドウ", -100, 100, 0, 1 }, { L"ハイライト", -100, 100, 0, 1 }, { L"LUT適用度", 0, 100, 100, 1 },
    // 27-38: ログホイール、39-: 範囲、RGBミキサー、ディテールとクリップ
    { L"ログ シャドウ Y", -1, 1, 0, 3 }, { L"ログ シャドウ R", -1, 1, 0, 3 }, { L"ログ シャドウ G", -1, 1, 0, 3 }, { L"ログ シャドウ B", -1, 1, 0, 3 }, { L"ログ ミッドトーン Y", -1, 1, 0, 3 }, { L"ログ ミッドトーン R", -1, 1, 0, 3 }, { L"ログ ミッドトーン G", -1, 1, 0, 3 }, { L"ログ ミッドトーン B", -1, 1, 0, 3 }, { L"ログ ハイライト Y", -1, 1, 0, 3 }, { L"ログ ハイライト R", -1, 1, 0, 3 }, { L"ログ ハイライト G", -1, 1, 0, 3 }, { L"ログ ハイライト B", -1, 1, 0, 3 }, { L"ローレンジ", 0, 1, 0.333, 3 }, { L"ハイレンジ", 0, 1, 0.55, 3 }, { L"R出力 R", -2, 2, 1, 3 }, { L"R出力 G", -2, 2, 0, 3 }, { L"R出力 B", -2, 2, 0, 3 }, { L"G出力 R", -2, 2, 0, 3 }, { L"G出力 G", -2, 2, 1, 3 }, { L"G出力 B", -2, 2, 0, 3 }, { L"B出力 R", -2, 2, 0, 3 }, { L"B出力 G", -2, 2, 0, 3 }, { L"B出力 B", -2, 2, 1, 3 }, { L"モノクロ", 0, 1, 0, 0 }, { L"モノクロ R", -2, 2, 0.213, 3 }, { L"モノクロ G", -2, 2, 0.715, 3 }, { L"モノクロ B", -2, 2, 0.072, 3 }, { L"輝度を維持", 0, 1, 0, 0 }, { L"ぼかし・シャープ", -100, 100, 0, 1 }, { L"ミッドトーンディテール", -100, 100, 0, 1 }, { L"クリップ 上限", 0, 100, 100, 1 }, { L"上限の柔らかさ", 0, 100, 0, 1 }, { L"クリップ 下限", 0, 100, 0, 1 }, { L"下限の柔らかさ", 0, 100, 0, 1 }, { L"ビネット量", -100, 100, 0, 1 },
    { L"前後のコマ数", 0, 3, 0, 0 }, { L"時間 輝度", 0, 100, 0, 1 }, { L"時間 色", 0, 100, 0, 1 }, { L"動きの許容", 0, 100, 50, 1 }, { L"時間 適用度", 0, 100, 100, 1 }, { L"空間 範囲", 1, 3, 2, 0 }, { L"空間 輝度", 0, 100, 0, 1 }, { L"空間 色", 0, 100, 0, 1 }, { L"空間 適用度", 0, 100, 100, 1 }, { L"除いたノイズを表示", 0, 1, 0, 0 },
};
static const int kItems = (int)(sizeof(g_item) / sizeof(g_item[0]));
static const wchar_t* const kCurveKey[9] = { L"カーブ マスター", L"カーブ R", L"カーブ G", L"カーブ B", L"カーブ 色相-色相", L"カーブ 色相-彩度", L"カーブ 色相-輝度", L"カーブ 輝度-彩度", L"カーブ 彩度-彩度" };
static const wchar_t* const kWinKey = L"ウィンドウ"; static const wchar_t *const kViewKey = L"選択範囲を表示", *const kGrayKey = L"範囲外を灰色で表示";
static const wchar_t* const kMoveKey[4] = { L"ウィンドウ移動 X", L"ウィンドウ移動 Y", L"ウィンドウ拡大率", L"ウィンドウ回転" };
static const wchar_t* const kFxKey = L"エフェクト"; static fx::Set g_fx; static bool g_xdirty = false; // 選択中のノードに付けたエフェクト
static const wchar_t* const kLutKey = L"LUTファイル";
static GradeLink g_link;
static std::string g_lut; static std::wstring g_lutText; static bool g_lutBad = false; // 選択中のLUTと表示用の文字
static const wchar_t* const kWheelName[7] = { L"リフト", L"ガンマ", L"ゲイン", L"オフセット", L"シャドウ", L"ミッドトーン", L"ハイライト" };
static int g_page = 0; // 0=プライマリー 1=ログ 2=RGBミキサー 3=ディテール 4=ノイズ除去 5=エフェクト 6=自動
static int wbase(int w) { return w < 4 ? w * 4 : LOG0 + (w - 4) * 4; } // ホイールの最初の項目
static int wof(int i) { return i < 16 ? i / 4 : i >= LOG0 && i < LOWR ? 4 + (i - LOG0) / 4 : -1; } // 項目が属するホイール。無ければ-1
static const wchar_t* const kNodeKey[3] = { L"ノード接続", L"ノード処理", L"ノード名" };
static const int kTop[] = { 16, 17, 19, 20, 18 }, kTopLog[] = { LOWR, HIGHR, 19, 20, 18 }, kBottom[] = { 22, 24, 25, 21, 23, 26 }; // ホイールの上下に並べる項目
static const double kWheelScale[7] = { 0.25, 0.5, 0.5, 0.25, 0.2, 0.2, 0.2 }; // ホイールの端でのRGBのずれ量
static const double kYSpan[7] = { 1, 1, 2, 1, 0.6, 0.6, 0.6 };                // Yバーを端から端まで動かした時の変化量

enum Kind { NONE, WHEEL, YBAR, NAME, VALUE, RESET_WHEEL, PREV, NEXT, ADD, BYPASS, RESET_ALL, LUT_OPEN, LUT_CLEAR, LUT_PREV, LUT_NEXT, LUT_SAVE, PAGE, PAGE_MENU, TOGGLE, CHOICE, XPICK, XSLIDE, XVALUE, XRESET, XOFF, AUTO, AUTOLV, AUTONEW };
struct Hit { Kind kind; int i; RECT rc; };

static HWND g_hwnd;
static HINSTANCE g_inst;
static EDIT_HANDLE* g_edit;
static ULONG_PTR g_gdip;
static std::atomic<bool> g_posted{ false };
static std::vector<Hit> g_hits;
static int64_t g_object = 0, g_effect = 0; // 表示中の対象のID
static int64_t g_want = 0;                  // 選びたい効果のID
static ng::Graph g_graph; static bool g_valid = false, g_stale = false;
static bool g_mixer = false;
static std::wstring g_error;
static int g_scroll = 0, g_content = 0; static float g_viewH = 0; static void auto_changed();
static Bitmap* g_disc = nullptr;

static struct { Kind kind = NONE; int i = 0; POINT last{}; double x = 0, y = 0, mean = 0; } g_drag;
static bool g_dirty[kItems];
static DWORD g_lastWrite = 0;

// ---------------------------------------------------------------- 値の読み書き
static std::vector<EFFECT_HANDLE> find_effects(EDIT_SECTION* e, OBJECT_HANDLE obj) {
    std::vector<EFFECT_HANDLE> r;
    int n = e->get_effect_list(obj, nullptr, 0);
    if (n <= 0) return r;
    std::vector<EFFECT_HANDLE> all(n);
    n = e->get_effect_list(obj, all.data(), n);
    for (int i = 0; i < n; i++) {
        LPCWSTR name = e->get_effect_name(all[i]);
        if (name && !wcscmp(name, kEffect)) r.push_back(all[i]);
    }
    return r;
}

static void set_lut(const std::string& path) {
    g_lut = path; g_lutBad = false; g_lutText.clear(); if (path.empty()) return;
    auto l = lut_load(path); g_lutBad = !l->error.empty();
    std::wstring w = widen(path); g_lutText = w.substr(w.find_last_of(L"\\/") + 1);
    g_lutText += g_lutBad ? L"（" + widen(l->error) + L"）" : L"  " + (l->n3 ? std::to_wstring(l->n3) + L"³" : L"1D " + std::to_wstring(l->n1));
}

static unsigned used_flags(EDIT_SECTION* e, EFFECT_HANDLE f) { // ノードに表示する印
    unsigned u = 0; auto get = [&](const wchar_t* k) { LPCSTR s = e->get_effect_item_value(f, k); return std::string(s ? s : ""); };
    for (int i = 0; i < kItems; i++) { std::string s = get(g_item[i].key); if (i != 26 && i != VIGN && !s.empty() && (s.find(',') != s.npos || fabs(atof(s.c_str()) - g_item[i].def) > 1e-6)) u |= 1; }
    for (auto k : kCurveKey) if (!get(k).empty()) u |= 2;
    if (atoi(get(L"有効").c_str())) u |= 4; if (!get(kLutKey).empty()) u |= 8; if (atof(get(L"ビネット量").c_str()) != 0) u |= 16; if (!get(kWinKey).empty()) u |= 32; if (int k = fx::parse(get(kFxKey)).kind; k >= 0) u |= 64 | (unsigned)k << 8; return u;
}
static std::vector<ng::Raw> read_nodes(EDIT_SECTION* e, const std::vector<EFFECT_HANDLE>& fx) {
    std::vector<ng::Raw> r; for (EFFECT_HANDLE f : fx) { LPCSTR a = e->get_effect_item_value(f, kNodeKey[0]); std::string ga = a ? a : ""; LPCSTR b = e->get_effect_item_value(f, kNodeKey[2]); r.push_back({ ga, e->get_effect_enable(f), b ? b : "", e->get_effect_id(f), used_flags(e, f) }); } return r;
}

static bool alive() { __try { g_edit->get_edit_state(); return true; } __except (GetExceptionCode() == EXCEPTION_ACCESS_VIOLATION ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) { return false; } } // 値を読むだけの関数なので、失敗しても本体の状態は変わらない
bool host_ready() {
    static bool ok = false; if (ok || !g_edit) return ok; HWND h = g_edit->get_host_app_window ? g_edit->get_host_app_window() : nullptr;
    return ok = h && IsWindowVisible(h) && IsWindowEnabled(h) && alive();
}
bool host_editing() { return host_ready() && g_edit->get_edit_state() == EDIT_HANDLE::EDIT_STATE_EDIT; }
static bool g_live = false; // どれかの画面でドラッグ中
static void refresh() {
    if (g_drag.kind != NONE || g_live || !g_edit || !host_ready()) return; // ドラッグ中 (カーブなど他の画面も含む) は手元の値を優先。離した時に読み直す
    EDIT_INFO info{};
    g_edit->get_edit_info(&info, sizeof(info));
    struct P { int64_t obj = 0, eff = 0; int frame = 0; GradeLink link; std::string lut, fx; ng::Graph graph; std::vector<std::string> exec; } p; p.frame = info.frame;
    bool ok = g_edit->call_read_section_param(&p, [](void* q, EDIT_SECTION* e) {
        P& p = *(P*)q;
        OBJECT_HANDLE o = e->get_focus_object();
        if (!o) return;
        p.obj = e->get_object_id(o);
        auto fx = find_effects(e, o); if (fx.empty()) return;
        p.graph = ng::load(read_nodes(e, fx));
        for (EFFECT_HANDLE h : fx) { LPCSTR s = e->get_effect_item_value(h, kNodeKey[1]); p.exec.push_back(s ? s : ""); }
        EFFECT_HANDLE f = nullptr; for (int64_t want : { g_want, g_effect }) if (!f) for (EFFECT_HANDLE x : fx) if (e->get_effect_id(x) == want) f = x;
        if (!f) { f = fx.back(); for (auto& a : p.graph.n) if (!a.mixer()) for (EFFECT_HANDLE x : fx) if (e->get_effect_id(x) == a.fx) f = x; } // 初めて選んだ時は最後の補正ノード
        p.eff = e->get_effect_id(f);
        for (int i = 0; i < 9; i++) if (LPCSTR s = e->get_effect_item_value(f, kCurveKey[i])) p.link.curve[i] = s;
        if (LPCSTR s = e->get_effect_item_value(f, kLutKey)) p.lut = s;
        if (LPCSTR s = e->get_effect_item_value(f, kWinKey)) p.link.win = s;
        if (LPCSTR s = e->get_effect_item_value(f, kFxKey)) p.fx = s;
        if (LPCSTR s = e->get_effect_item_value(f, kViewKey)) p.link.view = atoi(s) != 0;
        if (LPCSTR s = e->get_effect_item_value(f, kGrayKey)) if (p.link.view && atoi(s)) p.link.view = 2;
        for (auto& a : qk::kItem) if (LPCSTR s = e->get_effect_item_value(f, a.key)) { double v = atof(s); if (strchr(s, ',')) { p.link.anim.insert(a.var); e->get_effect_track_value(f, a.key, p.frame, &v); } p.link.q[a.var] = v; }
        for (int i = 0; i < 4; i++) if (LPCSTR s = e->get_effect_item_value(f, kMoveKey[i])) { double v; p.link.move[i] = strchr(s, ',') && e->get_effect_track_value(f, kMoveKey[i], p.frame, &v) ? v : atof(s); }
        { OBJECT_LAYER_FRAME r = e->get_object_layer_frame(o); p.link.start = r.start; p.link.end = r.end; p.link.frame = p.frame; double v; EFFECT_HANDLE m = e->find_effect(o, L"動画ファイル"); p.link.movie = m != nullptr; if (m && e->get_effect_track_value(m, L"再生位置", r.start, &v)) p.link.pos = v; if (m && e->get_effect_track_value(m, L"再生速度", r.start, &v)) p.link.speed = v; }
        for (Item& it : g_item) {
            LPCSTR s = e->get_effect_item_value(f, it.key);
            it.anim = s && strchr(s, ','); // 移動設定あり
            it.v = s ? atof(s) : it.def;
            double v;
            if (it.anim && e->get_effect_track_value(f, it.key, p.frame, &v)) it.v = v;
        }
    });
    if (!ok) return;
    if (!p.eff) for (Item& it : g_item) { it.v = it.def; it.anim = false; }
    if (p.obj != g_object || p.eff != g_effect) g_error.clear();
    g_object = p.obj; g_effect = p.eff; g_fx = fx::parse(p.fx); g_want = 0; g_graph = p.graph;
    ng::Plan plan = ng::compile(g_graph); g_valid = plan.ok; g_stale = false; g_mixer = false;
    for (size_t i = 0; i < g_graph.n.size(); i++) { const ng::Node& a = g_graph.n[i]; g_stale |= plan.order[i] != a.id || (a.on && plan.exec[a.id] != p.exec[i]); if (a.fx == g_effect) g_mixer = a.mixer(); }
    p.link.fps = info.rate > 0 && info.scale > 0 ? (double)info.rate / info.scale : 30; p.link.object = p.obj != 0; p.link.mixer = g_mixer; p.link.id = g_mixer ? 0 : p.eff; g_link = p.link; set_lut(p.lut);
    InvalidateRect(g_hwnd, nullptr, FALSE); curve_changed(); nodes_changed(); window_changed(); qualifier_changed(); auto_changed();
}

// 対象の効果に対して編集を行う。選択が変わっていたら何もしない
template <class F> static bool edit(F func) {
    struct P { F* func; bool done; } p{ &func, false };
    bool ok = g_edit->call_edit_section_param(&p, [](void* q, EDIT_SECTION* e) {
        P& p = *(P*)q;
        OBJECT_HANDLE o = e->get_focus_object();
        if (!o || e->get_object_id(o) != g_object) return;
        EFFECT_HANDLE f = nullptr;
        for (EFFECT_HANDLE x : find_effects(e, o)) if (e->get_effect_id(x) == g_effect) f = x;
        p.done = (*p.func)(e, o, f);
    });
    g_error = ok && p.done ? L"" : L"変更できませんでした（再生中・出力中、または選択が変わっています）";
    return ok && p.done;
}

// ---- ドラッグ: 編集1回が取り消し1回分になり、履歴の数には上限(標準100)があるので、動かしている間は設定を書き換えない。
// 途中の値はスクリプトへ直接渡して映像だけを更新し(live_set)、離した時に1回で書き込む
static const char* const kVar[] = { "ly", "lr", "lg", "lb", "my", "mr", "mg", "mb", "gy", "gr", "gg", "gb", "oy", "or_", "og", "ob", "temp", "tint", "expo", "cont", "pivot", "sat", "boost", "hue", "shad", "high", "lutmix",
    "lsy", "lsr", "lsg", "lsb", "lmy", "lmr", "lmg", "lmb", "lhy", "lhr", "lhg", "lhb", "lr0", "lr1", "x11", "x12", "x13", "x21", "x22", "x23", "x31", "x32", "x33", "xm", "xmr", "xmg", "xmb", "xpl", "bs", "md", "sch", "scs", "scl", "sct", "vig", "ntn", "nty", "ntc", "ntm", "ntb", "nsr", "nsy", "nsc", "nsb", "nrv" }; // g_item と同じ順の、anm2での変数名
static_assert(sizeof(kVar) / sizeof(kVar[0]) == sizeof(g_item) / sizeof(g_item[0]), "");
static const char* const kCurveVar[9] = { "cv0", "cv1", "cv2", "cv3", "cv4", "cv5", "cv6", "cv7", "cv8" };
static int64_t g_liveFx = 0; static std::map<std::string, std::pair<const wchar_t*, std::string>> g_hold; // 変数名 -> 項目名と、離した時に書く値
static bool redraw_video() { return edit([](EDIT_SECTION* e, OBJECT_HANDLE, EFFECT_HANDLE f) { LPCSTR s = f ? e->get_effect_item_value(f, kNodeKey[2]) : nullptr; std::string v = s ? s : ""; return f && g_effect == g_liveFx && e->set_effect_item_value(f, kNodeKey[2], v.c_str()); }); } // 同じ値を書くと、取り消し履歴を増やさずに映像が描き直される
static void hold(const char* var, const wchar_t* key, const std::string& value) { g_hold[var] = { key, value }; }
static bool show_hold() { if (live_busy()) { SetTimer(g_hwnd, TIMER_LIVE, 10, nullptr); return true; } KillTimer(g_hwnd, TIMER_LIVE); std::string s; /* 前の描画が終わる前に頼むと、終わるまで画面が固まる。少し後で一番新しい値だけを渡す */ for (auto& a : g_hold) s += a.first + "\t" + a.second.second + "\n"; live_set(g_effect, s); return redraw_video(); }
void live_begin() { g_hold.clear(); g_live = true; g_liveFx = g_effect; }
bool live_end() { // 失敗したら何も変えず、映像も元に戻す
    KillTimer(g_hwnd, TIMER_LIVE); if (!g_live) return true; g_live = false; if (g_hold.empty()) return true;
    bool ok = edit([](EDIT_SECTION* e, OBJECT_HANDLE, EFFECT_HANDLE f) {
        if (!f || g_effect != g_liveFx) return false; bool ok = true; // 途中で選択が変わっていたら書かない
        for (auto& a : g_hold) { LPCSTR s = e->get_effect_item_value(f, a.second.first); if (!s || a.second.second != s) ok &= e->set_effect_item_value(f, a.second.first, a.second.second.c_str()); } return ok; });
    g_hold.clear(); live_set(0, "");
    if (!ok) { g_error = L"変更できませんでした（再生中・出力中、または選択が変わっています）"; g_edit->call_edit_section_param(nullptr, [](void*, EDIT_SECTION* e) { EDIT_INFO i{}; g_edit->get_edit_info(&i, sizeof(i)); e->set_cursor_layer_frame(i.layer, i.frame); }); } // 今の位置を設定し直すと、選択に関係なく描き直される
    return ok;
}

const GradeLink& grade_link() { return g_link; }
void grade_refresh() { refresh(); }
void panel_redraw() { if (HWND h = g_hwnd) InvalidateRect(h, nullptr, FALSE); }
static bool set_string(int64_t id, const wchar_t* key, const std::string& value, const char* var = nullptr) {
    if (g_live && var && id && id == g_effect) { hold(var, key, value); return show_hold(); }
    return id && id == g_effect && edit([&](EDIT_SECTION* e, OBJECT_HANDLE, EFFECT_HANDLE f) { return f && e->set_effect_item_value(f, key, value.c_str()); });
}
bool grade_set_curve(int64_t id, int i, const std::string& value) {
    bool ok = set_string(id, kCurveKey[i], value, kCurveVar[i]);
    if (ok) g_link.curve[i] = value;
    return ok;
}
bool grade_set_window(int64_t id, const std::string& value) { bool ok = set_string(id, kWinKey, value, "win"); if (ok) g_link.win = value; return ok; }
void grade_set_view(int m) { int64_t id = g_link.id; if (id && id == g_effect) edit([&](EDIT_SECTION* e, OBJECT_HANDLE, EFFECT_HANDLE f) { return f && e->set_effect_item_value(f, kViewKey, m ? "1" : "0") && (!m || e->set_effect_item_value(f, kGrayKey, m == 2 ? "1" : "0")); }); refresh(); }
bool grade_set_values(int64_t id, const std::map<std::string, double>& v) { // 変わった項目だけを書く。移動設定のある項目は触らない
    if (!id || id != g_effect) return false; std::vector<std::pair<const qk::Item*, std::string>> w;
    for (auto& a : v) { auto* k = qk::find(a.first); auto o = g_link.q.find(a.first); if (!k || g_link.anim.count(a.first) || (!g_live && fabs((o == g_link.q.end() ? k->def : o->second) - a.second) < 1e-9)) continue; char t[32]; snprintf(t, 32, k->hi == 1 ? "%.0f" : "%.1f", a.second); w.push_back({ k, t }); }
    if (w.empty()) return true; bool ok; if (g_live) { for (auto& a : w) { auto o = g_link.q.find(a.first->var); if (g_hold.count(a.first->var) || fabs((o == g_link.q.end() ? a.first->def : o->second) - atof(a.second.c_str())) > 1e-9) hold(a.first->var, a.first->key, a.second); } return show_hold(); }
    ok = edit([&](EDIT_SECTION* e, OBJECT_HANDLE, EFFECT_HANDLE f) { bool r = f != nullptr; if (f) for (auto& a : w) r &= e->set_effect_item_value(f, a.first->key, a.second.c_str()); return r; }); if (ok) for (auto& a : v) g_link.q[a.first] = a.second; return ok;
}
const ng::Graph& grade_graph() { return g_graph; }
int grade_current() { for (auto& a : g_graph.n) if (a.fx == g_effect) return a.id; return 0; }
int64_t grade_object() { return g_object; }
bool grade_valid() { return g_valid; }
bool grade_stale() { return g_stale; }
bool grade_failed() { return !g_error.empty(); }
void grade_select(int id) { if (const ng::Node* a = g_graph.get(id)) { g_want = a->fx; refresh(); } }
static std::function<bool(EDIT_SECTION*, OBJECT_HANDLE, EFFECT_HANDLE, int)> g_fill; // 新しいノードに入れる中身 (貼り付け)
bool grade_commit(ng::Graph g, int select, const std::string& fxs) {
    ng::settle_ends(g, g_graph);
    int64_t want = 0; std::set<int64_t> known; for (auto& a : g_graph.n) known.insert(a.fx);
    bool ok = edit([&](EDIT_SECTION* e, OBJECT_HANDLE o, EFFECT_HANDLE) {
        std::set<int64_t> have; for (EFFECT_HANDLE h : find_effects(e, o)) have.insert(e->get_effect_id(h)); if (have != known) return false; // 表示後に変わっていたら中止
        for (auto& a : g.n) if (!a.fx) { EFFECT_HANDLE h = e->create_effect(o, kEffect); if (!h) return false; a.fx = e->get_effect_id(h); if (!fxs.empty() && !a.mixer()) e->set_effect_item_value(h, kFxKey, fxs.c_str()); if (g_fill && !g_fill(e, o, h, a.id)) return false; }
        std::map<int64_t, const ng::Node*> by; for (auto& a : g.n) by[a.fx] = &a;
        auto find = [&](int64_t id) -> EFFECT_HANDLE { for (EFFECT_HANDLE h : find_effects(e, o)) if (e->get_effect_id(h) == id) return h; return nullptr; };
        for (int64_t id : have) if (!by.count(id)) if (EFFECT_HANDLE h = find(id)) if (!e->delete_effect(o, h)) return false;
        ng::Plan plan = ng::compile(g); int n = e->get_effect_list(o, nullptr, 0); std::vector<EFFECT_HANDLE> all(n); e->get_effect_list(o, all.data(), n);
        std::vector<int64_t> cur, to; size_t k = 0; for (EFFECT_HANDLE h : all) cur.push_back(e->get_effect_id(h)); to = cur; // 他の効果の位置は変えず、ノードの並びだけ替える
        for (int64_t& id : to) if (by.count(id)) id = g.get(plan.order[k++])->fx;
        bool ok = true;
        for (int i = 0; i < n; i++) if (cur[i] != to[i]) { EFFECT_HANDLE h = find(to[i]); if (!h || e->move_effect(o, h, i) != i) { ok = false; break; } auto it = std::find(cur.begin() + i, cur.end(), to[i]); std::rotate(cur.begin() + i, it, it + 1); }
        for (auto& a : g.n) if (EFFECT_HANDLE h = find(a.fx)) {
            const std::string v[3] = { ng::format(g, a), plan.exec[a.id], a.label };
            for (int i = 0; i < 3; i++) { LPCSTR s = e->get_effect_item_value(h, kNodeKey[i]); if ((s ? s : "") != v[i]) ok &= e->set_effect_item_value(h, kNodeKey[i], v[i].c_str()); }
            if (e->get_effect_enable(h) != a.on) e->set_effect_enable(h, a.on);
        }
        if (const ng::Node* a = g.get(select)) want = a->fx;
        return ok;
    });
    std::wstring err = g_error; if (want) g_want = want; refresh(); if (!ok) { g_error = err; InvalidateRect(g_hwnd, nullptr, FALSE); nodes_changed(); } return ok;
}
bool grade_copy(int from, int to) {
    const ng::Node *a = g_graph.get(from), *b = g_graph.get(to); if (!a || !b || a->mixer() || b->mixer()) return false; int64_t fa = a->fx, fb = b->fx; std::vector<std::wstring> keys;
    g_edit->enum_effect_item(kEffect, &keys, [](void* p, LPCWSTR n, int) { if (n && std::none_of(kNodeKey, kNodeKey + 3, [&](auto k) { return !wcscmp(k, n); })) ((std::vector<std::wstring>*)p)->push_back(n); });
    bool ok = edit([&](EDIT_SECTION* e, OBJECT_HANDLE o, EFFECT_HANDLE) { EFFECT_HANDLE x = nullptr, y = nullptr; for (EFFECT_HANDLE h : find_effects(e, o)) { if (e->get_effect_id(h) == fa) x = h; if (e->get_effect_id(h) == fb) y = h; } if (!x || !y) return false; for (auto& k : keys) if (LPCSTR s = e->get_effect_item_value(x, k.c_str())) { std::string v = s; e->set_effect_item_value(y, k.c_str(), v.c_str()); } return true; });
    refresh(); return ok;
}
#include "clip.inl"
bool grade_set_fx(int node, int kind) { grade_select(node); return grade_current() == node && !g_mixer && set_string(g_effect, kFxKey, fx::format(fx::make(kind))) && (refresh(), true); }
void panel_page_fx() { if (!g_hwnd) return; g_page = 5; g_scroll = 0; auto_changed(); InvalidateRect(g_hwnd, nullptr, FALSE); }
void grade_add() { ng::Graph g = g_graph; int id = ng::append(g); grade_commit(g, id); }

// ---- 入力欄
static std::function<void(const std::wstring&)> g_done; static HWND g_box; static WNDPROC g_boxProc; static HFONT g_boxFont;
static void close_box(bool ok) { if (!g_box) return; HWND h = g_box; g_box = nullptr; wchar_t t[256]; GetWindowTextW(h, t, 256); auto f = std::move(g_done); g_done = nullptr; HWND p = GetParent(h); DestroyWindow(h); DeleteObject(g_boxFont); SetFocus(p); if (ok && f) f(t); }
void edit_text(HWND parent, RECT r, const std::wstring& init, float u, std::function<void(const std::wstring&)> done) {
    close_box(true); HWND h = CreateWindowExW(0, L"EDIT", init.c_str(), WS_CHILD | WS_VISIBLE | WS_BORDER | ES_CENTER | ES_AUTOHSCROLL, r.left, r.top, r.right - r.left, r.bottom - r.top, parent, nullptr, g_inst, nullptr); if (!h) return;
    g_boxFont = CreateFontW(-(int)(12 * u), 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Yu Gothic UI"); SendMessageW(h, WM_SETFONT, (WPARAM)g_boxFont, 0); g_box = h; g_done = std::move(done);
    g_boxProc = (WNDPROC)SetWindowLongPtrW(h, GWLP_WNDPROC, (LONG_PTR)(WNDPROC)[](HWND h, UINT m, WPARAM w, LPARAM l) -> LRESULT {
        if (m == WM_GETDLGCODE) return DLGC_WANTALLKEYS;
        if (m == WM_KEYDOWN && (w == VK_RETURN || w == VK_ESCAPE || w == VK_TAB)) { close_box(w != VK_ESCAPE); return 0; }
        if (m == WM_CHAR && (w == L'\r' || w == 27 || w == L'\t')) return 0;
        if (m == WM_KILLFOCUS) { close_box(true); return 0; }
        return CallWindowProcW(g_boxProc, h, m, w, l); });
    SendMessageW(h, EM_SETSEL, 0, -1); SetFocus(h);
}

static void flush() {
    KillTimer(g_hwnd, TIMER_FLUSH);
    if (!g_xdirty && std::none_of(g_dirty, g_dirty + kItems, [](bool b) { return b; })) return; const std::string xs = fx::format(g_fx);
    auto str = [](int i) { char s[64]; snprintf(s, sizeof(s), "%.*f", g_item[i].dec, g_item[i].v); return std::string(s); };
    if (g_live) { for (int i = 0; i < kItems; i++) if (g_dirty[i]) hold(kVar[i], g_item[i].key, str(i)); if (g_xdirty) hold("fxs", kFxKey, xs); show_hold(); }
    else edit([&](EDIT_SECTION* e, OBJECT_HANDLE, EFFECT_HANDLE f) {
        if (!f) return false;
        bool ok = true;
        for (int i = 0; i < kItems; i++) if (g_dirty[i]) {
            std::string s = str(i);
            ok &= e->set_effect_item_value(f, g_item[i].key, s.c_str());
        }
        if (g_xdirty) ok &= e->set_effect_item_value(f, kFxKey, xs.c_str());
        return ok;
    });
    g_xdirty = false; std::fill(g_dirty, g_dirty + kItems, false);
    g_lastWrite = GetTickCount();
}

static void set_value(int i, double v) {
    Item& it = g_item[i];
    if (it.anim) return; // 移動設定のある項目は壊さない
    double p = pow(10, it.dec);
    v = std::clamp(round(v * p) / p, it.lo, it.hi) + 0.0;
    if (v == it.v) return;
    it.v = v; g_dirty[i] = true;
    InvalidateRect(g_hwnd, nullptr, FALSE);
}

static void schedule() {
    DWORD d = GetTickCount() - g_lastWrite;
    if (d >= kWriteInterval) flush(); else SetTimer(g_hwnd, TIMER_FLUSH, kWriteInterval - d, nullptr);
}

static bool wheel_locked(int w) { for (int k = 1; k < 4; k++) if (g_item[wbase(w) + k].anim) return true; return false; }
static void wheel_state(int w, double& x, double& y, double& mean) {
    double d[3]; mean = 0;
    for (int k = 0; k < 3; k++) { const Item& t = g_item[wbase(w) + 1 + k]; d[k] = t.v - t.def; mean += d[k] / 3; }
    wheel::from_rgb(d, kWheelScale[w], x, y);
}

// ---------------------------------------------------------------- 描画
static Bitmap* disc(int d) {
    if (g_disc && (int)g_disc->GetWidth() == d) return g_disc;
    delete g_disc; g_disc = new Bitmap(d, d, PixelFormat32bppARGB);
    BitmapData bd; Rect r(0, 0, d, d);
    if (g_disc->LockBits(&r, ImageLockModeWrite, PixelFormat32bppARGB, &bd) != Ok) return g_disc;
    double R = d / 2.0, ring = std::max(4.0, d * 0.045);
    for (int y = 0; y < d; y++) for (int x = 0; x < d; x++) {
        double dx = x + 0.5 - R, dy = R - y - 0.5, l = sqrt(dx * dx + dy * dy), c[3];
        wheel::hue_color(dx, dy, c);
        double a = std::clamp(R - l, 0.0, 1.0), t = std::clamp(l - (R - ring), 0.0, 1.0);
        double k = std::min(l / R, 1.0); BYTE o[3];
        for (int i = 0; i < 3; i++) o[i] = (BYTE)((1 - t) * (27 + 26 * k * k * c[i]) + t * (40 + 185 * c[i]));
        ((DWORD*)((BYTE*)bd.Scan0 + (ptrdiff_t)y * bd.Stride))[x] = (DWORD)(a * 255) << 24 | o[0] << 16 | o[1] << 8 | o[2];
    }
    g_disc->UnlockBits(&bd);
    return g_disc;
}

static void add_hit(Kind k, int i, RectF r) { g_hits.push_back({ k, i, { (LONG)r.X, (LONG)r.Y, (LONG)ceilf(r.GetRight()), (LONG)ceilf(r.GetBottom()) } }); }

// マスターホイール: 黒い溝の中で横に回るダイヤル。目盛りは中央が明るく、両端へ向かって消える。値に応じて目盛りが動く
static void dial(Graphics& g, RectF r, double turn, bool on, float s) {
    float R = r.Height; GraphicsPath p; p.AddArc(r.X, r.Y, R, R, 90, 180); p.AddArc(r.GetRight() - R, r.Y, R, R, 270, 180); p.CloseFigure();
    LinearGradientBrush b(RectF(r.X - 1, r.Y, r.Width + 2, r.Height), gray(5), gray(5), LinearGradientModeHorizontal); Color c[5] = { gray(4), gray(14), gray(on ? 25 : 18), gray(14), gray(4) }; REAL q[5] = { 0, .2f, .5f, .8f, 1 }; b.SetInterpolationColors(c, q, 5); g.FillPath(&b, &p);
    double pitch = 4.2 * s, cx = r.X + r.Width / 2, half = r.Width / 2 - r.Height * .35, off = fmod(turn * 60 * s, pitch); float h = r.Height * .44f, y = r.Y + (r.Height - h) / 2;
    for (double x = off - ceil(half / pitch + 1) * pitch; x < half; x += pitch) if (x > -half && x + pitch * .5 < half) { double u = fabs(x + pitch * .25) / half, k = exp(-pow(u / .52, 3)); SolidBrush t(Color((BYTE)((on ? 32 : 14) + (on ? 190 : 45) * k), 118, 118, 118)); g.FillRectangle(&t, (float)(cx + x), y, (float)(pitch * .52), h); }
}
// 表示する値。RGBはマスター(Y)を含めた値にする (マスターを動かすとYRGBが一緒に動いて見える)
static double shown(int i) { int w = wof(i); if (w < 0 || i == wbase(w)) return g_item[i].v; double y = g_item[wbase(w)].v; return w == 2 ? g_item[i].v * y : g_item[i].v + y; }
static void set_shown(int i, double v) { int w = wof(i); if (w >= 0 && i != wbase(w)) { double y = g_item[wbase(w)].v; v = w == 2 ? (y > 1e-6 ? v / y : g_item[i].v) : v - y; } set_value(i, v); }

static void button(Graphics& g, const Font& f, const wchar_t* s, RectF r, Kind k, int i, bool on, bool accent = false) {
    tab(g, f, s, r, accent, on, ui_scale(g_edit)); if (on) add_hit(k, i, r);
}

// 絵の付いた目立つボタン。icon: 0=開く(下向き矢印) 1=書き出す(上向き矢印)
static void big_button(Graphics& g, const Font& f, const wchar_t* t, RectF r, Kind k, bool on, int icon, float s) {
    LinearGradientBrush b(RectF(r.X, r.Y - 1, r.Width, r.Height + 2), gray(on ? 92 : 44), gray(on ? 70 : 40), LinearGradientModeVertical); Pen o(gray(on ? 132 : 58), 1); g.FillRectangle(&b, r); g.DrawRectangle(&o, r); Color c = on ? icon ? Color(255, 120, 200, 140) : Color(255, 240, 175, 80) : gray(95); Pen p(c, 1.6f * s);
    float x = r.X + 13 * s, y = r.Y + r.Height / 2, d = icon ? -1.f : 1.f; g.DrawLine(&p, x, y - 5 * s, x, y + 2 * s); g.DrawLine(&p, x, y + (icon ? -5.f : 2.f) * s, x - 3 * s, y + (icon ? -5.f : 2.f) * s - 3 * s * d); g.DrawLine(&p, x, y + (icon ? -5.f : 2.f) * s, x + 3 * s, y + (icon ? -5.f : 2.f) * s - 3 * s * d);
    PointF q[4] = { { x - 6 * s, y + 2 * s }, { x - 6 * s, y + 6 * s }, { x + 6 * s, y + 6 * s }, { x + 6 * s, y + 2 * s } }; g.DrawLines(&p, q, 4); text(g, f, t, RectF(r.X + 21 * s, r.Y, r.Width - 23 * s, r.Height), gray(on ? 245 : 95)); if (on) add_hit(k, 0, r);
}

static void params(Graphics& g, const Font& f, const int* id, int n, float x, float y, float w, float rowh, int cols, bool on, float s) { // 「名前 値」の並び
    for (int k = 0; k < n; k++) {
        Item& it = g_item[id[k]]; bool live = on && !it.anim, moved = fabs(it.v - it.def) > 1e-9; float cw = w / cols, cx = x + cw * (k % cols), cy = y + rowh * (k / cols), vw = std::min(50 * s, cw * 0.45f);
        RectF rn(cx, cy, cw - vw - 6 * s, rowh), rv(cx + cw - vw - 4 * s, cy + 2 * s, vw, rowh - 4 * s); SolidBrush b(gray(on ? 24 : 34)); g.FillRectangle(&b, rv);
        const wchar_t* name = id[k] == 22 ? L"カラーブースト" : it.key; text(g, f, name, rn, !on ? gray(90) : gray(165), StringAlignmentFar);
        wchar_t t[32]; swprintf(t, 32, L"%.*f", std::min(it.dec, 3), it.v); text(g, f, t, rv, !on ? gray(90) : it.anim ? Color(255, 235, 170, 80) : gray(moved ? 245 : 185)); if (live) { add_hit(NAME, id[k], rn); add_hit(VALUE, id[k], rv); }
    }
}

static float auto_page(Graphics& g, const Font& f, float x, float y, float w, bool on, float s); static int auto_look();
static bool page_used(int p) { if (p == 6) return auto_look() >= 0; if (p == 5) return g_fx.kind >= 0; auto r = [](int a, int b) { for (int i = a; i < b; i++) if (fabs(g_item[i].v - g_item[i].def) > 1e-9) return true; return false; }; return p == 0 ? r(0, 26) : p == 1 ? r(LOG0, MIX0) : p == 2 ? r(MIX0, BLUR) : p == 3 ? r(BLUR, NRN) : g_item[NRV].v != 0 || (g_item[NRN].v > 0 && (g_item[NRT].v > 0 || g_item[NRT + 1].v > 0)) || g_item[NRS].v > 0 || g_item[NRS + 1].v > 0; }
static void slider(Graphics& g, const Font& f, int i, const wchar_t* name, RectF r, float nw, Color c, bool on, float s) { // 名前・横棒・数値。横棒は初期値からの差を塗る
    Item& it = g_item[i]; bool live = on && !it.anim; float vw = 48 * s; RectF rn(r.X, r.Y, nw, r.Height), rv(r.GetRight() - vw, r.Y + 2 * s, vw, r.Height - 4 * s), rb(rn.GetRight() + 7 * s, r.Y + r.Height / 2 - 2 * s, rv.X - rn.GetRight() - 15 * s, 4 * s); SolidBrush b(gray(on ? 22 : 34)), q(on ? c : gray(60)), k(gray(on ? 215 : 95));
    text(g, f, name, rn, gray(on ? 170 : 90), StringAlignmentFar); g.FillRectangle(&b, rv); g.FillRectangle(&b, rb); auto at = [&](double v) { return rb.X + rb.Width * (float)((v - it.lo) / (it.hi - it.lo)); }; float a = at(it.def), z = at(it.v); g.FillRectangle(&q, std::min(a, z), rb.Y, fabsf(z - a), rb.Height); g.FillEllipse(&k, z - 4.5f * s, rb.Y - 2.5f * s, 9 * s, 9 * s);
    wchar_t t[32]; swprintf(t, 32, L"%.*f", it.dec, it.v); text(g, f, t, rv, !on ? gray(90) : it.anim ? Color(255, 235, 170, 80) : gray(fabs(it.v - it.def) > 1e-9 ? 245 : 185)); if (live) { add_hit(NAME, i, RectF(rn.X, r.Y, rv.X - rn.X - 2 * s, r.Height)); add_hit(VALUE, i, rv); }
}
static float extra_page(Graphics& g, const Font& f, float x, float y, float w, bool on, float s) { // RGBミキサーとディテール。戻り値は下端
    const float row = 23 * s; static const Color col[3] = { Color(255, 225, 80, 75), Color(255, 85, 185, 95), Color(255, 85, 125, 235) }; auto head = [&](const wchar_t* t, float px, float py, float pw, Color c) { text(g, f, t, RectF(px, py, pw, 20 * s), c, StringAlignmentNear); Pen p(gray(62), 1); g.DrawLine(&p, px, py + 20 * s, px + pw, py + 20 * s); };
    if (g_page == 2) {
        bool mono = g_item[MONO].v != 0; button(g, f, L"モノクロ", RectF(x, y + 3 * s, 58 * s, 20 * s), TOGGLE, MONO, on, mono); if (!mono) button(g, f, L"輝度を維持", RectF(x + 62 * s, y + 3 * s, 70 * s, 20 * s), TOGGLE, KEEP, on, g_item[KEEP].v != 0); y += 28 * s;
        static const wchar_t *out[3] = { L"赤の出力", L"緑の出力", L"青の出力" }, *in[3] = { L"R", L"G", L"B" }; int n = mono ? 1 : 3, cols = mono ? 1 : w >= 540 * s ? 3 : 1; float cw = w / cols, h = 24 * s + 3 * row + 6 * s; if (mono) cw = std::min(cw, 420 * s);
        for (int o = 0; o < n; o++) { float px = x + cw * (o % cols), py = y + h * (o / cols), pw = cw - 12 * s; head(mono ? L"明るさの元にする割合" : out[o], px, py, pw, mono || !on ? gray(on ? 200 : 90) : col[o]); for (int i = 0; i < 3; i++) slider(g, f, mono ? MONO0 + i : MIX0 + o * 3 + i, in[i], RectF(px, py + 24 * s + row * i, pw, row), 16 * s, col[i], on, s); } return y + h * ((n + cols - 1) / cols);
    }
    int cols = w >= 480 * s ? 2 : 1; float cw = w / cols, pw = cw - 12 * s, nw = std::min(118 * s, pw * .42f); const Color c = gray(150); y += 3 * s;
    if (g_page == 4) { // ノイズ除去
        nw = std::min(76 * s, pw * .36f); auto pick = [&](const wchar_t* name, int item, const wchar_t* const* t, int lo, int n, float px, float py) { text(g, f, name, RectF(px, py, nw, row), gray(on ? 170 : 90), StringAlignmentFar); float bw = std::min(40 * s, (pw - nw - 8 * s) / n); for (int i = 0; i < n; i++) button(g, f, t[i], RectF(px + nw + 7 * s + bw * i, py + 2 * s, bw - 3 * s, row - 4 * s), CHOICE, (item - NRN) * 8 + lo + i, on && !g_item[item].anim, (int)g_item[item].v == lo + i); };
        static const wchar_t *tn[4] = { L"なし", L"1", L"2", L"3" }, *sn[3] = { L"小", L"中", L"大" }, *ln[4] = { L"輝度", L"色", L"動きの許容", L"適用度" }; const ng::Node* a = g_graph.get(grade_current()); bool first = a && std::find(a->in.begin(), a->in.end(), ng::SOURCE) != a->in.end(), t = on && g_item[NRN].v > 0; const bool usable = g_link.movie && first;
        head(L"時間（前後のコマと比べる）", x, y, pw, gray(on ? 200 : 90)); pick(L"前後のコマ", NRN, tn, 0, 4, x, y + 24 * s); for (int i = 0; i < 4; i++) slider(g, f, NRT + i, ln[i], RectF(x, y + 24 * s + row * (i + 1), pw, row), nw, c, t, s); float py = y + 24 * s + row * 5;
        if (on && !usable && (t || g_link.movie || !first)) { text(g, f, !g_link.movie ? L"動画ファイル以外では効きません（空間は使えます）" : L"ソースにつながる最初のノードで使ってください", RectF(x, py, pw, row), Color(255, 235, 170, 80), StringAlignmentNear); py += row; }
        else if (t && effect_short(g_link.id)) { text(g, f, L"映像が大きい（4Kなど）ため、時間は使えません。空間は使えます", RectF(x, py, pw, row), Color(255, 235, 170, 80), StringAlignmentNear); py += row; }
        float px = cols == 2 ? x + cw : x, y2 = cols == 2 ? y : py + 8 * s; head(L"空間（1コマの中でならす）", px, y2, pw, gray(on ? 200 : 90)); pick(L"範囲", NRR, sn, 1, 3, px, y2 + 24 * s); static const int id[3] = { NRS, NRS + 1, NRSB }; static const wchar_t* s2[3] = { L"輝度", L"色", L"適用度" }; for (int i = 0; i < 3; i++) slider(g, f, id[i], s2[i], RectF(px, y2 + 24 * s + row * (i + 1), pw, row), nw, c, on, s);
        float y3 = y2 + 24 * s + row * 4 + 3 * s; button(g, f, L"除いたノイズを表示", RectF(px + nw + 7 * s, y3, 110 * s, 20 * s), TOGGLE, NRV, on, g_item[NRV].v != 0); return std::max(py, y3 + 24 * s) + 4 * s;
    }
    head(L"ディテール", x, y, pw, gray(on ? 200 : 90)); slider(g, f, BLUR, L"シャープ ← → ぼかし", RectF(x, y + 24 * s, pw, row), nw, c, on, s); slider(g, f, DETAIL, L"ミッドトーンディテール", RectF(x, y + 24 * s + row, pw, row), nw, c, on, s); slider(g, f, VIGN, L"ビネット", RectF(x, y + 24 * s + 2 * row, pw, row), nw, c, on, s);
    float px = cols == 2 ? x + cw : x, py = cols == 2 ? y : y + 30 * s + 3 * row; static const wchar_t* cn[4] = { L"上限", L"上限の柔らかさ", L"下限", L"下限の柔らかさ" }; head(L"ソフトクリップ", px, py, pw, gray(on ? 200 : 90)); for (int i = 0; i < 4; i++) slider(g, f, CLIP0 + i, cn[i], RectF(px, py + 24 * s + row * i, pw, row), nw, c, on, s); return py + 28 * s + 4 * row;
}

#include "fx_ui.inl"

static void draw(Graphics& g, int W, int H) {
    const float s = ui_scale(g_edit);
    const Color dim = gray(95), fg = gray(200), warn(255, 235, 170, 80);
    g.Clear(gray(38)); g.SetSmoothingMode(SmoothingModeAntiAlias); g.SetTextRenderingHint(TextRenderingHintClearTypeGridFit);
    Font font(L"Yu Gothic UI", 12 * s, FontStyleRegular, UnitPixel), small_(L"Yu Gothic UI", 11 * s, FontStyleRegular, UnitPixel);
    g_hits.clear(); g_viewH = (float)H;
    const bool on = g_effect != 0 && !g_mixer;
    const float pad = 6 * s, head = 28 * s, rowh = 22 * s, x0 = 4 * s, w0 = W - 8 * s;
    const int nt = (int)std::size(kTop), nb = (int)std::size(kBottom), tc = std::clamp((int)(W / (112 * s)), 1, nt), bc = std::clamp((int)(W / (112 * s)), 1, nb), tr = (nt + tc - 1) / tc, br = (nb + bc - 1) / bc;

    // 上から: 見出し、調整項目、ホイール、調整項目、LUT
    const float th = tr * rowh + 6 * s, lh = 29 * s, bh = br * rowh + lh + 8 * s, extra = 74 * s; float best = 0; int wc = 4;
    for (int c : { 4, 2, 1 }) { int rows = 4 / c; float d = std::min(W / (float)c - 3 * pad, (H - head - th - bh) / rows - extra); if (d > best) { best = d; wc = c; } }
    if (best < 84 * s) { wc = W >= 400 * s ? 4 : W >= 190 * s ? 2 : 1; best = std::clamp(W / (float)wc - 3 * pad, 40 * s, 110 * s); }
    const float d = floorf(std::min(best, 260 * s)), cellh = d + extra, cellw = W / (float)wc;
    g_content = (int)(head + th + cellh * (4 / wc) + bh); g_scroll = std::clamp(g_scroll, 0, std::max(0, g_content - H));
    const float y0 = head - g_scroll, free = std::max(0.0f, H - (float)g_content) / 2;
    float y;
    if (g_page > 1) { y = (g_page == 6 ? auto_page : g_page == 5 ? fx_page : extra_page)(g, small_, pad, head - g_scroll, W - 2 * pad, on, s); g_content = (int)(y + g_scroll + lh + 4 * s); g_scroll = std::clamp(g_scroll, 0, std::max(0, g_content - H)); y = std::max(y, H - lh - 2 * s); }
    else {
    params(g, small_, g_page ? kTopLog : kTop, nt, x0, y0 + 3 * s, w0, rowh, tc, on, s);

    for (int slot = 0; slot < 4; slot++) {
        const int w = g_page && slot < 3 ? 4 + slot : slot; float cx = cellw * (slot % wc) + cellw / 2, y = y0 + th + free + cellh * (slot / wc), bw = std::max(d, std::min(cellw - 2 * pad, 150 * s));
        bool live = on && !wheel_locked(w);
        text(g, font, kWheelName[w], RectF(cx - bw / 2, y, bw, 20 * s), on ? fg : dim);
        if (on) { RectF r(cx + bw / 2 - 18 * s, y + 1 * s, 18 * s, 18 * s); text(g, font, L"↺", r, gray(165)); add_hit(RESET_WHEEL, w, r); }
        y += 21 * s;
        RectF rd(cx - d / 2, y, d, d);
        g.DrawImage(disc((int)d), (int)rd.X, (int)rd.Y);
        Pen cross(gray(74), 1); float R = d / 2, cy = y + R;
        g.DrawLine(&cross, cx - R * 0.88f, cy, cx + R * 0.88f, cy); g.DrawLine(&cross, cx, cy - R * 0.88f, cx, cy + R * 0.88f);
        if (on) {
            double px, py, m; wheel_state(w, px, py, m);
            double l = sqrt(px * px + py * py); if (l > 1) { px /= l; py /= l; }
            float r = 4.5f * s, ux = cx + (float)px * R * 0.9f, uy = cy - (float)py * R * 0.9f;
            Pen o(gray(0), 3 * s), p(live ? gray(255) : gray(130), 1.5f * s);
            g.DrawEllipse(&o, ux - r, uy - r, 2 * r, 2 * r); g.DrawEllipse(&p, ux - r, uy - r, 2 * r, 2 * r);
            if (live) add_hit(WHEEL, w, rd);
        } else { SolidBrush v(Color(150, 38, 38, 42)); g.FillEllipse(&v, rd); }
        y += d + 6 * s;
        Item& Y = g_item[wbase(w)]; RectF rb(cx - bw / 2, y, bw, 15 * s);
        dial(g, rb, (Y.v - Y.def) / kYSpan[w], on && !Y.anim, s); if (on && !Y.anim) add_hit(YBAR, w, rb);
        y += 20 * s;
        static const Color col[4] = { Color(255, 200, 200, 200), Color(255, 225, 80, 75), Color(255, 85, 185, 95), Color(255, 85, 125, 235) };
        for (int k = 0; k < 4; k++) { // YRGBの数値。下線の色がチャンネルを示す
            int i = wbase(w) + k; wchar_t t[32]; swprintf(t, 32, L"%.2f", shown(i)); RectF r(cx - bw / 2 + bw * k / 4 + 1 * s, y, bw / 4 - 2 * s, 17 * s); SolidBrush b(gray(on ? 24 : 34)), u(on ? col[k] : gray(60));
            g.FillRectangle(&b, r); g.FillRectangle(&u, r.X, r.GetBottom(), r.Width, 1.5f * s); text(g, small_, t, r, !on ? dim : g_item[i].anim ? warn : gray(215)); if (on && !g_item[i].anim) add_hit(VALUE, i, r);
        }
    }
    y = std::max(y0 + th + cellh * (4 / wc), H - bh);
    params(g, small_, kBottom, nb, x0, y, w0, rowh, bc, on, s); y += br * rowh + 3 * s;
    }
    { // LUTの行
        float x = pad, bw = 22 * s, h = lh - 5 * s; bool has = on && !g_lut.empty(), any = !g_graph.n.empty(), wide = W >= 430 * s; y += 1 * s;
        big_button(g, small_, wide ? L"LUTを読み込む" : L"読込", RectF(x, y, (wide ? 106 : 52) * s, h), LUT_OPEN, on, 0, s); x += (wide ? 110 : 55) * s; float sw = (wide ? 106 : 52) * s, w = std::max(20 * s, W - x - pad - 3 * (bw + 2 * s) - sw - 4 * s);
        SolidBrush b(gray(on ? 24 : 34)); RectF r(x, y, w, h); g.FillRectangle(&b, r);
        text(g, small_, has ? g_lutText.c_str() : wide ? L"LUTなし（クリックして .cube を選ぶ）" : L"なし", RectF(x + 5 * s, y, w - 8 * s, h), !on ? dim : g_lutBad ? warn : has ? fg : gray(135), StringAlignmentNear); if (on) add_hit(LUT_OPEN, 0, r); x += w + 2 * s;
        button(g, small_, L"◀", RectF(x, y, bw, h), LUT_PREV, 0, has); x += bw + 2 * s; button(g, small_, L"▶", RectF(x, y, bw, h), LUT_NEXT, 0, has); x += bw + 2 * s;
        button(g, small_, L"×", RectF(x, y, bw, h), LUT_CLEAR, 0, has); x += bw + 4 * s;
        big_button(g, small_, wide ? L"LUTを書き出す" : L"書出", RectF(x, y, sw, h), LUT_SAVE, any, 1, s);
    }

    // 見出し (スクロールしても固定)
    SolidBrush hb(gray(44)); g.FillRectangle(&hb, 0.0f, 0.0f, (float)W, head);
    g_hits.erase(std::remove_if(g_hits.begin(), g_hits.end(), [&](Hit& h) { return h.rc.bottom <= head; }), g_hits.end());
    size_t body = g_hits.size(); static const wchar_t* pn[7] = { L"ホイール", L"ログ", L"ミキサー", L"ディテール", L"ノイズ", L"エフェクト", L"自動" }; static const float pw[7] = { 50, 32, 50, 58, 38, 58, 34 }; const bool tabs = W >= 616 * s; const float tw = (tabs ? 336 : 28) * s; float x = pad, by = 4 * s, bh2 = head - 8 * s;
    if (!g_graph.n.empty()) {
        const ng::Node* a = g_graph.get(grade_current()); wchar_t t[32]; swprintf(t, 32, L"ノード %02d", a ? g_graph.number(a->id) : 0); std::wstring name = !a ? L"" : a->mixer() ? L"ミキサー" : a->label.empty() ? t : std::wstring(t) + L"  " + widen(a->label);
        button(g, small_, L"◀", RectF(x, by, 18 * s, bh2), PREV, 0, true); x += 20 * s; button(g, small_, L"▶", RectF(x, by, 18 * s, bh2), NEXT, 0, true); x += 22 * s;
        RectF mb; g.MeasureString(name.c_str(), -1, &font, PointF(0, 0), &mb); float nw = std::min(mb.Width + 3 * s, std::clamp(W - x - 136 * s - tw, 50 * s, 220 * s)); text(g, font, name.c_str(), RectF(x, by, nw, bh2), gray(225), StringAlignmentNear); x += nw + 2 * s; // ＋は名前のすぐ右
        button(g, small_, L"＋", RectF(x, by, 22 * s, bh2), ADD, 0, true); x += 30 * s;
        if (a) { button(g, small_, L"有効", RectF(x, by, 34 * s, bh2), BYPASS, 0, true, a->on); x += 36 * s; }
        if (on) button(g, small_, L"↺ 全て", RectF(x, by, 46 * s, bh2), RESET_ALL, 0, true);
    } else { button(g, small_, L"＋効果を追加", RectF(x, by, 84 * s, bh2), ADD, 0, g_object != 0, g_object != 0); button(g, small_, L"自動で色を整える", RectF(x + 88 * s, by, 104 * s, bh2), AUTONEW, 0, g_object != 0); }
    if (on) { x = W - tw; if (tabs) for (int i : { 6, 0, 1, 2, 3, 4, 5 }) { RectF r(x, by, pw[i] * s, bh2); tab(g, small_, pn[i], r, g_page == i, true, s, g_page != i && page_used(i) ? Color(255, 255, 215, 120) : Color(0, 0, 0, 0)); add_hit(PAGE, i, r); x += (pw[i] + 2) * s; } else button(g, small_, L"▾", RectF(x, by, 24 * s, bh2), PAGE_MENU, 0, true); } // 使用中のページは黄色
    std::rotate(g_hits.begin(), g_hits.begin() + body, g_hits.end()); // 見出しのボタンを優先
    bool anim = on && std::any_of(g_item, g_item + kItems, [](Item& i) { return i.anim; });
    const wchar_t* msg = !g_error.empty() ? g_error.c_str() : !g_object ? L"タイムラインでオブジェクトを選択してください"
        : g_graph.n.empty() ? L"「＋効果を追加」を押すと調整できます" : g_mixer ? L"ミキサーに調整項目はありません。補正ノードを選んでください" : anim ? L"橙色の値は移動設定があるため、設定ウィンドウで変更してください" : L"";
    if (*msg) { SolidBrush b(Color(225, 44, 42, 38)); g.FillRectangle(&b, 0.0f, head, (float)W, 18 * s); text(g, small_, msg, RectF(pad, head, W - 2 * pad, 18 * s), warn, StringAlignmentNear); }
}

// ---------------------------------------------------------------- 操作
static const Hit* hit_test(POINT p) { for (auto& h : g_hits) if (PtInRect(&h.rc, p)) return &h; return nullptr; }

static void reset_items(int a, int b) { for (int i = a; i < b; i++) set_value(i, g_item[i].def); flush(); }

static void apply_lut(int64_t id, const std::string& path) { set_string(id, kLutKey, path); refresh(); }

static void open_lut() {
    int64_t id = g_effect; std::wstring cur = widen(g_lut); wchar_t file[2048] = L"", dir[1024] = L"", ini[1024];
    GetModuleFileNameW(g_inst, ini, 1024); PathRenameExtensionW(ini, L".ini"); GetPrivateProfileStringW(L"LUT", L"dir", L"", dir, 1024, ini);
    if (!cur.empty()) { std::wstring d = cur.substr(0, cur.find_last_of(L"\\/")); wcsncpy_s(dir, d.c_str(), _TRUNCATE); }
    OPENFILENAMEW o{ sizeof(o) }; o.hwndOwner = g_edit->get_host_app_window ? g_edit->get_host_app_window() : nullptr; o.lpstrFilter = L"LUT (*.cube)\0*.cube\0すべてのファイル\0*.*\0"; o.lpstrFile = file; o.nMaxFile = 2048; o.lpstrInitialDir = *dir ? dir : nullptr;
    o.lpstrTitle = L"LUTを選択"; o.Flags = OFN_FILEMUSTEXIST | OFN_HIDEREADONLY | OFN_NOCHANGEDIR | OFN_EXPLORER;
    if (!GetOpenFileNameW(&o)) return;
    std::wstring f = file; WritePrivateProfileStringW(L"LUT", L"dir", f.substr(0, f.find_last_of(L"\\/")).c_str(), ini);
    apply_lut(id, narrow(f));
}

// ---- 今のグレード全体をLUTとして書き出す
struct Bake { bool ok = false, bypass = false, anim = false, vignette = false, around = false, matte = false, noise = false, effect = false; std::vector<bake::Fx> fx; std::vector<int> num; int frame = 0; };
static Bake bake_read() {
    Bake p; p.bypass = g_graph.bypass || !g_valid; EDIT_INFO i{}; g_edit->get_edit_info(&i, sizeof(i)); p.frame = i.frame;
    g_edit->call_read_section_param(&p, [](void* q, EDIT_SECTION* e) {
        Bake& p = *(Bake*)q; OBJECT_HANDLE o = e->get_focus_object(); if (!o || e->get_object_id(o) != g_object) return;
        for (EFFECT_HANDLE h : find_effects(e, o)) {
            if (!e->get_effect_enable(h)) continue; bake::Fx x; auto str = [&](const wchar_t* k) { LPCSTR s = e->get_effect_item_value(h, k); return std::string(s ? s : ""); }; x.exec = str(kNodeKey[1]); if (x.exec == "op=skip") continue;
            for (int i = 0; i < bake::ITEMS; i++) { std::string s = str(bake::kItem[i].key); if (s.empty()) continue; double v; if (s.find(',') != s.npos && e->get_effect_track_value(h, bake::kItem[i].key, p.frame, &v)) { x.v[i] = v; p.anim = true; } else x.v[i] = atof(s.c_str()); }
            for (int i = 0; i < 9; i++) x.curve[i] = str(kCurveKey[i]); std::string l = str(kLutKey); if (!l.empty()) { auto t = lut_load(l); if (t->error.empty()) x.lut = t; }
            p.effect |= !str(kFxKey).empty(); x.window = !str(kWinKey).empty(); p.vignette |= x.v[bake::VIG] != 0; p.noise |= (atof(str(L"前後のコマ数").c_str()) >= 1 && atof(str(L"時間 輝度").c_str()) + atof(str(L"時間 色").c_str()) > 0) || atof(str(L"空間 輝度").c_str()) + atof(str(L"空間 色").c_str()) > 0; p.around |= x.v[bake::BS] != 0 || x.v[bake::MD] != 0; p.matte |= x.v[bake::QON] != 0 && (x.v[bake::QCB] > 0 || x.v[bake::QCW] > 0 || x.v[bake::QKR] > 0); x.prepare(); int n = 0; for (auto& a : g_graph.n) if (a.fx == e->get_effect_id(h)) n = g_graph.number(a.id);
            p.num.push_back(n); p.fx.push_back(std::move(x));
        }
        p.ok = true; });
    return p;
}
static bool bake_write(const Bake& p, const std::wstring& path, int n) {
    std::string s = bake::cube(p.fx, n, "AviUtl2 ColorGrade"); std::wstring tmp = path + L".tmp"; HANDLE f = CreateFileW(tmp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr); if (f == INVALID_HANDLE_VALUE) return false; // 失敗しても元のファイルを壊さない
    DWORD w = 0; BOOL ok = WriteFile(f, s.data(), (DWORD)s.size(), &w, nullptr) && w == s.size(); CloseHandle(f); ok = ok && MoveFileExW(tmp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING); if (!ok) DeleteFileW(tmp.c_str()); return ok != 0;
}
static std::wstring bake_note(const Bake& p) { // LUTに入れられなかったもの
    std::wstring t; std::vector<char> sk(p.fx.size()); bake::run(p.fx, { .5, .4, .3 }, &sk); std::wstring n; for (size_t i = 0; i < sk.size(); i++) if (sk[i]) { wchar_t b[8]; swprintf(b, 8, L"%02d", p.num[i]); n += (n.empty() ? L"" : L"、") + std::wstring(b); }
    if (!n.empty()) t += L"\n・ノード " + n + L"：パワーウィンドウで範囲を絞った調整"; if (p.vignette) t += L"\n・ビネット"; if (p.around) t += L"\n・ぼかし、シャープ、ミッドトーンディテール"; if (p.noise) t += L"\n・ノイズ除去"; if (p.effect) t += L"\n・エフェクト（グローなど）"; if (p.matte) t += L"\n・クオリファイアーのマットの仕上げのうち、クリーンとぼかし"; if (!t.empty()) t = L"\n\nLUTは色だけを変えるファイルなので、場所によって変わる次の調整は入っていません。" + t;
    if (p.anim) t += L"\n\n時間で動く値は、今のフレームの値を使いました。"; return t;
}
static void save_lut() {
    HWND own = g_edit->get_host_app_window ? g_edit->get_host_app_window() : nullptr; Bake p = bake_read(); auto say = [&](const std::wstring& t, UINT i) { MessageBoxW(own, t.c_str(), L"LUTの書き出し", i); }; if (!p.ok) return;
    if (p.bypass) return say(L"グレードがオフか、ノードの接続が途切れているため、書き出す色調がありません。", MB_ICONWARNING);
    wchar_t file[2048] = L"カラグレ.cube", dir[1024] = L"", ini[1024]; GetModuleFileNameW(g_inst, ini, 1024); PathRenameExtensionW(ini, L".ini"); GetPrivateProfileStringW(L"LUT", L"save", L"", dir, 1024, ini); if (!*dir) GetPrivateProfileStringW(L"LUT", L"dir", L"", dir, 1024, ini);
    OPENFILENAMEW o{ sizeof(o) }; o.hwndOwner = own; o.lpstrFilter = L"標準 33点 (*.cube)\0*.cube\0高精度 65点 (*.cube)\0*.cube\0"; o.nFilterIndex = 1; o.lpstrFile = file; o.nMaxFile = 2048; o.lpstrInitialDir = *dir ? dir : nullptr; o.lpstrDefExt = L"cube"; o.lpstrTitle = L"今の色調をLUTとして書き出す"; o.Flags = OFN_OVERWRITEPROMPT | OFN_HIDEREADONLY | OFN_NOCHANGEDIR | OFN_EXPLORER | OFN_PATHMUSTEXIST;
    if (!GetSaveFileNameW(&o)) return; std::wstring f = file; WritePrivateProfileStringW(L"LUT", L"save", f.substr(0, f.find_last_of(L"\\/")).c_str(), ini);
    HCURSOR c = SetCursor(LoadCursorW(nullptr, IDC_WAIT)); bool ok = bake_write(p, f, o.nFilterIndex == 2 ? 65 : 33); SetCursor(c); if (!ok) return say(L"書き出せませんでした。保存先を確かめてください。\n" + f, MB_ICONWARNING);
    say(L"LUTを書き出しました。\n" + f + bake_note(p), MB_ICONINFORMATION);
}

#include "auto.inl"

static void step_lut(int d) { // 同じフォルダの前後のLUTへ
    std::wstring cur = widen(g_lut); size_t k = cur.find_last_of(L"\\/"); if (k == std::wstring::npos) return;
    std::wstring dir = cur.substr(0, k + 1), name = cur.substr(k + 1); std::vector<std::wstring> v; WIN32_FIND_DATAW fd; HANDLE h = FindFirstFileW((dir + L"*.cube").c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) return;
    do if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) v.push_back(fd.cFileName); while (FindNextFileW(h, &fd)); FindClose(h);
    if (v.empty()) return;
    std::sort(v.begin(), v.end(), [](auto& a, auto& b) { return StrCmpLogicalW(a.c_str(), b.c_str()) < 0; });
    int n = (int)v.size(), i = 0; while (i < n && _wcsicmp(v[i].c_str(), name.c_str())) i++;
    apply_lut(g_effect, narrow(dir + v[i == n ? 0 : (i + d + n) % n]));
}

static void drag(POINT p);
static void type_value(const Hit& h) {
    int i = h.i; int64_t id = g_effect; float s = ui_scale(g_edit); wchar_t t[32]; swprintf(t, 32, L"%.*f", g_item[i].dec, shown(i)); RECT r = h.rc; r.left -= (LONG)(4 * s); r.right += (LONG)(4 * s); r.top -= 2; r.bottom += 2;
    edit_text(g_hwnd, r, t, s, [i, id](const std::wstring& x) { wchar_t* e; double v = wcstod(x.c_str(), &e); if (e == x.c_str() || !std::isfinite(v) || g_effect != id) return; set_shown(i, v); flush(); refresh(); });
}

static void press(const Hit& hit, POINT p, bool dbl, bool ctrl, bool shift) {
    if (hit.kind >= AUTO) { Hit h = hit; if (!dbl) auto_press(h); return; } if (hit.kind >= XPICK) { Hit h = hit; fx_press(h, p, dbl); return; }
    Hit h = hit; if (h.kind == WHEEL && ctrl) { if (g_item[wbase(h.i)].anim) return; h.kind = YBAR; dbl = false; } // Ctrl+ドラッグはマスターホイールと同じ
    switch (h.kind) {
    case WHEEL: if (dbl) { reset_items(wbase(h.i) + 1, wbase(h.i) + 4); return; } break;
    case YBAR: if (dbl) { reset_items(wbase(h.i), wbase(h.i) + 1); return; } break;
    case NAME: if (dbl) { reset_items(h.i, h.i + 1); return; } break;
    case VALUE: if (dbl) { type_value(h); return; } break;
    case RESET_WHEEL: reset_items(wbase(h.i), wbase(h.i) + 4); return;
    case RESET_ALL: if (g_fx.kind >= 0) { g_fx = {}; g_xdirty = true; } reset_items(0, kItems); refresh(); return;
    case PREV: case NEXT: { auto& n = g_graph.n; int k = 0, c = (int)n.size(); for (int i = 0; i < c; i++) if (n[i].fx == g_effect) k = i; for (int i = 1; i <= c; i++) { int j = (k + (h.kind == NEXT ? i : c * 2 - i)) % c; if (!n[j].mixer()) { grade_select(n[j].id); break; } } return; }
    case BYPASS: { ng::Graph g = g_graph; int c = grade_current(); if (ng::Node* a = g.get(c)) { a->on = !a->on; grade_commit(g, c); } return; }
    case ADD: grade_add(); return;
    case LUT_OPEN: open_lut(); return;
    case LUT_CLEAR: apply_lut(g_effect, ""); return;
    case LUT_PREV: step_lut(-1); return;
    case LUT_NEXT: step_lut(1); return;
    case LUT_SAVE: save_lut(); return;
    case PAGE: g_page = h.i; g_scroll = 0; auto_changed(); InvalidateRect(g_hwnd, nullptr, FALSE); return;
    case PAGE_MENU: { static const wchar_t* n[7] = { L"プライマリーホイール", L"ログホイール", L"RGBミキサー", L"ディテールとソフトクリップ", L"ノイズ除去", L"エフェクト", L"自動" }; HMENU m = CreatePopupMenu(); for (int i : { 6, 0, 1, 2, 3, 4, 5 }) AppendMenuW(m, MF_STRING | (i == g_page ? MF_CHECKED : 0), i + 1, n[i]); POINT q{ h.rc.left, h.rc.bottom }; ClientToScreen(g_hwnd, &q); int c = TrackPopupMenu(m, TPM_RETURNCMD, q.x, q.y, 0, g_hwnd, nullptr); DestroyMenu(m); if (c) { g_page = c - 1; g_scroll = 0; auto_changed(); InvalidateRect(g_hwnd, nullptr, FALSE); } return; }
    case TOGGLE: set_value(h.i, g_item[h.i].v == 0); flush(); return;
    case CHOICE: { int i = NRN + h.i / 8; set_value(i, h.i % 8); if (i == NRN && h.i % 8 && g_item[NRT].v == 0 && g_item[NRT + 1].v == 0 && !g_item[NRT].anim && !g_item[NRT + 1].anim) { set_value(NRT, 25); set_value(NRT + 1, 25); } flush(); return; } // 強さが0のままでは何も起きないので、控えめな値を入れる
    default: return;
    }
    g_drag.kind = h.kind; g_drag.i = h.i; g_drag.last = p;
    SetCapture(g_hwnd); live_begin();
    if (h.kind == WHEEL) {
        wheel_state(h.i, g_drag.x, g_drag.y, g_drag.mean);
        if (shift) { double R = (h.rc.right - h.rc.left) / 2.0; g_drag.x = (p.x - h.rc.left - R) / (R * 0.9); g_drag.y = (h.rc.top + R - p.y) / (R * 0.9); drag(p); } // Shift+クリックでその位置へ飛ぶ
    } else g_drag.x = h.kind == YBAR ? g_item[wbase(h.i)].v : shown(h.i);
}

static void drag(POINT p) {
    double dx = p.x - g_drag.last.x, dy = g_drag.last.y - p.y;
    g_drag.last = p; if (g_drag.kind >= XPICK) { fx_drag(dx); schedule(); return; }
    const Hit* h = nullptr;
    for (auto& t : g_hits) if (t.kind == g_drag.kind && t.i == g_drag.i) h = &t;
    if (!h) return;
    double w = std::max(1L, h->rc.right - h->rc.left);
    if (g_drag.kind == WHEEL) {
        double R = w / 2 * 0.9; g_drag.x += dx / R; g_drag.y += dy / R;
        double l = sqrt(g_drag.x * g_drag.x + g_drag.y * g_drag.y); if (l > 1) { g_drag.x /= l; g_drag.y /= l; }
        double d[3]; wheel::to_rgb(g_drag.x, g_drag.y, kWheelScale[g_drag.i], d);
        for (int c = 0; c < 3; c++) { int i = wbase(g_drag.i) + 1 + c; set_value(i, g_item[i].def + g_drag.mean + d[c]); }
    } else {
        int i = g_drag.kind == YBAR ? wbase(g_drag.i) : g_drag.i, w1 = wof(i); Item& it = g_item[i]; bool rgb = w1 >= 0 && i != wbase(w1);
        g_drag.x += g_drag.kind == YBAR ? dx / w * kYSpan[g_drag.i] : dx / (360 * ui_scale(g_edit)) * (w1 >= 0 ? kYSpan[w1] : it.hi - it.lo); // 名前や数値の上でのドラッグは、枠の外まで続けられる
        if (!rgb) g_drag.x = std::clamp(g_drag.x, it.lo, it.hi); set_shown(i, g_drag.x);
    }
    schedule();
}

static void end_drag() { if (g_drag.kind == NONE) return; flush(); bool ok = live_end(); std::wstring err = g_error; g_drag.kind = NONE; refresh(); if (!ok) { g_error = err; InvalidateRect(g_hwnd, nullptr, FALSE); } }

static LRESULT CALLBACK wnd_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    POINT p{ GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
    switch (msg) {
    case WM_ERASEBKGND: return 1;
    case WM_SIZE: InvalidateRect(hwnd, nullptr, FALSE); return 0;
    case WM_PRINTCLIENT:
    case WM_PAINT: paint(hwnd, msg, wp, draw); return 0;
    case WM_REFRESH: g_posted = false; refresh(); return 0;
    case WM_AUTO: g_autoPosted = false; if (auto_live()) SetTimer(hwnd, TIMER_AUTO, 120, nullptr); return 0;
    case WM_SHOWWINDOW: auto_changed(); break;
    case WM_TIMER: if (wp == TIMER_AUTO) { auto_timer(); return 0; } if (wp == TIMER_FLUSH) { flush(); return 0; } if (wp == TIMER_LIVE) { KillTimer(hwnd, TIMER_LIVE); if (g_live && !g_hold.empty()) show_hold(); return 0; } break;
    case WM_LBUTTONDOWN: case WM_LBUTTONDBLCLK:
        SetFocus(hwnd); if (const Hit* h = hit_test(p)) { Hit c = *h; press(c, p, msg == WM_LBUTTONDBLCLK && (c.kind <= VALUE || c.kind >= XPICK), (wp & MK_CONTROL) != 0, (wp & MK_SHIFT) != 0); }
        return 0;
    case WM_KEYDOWN: case WM_SYSKEYDOWN: case WM_SYSCHAR: case WM_KEYUP: if (node_key(msg, wp, lp, false)) return 0; break;
    case WM_TESTPOS: for (auto& h : g_hits) if (h.kind == (int)(wp >> 8) && h.i == (int)(wp & 255)) return MAKELONG((h.rc.left + h.rc.right) / 2, (h.rc.top + h.rc.bottom) / 2); return 0; // 部品の位置 (テスト用)
    case WM_MOUSEMOVE: if (g_drag.kind != NONE) drag(p); return 0;
    case WM_LBUTTONUP: if (g_drag.kind != NONE) ReleaseCapture(); return 0;
    case WM_CAPTURECHANGED: end_drag(); return 0;
    case WM_MOUSEWHEEL: {
        ScreenToClient(hwnd, &p);
        double n = GET_WHEEL_DELTA_WPARAM(wp) / (double)WHEEL_DELTA, k = GET_KEYSTATE_WPARAM(wp) & MK_SHIFT ? 0.1 : 1;
        const Hit* h = hit_test(p);
        if (g_drag.kind != NONE) return 0;
        if (h && (h->kind == XSLIDE || h->kind == XVALUE)) { fx_value(h->i, g_fx.v[h->i] + n * k); schedule(); return 0; }
        if (h && (h->kind == YBAR || h->kind == NAME || h->kind == VALUE)) {
            int i = h->kind == YBAR ? wbase(h->i) : h->i, w1 = wof(i); double step = (w1 >= 0 ? kYSpan[w1] : g_item[i].hi - g_item[i].lo) / 100;
            set_shown(i, shown(i) + n * step * k); schedule();
        } else { g_scroll -= (int)(n * 48 * ui_scale(g_edit)); InvalidateRect(hwnd, nullptr, FALSE); }
        return 0;
    }
    case WM_TESTPOS - 1: { if (InSendMessage()) return 0; Bake p = bake_read(); return p.ok && bake_write(p, (const wchar_t*)lp, (int)wp) ? 1 + (LRESULT)bake_note(p).size() : 0; } // 保存先を渡して書き出す (テスト用)
    case WM_DESTROY: delete g_disc; g_disc = nullptr; g_hwnd = nullptr; pick_enable(0, 1); return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

// ---------------------------------------------------------------- プラグインの登録
#define EXPORT extern "C" __declspec(dllexport)
static COMMON_PLUGIN_TABLE g_table = { kTitle, L"カラーグレーディング パネル v1.9" };
EXPORT COMMON_PLUGIN_TABLE* GetCommonPluginTable() { return &g_table; }
EXPORT DWORD RequiredVersion() { return 2012200; }
EXPORT bool InitializePlugin(DWORD) { GdiplusStartupInput in; return GdiplusStartup(&g_gdip, &in, nullptr) == Ok; }
EXPORT void UninitializePlugin() { page_unregister(); if (g_gdip) { delete g_disc; g_disc = nullptr; GdiplusShutdown(g_gdip); g_gdip = 0; } }
EXPORT void RegisterPlugin(HOST_APP_TABLE* host) {
    WNDCLASSEXW wc{ sizeof(wc) };
    wc.style = CS_DBLCLKS; wc.lpszClassName = L"ColorGradePanel"; wc.lpfnWndProc = wnd_proc; wc.hInstance = g_inst; wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    if (!RegisterClassExW(&wc)) return;
    g_edit = host->create_edit_handle();
    scope_register(host, g_edit, g_inst);
    curve_register(host, g_edit, g_inst);
    lut_register(host);
    node_register(host, g_edit, g_inst);
    window_register(host, g_edit, g_inst);
    qualifier_register(host, g_edit, g_inst);
    page_register(host, g_edit, g_inst);
    g_hwnd = CreateWindowExW(0, wc.lpszClassName, kTitle, WS_POPUP, 0, 0, 760, 420, nullptr, nullptr, g_inst, nullptr);
    if (!g_hwnd) return;
    host->register_window_client(kTitle, g_hwnd);
    // イベントは別スレッドから届くので、ウィンドウに通知するだけにする
    for (EVENT_TYPE t : { EVENT_TYPE::UPDATE_OBJECT, EVENT_TYPE::CHANGE_EDIT_FRAME, EVENT_TYPE::CHANGE_EDIT_SCENE, EVENT_TYPE::CHANGE_FOCUS_OBJECT })
        host->register_event_listener(t, nullptr, [](void*) { if (g_hwnd && !g_posted.exchange(true)) PostMessageW(g_hwnd, WM_REFRESH, 0, 0); });
}
BOOL WINAPI DllMain(HINSTANCE h, DWORD reason, LPVOID) { if (reason == DLL_PROCESS_ATTACH) { g_inst = h; DisableThreadLibraryCalls(h); } return TRUE; }
