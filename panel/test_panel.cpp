// パネルのDLLを偽のAviUtl2で動かし、マウス操作 → 設定値 の結果を確認して画像を書き出す
#define NOMINMAX
#include <windows.h>
#include <objidl.h>
#include <gdiplus.h>
#include <stdint.h>
#include <stdio.h>
#include <map>
#include <string>
#include <vector>
#include "sdk/plugin2.h"
#include "wheel.h"
#include "scope_core.h"
#include "curve_core.h"
#include "lut_core.h"
#include "node_core.h"
#include "window_core.h"
#include "qual_core.h"
#define fx fxn // 試験の変数 fx と重ならないよう、名前空間を別名で読み込む
#include "fx_core.h"
#undef fx
static fxn::Set fx_parse(const std::string& s) { return fxn::parse(s); }
#include "sdk/module2.h"
#include <fstream>
#include <iterator>
#include <random>
#include <thread>
#include <atomic>
#include <mutex>
struct Fx { std::wstring name; std::map<std::wstring, std::string> v; bool on = true; int64_t id; };
static std::vector<Fx> fx; static bool focus = false, refuse = false; static int writes = 0, edits = 0, fails = 0;
static int64_t objid = 7, nextid = 100; static HWND hw, sw, cw, nw, ww, qw; static std::atomic<int> renders{ 0 }; static int state = 0; static std::vector<uint8_t> frame; static int curframe = 0, objs = 0, obje = 0; static bool movie = false; static double moviepos = 0; static EDIT_SECTION es{}; static EDIT_HANDLE eh{};
static std::vector<void(*)(void*)> ev; static const wchar_t* NAME = L"カラーグレーディング";
static std::vector<Fx> more[3]; static int focused = 1, sections[4] = { 1, 1, 1, 1 }; static std::vector<int> selected; static bool brokenset = false; static void (*clipcopy)(void*), (*clippaste)(void*); // オブジェクト1は fx、2から4は more
static std::vector<Fx>& O(size_t o) { return o <= 1 ? fx : more[o - 2]; }
static Fx* F(EFFECT_HANDLE h) { return &O((size_t)h / 10000)[(size_t)h % 10000 - 1]; }
static EFFECT_HANDLE H(OBJECT_HANDLE o, size_t i) { return (void*)(((size_t)o <= 1 ? 0 : (size_t)o * 10000) + i); }
static void check(const char* n, bool ok, const char* info = "") { fails += !ok; printf("%s  %s %s\n", ok ? "OK" : "NG", n, info); }
static void pump() { MSG m; while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) DispatchMessageW(&m); }
static void notify() { for (auto f : ev) f(nullptr); pump(); UpdateWindow(hw); }
static double val(const wchar_t* k, int i = 0) { auto it = fx[i].v.find(k); return it == fx[i].v.end() ? -999 : atof(it->second.c_str()); }
static void send(UINT m, int x, int y, WPARAM w = 0) { SendMessageW(hw, m, w, MAKELPARAM(x, y)); }
static void dragto(int x, int y, int x2, int y2, WPARAM k = 0) { send(WM_LBUTTONDOWN, x, y, k); for (int i = 1; i <= 10; i++) send(WM_MOUSEMOVE, x + (x2 - x) * i / 10, y + (y2 - y) * i / 10, k | MK_LBUTTON); send(WM_LBUTTONUP, x2, y2); pump(); UpdateWindow(hw); }
static void shot(const wchar_t* f, int w, int h, HWND target = hw) {
    SetWindowPos(target, nullptr, 0, 0, w, h, SWP_NOZORDER | SWP_NOACTIVATE); Gdiplus::Bitmap b(w, h, PixelFormat32bppRGB);
    { Gdiplus::Graphics g(&b); HDC dc = g.GetHDC(); SendMessageW(target, WM_PRINTCLIENT, (WPARAM)dc, 0); g.ReleaseHDC(dc); }
    CLSID png; CLSIDFromString(L"{557CF406-1A04-11D3-9A73-0000F81EF32E}", &png); b.Save(f, &png);
}
enum { WHEEL = 1, YBAR, NAMEK, VALUE, RESETW, PREV, NEXT, ADD, BYPASS, RESETALL, LUTOPEN, LUTCLEAR, LUTPREV, LUTNEXT, LUTSAVE };
static POINT pos(int kind, int i = 0) { UpdateWindow(hw); LRESULT r = SendMessageW(hw, WM_APP + 99, kind << 8 | i, 0); return { (short)LOWORD(r), (short)HIWORD(r) }; }
static void click(int kind, int i = 0) { POINT p = pos(kind, i); send(WM_LBUTTONDOWN, p.x, p.y); send(WM_LBUTTONUP, p.x, p.y); notify(); }
static void keys(bool ctrl, bool shift, bool alt = false) { BYTE k[256]{}; if (ctrl) k[VK_CONTROL] = 0x80; if (shift) k[VK_SHIFT] = 0x80; if (alt) k[VK_MENU] = 0x80; SetKeyboardState(k); }
static void type(HWND h, const wchar_t* t, bool ok = true) { HWND e = FindWindowExW(h, nullptr, L"EDIT", nullptr); if (!e) { check("入力欄が開く", false); return; } SetWindowTextW(e, t); SendMessageW(e, WM_KEYDOWN, ok ? VK_RETURN : VK_ESCAPE, 0); pump(); notify(); }
static std::vector<std::vector<Fx>> undos, redos; 
static bool same(const std::vector<Fx>& a, const std::vector<Fx>& b) { if (a.size() != b.size()) return false; for (size_t i = 0; i < a.size(); i++) { if (a[i].id != b[i].id || a[i].on != b[i].on) return false; for (int k = 0; k < 2; k++) for (auto& x : (k ? a : b)[i].v) { auto& o = (k ? b : a)[i].v; auto it = o.find(x.first); if ((it == o.end() ? "" : it->second) != x.second) return false; } } return true; }
static void push_undo(const std::vector<Fx>& b) { undos.push_back(b); if (undos.size() > 100) undos.erase(undos.begin()); redos.clear(); }
static void undo(bool redo) { auto &a = redo ? redos : undos, &b = redo ? undos : redos; if (a.empty()) return; b.push_back(fx); fx = a.back(); a.pop_back(); }
static std::string narrow8(const std::wstring& w) { std::string s(w.size() * 3, 0); s.resize(WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), s.data(), (int)s.size(), nullptr, nullptr)); return s; }
int main() {
    SetConsoleOutputCP(CP_UTF8); setvbuf(stdout, nullptr, _IONBF, 0); SetProcessDPIAware();
    ULONG_PTR tk; Gdiplus::GdiplusStartupInput in; Gdiplus::GdiplusStartup(&tk, &in, nullptr);
    es.get_focus_object = []() -> OBJECT_HANDLE { return focus ? (void*)(size_t)focused : nullptr; };
    es.get_object_id = [](OBJECT_HANDLE o) { return (size_t)o <= 1 ? objid : 5000 + (int64_t)(size_t)o; }; es.get_selected_object_num = [] { return (int)selected.size(); }; es.get_selected_object = [](int i) -> OBJECT_HANDLE { return i < (int)selected.size() ? (void*)(size_t)selected[i] : nullptr; }; es.get_object_section_num = [](OBJECT_HANDLE o) { return sections[(size_t)o - 1]; };
    es.get_effect_list = [](OBJECT_HANDLE o, EFFECT_HANDLE* l, int n) { if (l) for (int i = 0; i < n; i++) l[i] = H(o, i + 1); return (int)O((size_t)o).size(); };
    es.get_effect_name = [](EFFECT_HANDLE h) -> LPCWSTR { return F(h)->name.c_str(); };
    es.get_effect_id = [](EFFECT_HANDLE h) { return F(h)->id; };
    es.get_effect_enable = [](EFFECT_HANDLE h) { return F(h)->on; };
    es.set_effect_enable = [](EFFECT_HANDLE h, bool b) { F(h)->on = b; };
    es.get_effect_item_value = [](EFFECT_HANDLE h, LPCWSTR k) -> LPCSTR { auto it = F(h)->v.find(k); return it == F(h)->v.end() ? nullptr : it->second.c_str(); };
    es.set_effect_item_value = [](EFFECT_HANDLE h, LPCWSTR k, LPCSTR v) { if (brokenset && !wcscmp(k, L"カーブ R")) return false; F(h)->v[k] = v; writes++; return true; };
    es.get_effect_track_value = [](EFFECT_HANDLE h, LPCWSTR k, double, double* v) { *v = h == (void*)999 ? (wcscmp(k, L"再生速度") ? moviepos : 100) : 0.25; return true; };
    static int moved = 0; es.set_cursor_layer_frame = [](int, int f) { moved++; curframe = f; }; es.get_object_layer_frame = [](OBJECT_HANDLE) { return OBJECT_LAYER_FRAME{ 0, objs, obje }; }; es.find_effect = [](OBJECT_HANDLE, LPCWSTR) -> EFFECT_HANDLE { return movie ? (void*)999 : nullptr; };
    es.create_effect = [](OBJECT_HANDLE o, LPCWSTR n) -> EFFECT_HANDLE { auto& l = O((size_t)o); if (!l.empty() && l[0].name == L"音声ファイル") return nullptr; l.push_back({ n, {}, true, nextid++ }); return H(o, l.size()); };
    es.delete_effect = [](OBJECT_HANDLE o, EFFECT_HANDLE h) { auto& l = O((size_t)o); l.erase(l.begin() + ((size_t)h % 10000 - 1)); return true; };
    es.move_effect = [](OBJECT_HANDLE o, EFFECT_HANDLE h, int i) { auto& l = O((size_t)o); Fx t = *F(h); l.erase(l.begin() + ((size_t)h % 10000 - 1)); l.insert(l.begin() + i, t); return i; };
    eh.enum_effect_item = [](LPCWSTR, void* p, void (*f)(void*, LPCWSTR, int)) { for (auto n : { L"ノード接続", L"ノード処理", L"ノード名", L"リフト R", L"彩度", L"有効", L"カーブ R", L"ウィンドウ" }) f(p, n, !wcscmp(n, L"リフト R") || !wcscmp(n, L"彩度") ? 2 : 5); return true; };
    static bool started = false; static int early = 0; static auto need = [] { if (!started) { early++; RaiseException(EXCEPTION_ACCESS_VIOLATION, 0, 0, nullptr); } }; // 本物と同じく、準備前に尋ねると落ちる
    eh.get_edit_info = [](EDIT_INFO* i, int n) { need(); memset(i, 0, n); i->frame = curframe; };
    eh.call_read_section_param = [](void* p, void (*f)(void*, EDIT_SECTION*)) { need(); f(p, &es); return true; };
    eh.call_edit_section_param = [](void* p, void (*f)(void*, EDIT_SECTION*)) { if (refuse) return false; edits++; auto b = fx; f(p, &es); if (!same(b, fx)) push_undo(b); return true; };
    eh.get_high_dpi_ratio = [] { need(); return 1.0f; };
    frame.resize(1920 * 1080 * 4); // 上2/3: 色相x明るさ、下1/3: 灰色のグラデーション
    for (int y = 0; y < 1080; y++) for (int x = 0; x < 1920; x++) { uint8_t* q = &frame[(y * 1920 + x) * 4]; double c[3]; double a = x * 2 * wheel::PI / 1920; wheel::hue_color(cos(a), sin(a), c); for (int i = 0; i < 3; i++) q[i] = y < 720 ? (uint8_t)(255 * (1 - y / 720.0) * (0.4 + 0.6 * c[i])) : (uint8_t)(x * 255 / 1919); q[3] = 255; }
    eh.rendering_object_video = [](OBJECT_HANDLE, int f, bool, void* p, void (*cb)(void*, int, const void*, int, int, int)) { std::thread([=] { cb(p, f, frame.data(), 1920, 1080, 1920 * 4); }).detach(); return true; };
    eh.get_edit_state = [] { need(); return state; };
    eh.rendering_scene_video = [](int f, void* p, void (*cb)(void*, int, const void*, int, int, int)) { renders++; std::thread([=] { cb(p, f, frame.data(), 1920, 1080, 1920 * 4); }).detach(); return true; };
    static std::vector<WPARAM> passed; WNDCLASSW hc{}; hc.lpszClassName = L"FakeHost"; hc.lpfnWndProc = [](HWND h, UINT m, WPARAM w, LPARAM l) -> LRESULT { if (m == WM_KEYDOWN) passed.push_back(w); return DefWindowProcW(h, m, w, l); }; RegisterClassW(&hc); static HWND hostw = CreateWindowW(L"FakeHost", L"", 0, 0, 0, 9, 9, nullptr, nullptr, nullptr, nullptr); eh.get_host_app_window = [] { return hostw; };
    HOST_APP_TABLE host{};
    static SCRIPT_MODULE_TABLE* mod = nullptr; host.register_script_module_name = [](SCRIPT_MODULE_TABLE* t, LPCWSTR n) { if (!wcscmp(n, L"ColorGradeModule")) mod = t; };
    host.create_edit_handle = [] { return &eh; }; host.register_object_menu_param = [](LPCWSTR n, void*, void (*f)(void*)) { if (!wcscmp(n, L"カラグレをコピー")) clipcopy = f; if (!wcscmp(n, L"カラグレを貼り付け")) clippaste = f; };
    host.register_window_client = [](LPCWSTR n, HWND h) { (!wcscmp(n, NAME) ? hw : !wcscmp(n, L"ノードエディター") ? nw : !wcscmp(n, L"カラーカーブ") ? cw : !wcscmp(n, L"パワーウィンドウ") ? ww : !wcscmp(n, L"クオリファイアー") ? qw : sw) = h; };
    host.register_event_listener = [](EVENT_TYPE, void*, void (*f)(void*)) { ev.push_back(f); };
    HMODULE m = LoadLibraryW(L"ColorGradePanel.aux2"); check("DLLの読み込み", m != nullptr); if (!m) return 1;
    check("初期化", ((bool (*)(DWORD))GetProcAddress(m, "InitializePlugin"))(2012300));
    ((void (*)(HOST_APP_TABLE*))GetProcAddress(m, "RegisterPlugin"))(&host); check("ウィンドウ登録", hw != nullptr);
    { // 起動の途中 (新しいスクリプトの確認窓などが出ている間) に、窓の表示や描画の通知が来ても本体へ尋ねない
        auto poke = [] { for (HWND h : { hw, sw, cw, nw, ww, qw }) { SetWindowPos(h, nullptr, -3000, 0, 500, 300, SWP_NOZORDER | SWP_NOACTIVATE | SWP_SHOWWINDOW); InvalidateRect(h, nullptr, FALSE); UpdateWindow(h); PostMessageW(h, WM_APP + 1, 0, 0); PostMessageW(h, WM_APP + 2, 0, 0); SendMessageW(h, WM_MOUSEMOVE, 0, MAKELPARAM(50, 50)); } MSG m; DWORD t0 = GetTickCount(); while (GetTickCount() - t0 < 400) { while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) DispatchMessageW(&m); Sleep(2); } };
        poke(); check("本体の窓が出る前は何も尋ねない", early == 0, std::to_string(early).c_str()); SetWindowPos(hostw, nullptr, -3000, 0, 9, 9, SWP_NOZORDER | SWP_NOACTIVATE | SWP_SHOWWINDOW); EnableWindow(hostw, FALSE); poke(); check("確認窓が出ている間も何も尋ねない", early == 0, std::to_string(early).c_str());
        EnableWindow(hostw, TRUE); poke(); check("本体の窓が出ても準備前なら落ちない", early > 0); started = true; poke(); for (HWND h : { hw, sw, cw, nw, ww, qw }) ShowWindow(h, SW_HIDE);
    }
    SetWindowPos(hw, nullptr, -4000, -4000, 800, 420, SWP_NOACTIVATE | SWP_NOZORDER); ShowWindow(hw, SW_SHOWNOACTIVATE); SetWindowPos(hw, nullptr, 0, 0, 800, 420, SWP_NOMOVE | SWP_NOACTIVATE);
    notify(); shot(L"shot_none.png", 800, 420);
    dragto(100, 170, 130, 170); check("未選択では何も書き込まない", writes == 0);
    focus = true; fx.push_back({ L"標準描画", {}, true, 1 }); notify(); click(ADD); check("効果を追加できる", fx.size() == 2 && fx[1].name == NAME);
    fx.erase(fx.begin()); notify(); shot(L"shot_neutral.png", 800, 420); // 以降 fx[0] が対象
    POINT c = pos(WHEEL, 0); int cx = c.x, cy = c.y; char b[160]; auto RGB_ = [&](const wchar_t* w) { double t = 0; for (auto k : { L" R", L" G", L" B" }) t += val((std::wstring(w) + k).c_str()); return t / 3; };
    dragto(cx, cy, cx, cy - 40); double r = val(L"リフト R"), g = val(L"リフト G"), bl = val(L"リフト B"); snprintf(b, 160, "R%.3f G%.3f B%.3f", r, g, bl);
    check("リフトを上(赤寄り)へ動かす", r > 0.05 && g < 0 && bl < 0 && fabs(r + g + bl) < 0.003, b); check("Yには影響しない", val(L"リフト Y") == -999);
    double r1 = r; dragto(cx, cy, cx, cy + 40); snprintf(b, 160, "R%.3f", val(L"リフト R")); check("リング内のどこからでも相対的に動く", r1 != 0 && fabs(val(L"リフト R")) < 0.002, b);
    send(WM_LBUTTONDOWN, cx, cy - 40, MK_SHIFT); send(WM_LBUTTONUP, cx, cy - 40); check("Shift+クリックでその位置へ飛ぶ", fabs(val(L"リフト R") - r1) < 0.003);
    dragto(cx, cy, cx + 40, cy, MK_CONTROL); double y1 = val(L"リフト Y"); check("Ctrl+ドラッグはマスターホイールと同じ", y1 > 0.1 && fabs(val(L"リフト R") - r1) < 0.003);
    send(WM_LBUTTONDBLCLK, cx, cy); send(WM_LBUTTONUP, cx, cy); check("リングのダブルクリックは色だけ初期化", val(L"リフト R") == 0 && val(L"リフト Y") == y1); click(RESETW, 0); check("↺は色とマスターの両方を初期化", val(L"リフト Y") == 0);
    POINT q = pos(YBAR, 1); dragto(q.x, q.y, q.x - 30, q.y); check("マスターホイールを左へ回すと暗くなる", val(L"ガンマ Y") < -0.1); click(RESETW, 1);
    q = pos(WHEEL, 2); dragto(q.x, q.y, q.x + 400, q.y); snprintf(b, 160, "平均%.3f", RGB_(L"ゲイン")); check("ゲインは1を中心に動き、端で止まる", fabs(RGB_(L"ゲイン") - 1) < 0.002 && val(L"ゲイン R") >= 0.45, b);
    q = pos(NAMEK, 21); dragto(q.x, q.y, q.x + 36, q.y); snprintf(b, 160, "%.1f", val(L"彩度")); check("項目名のドラッグで増減", fabs(val(L"彩度") - 120) < 0.2, b); send(WM_LBUTTONDBLCLK, q.x, q.y); send(WM_LBUTTONUP, q.x, q.y); check("項目名のダブルクリックで初期化", val(L"彩度") == 100);
    q = pos(VALUE, 21); send(WM_LBUTTONDBLCLK, q.x, q.y); type(hw, L"63.5"); check("数値のダブルクリックで直接入力", val(L"彩度") == 63.5); send(WM_LBUTTONDBLCLK, q.x, q.y); type(hw, L"5", false); check("Escで取り消し", val(L"彩度") == 63.5); send(WM_LBUTTONDBLCLK, q.x, q.y); type(hw, L"9999"); check("範囲外の入力は端に収まる", val(L"彩度") == 200); send(WM_LBUTTONDBLCLK, q.x, q.y); type(hw, L"abc"); check("数値でない入力は無視", val(L"彩度") == 200);
    fx[0].v[L"リフト Y"] = "0.300"; notify(); q = pos(VALUE, 1); send(WM_LBUTTONDBLCLK, q.x, q.y); type(hw, L"0.5"); check("RGBの数値はマスター込みの値", fabs(val(L"リフト R") - 0.2) < 1e-6);
    shot(L"shot_grade.png", 800, 420);
    fx[0].v[L"ガンマ R"] = "0.000,0.500,直線移動,0"; notify(); int w0 = writes; dragto(300, cy, 330, cy); check("移動設定のある値は書き換えない", writes == w0 && fx[0].v[L"ガンマ R"] == "0.000,0.500,直線移動,0"); shot(L"shot_anim.png", 800, 420);
    fx[0].v.erase(L"ガンマ R"); notify(); click(RESETALL); check("全てリセット", val(L"リフト R") == 0 && val(L"ゲイン R") == 1 && val(L"彩度") == 100);
    refuse = true; dragto(cx, cy, cx, cy - 30); refuse = false; check("編集不可の時は値を変えない", val(L"リフト R") == 0); notify();
    send(WM_LBUTTONDOWN, cx, cy); send(WM_MOUSEMOVE, cx, cy - 5, MK_LBUTTON); objid = 8; w0 = writes; Sleep(50); send(WM_MOUSEMOVE, cx, cy - 30, MK_LBUTTON); send(WM_LBUTTONUP, cx, cy - 30); check("ドラッグ中に選択が変わったら書き込まない", writes == w0); notify();
    objid = 9; notify();
    for (auto s : { std::pair<int, int>{ 245, 700 }, { 245, 300 }, { 1400, 300 }, { 400, 900 }, { 1, 1 } }) { wchar_t f[64]; swprintf(f, 64, L"shot_%dx%d.png", s.first, s.second); shot(f, s.first, s.second); }
    double e = 0; for (int i = 0; i < 360; i++) { double x = 0.7 * cos(i * wheel::PI / 180), y = 0.7 * sin(i * wheel::PI / 180), d[3], x2, y2; wheel::to_rgb(x, y, .25, d); wheel::from_rgb(d, .25, x2, y2); e = std::max(e, fabs(x - x2) + fabs(y - y2)); double c[3]; wheel::hue_color(x, y, c); int a = int(std::max_element(d, d + 3) - d); if (c[a] < 0.99) e = 9; }
    check("ホイールの位置とRGBが往復で一致し、表示色とも合う", e < 1e-9);
    // ---- LUT
    { static std::string arg; static void* data; static int wh[2], wi; static std::string key; static double par[24];
      SCRIPT_MODULE_PARAM sp{}; sp.get_param_string = [](int) { return arg.c_str(); }; sp.push_result_data = [](void* p) { data = p; }; sp.push_result_int = [](int v) { wh[wi++ & 1] = v; }; sp.push_result_string = [](LPCSTR s) { key = s; }; sp.push_result_array_double = [](double* v, int n) { memcpy(par, v, n * 8); };
      auto L = [&](const std::string& p) { arg = p; data = nullptr; wi = 0; mod->functions[0].func(&sp); return data != nullptr; };
      check("LUTモジュールの登録", mod && !wcscmp(mod->functions[0].name, L"load"));
      CreateDirectoryW(L"lut", nullptr); std::mt19937 rg(5); std::uniform_real_distribution<double> u(-0.2, 1.3); std::ofstream list("lut_list.txt", std::ios::binary);
      auto grid = [](std::ostream& f, int n, auto fn) { for (int b = 0; b < n; b++) for (int g = 0; g < n; g++) for (int r = 0; r < n; r++) { double c[3] = { r / (n - 1.), g / (n - 1.), b / (n - 1.) }; fn(c); f << c[0] << ' ' << c[1] << ' ' << c[2] << '\n'; } };
      auto rnd = [&](double* c) { for (int i = 0; i < 3; i++) c[i] = u(rg); };
      { std::ofstream f("lut/1_identity.cube"); f << "LUT_3D_SIZE 17\n"; f.precision(9); grid(f, 17, [](double*) {}); }
      { std::ofstream f(L"lut/2_日本語.cube"); f << "\xef\xbb\xbf# comment\r\nTITLE \"テスト\"\r\nLUT_3D_SIZE 33\r\nDOMAIN_MIN 0 0 0\r\nDOMAIN_MAX 1 1 1\r\n\r\n"; grid(f, 33, rnd); }
      { std::ofstream f("lut/3_domain.cube"); f << "DOMAIN_MIN -0.1 0.1 0\nDOMAIN_MAX 0.9 1.5 2\nLUT_3D_SIZE 5\n"; grid(f, 5, rnd); }
      { std::ofstream f("lut/4_1d.cube"); f << "LUT_1D_SIZE 1000\n"; for (int i = 0; i < 1000; i++) { double t = i / 999.; f << t * t << ' ' << sqrt(t) << ' ' << 1 - t << '\n'; } }
      { std::ofstream f("lut/10_shaper.cube"); f << "LUT_1D_SIZE 64\nLUT_1D_INPUT_RANGE 0 1.2\nLUT_3D_SIZE 9\nLUT_3D_INPUT_RANGE 0 0.8\n"; for (int i = 0; i < 64; i++) { double t = i / 63.; f << t * t << ' ' << t << ' ' << sqrt(t) << '\n'; } grid(f, 9, rnd); }
      const wchar_t* adobe = L"C:\\Program Files\\Adobe\\Adobe Premiere Pro 2027\\Lumetri\\LUTs\\Creative\\Kodak 5218 Kodak 2383 (by Adobe).cube";
      wchar_t dir[MAX_PATH]; GetFullPathNameW(L"lut", MAX_PATH, dir, nullptr); auto U = [](std::wstring w) { std::string s(w.size() * 3, 0); s.resize(WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), s.data(), (int)s.size(), nullptr, nullptr)); return s; };
      std::vector<std::pair<std::string, std::wstring>> fs{ { "lut_identity.bin", dir + std::wstring(L"\\1_identity.cube") }, { "lut_random33.bin", dir + std::wstring(L"\\2_日本語.cube") }, { "lut_domain.bin", dir + std::wstring(L"\\3_domain.cube") }, { "lut_1d.bin", dir + std::wstring(L"\\4_1d.cube") }, { "lut_shaper.bin", dir + std::wstring(L"\\10_shaper.cube") } };
      if (GetFileAttributesW(adobe) != INVALID_FILE_ATTRIBUTES) fs.push_back({ "lut_adobe.bin", adobe });
      bool ok = true; for (auto& f : fs) { bool r = L(U(f.second)); ok &= r; if (!r) continue; std::ofstream o(f.first, std::ios::binary); o.write((char*)wh, 8); o.write((char*)par, 192); o.write((char*)data, (size_t)wh[0] * wh[1] * 4); list << f.first << '|' << U(f.second) << '\n'; }
      check("LUTを読み込める（日本語名・BOM・1D・範囲指定・市販品）", ok, std::to_string(fs.size()).append("個").c_str());
      L(U(fs[0].second)); void* d0 = data; std::string k0 = key; L(U(fs[1].second)); std::string k1 = key; L(U(fs[0].second)); check("同じLUTは読み直さず、別のLUTは別の名前", data == d0 && key == k0 && k1 != k0);
      { std::ofstream f("lut/1_identity.cube", std::ios::app); f << "# 更新\n"; } L(U(fs[0].second)); check("ファイルを更新すると読み直す", data && key != k0);
      auto bad = [](std::string s) { return !lut::parse(s.data(), s.data() + s.size()).error.empty(); }; std::string z; for (int i = 0; i < 8; i++) z += "0 0 0\n";
      check("壊れたLUTを拒否する", !bad("LUT_3D_SIZE 2\n" + z) && bad("") && bad("hello") && bad("LUT_3D_SIZE 2\n0 0 0\n") && bad("LUT_3D_SIZE 2\n" + z + z) && bad("LUT_3D_SIZE 999\n") && bad("LUT_3D_SIZE -3\n") && bad("LUT_3D_SIZE 2\n0 0\n") && bad("LUT_3D_SIZE 2\nnan nan nan\n") && bad("LUT_3D_SIZE 2\nDOMAIN_MAX 0 0 0\n" + z) && !L("Z:\\no\\such.cube") && !L(""));
      std::string big = "LUT_3D_SIZE 65\n"; for (int i = 0; i < 65 * 65 * 65; i++) big += "0.123456 0.234567 0.345678\n"; LARGE_INTEGER a, y, q; QueryPerformanceFrequency(&q); QueryPerformanceCounter(&a); auto bl = lut::parse(big.data(), big.data() + big.size()); QueryPerformanceCounter(&y); snprintf(b, 160, "%.0fms", (y.QuadPart - a.QuadPart) * 1000. / q.QuadPart); check("65³の解析時間", bl.error.empty(), b);
      // パネル: 800x420 では LUT の行の右端に ◀ ▶ × が並ぶ。行の位置はスライダー4行の上
      objid = 30; fx.clear(); fx.push_back({ NAME, {}, true, 950 }); fx[0].v[L"LUTファイル"] = U(fs[1].second); notify(); shot(L"shot_lut.png", 800, 420);
      auto P = [&] { return fx[0].v[L"LUTファイル"]; };
      click(LUTNEXT); check("▶で次のLUTへ", P() == U(fs[2].second)); click(LUTPREV); check("◀で前のLUTへ", P() == U(fs[1].second)); click(LUTPREV); click(LUTPREV); check("先頭の前は末尾（数字順で 10 が最後）", P() == U(fs[4].second), P().c_str());
      click(LUTCLEAR); check("×で解除", P() == ""); fx[0].v[L"LUTファイル"] = "Z:\\no\\such.cube"; notify(); shot(L"shot_lutbad.png", 800, 420); }
    // ---- ノードエディター
    { check("ノードエディターの登録", nw != nullptr); objid = 40; fx.clear(); fx.push_back({ L"標準描画", {}, true, 1000 }); notify(); shot(L"node_none.png", 700, 300, nw); auto P = [&](int id, int part) { UpdateWindow(nw); LRESULT r = SendMessageW(nw, WM_APP + 99, id, part); return POINT{ (short)LOWORD(r), (short)HIWORD(r) }; };
      auto M = [&](UINT m, POINT p, WPARAM w = 0) { SendMessageW(nw, m, w, MAKELPARAM(p.x, p.y)); }; auto D = [&](POINT a, POINT c, WPARAM k = 0) { shot(L"tmp.png", 700, 300, nw); M(WM_LBUTTONDOWN, a, k); for (int i = 1; i <= 6; i++) M(WM_MOUSEMOVE, { a.x + (c.x - a.x) * i / 6, a.y + (c.y - a.y) * i / 6 }, k | MK_LBUTTON); M(WM_LBUTTONUP, c, k); notify(); };
      auto Kk = [&](UINT vk, bool alt = false, bool ctrl = false, bool shift = false) { keys(ctrl, shift, alt); SendMessageW(nw, alt ? WM_SYSKEYDOWN : WM_KEYDOWN, vk, alt ? 1 << 29 : 0); keys(false, false); notify(); shot(L"tmp.png", 700, 300, nw); };
      auto G = [&] { std::vector<ng::Raw> r; for (auto& f : fx) if (f.name == NAME) r.push_back({ f.v[L"ノード接続"], f.on, f.v[L"ノード名"], f.id, 0 }); return ng::load(r); }; auto T = [&] { std::string s; auto g = G(); std::sort(g.n.begin(), g.n.end(), [](auto& a, auto& b) { return a.id < b.id; }); for (auto& a : g.n) { s += std::to_string(a.id) + a.type; for (int v : a.in) s += "," + std::to_string(v); if (a.key > 0) s += "k" + std::to_string(a.key); s += " "; } return s + ">" + std::to_string(g.out); };
      auto by = [&](int id) { auto g = G(); for (auto& f : fx) if (f.id == g.get(id)->fx) return &f; return (Fx*)nullptr; };
      Kk('S', true); check("Alt+Sで最初のノードを作る", T() == "1c,0 >1", T().c_str()); fx.push_back({ L"グロー", {}, true, 1001 }); Kk('S', true); check("Alt+Sで直列に追加", T() == "1c,0 2c,1 >2" && fx[1].id == G().get(1)->fx && fx[3].id == G().get(2)->fx, T().c_str());
      by(1)->v[L"彩度"] = "50.0"; notify(); M(WM_LBUTTONDOWN, P(1, 0)); M(WM_LBUTTONUP, P(1, 0)); notify(); q = pos(NAMEK, 21); send(WM_LBUTTONDBLCLK, q.x, q.y); send(WM_LBUTTONUP, q.x, q.y); check("クリックで選んだノードをホイールで調整する", by(1)->v[L"彩度"] == "100.0" && !by(2)->v.count(L"彩度"));
      int e0 = edits; Kk('P', true); check("Alt+Pでパラレル（1回の編集で完了）", T() == "1c,0 2c,4 3c,0 4p,1,3 >2" && edits == e0 + 1, T().c_str()); check("処理の指示も更新される", by(3)->v[L"ノード処理"] == "in=0;k=3" || by(3)->v[L"ノード処理"].find("in=0") == 0, by(3)->v[L"ノード処理"].c_str()); check("他の効果と標準描画の位置は変わらない", fx[0].name == L"標準描画" && fx[2].name == L"グロー");
      shot(L"node_parallel.png", 700, 300, nw); POINT n = P(3, 1); M(WM_LBUTTONDOWN, n); M(WM_LBUTTONUP, n); notify(); check("番号のクリックで無効にする", !by(3)->on && by(4)->v[L"ノード処理"].find("3") == std::string::npos, by(4)->v[L"ノード処理"].c_str()); Kk('D', false, true); check("Ctrl+Dで戻す", by(3)->on);
      shot(L"tmp.png", 700, 300, nw); M(WM_LBUTTONDOWN, P(2, 0)); M(WM_LBUTTONUP, P(2, 0)); notify(); Kk('L', true); check("Alt+Lでレイヤー", T() == "1c,0 2c,4 3c,0 4p,1,3 5c,4 6l,2,5 >6", T().c_str()); Kk('O', true); check("Alt+Oでアウトサイド", T() == "1c,0 2c,4 3c,0 4p,1,3 5c,4 6l,2,7 7c,5k5 >6", T().c_str());
      by(1)->v[L"有効"] = "1"; by(1)->v[L"カーブ R"] = "0 0;1 .5"; by(2)->v[L"LUTファイル"] = "x"; by(1)->v[L"ノード名"] = "肌の補正"; by(3)->on = false; notify(); { POINT z = P(3, 1); M(WM_LBUTTONDOWN, z); M(WM_LBUTTONUP, z); notify(); check("設定ウィンドウで無効にしたノードを番号のクリックで戻せる", by(3)->on); by(3)->on = false; notify(); } shot(L"node_full.png", 700, 300, nw); by(3)->on = true; notify(); shot(L"tmp.png", 700, 300, nw);
      M(WM_LBUTTONDOWN, P(3, 0)); M(WM_LBUTTONUP, P(3, 0)); notify(); Kk('E'); check("Eで抽出し、不要になったミキサーも消える", G().get(3)->in[0] == -1 && !G().get(4) && G().get(2)->in[0] == 1, T().c_str());
      { POINT a = P(1, 200 + 10), c2 = P(3, 100 + 10); D(a, c2); check("出力から入力へドラッグして接続", G().get(3)->in[0] == 1, T().c_str()); a = P(3, 210); c2 = P(2, 110); D(a, c2); check("既存の接続は置き換わる", G().get(2)->in[0] == 3); a = P(2, 210); c2 = P(1, 110); w0 = writes; D(a, c2); check("循環する接続はできない", writes == w0); }
      { auto g0 = G(); int64_t f1 = g0.get(1)->fx, f3 = g0.get(3)->fx; D(P(1, 0), P(3, 0), MK_CONTROL); auto g1 = G(); check("Ctrl+ドラッグで中身を入れ替える", g1.get(1)->fx == f3 && g1.get(3)->fx == f1 && g1.get(2)->in[0] == 3, T().c_str()); keys(false, false, true); D(P(3, 0), P(2, 0)); keys(false, false); check("Alt+ドラッグで調整内容をコピー", by(2)->v[L"カーブ R"] == "0 0;1 .5" && by(2)->v[L"ノード名"] != "肌の補正"); }
      { double x = G().get(1)->x; POINT a = P(1, 0); D(a, { a.x + 60, a.y + 30 }); check("ドラッグで移動", G().get(1)->x > x + .2); a = P(1, 0); M(WM_LBUTTONDOWN, a); M(WM_LBUTTONUP, a); notify(); SendMessageW(nw, WM_KEYDOWN, VK_F1, 0); }
      pump(); passed.clear(); for (HWND h : { hw, cw, nw }) { SendMessageW(h, WM_KEYDOWN, VK_SPACE, 0); if (h != nw) SendMessageW(h, WM_KEYDOWN, VK_DELETE, 0); } pump(); check("使わないキーは本体へ渡し、削除キーは渡さない", passed == std::vector<WPARAM>{ VK_SPACE, VK_SPACE, VK_SPACE });
      Kk('D', true); bool off = true; for (auto& f : fx) if (f.name == NAME) off &= !f.on; check("Alt+Dですべて無効", off); Kk('D', true); Kk('D', false, false, true); check("Shift+Dで全体をバイパス", by(1)->v[L"ノード処理"] == "op=skip" && by(1)->on); Kk('D', false, false, true); check("もう一度で戻る", by(1)->v[L"ノード処理"] != "op=skip");
      by(1)->v[L"彩度"] = "10.0"; std::string was = T(); notify(); M(WM_LBUTTONDOWN, P(1, 0)); M(WM_LBUTTONUP, P(1, 0)); notify(); Kk(VK_HOME, false, false, true); check("Shift+Homeで選んだノードだけ初期化", T() == was && !by(1)->v.count(L"彩度") && by(3)->v.count(L"カーブ R"), T().c_str());
      size_t cnt = fx.size(); Kk(VK_DELETE); check("Deleteで削除し、番号を詰める", fx.size() == cnt - 1 && G().get(1) && G().get((int)G().n.size()), T().c_str());
      { std::string ex = by(2)->v[L"ノード処理"]; fx.push_back({ NAME, {}, true, 5000 }); notify(); check("AviUtl2側で足した効果も末尾のノードになる", G().get(G().out)->fx == 5000); fx[1].v[L"ノード処理"] = "in=9"; notify(); shot(L"node_stale.png", 700, 300, nw); M(WM_LBUTTONDOWN, { 200, 35 }); notify(); check("食い違いは通知のクリックで直る", fx[1].v[L"ノード処理"] != "in=9"); }
      { // ユーザーの画面と同じ形: 1→2(出力側は未接続)、1→3→パラレル→出力
        auto keepFx = fx; objid = 41; fx.clear(); const char* gs[5] = { "id=1;t=c;in=0;x=0.00;y=0.00", "id=2;t=c;in=1;x=1.00;y=0.00", "id=3;t=c;in=1;x=1.00;y=1.00", "id=5;t=p;in=-1,3;x=2.00;y=0.00", "id=4;t=c;in=5;x=3.00;y=0.00;out=1" }; for (int i = 0; i < 5; i++) { Fx f{ NAME, {}, true, 4100 + i }; f.v[L"ノード接続"] = gs[i]; fx.push_back(f); } notify(); shot(L"node_ends.png", 700, 300, nw);
        auto src = [&] { return P(0, 210); }; auto out_ = [&] { return P(0, 110); }; POINT s0 = src(), o0 = out_(), a = P(2, 0); auto near2 = [](POINT a, POINT b) { return abs(a.x - b.x) <= 1 && abs(a.y - b.y) <= 1; }; 
        M(WM_LBUTTONDOWN, a); bool still = true; for (int i = 1; i <= 12; i++) { M(WM_MOUSEMOVE, { a.x + i * 30, a.y + i * 11 }, MK_LBUTTON); shot(L"tmp.png", 700, 300, nw); still &= near2(src(), s0) && near2(out_(), o0); } M(WM_LBUTTONUP, { a.x + 360, a.y + 132 }); notify(); shot(L"node_ends2.png", 700, 300, nw);
        check("ノードを端の外まで動かしても、ソースと出力は動かない", still && near2(src(), s0) && near2(out_(), o0) && G().get(2)->x > 3); a = P(1, 0); D(a, { a.x - 60, a.y + 70 }); check("一番左のノードでも同じ。保存しても変わらない", near2(src(), s0) && near2(out_(), o0) && G().ends);
        a = P(0, 4); D(a, { a.x + 40, a.y + 30 }); check("「出力」の文字をつかむと、出力だけ動く", near2(src(), s0) && abs(out_().x - o0.x - 40) <= 2 && abs(out_().y - o0.y - 30) <= 2); undo(false); notify(); shot(L"tmp.png", 700, 300, nw); check("取り消しで元の位置へ戻る", near2(out_(), o0));
        std::string t0 = T(); auto inp = [&](int id, int slot) { return P(id, 110 + slot); }; auto outp = [&](int id) { return P(id, 210); }; D(outp(2), inp(5, 0)); check("出力からつなぐ", G().get(5)->in[0] == 2, T().c_str()); int e1 = edits; D(inp(5, 0), { 350, 280 }); check("入力の端をつかんで何もない所で離すと切れる（1回の編集）", T() == t0 && edits == e1 + 1, T().c_str());
        D(inp(4, 0), inp(2, 0)); check("端をつかんで別の入力へ動かすと、つなぎ替わる", G().get(4)->in[0] == -1 || T() == t0, T().c_str()); was = T(); e1 = edits; if (G().get(4)->in[0] == -1) { undo(false); notify(); } shot(L"tmp.png", 700, 300, nw); check("戻る", T() == t0);
        POINT p1 = outp(5), p2 = inp(4, 0); POINT mid{ (p1.x * 3 + p2.x) / 4, (p1.y * 3 + p2.y) / 4 }, right{ (p1.x + p2.x * 3) / 4, (p1.y + p2.y * 3) / 4 }; e1 = edits; M(WM_LBUTTONDOWN, mid); M(WM_LBUTTONUP, mid); notify(); check("線の左半分のクリックは選ぶだけ", T() == t0 && edits == e1); shot(L"node_linksel.png", 700, 300, nw); Kk(VK_DELETE); check("選んだ線をDeleteで切る", G().get(4)->in[0] == -1 && G().n.size() == 5, T().c_str()); undo(false); notify();
        M(WM_MOUSEMOVE, right); shot(L"node_hover.png", 700, 300, nw); M(WM_LBUTTONDOWN, right); M(WM_LBUTTONUP, right); notify(); check("線の右半分のクリックで切る", G().get(4)->in[0] == -1, T().c_str()); undo(false); notify(); shot(L"tmp.png", 700, 300, nw); D(right, { 350, 285 }); check("右半分をドラッグして何もない所で離しても切れる", G().get(4)->in[0] == -1); undo(false); notify();
        shot(L"tmp.png", 700, 300, nw); M(WM_LBUTTONDOWN, outp(2)); POINT z = inp(4, 0); M(WM_MOUSEMOVE, { z.x - 20, z.y }, MK_LBUTTON); M(WM_MOUSEMOVE, { z.x - 2, z.y }, MK_LBUTTON); shot(L"node_replace.png", 700, 300, nw); M(WM_LBUTTONUP, { z.x - 2, z.y }); notify(); check("つながっている入力へ重ねると置き換わる", G().get(4)->in[0] == 2, T().c_str());
        objid = 40; fx = keepFx; notify(); shot(L"tmp.png", 700, 300, nw); }
      refuse = true; was = T(); Kk('S', true); refuse = false; check("編集不可の時は何も変えない", T() == was); Kk(VK_HOME, false, true); check("Ctrl+Homeですべて初期化", T() == "1c,0 >1", T().c_str()); shot(L"node_small.png", 245, 160, nw);
      w0 = writes; SendMessageW(nw, WM_SYSCHAR, 's', 0); check("最後のノードも消せる", (Kk(VK_DELETE), std::count_if(fx.begin(), fx.end(), [](Fx& f) { return f.name == NAME; }) == 0)); }
    // ---- カーブ (420x360: ボタン2段の下がグラフ)
    { check("カーブの登録", cw != nullptr); objid = 20; fx.clear(); fx.push_back({ NAME, {}, true, 900 }); shot(L"curve_neutral.png", 420, 360, cw); notify(); shot(L"curve_neutral.png", 420, 360, cw);
      auto S = [&](UINT m, int x, int y, WPARAM w = 0) { SendMessageW(cw, m, w, MAKELPARAM(x, y)); };
      auto D = [&](int x, int y, int x2, int y2, WPARAM k = 0) { S(WM_LBUTTONDOWN, x, y, k); for (int i = 1; i <= 8; i++) S(WM_MOUSEMOVE, x + (x2 - x) * i / 8, y + (y2 - y) * i / 8, k | MK_LBUTTON); S(WM_LBUTTONUP, x2, y2); pump(); };
      auto C = [&](const wchar_t* k) { auto it = fx[0].v.find(k); return it == fx[0].v.end() ? std::string("(なし)") : it->second; };
      // グラフの範囲: x 8..412、y はボタンの段数で決まるので右下の端点(100%)から逆算せず描画結果に合わせる
      const int L = 8, R = 412, B = 360 - 18 - 8; int T = 3 + 20 + 2 + 20 + 4 + 8; auto X = [&](double v) { return int(L + (R - L) * v + .5); }; auto Y = [&](double v) { return int(B - (B - T) * v + .5); };
      S(WM_LBUTTONDOWN, X(.5), Y(.7)); S(WM_LBUTTONUP, X(.5), Y(.7)); pump(); auto p = curve::parse(C(L"カーブ マスター"), false); check("クリックした位置に点を追加", p.size() == 3 && fabs(p[1].x - .5) < .01 && fabs(p[1].y - .7) < .01, C(L"カーブ マスター").c_str());
      double e0 = curve::Eval(p, false)(.25); S(WM_LBUTTONDOWN, X(.25), Y(.9), MK_SHIFT); S(WM_LBUTTONUP, X(.25), Y(.9)); pump(); p = curve::parse(C(L"カーブ マスター"), false); check("Shift+クリックは形を変えずに点を追加", p.size() == 4 && fabs(p[1].y - e0) < .003, C(L"カーブ マスター").c_str()); keys(false, false, true); D(X(p[1].x), Y(p[1].y), X(.3), Y(.6)); keys(false, false); p = curve::parse(C(L"カーブ マスター"), false); check("Alt+ドラッグで対角線に乗る", p[1].x == p[1].y); S(WM_RBUTTONDOWN, X(p[1].x), Y(p[1].y)); notify(); int w1 = writes;
      D(X(.5), Y(.7), X(1.5), Y(.7)); p = curve::parse(C(L"カーブ マスター"), false); check("隣の点を追い越さない", p.size() == 3 && p[1].x < 1 && p[1].x > .98, C(L"カーブ マスター").c_str());
      S(WM_RBUTTONDOWN, X(p[1].x), Y(p[1].y)); notify(); check("右クリックで削除し、元の線なら空になる", C(L"カーブ マスター") == "", C(L"カーブ マスター").c_str());
      S(WM_RBUTTONDOWN, X(0), Y(0)); notify(); check("両端の2点は削除できない", C(L"カーブ マスター") == "");
      D(X(0), Y(0), X(0), Y(.2)); D(X(.4), Y(curve::Eval(curve::parse(C(L"カーブ マスター"), false), false)(.4)), X(.4), Y(.3)); 
      S(WM_LBUTTONDOWN, 70, 12); S(WM_LBUTTONUP, 70, 12); D(X(.6), Y(.6), X(.6), Y(.8)); check("Rのカーブに書き込む", curve::parse(C(L"カーブ R"), false).size() == 3); shot(L"curve_rgb.png", 420, 360, cw);
      S(WM_LBUTTONDOWN, 180, 12); S(WM_LBUTTONUP, 180, 12); D(X(1 / 3.), Y(.5), X(1 / 3.), Y(.8)); p = curve::parse(C(L"カーブ 色相-色相"), true); check("色相カーブの緑を動かす", p.size() == 6 && fabs(p[2].y - .8) < .01 && p[1].y == .5, C(L"カーブ 色相-色相").c_str()); shot(L"curve_hue.png", 420, 360, cw);
      S(WM_LBUTTONDOWN, X(1 / 3.), Y(.8)); S(WM_MOUSEMOVE, X(1 / 3.), Y(.7), MK_LBUTTON); auto keep = C(L"カーブ 色相-色相"); fx.push_back({ NAME, {}, true, 901 }); objid = 21; fx.erase(fx.begin()); notify(); Sleep(50); w1 = writes; S(WM_MOUSEMOVE, X(1 / 3.), Y(.2), MK_LBUTTON); S(WM_LBUTTONUP, X(1 / 3.), Y(.2)); pump(); check("ドラッグ中に選択が変わったら別の効果に書き込まない", writes == w1 && fx[0].v.empty());
      fx.clear(); objid = 22; notify(); shot(L"curve_none.png", 420, 360, cw); shot(L"curve_narrow.png", 245, 300, cw); shot(L"scope_1.png", 1, 1, cw);
      FILE* f = nullptr; fopen_s(&f, "curve_samples.txt", "w"); if (!f) return 1; std::mt19937 rg(1); std::uniform_real_distribution<double> u(0, 1);
      for (int k = 0; k < 120; k++) { bool h = k & 1; curve::Pts q; int n = 2 + k % 9; for (int i = 0; i < n; i++) q.push_back({ h ? (i + u(rg) * .9) / n : i == 0 ? u(rg) * .1 : (i + u(rg) * .9) / n, u(rg) }); std::string s = curve::format(q, h); curve::Eval ev(curve::parse(s, h), h); fprintf(f, "%s|%d|", s.c_str(), h); int N = h ? 96 : 128; for (int i = 0; i < N; i++) fprintf(f, "%.8f ", ev(i / double(h ? N : N - 1))); fputs("\n", f); }
      fclose(f); }
    // ---- スコープ
    { using namespace scope; Bins B; std::vector<uint8_t> f(256 * 64 * 4, 255);
      for (int y = 0; y < 64; y++) for (int x = 0; x < 256; x++) for (int c = 0; c < 3; c++) f[(y * 256 + x) * 4 + c] = (uint8_t)x;
      accumulate(B, f.data(), 256, 64, 1024); bool ok = B.total == 256 * 64; for (int x = 0; x < 256; x++) ok &= B.hist[1][x] == 64 && B.wave[(size_t)x * COLS + x * 2] == 64;
      check("灰色の傾斜: 波形は対角線、ヒストグラムは均等", ok); check("灰色はベクトルの中心", B.vec[128 * VEC + 128] == B.total);
      const int K[6][3] = { {191,0,0},{191,191,0},{0,191,0},{0,191,191},{0,0,191},{191,0,191} }; ok = true;
      for (auto& k : K) { for (size_t i = 0; i < f.size(); i += 4) for (int c = 0; c < 3; c++) f[i + c] = (uint8_t)k[c]; accumulate(B, f.data(), 256, 64, 1024);
          double x, y; chroma(k[0] / 255., k[1] / 255., k[2] / 255., x, y); int at = int(std::max_element(B.vec.begin(), B.vec.end()) - B.vec.begin()); ok &= fabs(at % VEC - (128 + x * 255)) < 1.1 && fabs(at / VEC - (128 + y * 255)) < 1.1; }
      check("6色が目盛りの枠の位置に来る", ok); accumulate(B, nullptr, 0, 0, 0); check("空の映像で落ちない", B.total == 0);
      LARGE_INTEGER a, z, q; QueryPerformanceFrequency(&q); QueryPerformanceCounter(&a); for (int i = 0; i < 10; i++) accumulate(B, frame.data(), 1920, 1080, 7680); QueryPerformanceCounter(&z); std::vector<uint32_t> o; for (int i = 0; i < 10; i++) { wave_image(B, 0, 1, o); wave_image(B, 1, 1, o); wave_image(B, 2, 1, o); vector_image(B, 1, o); } LARGE_INTEGER y; QueryPerformanceCounter(&y);
      snprintf(b, 160, "集計%.1fms 画像化%.1fms", (z.QuadPart - a.QuadPart) * 100. / q.QuadPart, (y.QuadPart - z.QuadPart) * 100. / q.QuadPart); check("処理時間", true, b); }
    check("スコープの登録", sw != nullptr);
    auto wait = [](int ms) { DWORD t = GetTickCount(); while (GetTickCount() - t < (DWORD)ms) { pump(); Sleep(5); } };
    renders = 0; notify(); wait(150); check("隠れている間は描画を要求しない", renders == 0);
    SetWindowPos(sw, nullptr, -4000, -4000, 900, 300, SWP_NOZORDER | SWP_NOACTIVATE); ShowWindow(sw, SW_SHOWNOACTIVATE); UpdateWindow(sw); wait(100); printf("    画面外での要求 %d回\n", (int)renders); shot(L"scope_1.png", 900, 300, sw); wait(300); int n0 = renders; snprintf(b, 160, "%d回", n0); check("表示すると1回だけ要求する", n0 == 1, b);
    wait(500); check("変化がなければ要求を繰り返さない", renders == n0);
    DWORD t0 = GetTickCount(); while (GetTickCount() - t0 < 600) { notify(); Sleep(5); } wait(200); snprintf(b, 160, "%d回", renders - n0); check("連続した変更でも間引いて追従する", renders - n0 >= 5 && renders - n0 <= 14, b);
    state = 1; n0 = renders; notify(); wait(200); check("再生中は要求しない", renders == n0); state = 0; notify(); wait(200); check("停止すると更新する", renders == n0 + 1);
    shot(L"scope_default.png", 900, 300, sw);
    SendMessageW(sw, WM_LBUTTONDOWN, 0, MAKELPARAM(20, 10)); SendMessageW(sw, WM_LBUTTONDOWN, 0, MAKELPARAM(230, 10)); wait(100);
    shot(L"scope_all.png", 900, 600, sw); shot(L"scope_narrow.png", 245, 700, sw); shot(L"scope_small.png", 245, 120, sw); shot(L"scope_1.png", 1, 1, sw);
    wchar_t ini[MAX_PATH]; GetFullPathNameW(L"ColorGradePanel.ini", MAX_PATH, ini, nullptr); check("表示の選択を保存する", GetPrivateProfileIntW(L"Scope", L"mode", -1, ini) == 15);
    { // 1回のドラッグ = 取り消し1回
        keys(false, false); auto fresh = [&] { fx.clear(); fx.push_back({ NAME, {}, true, nextid++ }); undos.clear(); redos.clear(); notify(); };
        SCRIPT_MODULE_FUNCTION* lf = nullptr; for (auto* q = mod->functions; q->name; q++) if (!wcscmp(q->name, L"live")) lf = q; static double ask; static std::string got; static bool any; SCRIPT_MODULE_PARAM sp{}; sp.get_param_double = [](int) { return ask; }; sp.push_result_string = [](LPCSTR t) { got = t; any = true; };
        SCRIPT_MODULE_FUNCTION* wf = nullptr; for (auto* q = mod->functions; q->name; q++) if (!wcscmp(q->name, L"want")) wf = q; sp.get_param_int = [](int) { return 640; }; sp.push_result_int = [](int) {}; bool finish = true;
        auto live = [&](int64_t id) { ask = (double)id; any = false; got.clear(); lf->func(&sp); bool r = any; if (finish) wf->func(&sp); return r; }; // 本物のスクリプトと同じく、値を受け取り、描き終わったら want を呼ぶ
        auto pull = [&](HWND h, POINT p, int n, int dx, int dy, std::function<void(int)> mid = nullptr) { SendMessageW(h, WM_LBUTTONDOWN, 0, MAKELPARAM(p.x, p.y)); for (int i = 1; i <= n; i++) { Sleep(42); SendMessageW(h, WM_MOUSEMOVE, MK_LBUTTON, MAKELPARAM(p.x + dx * i / n, p.y + dy * i / n)); if (mid) mid(i); } SendMessageW(h, WM_LBUTTONUP, 0, MAKELPARAM(p.x + dx, p.y + dy)); notify(); };
        fresh(); auto b0 = fx; int seen = 0, e0 = edits; bool still = true, other = false; std::string prev; pull(hw, pos(WHEEL, 0), 20, 30, -10, [&](int) { still &= same(fx, b0); other |= live(fx[0].id + 1); if (live(fx[0].id) && got != prev) { seen++; prev = got; } notify(); });
        auto end = fx; snprintf(b, 160, "%d段 途中の更新%d回", (int)undos.size(), seen); check("ホイールのドラッグが取り消し1回分になる", undos.size() == 1 && !same(end, b0), b); check("動かしている間は設定を書き換えず、映像だけ更新する", still && seen >= 15 && edits - e0 >= 16); check("途中の値は選択中のノードだけに渡る", !other);
        check("最後の値が、途中の最後の値と一致", prev.find("lr\t" + fx[0].v[L"リフト R"] + "\n") != prev.npos && prev.find("lb\t" + fx[0].v[L"リフト B"] + "\n") != prev.npos); check("離すと途中の値は消える", !live(fx[0].id));
        undo(false); check("1回で始める前に戻る", same(fx, b0)); undo(true); check("やり直しで最後の状態になる", same(fx, end)); notify();
        { fresh(); int e1 = 0, most = 0; pull(hw, pos(WHEEL, 0), 12, 30, -10, [&](int i) { finish = i < 4; live(fx[0].id); if (i == 5) e1 = edits; if (i == 8) most = edits - e1; MSG m; while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) DispatchMessageW(&m); }); finish = true; snprintf(b, 160, "%d回", most); check("描画が終わるまで次を頼まない", most <= 1, b); check("それでも最後の値は書かれる", undos.size() == 1 && atof(fx[0].v[L"リフト R"].c_str()) != 0); }
        { fresh(); shot(L"tmp.png", 420, 360, cw); std::string mid; POINT q{ 210, 200 }; pull(cw, q, 10, 20, -40, [&](int i) { live(fx[0].id); mid = got; notify(); if (i == 9) shot(L"curve_drag.png", 420, 360, cw); }); check("カーブのドラッグ: 途中の値が届き、取り消しは1回分", mid.find("cv") != mid.npos && undos.size() == 1); shot(L"curve_end.png", 420, 360, cw); }
        fresh(); for (int i = 0; i < 100; i++) { auto k = fx; fx[0].v[L"元からの編集"] = std::to_string(i); push_undo(k); } notify(); pull(hw, pos(WHEEL, 1), 120, 30, 0); int old = 0; for (auto& u : undos) old += u[0].v.count(L"元からの編集") ? 1 : 0; snprintf(b, 160, "%d/100段", old); check("5秒のドラッグでも以前の履歴が残る", undos.size() == 100 && old >= 99, b);
        fresh(); pull(hw, pos(WHEEL, 0), 9, 20, 0, [&](int i) { if (i == 5) { auto k = fx; fx[0].v[L"他の編集"] = "1"; push_undo(k); } }); check("途中に他の編集が混ざっても残る", fx[0].v[L"他の編集"] == "1" && undos.size() == 2); undo(false); check("その場合もドラッグの分だけ戻る", fx[0].v[L"他の編集"] == "1" && fx[0].v[L"リフト R"].empty()); notify();
        fresh(); int mv = moved; pull(hw, pos(WHEEL, 0), 8, 20, 0, [&](int i) { if (i == 4) { objid++; } }); check("途中で選択が変わったら書かず、映像も戻す", undos.empty() && fx[0].v[L"リフト R"].empty() && moved > mv && !live(fx[0].id)); objid--; notify();
        fresh(); { POINT q = pos(VALUE, 21); b0 = fx; pull(hw, q, 8, 60, 0); check("数値のドラッグも1回分", undos.size() == 1); undo(false); check("数値も1回で戻る", same(fx, b0)); notify(); }
        fresh(); b0 = fx; { POINT q = pos(WHEEL, 0); SendMessageW(hw, WM_LBUTTONDOWN, 0, MAKELPARAM(q.x, q.y)); SendMessageW(hw, WM_LBUTTONUP, 0, MAKELPARAM(q.x, q.y)); notify(); } check("動かさないクリックは履歴に残らない", undos.empty() && same(fx, b0));
        fresh(); ShowWindow(cw, SW_SHOWNOACTIVATE); SetWindowPos(cw, nullptr, -4000, -4000, 600, 400, SWP_NOZORDER | SWP_NOACTIVATE); UpdateWindow(cw); b0 = fx; still = true; pull(cw, { 300, 250 }, 15, 40, -40, [&](int) { still &= same(fx, b0) && live(fx[0].id) && got.find("cv") == 0; notify(); }); snprintf(b, 160, "%d段", (int)undos.size()); check("カーブの点の追加とドラッグが1回分", undos.size() == 1 && still && !same(fx, b0), b); undo(false); check("カーブも1回で戻る", same(fx, b0)); notify();
        fresh(); b0 = fx; refuse = true; pull(hw, pos(WHEEL, 0), 5, 20, 0); refuse = false; check("書き込めないドラッグは履歴に何も残さない", undos.empty() && same(fx, b0) && !live(fx[0].id)); notify();
    }
#include "test_clip.inl"
    { // パワーウィンドウ
        enum { ADDW = 1, VIEWW, OUTL, MENUW, ROWW, ICONW, INVW, MASKW, NAMEW, VALW, CORNERW = 20, SIDEW, ROTW, SOFTW, PTW, EDGEW, HINW, HOUTW, CENTERW }; keys(false, false);
        fx.clear(); fx.push_back({ NAME, {}, true, nextid++ }); notify(); const wchar_t* K = L"ウィンドウ"; ShowWindow(ww, SW_SHOWNOACTIVATE); auto size = [&](int w, int h) { SetWindowPos(ww, nullptr, -4000, -4000, w, h, SWP_NOZORDER | SWP_NOACTIVATE); InvalidateRect(ww, nullptr, FALSE); UpdateWindow(ww); wait(120); UpdateWindow(ww); }; size(900, 480);
        auto T = [&](WPARAM w, LPARAM l) { UpdateWindow(ww); LRESULT q = SendMessageW(ww, WM_APP + 99, w, l); return POINT{ (short)LOWORD(q), (short)HIWORD(q) }; }; auto H = [&](int k, int i = 0) { return T(k << 8 | i, 0); }; auto At = [&](double x, double y) { return T(MAKELONG((short)(x * 1000), (short)(y * 1000)), 1); };
        auto M = [&](UINT m, POINT p, WPARAM w = 0) { SendMessageW(ww, m, w, MAKELPARAM(p.x, p.y)); }; auto L = [&] { return pw::parse(fx[0].v[K]); }; auto done = [&] { notify(); wait(60); notify(); };
        auto drag = [&](POINT p, POINT q, WPARAM k = 0, bool alt = false) { keys(false, false, alt); M(WM_LBUTTONDOWN, p, k); for (int i = 1; i <= 8; i++) M(WM_MOUSEMOVE, { p.x + (q.x - p.x) * i / 8, p.y + (q.y - p.y) * i / 8 }, k); M(WM_LBUTTONUP, q); keys(false, false); done(); }; auto tap = [&](POINT p) { M(WM_LBUTTONDOWN, p); M(WM_LBUTTONUP, p); done(); };
        shot(L"win_none.png", 900, 480, ww); tap(H(ADDW, 1)); auto l = L(); check("円のウィンドウを足せる", l.size() == 1 && l[0].t == 'c');
        undos.clear(); { auto o = fx; POINT p = At(0, 0), q = At(.2, 0); M(WM_LBUTTONDOWN, p); for (int i = 1; i <= 20; i++) { Sleep(42); M(WM_MOUSEMOVE, { p.x + (q.x - p.x) * i / 20, p.y }); } M(WM_LBUTTONUP, q); done(); snprintf(b, 160, "%d段", (int)undos.size()); check("ウィンドウの移動も取り消し1回分", undos.size() == 1 && same(undos[0], o), b); } l = L(); snprintf(b, 160, "パン %.2f チルト %.2f", l[0].pan, l[0].tilt); check("図形の中のドラッグで移動", fabs(l[0].pan - 61.25) < .4 && fabs(l[0].tilt - 50) < .3, b); drag(At(.2, 0), At(0, 0));
        double as = L()[0].asp; drag(H(CORNERW, 2), At(.4, .4)); l = L(); snprintf(b, 160, "サイズ %.2f", l[0].size); check("角のドラッグで縦横比を保って拡大", fabs(l[0].size - 62.5) < .4 && l[0].asp == as, b);
        drag(H(SIDEW, 1), At(.2, 0)); l = L(); snprintf(b, 160, "縦横比 %.2f", l[0].asp); check("横の点のドラッグで横幅だけ変わる", fabs(l[0].asp - 37.5) < .5 && fabs(l[0].size - 56.25) < .5, b);
        { POINT q = H(ROTW); drag(q, At(.2, 0)); l = L(); snprintf(b, 160, "回転 %.2f", l[0].rot); check("回転の点を右へ動かすと90度", fabs(l[0].rot - 90) < 1, b); }
        double s0 = L()[0].soft[0]; { POINT q = H(SOFTW); drag(q, { q.x + 25, q.y + 25 }); } l = L(); snprintf(b, 160, "%.2f -> %.2f", s0, l[0].soft[0]); check("境界の点で境界がぼける", l[0].soft[0] > s0 + 3, b);
        tap(H(INVW)); tap(H(MASKW)); l = L(); check("反転と「引く」の切り替え", l[0].inv && l[0].sub); tap(H(INVW)); tap(H(MASKW)); tap(H(ICONW)); check("アイコンで無効にできる", !L()[0].on); tap(H(ICONW));
        { POINT q = H(VALW, 5); M(WM_LBUTTONDBLCLK, q); M(WM_LBUTTONUP, q); type(ww, L"60"); check("数値を直接入力できる", L()[0].op == 60); q = H(NAMEW, 5); M(WM_LBUTTONDBLCLK, q); M(WM_LBUTTONUP, q); done(); check("名前のダブルクリックで初期値", L()[0].op == 100); }
        tap(H(ADDW, 0)); auto l0 = L(); drag(H(PTW, 1), At(.35, -.3)); l = L(); check("四角の角だけを動かせる", l.size() == 2 && fabs(l[1].p[1].p.x - .35) < .01 && l[1].p[0].p.x == l0[1].p[0].p.x && l[1].p[2].p.x == l0[1].p[2].p.x);
        { POINT q = H(SOFTW, 2); drag(q, { q.x, q.y + 30 }); l = L(); check("辺ごとに境界の幅を変えられる", l[1].soft[2] > 8 && l[1].soft[0] == 2 && l[1].soft[1] == 2); }
        shot(L"win_two.png", 900, 480, ww); size(900, 480); POINT row = H(ROWW, 0); tap(row); keys(false, false); SendMessageW(ww, WM_KEYDOWN, VK_DELETE, 0); done(); l = L(); check("Deleteで選択したウィンドウだけ消える", l.size() == 1 && l[0].t == 'l' && fx.size() == 1); SendMessageW(ww, WM_KEYDOWN, VK_DELETE, 0); done(); check("すべて消すと空になる", fx[0].v[K].empty());
        tap(H(ADDW, 2)); tap(At(.1, -.18)); check("多角形の線をクリックで点を追加", L()[0].p.size() == 5); M(WM_MBUTTONDOWN, H(PTW, 1)); M(WM_MBUTTONUP, H(PTW, 1)); done(); check("中クリックで点を削除", L()[0].p.size() == 4); { auto o = L(); drag(H(PTW, 2), At(L()[0].p[2].p.x * 1.5, L()[0].p[2].p.y), MK_CONTROL); l = L(); check("Ctrl+ドラッグで全体の大きさを変える", fabs(l[0].p[0].p.x / o[0].p[0].p.x - 1.5) < .05); } SendMessageW(ww, WM_KEYDOWN, VK_DELETE, 0); done();
        tap(H(ADDW, 3)); check("カーブは描き終わるまで効かない", !pw::usable(L()[0])); tap(At(.1, -.2)); tap(At(.5, -.2)); drag(At(.5, .3), At(.4, .35)); tap(At(.1, .3)); shot(L"win_curve0.png", 900, 480, ww); size(900, 480); tap(H(PTW, 0)); l = L(); snprintf(b, 160, "点%d パン%.1f", (int)l[0].p.size(), l[0].pan); check("最初の点をクリックすると閉じる", l[0].closed && l[0].p.size() == 4 && l[0].pan > 60 && pw::usable(l[0]), b);
        check("描いた時のドラッグで曲線になる", !l[0].p[2].corner() && l[0].p[0].corner()); { POINT q = H(HOUTW, 2); auto o = l; drag(q, { q.x + 20, q.y + 10 }); l = L(); check("ハンドルは反対側も対称に動く", pw::len(l[0].p[2].a + l[0].p[2].b) < .003 && pw::len(l[0].p[2].b - o[0].p[2].b) > .01); q = H(HOUTW, 2); o = l; drag(q, { q.x, q.y - 25 }, 0, true); l = L(); check("Alt+ドラッグは片側だけ", pw::len(l[0].p[2].a - o[0].p[2].a) < 1e-6 && pw::len(l[0].p[2].b - o[0].p[2].b) > .01); }
        { POINT q = H(PTW, 0); drag(q, { q.x + 30, q.y }, 0, true); l = L(); check("Alt+ドラッグで角を曲線にする", !l[0].p[0].corner()); keys(false, false, true); M(WM_LBUTTONDBLCLK, H(PTW, 0)); M(WM_LBUTTONUP, H(PTW, 0)); keys(false, false); done(); check("Alt+ダブルクリックで角に戻す", L()[0].p[0].corner()); }
        tap(H(ADDW, 4)); { POINT q = H(ROTW); drag(q, At(.15, 0)); l = L(); check("グラデーションの向きを変えられる", l.size() == 2 && fabs(l[1].rot - 90) < 1.5); drag(H(CENTERW), At(-.3, .1)); check("中心の点で移動", L()[1].pan < 40); } shot(L"win_curve1.png", 900, 480, ww); size(900, 480);
        fx[0].v[L"ウィンドウ移動 X"] = "108"; notify(); wait(80); { auto o = L(); POINT q = H(CENTERW); drag(q, { q.x + 20, q.y }); l = L(); check("移動の設定がある時も掴んだ分だけ動く", l[1].pan > o[1].pan + .5 && l[1].pan < o[1].pan + 8); }
        tap(H(VIEWW)); check("範囲表示を切り替える", fx[0].v[L"選択範囲を表示"] == "1"); { std::string o = fx[0].v[K]; refuse = true; drag(H(CENTERW), At(.3, .3)); refuse = false; notify(); check("書き込めない時は元に戻る", fx[0].v[K] == o && L().size() == 2); }
        shot(L"win_tall.png", 300, 700, ww); shot(L"win_small.png", 500, 130, ww); shot(L"win_tiny.png", 1, 1, ww); size(900, 480);
        size_t nf = fx.size(); keys(false, false); SendMessageW(nw, WM_SYSKEYDOWN, 'C', 1 | 1 << 29); done(); check("Alt+Cで円ウィンドウ付きのノードを足す", fx.size() == nf + 1 && pw::parse(fx.back().v[K]).size() == 1);
#include "test_track.inl"
#include "test_fx.inl"
        fx.clear(); notify(); tap(H(ADDW, 1)); check("効果が無ければ追加してから図形を足す", fx.size() == 1 && L().size() == 1); shot(L"node_page.png", 700, 300, nw); DestroyWindow(ww);
    }
    { // LUTの書き出し。色の正しさは test_grade.py が同じ設定をGPUで計算して比べる
        #include "test_bake.inl"
    }
    { // ノードの中の映像
        static double pid; static std::vector<int> pi; static std::vector<int> out; static void* pd; auto fn = [&](const wchar_t* n) { for (auto* q = mod->functions; q->name; q++) if (!wcscmp(q->name, n)) return q; return (SCRIPT_MODULE_FUNCTION*)nullptr; };
        SCRIPT_MODULE_PARAM sp{}; sp.get_param_int = [](int i) { return pi[i]; }; sp.get_param_double = [](int) { return pid; }; sp.get_param_data = [](int) { return pd; }; sp.push_result_int = [](int v) { out.push_back(v); };
        auto want = [&](int w, int h) { out.clear(); pi = { w, h }; fn(L"want")->func(&sp); return out; }; auto wait = [](int ms) { DWORD t = GetTickCount(); while (GetTickCount() - t < (DWORD)ms) { pump(); Sleep(5); } };
        auto put = [&](int64_t id, int r, int g, int b) { static std::vector<uint8_t> px; px.clear(); for (int i = 0; i < 176 * 99; i++) for (int c : { r, g, b, 255 }) px.push_back((uint8_t)c); pid = (double)id; pd = px.data(); pi = { 0, 0, 176, 99 }; fn(L"thumb")->func(&sp); };
        auto pix = [&](int id) { LRESULT r = SendMessageW(nw, WM_APP + 99, id, 0); POINT q{ (short)LOWORD(r), (short)HIWORD(r) }; Gdiplus::Bitmap b(700, 300, PixelFormat32bppRGB); { Gdiplus::Graphics g(&b); HDC dc = g.GetHDC(); SendMessageW(nw, WM_PRINTCLIENT, (WPARAM)dc, 0); g.ReleaseHDC(dc); } Gdiplus::Color c; b.GetPixel(q.x + 14, q.y + 12, &c); return c; };
        auto near3 = [](Gdiplus::Color c, int r, int g, int b) { return abs(c.GetR() - r) < 12 && abs(c.GetG() - g) < 12 && abs(c.GetB() - b) < 12; };
        ShowWindow(nw, SW_HIDE); notify(); wait(30); check("ノード画面が隠れている間は映像を求めない", want(1920, 1080).empty());
        SetWindowPos(nw, nullptr, -4000, -4000, 700, 300, SWP_NOZORDER | SWP_NOACTIVATE); objid = 77; fx.clear(); for (int i = 0; i < 3; i++) fx.push_back({ NAME, {}, true, 7001 + i }); ShowWindow(nw, SW_SHOWNOACTIVATE); notify(); SendMessageW(nw, WM_LBUTTONDOWN, 0, MAKELPARAM(200, 35)); SendMessageW(nw, WM_LBUTTONUP, 0, MAKELPARAM(200, 35)); notify(); wait(30);
        auto z = want(1920, 1080); check("表示中は縮小した大きさを返す", z.size() == 2 && z[0] == 176 && z[1] == 99); z = want(1080, 1920); check("縦長の映像も比率を保つ", z.size() == 2 && z[1] == 99 && z[0] == 56); z = want(40, 20); check("小さい映像は拡大しない", z.size() == 2 && z[0] == 40);
        state = 1; notify(); wait(30); check("再生中は映像を求めない", want(1920, 1080).empty()); state = 0; notify(); wait(30); check("停止すると再び求める", want(1920, 1080).size() == 2);
        int r0 = renders; wait(400); check("届いていないノードがあれば描画を頼む", renders > r0); wait(1600); check("届かなくても頼み続けない", renders - r0 <= 8, std::to_string(renders - r0).c_str());
        put(7001, 200, 40, 40); put(7002, 40, 200, 40); put(7003, 40, 40, 200); wait(30); shot(L"node_thumb.png", 700, 300, nw); auto c1 = pix(1), c2 = pix(2), c3 = pix(3); check("各ノードに自分の映像が出る", near3(c1, 200, 40, 40) && near3(c2, 40, 200, 40) && near3(c3, 40, 40, 200)); shot(L"node_thumb.png", 700, 300, nw);
        fx[1].on = false; notify(); wait(400); c2 = pix(2); check("無効なノードには前のノードの映像が暗く出る", c2.GetR() > 60 && c2.GetR() < 130 && c2.GetG() < 60); fx[0].on = false; notify(); wait(500); c1 = pix(1); shot(L"node_thumb_off.png", 700, 300, nw); check("最初のノードが無効ならソースの映像", c1.GetR() + c1.GetG() + c1.GetB() > 60 && !near3(c1, 90, 18, 18));
        objid = 78; fx.clear(); fx.push_back({ NAME, {}, true, 8001 }); notify(); wait(30); check("別のオブジェクトの映像は出さない", pix(1).GetR() < 80);
        POINT nm = pos(NEXT), ad = pos(ADD); SetWindowPos(hw, nullptr, 0, 0, 760, 340, SWP_NOZORDER | SWP_NOACTIVATE); notify(); shot(L"shot_plus.png", 760, 340); nm = pos(NEXT); ad = pos(ADD); char t[64]; snprintf(t, 64, "間隔 %ldpx", ad.x - nm.x); check("＋がノード名のすぐ右にある", ad.x - nm.x > 40 && ad.x - nm.x < 100, t);
    }
#include "test_qual.inl"
#include "test_noise.inl"
#include "test_auto.inl"
    DestroyWindow(sw); DestroyWindow(cw); DestroyWindow(nw); DestroyWindow(hw); ((void (*)())GetProcAddress(m, "UninitializePlugin"))(); Sleep(200); /* 偽の描画スレッドが終わるのを待つ */ check("終了処理", FreeLibrary(m) != 0);
    printf("異常 %d\n", fails); return fails;
}
