#pragma once
// パネルとスコープで共通の描画部品
#define NOMINMAX
#include <windows.h>
#include <windowsx.h>
#include <objidl.h>
#include <gdiplus.h>
#include <stdint.h>
#include <functional>
#include <map>
#include <set>
#include <memory>
#include <string>
#include "sdk/plugin2.h"
#include "node_core.h"

bool host_ready(); // 本体の準備が済んだか。起動の途中 (新しいスクリプトの確認窓が出ている間など) に編集情報を尋ねると本体が落ちるので、尋ねる前に必ず確かめる
bool host_editing(); // 編集中か (再生・出力中や、準備が済む前は false)
inline float ui_scale(EDIT_HANDLE* e) { float r = e && host_ready() ? e->get_high_dpi_ratio() : 1; return r > 0.5f && r < 8 ? r : 1; }
inline Gdiplus::Color gray(int v) { return Gdiplus::Color(255, (BYTE)v, (BYTE)v, (BYTE)(v < 110 ? v + 1 + v / 14 : v)); } // 暗い色はわずかに青い
static const Gdiplus::Color ACCENT(255, 230, 75, 61); // 選択中を示す色
static const UINT WM_TESTPOS = WM_APP + 99;
inline RECT to_rect(Gdiplus::RectF r) { return { (LONG)r.X, (LONG)r.Y, (LONG)ceilf(r.GetRight()), (LONG)ceilf(r.GetBottom()) }; }
inline void text(Gdiplus::Graphics& g, const Gdiplus::Font& f, const wchar_t* s, Gdiplus::RectF r, Gdiplus::Color c, Gdiplus::StringAlignment a = Gdiplus::StringAlignmentCenter) {
    using namespace Gdiplus;
    StringFormat sf(StringFormatFlagsNoWrap); sf.SetAlignment(a); sf.SetLineAlignment(StringAlignmentCenter); sf.SetTrimming(StringTrimmingEllipsisCharacter);
    SolidBrush b(c); g.DrawString(s, -1, &f, r, &sf, &b);
}
// 切り替えボタン: 選択中は白い文字と赤い下線
inline void tab(Gdiplus::Graphics& g, const Gdiplus::Font& f, const wchar_t* s, Gdiplus::RectF r, bool active, bool on, float u, Gdiplus::Color c = Gdiplus::Color(0, 0, 0, 0)) {
    Gdiplus::SolidBrush b(gray(active ? 62 : 48)), a(ACCENT); g.FillRectangle(&b, r); text(g, f, s, r, !on ? gray(95) : c.GetA() ? c : gray(active ? 245 : 165)); if (active && on) g.FillRectangle(&a, r.X, r.GetBottom() - 2 * u, r.Width, 2 * u);
}
// 裏画面に描いてから転送する。WM_PAINT と WM_PRINTCLIENT で使う
template <class F> void paint(HWND hwnd, UINT msg, WPARAM wp, F draw) {
    using namespace Gdiplus;
    PAINTSTRUCT ps; HDC dc = msg == WM_PAINT ? BeginPaint(hwnd, &ps) : (HDC)wp; RECT r; GetClientRect(hwnd, &r);
    if (r.right > 0 && r.bottom > 0) { // GDIの画像に描いて BitBlt で写す (GDI+ の DrawImage で画面へ写すより速い)
        BITMAPINFO bi{}; bi.bmiHeader.biSize = sizeof(bi.bmiHeader); bi.bmiHeader.biWidth = r.right; bi.bmiHeader.biHeight = -r.bottom; bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = 32; void* bits = nullptr;
        HDC mem = CreateCompatibleDC(dc); HBITMAP dib = mem ? CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &bits, nullptr, 0) : nullptr;
        if (dib && bits) { HGDIOBJ old = SelectObject(mem, dib); { Bitmap back(r.right, r.bottom, r.right * 4, PixelFormat32bppRGB, (BYTE*)bits); Graphics g(&back); draw(g, (int)r.right, (int)r.bottom); g.Flush(FlushIntentionSync); } GdiFlush(); BitBlt(dc, 0, 0, r.right, r.bottom, mem, 0, 0, SRCCOPY); SelectObject(mem, old); }
        if (dib) DeleteObject(dib); if (mem) DeleteDC(mem);
    }
    if (msg == WM_PAINT) EndPaint(hwnd, &ps);
}

// 数値やラベルの入力欄。Enterか他の場所のクリックで確定、Escで取り消し
void edit_text(HWND parent, RECT rc, const std::wstring& init, float u, std::function<void(const std::wstring&)> done);

// panel.cpp: 編集対象の効果 (選択中のノード)。カーブとノードのウィンドウもこれを使う
struct GradeLink { bool movie = false, object = false, mixer = false; int64_t id = 0; std::string curve[9]; std::string win; int view = 0; /* 選択範囲の表示: 0=しない 1=白黒 2=範囲外を灰色 */ std::map<std::string, double> q; std::set<std::string> anim; /* クオリファイアーの値と、移動設定のある項目 (anm2の変数名) */ double move[4] = { 0, 0, 100, 0 }; int start = 0, end = 0, frame = 0; double fps = 30, pos = 0, speed = 100; /* オブジェクトの範囲と今のコマ、動画の再生位置(秒)と速度 */ };
const GradeLink& grade_link();
bool grade_set_curve(int64_t id, int i, const std::string& value); // id が今の対象と違えば何もしない
bool grade_set_window(int64_t id, const std::string& value);
void grade_set_view(int mode);         // 選択範囲の表示
bool grade_set_values(int64_t id, const std::map<std::string, double>& v); // クオリファイアーの項目 (anm2の変数名)。live_begin の間は映像だけに反映
void grade_add();
void grade_refresh();
const ng::Graph& grade_graph();
int grade_current();                  // 選択中のノードのid
int64_t grade_object();
bool grade_valid(); bool grade_stale(); bool grade_failed(); // 接続が有効か / 効果側と食い違っていないか / 直前の変更に失敗したか
void grade_select(int id);
bool grade_commit(ng::Graph g, int select, const std::string& fx = ""); bool grade_set_fx(int node, int kind); void panel_page_fx(); /* fx: 新しいノードに付けるエフェクト */ // グラフの変更を効果へ反映する (1回の操作 = 1回の編集)
void clip_copy(); void clip_paste(); bool clip_ready(); // clip.inl。オブジェクトの全ノードを、別のオブジェクトへ写す
void nodeclip_copy(const std::set<int>& ids); void nodeclip_paste(const std::set<int>& to, int cur); void nodeclip_add(int cur); bool nodeclip_ready(); // ノード単位
bool grade_copy(int from, int to);    // 調整内容をコピー
void live_begin(); bool live_end();   // この間の変更は映像にだけ反映し、最後に1回で書き込む (1回のドラッグ = 取り消し1回)
// node.cpp
void node_register(HOST_APP_TABLE* host, EDIT_HANDLE* edit, HINSTANCE inst);
void nodes_changed();
void node_command(int cmd);
bool node_key(UINT msg, WPARAM vk, LPARAM lp, bool editor); // ノードのショートカット。処理したらtrue
// curve.cpp
void curve_register(HOST_APP_TABLE* host, EDIT_HANDLE* edit, HINSTANCE inst);
void curve_changed();
// window.cpp
void window_register(HOST_APP_TABLE* host, EDIT_HANDLE* edit, HINSTANCE inst);
void window_changed();
void window_new(char type);            // 選択中のノードにウィンドウを足す
// qualifier.cpp
void qualifier_register(HOST_APP_TABLE* host, EDIT_HANDLE* edit, HINSTANCE inst);
void qualifier_changed(); void qualifier_image();
// page.cpp
void page_register(HOST_APP_TABLE* host, EDIT_HANDLE* edit, HINSTANCE inst);
void page_unregister(); void page_toggle(); bool page_color(); // カラグレ専用画面と元の画面の切り替え
// lut.cpp
void live_set(int64_t id, const std::string& s); // ドラッグ中の値。スクリプトが設定値の代わりに使う (id=0で解除)
bool live_on(); bool live_busy(); // ドラッグ中か / 前に渡した値での描画がまだ終わっていないか
bool effect_short(int64_t id); void panel_redraw(); // 時間方式のノイズ除去を飛ばしたか
bool effect_size(int64_t id, int& w, int& h); // その効果が最後に受け取った画像の大きさ
struct Thumb { int w = 0, h = 0; DWORD at = 0; std::vector<uint32_t> pix; }; // 0xAARRGGBB
void thumb_enable(bool on); bool thumb_get(int64_t id, Thumb& o); void thumb_size(int w, int h, int& tw, int& th);
void thumb_put(int64_t id, const void* rgba, int w, int h);
void pick_enable(int64_t id, int who = 0); void auto_image(); // そのノードに入ってくる映像を求める (0=やめる)。who: 0=クオリファイアー 1=自動のページ
inline int64_t pick_key(int64_t id) { return -100 - id; } // その映像の番号
void thumbs_changed();                 // node.cpp。どのスレッドからでも呼べる
namespace lut { struct Lut; }
std::wstring widen(const std::string& s);
std::string narrow(const std::wstring& w);
std::shared_ptr<const lut::Lut> lut_load(const std::string& path, std::string* key = nullptr); // 失敗時は error に理由が入る
void lut_register(HOST_APP_TABLE* host);
// scope.cpp
void scope_register(HOST_APP_TABLE* host, EDIT_HANDLE* edit, HINSTANCE inst);
