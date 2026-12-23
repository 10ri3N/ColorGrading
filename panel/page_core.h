#pragma once
// カラグレ専用画面のレイアウト。AviUtl2の *.layout (UTF-8の設定ファイル) を書き換える
#include <algorithm>
#include <string>
#include <utility>
#include <vector>
namespace page {
struct Sec { std::string name; std::vector<std::pair<std::string, std::string>> v; void set(const std::string& k, const std::string& x) { for (auto& a : v) if (a.first == k) { a.second = x; return; } v.push_back({ k, x }); } };
inline std::vector<Sec> parse(const std::string& s) {
    std::vector<Sec> r; size_t i = 0; while (i < s.size()) { size_t e = std::min(s.find('\n', i), s.size()); std::string l = s.substr(i, e - i); i = e + 1; while (!l.empty() && l.back() == '\r') l.pop_back(); size_t q = l.find('=');
        size_t b = l.find('['); if (b != std::string::npos && b <= 3 && !l.empty() && l.back() == ']') r.push_back({ l.substr(b + 1, l.size() - b - 2), {} }); else if (q != std::string::npos && !r.empty()) r.back().v.push_back({ l.substr(0, q), l.substr(q + 1) }); } return r;
}
inline std::string write(const std::vector<Sec>& s) { std::string r; for (auto& a : s) { r += "[" + a.name + "]\r\n"; for (auto& k : a.v) r += k.first + "=" + k.second + "\r\n"; } return r; }
// 段(area): 2=上 4=中 3=下。group が同じ窓はタブにまとまり、hide=0 のものが最初に見える
struct Place { const char* name; const char *l, *t, *r, *b, *area, *group, *hide; };
static const Place kPlace[] = {
    { "preview", "0.000000", "0.000000", "0.550000", "0.500000", "2", "0", "0" }, { "ノードエディター", "0.550000", "0.000000", "1.000000", "0.500000", "2", "0", "0" },
    { "edit", "0.000000", "0.500000", "1.000000", "0.640000", "4", "0", "0" },
    { "カラーグレーディング", "0.000000", "0.640000", "0.400000", "1.000000", "3", "0", "0" }, { "カラーカーブ", "0.400000", "0.640000", "0.750000", "1.000000", "3", "1", "0" },
    { "クオリファイアー", "0.400000", "0.640000", "0.750000", "1.000000", "3", "1", "1" }, { "パワーウィンドウ", "0.400000", "0.640000", "0.750000", "1.000000", "3", "1", "1" }, { "setting", "0.400000", "0.640000", "0.750000", "1.000000", "3", "1", "1" }, { "カラースコープ", "0.750000", "0.640000", "1.000000", "1.000000", "3", "0", "0" },
};
inline std::string make(const std::string& now) { // 今の配置から、カラグレに必要な窓だけの配置を作る
    auto s = parse(now); for (auto& a : s) a.set("hide", "1");
    for (auto& p : kPlace) { std::string n = std::string("Window.") + p.name; auto it = std::find_if(s.begin(), s.end(), [&](Sec& a) { return a.name == n; }); if (it == s.end()) { s.push_back({ n, { { "x", "0" }, { "y", "0" }, { "w", "0" }, { "h", "0" }, { "zoom", "0" } } }); it = s.end() - 1; }
        it->set("left", p.l); it->set("top", p.t); it->set("right", p.r); it->set("bottom", p.b); it->set("area", p.area); it->set("group", p.group); it->set("groupId", p.group); it->set("hide", p.hide); it->set("floating", "0"); }
    return write(s);
}
inline std::string merge(const std::string& page, const std::string& now) { // 後から増えた窓は隠す。クオリファイアーは、パワーウィンドウと同じ所にタブとして入れる
    auto a = parse(page); bool add = false; for (auto& b : parse(now)) if (std::none_of(a.begin(), a.end(), [&](Sec& c) { return c.name == b.name; })) {
        if (b.name == "Window.クオリファイアー") { b.set("floating", "0"); for (auto& c : a) if (c.name == "Window.パワーウィンドウ") for (auto& k : c.v) for (auto w : { "left", "top", "right", "bottom", "area", "group", "groupId", "floating" }) if (k.first == w) b.set(k.first, k.second); }
        b.set("hide", "1"); a.push_back(b); add = true; } return add ? write(a) : page;
}
inline int differs(const std::string& ini, const std::string& layout) { // 見えている窓が違う数。layout に無い窓は数えない
    auto a = parse(ini), b = parse(layout); int n = 0, m = 0; for (auto& x : a) if (x.name.rfind("Window.", 0) == 0) for (auto& y : b) if (y.name == x.name) for (auto& k : x.v) if (k.first == "hide") for (auto& q : y.v) if (q.first == "hide") { m++; n += k.second != q.second; } return m ? n : 999;
}
inline bool stuck(const std::string& ini, const std::string& color, const std::string& edit) { return differs(ini, color) == 0 && differs(ini, edit) > 0; } // 専用画面のまま強制終了などで終わり、控えと食い違っている
inline bool broken(const std::string& color) { // 専用画面なのにカラーグレーディングの窓が見えない = 控えが壊れている
    for (auto& x : parse(color)) if (x.name == "Window.カラーグレーディング") for (auto& k : x.v) if (k.first == "hide" && k.second == "0") return false; return true;
}
inline std::string sync(const std::string& page, const std::string& ini, const std::string& edit) { // 終了時の設定にある窓の配置を写す。強制終了などで普通の画面の配置が残っている時は写さない
    if (differs(ini, page) >= differs(ini, edit)) return page;
    auto a = parse(page), b = parse(ini); for (auto& x : a) if (x.name.rfind("Window.", 0) == 0) for (auto& y : b) if (y.name == x.name) for (auto& k : x.v) for (auto& q : y.v) if (q.first == k.first) k.second = q.second; return write(a);
}
}
