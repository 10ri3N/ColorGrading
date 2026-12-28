// LUTファイルの読み込みとキャッシュ。スクリプトからは obj.module("ColorGradeModule").load(path) で使う
#include "ui.h"
#include <stdio.h>
#include <algorithm>
#include <atomic>
#include <list>
#include <mutex>
#include "sdk/module2.h"
#include "lut_core.h"

std::wstring widen(const std::string& s) { int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0); std::wstring w(n, 0); MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), w.data(), n); return w; }
std::string narrow(const std::wstring& w) { int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), nullptr, 0, nullptr, nullptr); std::string s(n, 0); WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), s.data(), n, nullptr, nullptr); return s; }

struct Entry { std::string path; uint64_t time, size; std::string key; std::shared_ptr<const lut::Lut> lut; };
static std::mutex g_lock;           // 描画スレッドとメインスレッドの両方から使う
static std::list<Entry> g_cache;    // 新しく使った順
static int g_serial = 0;

static lut::Lut read(const std::wstring& path, uint64_t size) {
    if (size > 200u << 20) return lut::fail("ファイルが大きすぎます");
    HANDLE f = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
    if (f == INVALID_HANDLE_VALUE) return lut::fail("LUTファイルを開けません");
    std::vector<char> b((size_t)size + 1); DWORD n = 0; BOOL ok = ReadFile(f, b.data(), (DWORD)size, &n, nullptr); CloseHandle(f);
    return ok ? lut::parse(b.data(), b.data() + n) : lut::fail("LUTファイルを読めません");
}
std::shared_ptr<const lut::Lut> lut_load(const std::string& path, std::string* key) {
    std::wstring w = widen(path); WIN32_FILE_ATTRIBUTE_DATA a{};
    if (!GetFileAttributesExW(w.c_str(), GetFileExInfoStandard, &a) || a.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) return std::make_shared<lut::Lut>(lut::fail("LUTファイルが見つかりません"));
    uint64_t t = (uint64_t)a.ftLastWriteTime.dwHighDateTime << 32 | a.ftLastWriteTime.dwLowDateTime, s = (uint64_t)a.nFileSizeHigh << 32 | a.nFileSizeLow;
    std::lock_guard<std::mutex> l(g_lock);
    auto it = std::find_if(g_cache.begin(), g_cache.end(), [&](Entry& e) { return e.path == path && e.time == t && e.size == s; });
    if (it != g_cache.end()) g_cache.splice(g_cache.begin(), g_cache, it);
    else {
        g_cache.push_front({ path, t, s, "cache:color_grade_lut" + std::to_string(++g_serial), std::make_shared<lut::Lut>(read(w, s)) });
        if (g_cache.size() > 24) g_cache.pop_back(); // 渡したデータは次の24種類を読むまで残る
    }
    if (key) *key = g_cache.front().key;
    return g_cache.front().lut;
}

static void load(SCRIPT_MODULE_PARAM* p) { // 失敗したら何も返さない (= nil)
    LPCSTR path = p->get_param_string(0); if (!path || !*path) return;
    std::string key; auto l = lut_load(path, &key); if (!l->error.empty()) return;
    p->push_result_data((void*)l->pix.data()); p->push_result_int(l->w); p->push_result_int(l->h); p->push_result_string(key.c_str()); p->push_result_array_double((double*)l->param, 24);
}
// ウィンドウの編集画面が、効果が受け取る画像の大きさを知るための記録
static std::mutex g_sizeLock; static std::list<std::pair<int64_t, std::pair<int, int>>> g_size;
static void size(SCRIPT_MODULE_PARAM* p) {
    int64_t id = (int64_t)p->get_param_double(0); int w = p->get_param_int(1), h = p->get_param_int(2); if (w <= 0 || h <= 0) return; std::lock_guard<std::mutex> l(g_sizeLock);
    g_size.remove_if([&](auto& a) { return a.first == id; }); g_size.push_front({ id, { w, h } }); if (g_size.size() > 64) g_size.pop_back();
}
bool effect_size(int64_t id, int& w, int& h) { std::lock_guard<std::mutex> l(g_sizeLock); for (auto& a : g_size) if (a.first == id) { w = a.second.first; h = a.second.second; return true; } return false; }
// 映像が大きくて一時画像の場所が足りず、時間方式のノイズ除去を飛ばした効果
static std::mutex g_shortLock; static std::list<int64_t> g_short;
bool effect_short(int64_t id) { std::lock_guard<std::mutex> l(g_shortLock); return std::find(g_short.begin(), g_short.end(), id) != g_short.end(); }
static void shortage(SCRIPT_MODULE_PARAM* p) { int64_t id = (int64_t)p->get_param_double(0); bool on = p->get_param_int(1) != 0; if (on == effect_short(id)) return; { std::lock_guard<std::mutex> l(g_shortLock); g_short.remove(id); if (on) g_short.push_front(id); if (g_short.size() > 64) g_short.pop_back(); } panel_redraw(); thumbs_changed(); }
// ドラッグ中の値
static std::mutex g_liveLock; static int64_t g_liveId = 0; static std::string g_liveText;
static bool g_liveDone = true, g_liveUsed = false; static DWORD g_liveTime = 0; static thread_local int64_t t_id = 0; static thread_local bool t_live = false; // 描画が終わったか、この効果が一度でも描画されたか
void live_set(int64_t id, const std::string& s) { std::lock_guard<std::mutex> l(g_liveLock); if (id != g_liveId) g_liveUsed = false; g_liveId = id; g_liveText = s; g_liveDone = false; g_liveTime = GetTickCount(); }
bool live_on() { std::lock_guard<std::mutex> l(g_liveLock); return g_liveId != 0; }
bool live_busy() { std::lock_guard<std::mutex> l(g_liveLock); return g_liveId && g_liveUsed && !g_liveDone && GetTickCount() - g_liveTime < 250; } // 映像に出ていない物なら待たない
static void live(SCRIPT_MODULE_PARAM* p) { int64_t id = (int64_t)p->get_param_double(0); std::string s; t_id = id; t_live = false; { std::lock_guard<std::mutex> l(g_liveLock); if (!g_liveId || id != g_liveId) return; s = g_liveText; t_live = g_liveUsed = true; } p->push_result_string(s.c_str()); }
// ノードに出す小さい映像。ノードエディターが見えていて編集中の間だけ、スクリプトに縮小した映像を渡してもらう
static std::mutex g_thumbLock; static std::list<std::pair<int64_t, Thumb>> g_thumb; static std::atomic<bool> g_thumbOn{ false };
void thumb_enable(bool on) { g_thumbOn = on; }
void thumb_put(int64_t id, const void* p, int w, int h) { if (!p || w <= 0 || h <= 0 || w > 1280 || h > 1280) return; Thumb t; t.w = w; t.h = h; t.at = GetTickCount(); t.pix.resize((size_t)w * h); const uint8_t* q = (const uint8_t*)p; for (auto& v : t.pix) { v = (q[3] || id >= -100 ? 0xff000000u : 0) | q[0] << 16 | q[1] << 8 | q[2]; q += 4; } std::lock_guard<std::mutex> l(g_thumbLock); g_thumb.remove_if([&](auto& a) { return a.first == id; }); g_thumb.emplace_front(id, std::move(t)); if (g_thumb.size() > 200) g_thumb.pop_back(); }
bool thumb_get(int64_t id, Thumb& o) { std::lock_guard<std::mutex> l(g_thumbLock); for (auto& a : g_thumb) if (a.first == id) { o = a.second; return true; } return false; }
void thumb_size(int w, int h, int& tw, int& th) { double k = std::min({ 1.0, 176.0 / w, 99.0 / h }); tw = std::max(1, (int)(w * k + .5)); th = std::max(1, (int)(h * k + .5)); }
static void want(SCRIPT_MODULE_PARAM* p) { int w = p->get_param_int(0), h = p->get_param_int(1), a, b; if (t_live) { t_live = false; std::lock_guard<std::mutex> l(g_liveLock); g_liveDone = true; }
    if (!g_thumbOn || w <= 0 || h <= 0) return; if (live_on()) { std::lock_guard<std::mutex> l(g_thumbLock); for (auto& t : g_thumb) if (t.first == t_id && GetTickCount() - t.second.at < 150) return; } // ドラッグ中は、小さい映像を作る回数を抑える
    thumb_size(w, h, a, b); p->push_result_int(a); p->push_result_int(b); }
static std::atomic<int64_t> g_pick[2]; void pick_enable(int64_t id, int who) { g_pick[who] = id; }
static void pick(SCRIPT_MODULE_PARAM* p) { int w = p->get_param_int(1), h = p->get_param_int(2); int64_t id = (int64_t)p->get_param_double(0); if (!id || (id != g_pick[0] && id != g_pick[1]) || w <= 0 || h <= 0) return; double k = std::min({ 1.0, 960.0 / w, 960.0 / h }); p->push_result_int(std::max(1, (int)(w * k + .5))); p->push_result_int(std::max(1, (int)(h * k + .5))); }
static void thumb(SCRIPT_MODULE_PARAM* p) { int64_t id = (int64_t)p->get_param_double(0); thumb_put(id, p->get_param_data(1), p->get_param_int(2), p->get_param_int(3)); if (id < -100) { qualifier_image(); auto_image(); } else thumbs_changed(); }
static SCRIPT_MODULE_FUNCTION g_func[] = { { L"load", load }, { L"size", size }, { L"live", live }, { L"want", want }, { L"thumb", thumb }, { L"pick", pick }, { L"short", shortage }, { nullptr, nullptr } };
static SCRIPT_MODULE_TABLE g_table = { L"カラーグレーディング LUT読み込み", g_func };
void lut_register(HOST_APP_TABLE* host) { host->register_script_module_name(&g_table, L"ColorGradeModule"); }
