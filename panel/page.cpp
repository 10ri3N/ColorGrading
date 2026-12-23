// カラグレ専用画面: AviUtl2の「レイアウト」機能を使い、必要な窓だけの画面と元の画面を行き来する
#include "ui.h"
#include "page_core.h"
static EDIT_HANDLE* g_ed; static HWND g_wnd; static std::wstring g_dir, g_ini; static const UINT WM_TOGGLE = WM_APP + 1;
static const wchar_t *const kColor = L"カラーグレーディング", *const kEdit = L"カラグレ前の画面";
static HWND host() { return g_ed && g_ed->get_host_app_window ? g_ed->get_host_app_window() : nullptr; }
static std::wstring file(const wchar_t* n) { return g_dir + n + L".layout"; }
static std::string load(const std::wstring& p) { std::string s; HANDLE f = CreateFileW(p.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr); if (f == INVALID_HANDLE_VALUE) return s; char b[4096]; DWORD n; while (ReadFile(f, b, 4096, &n, nullptr) && n) s.append(b, n); CloseHandle(f); return s; }
static bool store(const std::wstring& p, const std::string& s) { HANDLE f = CreateFileW(p.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr); if (f == INVALID_HANDLE_VALUE) return false; DWORD n = 0; BOOL ok = WriteFile(f, s.data(), (DWORD)s.size(), &n, nullptr); CloseHandle(f); return ok && n == s.size(); }
static std::wstring item(HMENU m, int i) { wchar_t t[256] = L""; GetMenuStringW(m, i, t, 256, MF_BYPOSITION); std::wstring s = t; return s.substr(0, s.find(L'\t')); }
static HMENU holder(HMENU m, const wchar_t* name) { for (int i = 0, n = GetMenuItemCount(m); i < n; i++) { if (HMENU s = GetSubMenu(m, i)) { if (HMENU r = holder(s, name)) return r; } else if (item(m, i) == name) return m; } return nullptr; } // その項目を持つメニュー
static UINT command(const wchar_t* mark, const wchar_t* name) { HWND h = host(); HMENU m = h && GetMenu(h) ? holder(GetMenu(h), mark) : nullptr; for (int i = 0, n = m ? GetMenuItemCount(m) : 0; i < n; i++) if (!GetSubMenu(m, i) && item(m, i) == name) return GetMenuItemID(m, i); return 0; }
static bool send(const wchar_t* mark, const wchar_t* name) { UINT id = command(mark, name); if (!id) return false; SendMessageW(host(), WM_COMMAND, id, 0); return true; }

// 「レイアウトを作成」の画面に名前を入れてOKを押す。対象はこの2つの名前だけ
static const wchar_t* g_name; static int g_step; static DWORD g_start; // 0:作成画面を待つ 1:OKを押した 2:上書きを確認した
struct Dlg { HWND make, same; };
static Dlg dialogs() { // 今開いている「レイアウトを作成」と、その同名確認
    Dlg r{}; EnumThreadWindows(GetCurrentThreadId(), [](HWND d, LPARAM p) -> BOOL { wchar_t c[32], t[128]; GetClassNameW(d, c, 32); if (wcscmp(c, L"#32770") || !IsWindowVisible(d)) return TRUE; GetWindowTextW(d, t, 128); Dlg& r = *(Dlg*)p; if (!wcscmp(t, L"レイアウトを作成")) r.make = d;
        for (HWND h = GetWindow(d, GW_CHILD); h; h = GetWindow(h, GW_HWNDNEXT)) { wchar_t s[256]; GetWindowTextW(h, s, 256); if (wcsstr(s, L"同名のレイアウトが存在しています")) r.same = d; } return TRUE; }, (LPARAM)&r); return r;
}
static bool press_ok(HWND d) { for (HWND h = GetWindow(d, GW_CHILD); h; h = GetWindow(h, GW_HWNDNEXT)) { wchar_t k[32], s[64]; GetClassNameW(h, k, 32); GetWindowTextW(h, s, 64); if (!_wcsicmp(k, L"Button") && !wcscmp(s, L"OK")) { PostMessageW(d, WM_COMMAND, MAKEWPARAM(GetDlgCtrlID(h), BN_CLICKED), (LPARAM)h); return true; } } return false; }
static void CALLBACK step(HWND, UINT, UINT_PTR, DWORD) { // 前面にいない時も動くよう、開いた画面を定期的に探す
    if (!g_name) return; Dlg d = dialogs();
    if (GetTickCount() - g_start > 3000) { if (d.same) PostMessageW(d.same, WM_CLOSE, 0, 0); else if (d.make) PostMessageW(d.make, WM_CLOSE, 0, 0); return; } // うまくいかない時は画面を残さない
    if (g_step == 0 && d.make) { HWND c = FindWindowExW(d.make, nullptr, L"ComboBox", nullptr), e = c ? FindWindowExW(c, nullptr, L"Edit", nullptr) : nullptr; if (!e) return; SendMessageW(e, WM_SETTEXT, 0, (LPARAM)g_name); wchar_t t[128] = L""; GetWindowTextW(e, t, 128); if (!wcscmp(t, g_name) && press_ok(d.make)) g_step = 1; }
    else if (g_step == 1 && d.same && press_ok(d.same)) g_step = 2;
}
static bool save(const wchar_t* name) { // 今の配置を保存する。以前の自分のファイルは退避しておき、失敗したら戻す
    std::wstring p = file(name), old = p + L".bak"; if (!command(L"レイアウトを作成", L"レイアウトを作成")) return false; bool had = MoveFileExW(p.c_str(), old.c_str(), MOVEFILE_REPLACE_EXISTING) != 0;
    g_name = name; g_step = 0; g_start = GetTickCount(); UINT_PTR id = SetTimer(nullptr, 0, 15, step); if (id) { send(L"レイアウトを作成", L"レイアウトを作成"); MSG m; while (dialogs().make && GetTickCount() - g_start < 5000) { while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) { TranslateMessage(&m); DispatchMessageW(&m); } Sleep(5); } KillTimer(nullptr, id); } g_name = nullptr;
    bool ok = !page::parse(load(p)).empty(); if (ok) DeleteFileW(old.c_str()); else if (had) MoveFileExW(old.c_str(), p.c_str(), MOVEFILE_REPLACE_EXISTING); return ok;
}
static void fail(const wchar_t* t) { MessageBoxW(host(), t, L"カラーグレーディング", MB_ICONWARNING); }
bool page_color() { return GetPrivateProfileIntW(L"Page", L"color", 0, g_ini.c_str()) == 1; }
static void flag(bool on) { WritePrivateProfileStringW(L"Page", L"color", on ? L"1" : L"0", g_ini.c_str()); }
static void zoom(bool enter) { // 表示倍率は、専用画面では窓に合わせ、戻る時に元の設定へ戻す
    int z = GetPrivateProfileIntW(L"Page", L"zoom", 0, g_ini.c_str()); send(L"WindowSize", enter || z <= 0 ? L"WindowSize" : (std::to_wstring(z) + L"%").c_str());
}
static void remember_zoom() { // aviutl2.ini は終了時に書かれるので、元の画面のまま終わった時の値だけを覚える
    std::string ini = load(g_dir + L"..\\aviutl2.ini"); if (page_color() || page::stuck(ini, load(file(kColor)), load(file(kEdit)))) return; for (auto& s : page::parse(ini)) if (s.name == "Window.preview") for (auto& k : s.v) if (k.first == "DisplayZoom") WritePrivateProfileStringW(L"Page", L"zoom", std::to_wstring(atoi(k.second.c_str())).c_str(), g_ini.c_str());
}
static bool g_refill; // 専用画面のまま起動すると、隠れていた一覧の中身が空のまま。戻る時に一度だけ隠して再表示し、読み込ませる
static void refill() {
    if (!g_refill) return; g_refill = false; static const struct { const char* sec; const wchar_t* menu; } k[] = { { "Window.scene.list", L"シーンリスト" }, { "Window.object.list", L"オブジェクトリスト" }, { "Window.mark.list", L"マークリスト" } };
    auto l = page::parse(load(file(kEdit))); for (auto& e : k) for (auto& s : l) if (s.name == e.sec) for (auto& v : s.v) if (v.first == "hide" && v.second == "0") { send(e.menu, e.menu); send(e.menu, e.menu); }
}
static void toggle() {
    if (!host() || !host_editing()) return fail(L"再生中や出力中は画面を切り替えられません。");
    const wchar_t* no = L"画面を切り替えられませんでした。今の配置は変えていません。\nメニューの「表示」→「レイアウト」から手動で切り替えられます。";
    if (page_color()) { save(kColor); if (!send(L"レイアウトを作成", kEdit)) return fail(no); flag(false); zoom(false); refill(); }
    else {
        if (!save(kEdit)) return fail(no); std::string now = load(file(kEdit)), col = load(file(kColor)); if (page::broken(col)) col.clear();
        if (col.empty() || !command(L"レイアウトを作成", kColor)) { if (!save(kColor)) return fail(no); if (col.empty()) col = page::make(now); store(file(kColor), col); }
        std::string m = page::merge(col, now); if (m != col) store(file(kColor), m);
        if (!send(L"レイアウトを作成", kColor)) return fail(no); flag(true); zoom(true);
    }
    nodes_changed();
}
// 起動した時は必ず普通の編集画面にする。専用画面のまま終えていたら元の配置へ戻し、v0.7以前が普通の画面に残したカラー系の窓は一度だけ隠す
static std::string g_boot; static DWORD g_bootAt; // 起動時に読み込まれた設定
static void tidy(const std::string& layout) {
    if (GetPrivateProfileIntW(L"Page", L"tidy", 0, g_ini.c_str()) == 1) return; static const struct { const char* sec; const wchar_t* menu; } k[] = { { "Window.カラーグレーディング", L"カラーグレーディング" }, { "Window.カラーカーブ", L"カラーカーブ" }, { "Window.ノードエディター", L"ノードエディター" }, { "Window.カラースコープ", L"カラースコープ" }, { "Window.パワーウィンドウ", L"パワーウィンドウ" } };
    auto l = page::parse(layout); for (auto& e : k) for (auto& s : l) if (s.name == e.sec) for (auto& v : s.v) if (v.first == "hide" && v.second == "0") send(L"シーンリスト", e.menu);
    WritePrivateProfileStringW(L"Page", L"tidy", L"1", g_ini.c_str());
}
// 画面の配置を変えてよい時か。動画の索引作りのように、別のプラグインが処理の途中でメッセージを回している間に変えると、本体が読み込みの途中なので固まる
static bool calm() {
    bool open = false; EnumThreadWindows(GetCurrentThreadId(), [](HWND w, LPARAM p) -> BOOL { wchar_t c[16]; if (IsWindowVisible(w) && GetClassNameW(w, c, 16) && !wcscmp(c, L"#32770")) *(bool*)p = true; return TRUE; }, (LPARAM)&open); if (open) return false;
    void* f[256]; HMODULE own = nullptr; GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCWSTR)&calm, &own);
    for (int i = 0, n = RtlCaptureStackBackTrace(0, 256, f, nullptr); i < n; i++) { HMODULE m = nullptr; wchar_t p[1024]; if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCWSTR)f[i], &m) || m == own || m == GetModuleHandleW(nullptr)) continue; DWORD k = GetModuleFileNameW(m, p, 1024); if (k > 5 && k < 1024 && wcschr(L"au", towlower(p[k - 4])) && p[k - 5] == L'.' && p[k - 1] == L'2') return false; } // .aux2 .aui2 .auf2 など
    return true;
}
static bool was_color() { return page_color() || page::stuck(g_boot, load(file(kColor)), load(file(kEdit))); }
static bool boot() { // 終わったら true
    HWND h = host(); if (!h || !IsWindowVisible(h) || !IsWindowEnabled(h) || !command(L"シーンリスト", L"シーンリスト") || !host_editing()) return GetTickCount() - g_bootAt > 60000;
    if (!calm()) return false;
    if (!was_color()) { tidy(g_boot); return true; }
    g_refill = true;
    std::string col = load(file(kColor)), m = page::sync(col, g_boot, load(file(kEdit))); if (!col.empty() && m != col) store(file(kColor), m); // 専用画面で動かした配置は次に使う
    if (!send(L"レイアウトを作成", kEdit)) return true; flag(false); zoom(false); refill(); tidy(load(file(kEdit))); nodes_changed(); return true;
}
// 起動直後の片付けと、切り替えの操作は同時に動かさない。片付けの前に切り替えられたら、先に片付けを済ませる
static bool g_switching, g_booted;
static void booted(HWND w) { KillTimer(w, 1); g_boot.clear(); g_booted = true; grade_refresh(); }
static bool first(HWND w) { if (g_booted) return true; bool was = was_color(); if (!boot()) return true; booted(w); return !was; } // 専用画面から戻す操作なら、片付けだけで済んでいる
void page_toggle() { if (g_wnd) PostMessageW(g_wnd, WM_TOGGLE, 0, 0); }
// タイムラインの右クリックメニューでは、奥の「プラグイン」に入る項目を一番上にも出す。番号は登録済みの項目と同じものを使う
static const wchar_t *const kMenu = L"カラグレ専用画面の切り替え", *const kCopy = L"カラグレをコピー", *const kPaste = L"カラグレを貼り付け";
void page_menu(HMENU m) {
    if (!m) return; int n = GetMenuItemCount(m); for (int i = 0; i < n; i++) if (!GetSubMenu(m, i) && item(m, i) == kMenu) return; // 「プラグイン」自身
    HMENU in = holder(m, kMenu); if (!in) return; UINT id = 0, copy = 0, paste = 0, other = 0; for (int i = 0, k = GetMenuItemCount(in); i < k; i++) if (!GetSubMenu(in, i)) { std::wstring s = item(in, i); (s == kMenu ? id : s == kCopy ? copy : s == kPaste ? paste : other) = GetMenuItemID(in, i); }
    if (!id || GetMenuItemID(m, 0) == id) return; int at = 0; auto add = [&](UINT f, UINT v, const wchar_t* s) { InsertMenuW(m, at++, MF_BYPOSITION | f, v, s); };
    add(MF_STRING, id, page_color() ? L"編集画面へ戻る" : L"カラグレ画面へ切り替え"); if (copy) add(MF_STRING, copy, kCopy); if (paste) add(MF_STRING | (clip_ready() ? 0 : MF_GRAYED), paste, kPaste); add(MF_SEPARATOR, 0, nullptr);
}
// 本体は開く直前の通知 (WM_INITMENUPOPUP) を出さないので、本体がメニューを開く関数を呼ぶ所に割り込む。対象は aviutl2.exe の呼び出しだけで、終了時に戻す
static decltype(&TrackPopupMenu) g_track = TrackPopupMenu; static decltype(&TrackPopupMenuEx) g_trackEx = TrackPopupMenuEx;
static BOOL WINAPI track(HMENU m, UINT f, int x, int y, int r, HWND h, const RECT* c) { page_menu(m); return g_track(m, f, x, y, r, h, c); }
static BOOL WINAPI track_ex(HMENU m, UINT f, int x, int y, HWND h, LPTPMPARAMS p) { page_menu(m); return g_trackEx(m, f, x, y, h, p); }
static void patch(void* from, void* to) {
    BYTE* b = (BYTE*)GetModuleHandleW(nullptr); auto nt = (IMAGE_NT_HEADERS*)(b + ((IMAGE_DOS_HEADER*)b)->e_lfanew); auto& d = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT]; if (!d.VirtualAddress) return;
    for (auto i = (IMAGE_IMPORT_DESCRIPTOR*)(b + d.VirtualAddress); i->Name; i++) { if (_stricmp((char*)(b + i->Name), "user32.dll")) continue; for (auto t = (void**)(b + i->FirstThunk); *t; t++) if (*t == from) { DWORD o; if (VirtualProtect(t, sizeof(*t), PAGE_READWRITE, &o)) { *t = to; VirtualProtect(t, sizeof(*t), o, &o); } } }
}
void page_register(HOST_APP_TABLE* h, EDIT_HANDLE* edit, HINSTANCE inst) {
    g_ed = edit; wchar_t path[1024]; DWORD n = GetModuleFileNameW(inst, path, 1024); g_ini.assign(path, n); g_dir = g_ini; g_ini = g_ini.substr(0, g_ini.rfind(L'.')) + L".ini";
    bool found = false; for (size_t k = g_dir.rfind(L'\\'); k != std::wstring::npos && k; k = g_dir.rfind(L'\\', k - 1)) if (GetFileAttributesW((g_dir.substr(0, k + 1) + L"aviutl2.ini").c_str()) != INVALID_FILE_ATTRIBUTES) { g_dir = g_dir.substr(0, k + 1) + L"Default\\"; found = true; break; }
    if (!found) { std::wstring s = g_dir; for (auto& c : s) c = towlower(c); size_t k = s.rfind(L"\\plugin\\"); g_dir = g_dir.substr(0, k != std::wstring::npos ? k + 1 : s.rfind(L'\\') + 1) + L"Default\\"; } // aviutl2.ini は本体を一度終えるまで無い。その時は Plugin フォルダの隣とみなす
    g_refill = page_color(); remember_zoom(); g_boot = load(g_dir + L"..\\aviutl2.ini"); g_bootAt = GetTickCount();
    WNDCLASSEXW wc{ sizeof(wc) }; wc.lpszClassName = L"ColorGradePage"; wc.hInstance = inst; wc.lpfnWndProc = [](HWND w, UINT m, WPARAM a, LPARAM b) -> LRESULT { if (m == WM_TOGGLE) { if (!g_switching && calm()) { g_switching = true; if (first(w)) toggle(); g_switching = false; } return 0; } if (m == WM_TIMER) { if (!g_switching) { g_switching = true; if (boot()) booted(w); g_switching = false; } return 0; } return DefWindowProcW(w, m, a, b); };
    if (!RegisterClassExW(&wc)) return; g_wnd = CreateWindowExW(0, wc.lpszClassName, L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, inst, nullptr); if (g_wnd) SetTimer(g_wnd, 1, 30, nullptr);
    auto run = [](void*) { page_toggle(); }; if (h->register_edit_menu_param) h->register_edit_menu_param(kMenu, nullptr, run); if (h->register_object_menu_param) h->register_object_menu_param(kMenu, nullptr, run); if (h->register_layer_menu_param) h->register_layer_menu_param(kMenu, nullptr, run);
    auto copy = [](void*) { clip_copy(); }; auto paste = [](void*) { clip_paste(); }; for (auto reg : { h->register_edit_menu_param, h->register_object_menu_param }) if (reg) { reg(kCopy, nullptr, copy); reg(kPaste, nullptr, paste); }
    patch((void*)g_track, (void*)track); patch((void*)g_trackEx, (void*)track_ex);
}
void page_unregister() { patch((void*)track, (void*)g_track); patch((void*)track_ex, (void*)g_trackEx); }
