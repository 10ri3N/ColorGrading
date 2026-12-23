#pragma once
// ノードのつながり (グラフ) の編集と、効果の並び順・処理内容への変換。ウィンドウやAviUtl2に依存しない部分
// 1ノード = 1つの「カラーグレーディング」効果。つながりは各効果の「ノード接続」に、スクリプトへの指示は「ノード処理」に保存する
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <algorithm>
#include <functional>
#include <map>
#include <set>
#include <string>
#include <vector>
namespace ng {
constexpr int SOURCE = 0, NONE = -1, MAXIN = 8;
struct Node {
    int id = 0; char type = 'c';          // c=補正 p=パラレルミキサー l=レイヤーミキサー
    std::vector<int> in{ NONE };          // 入力元のid (0=ソース, -1=未接続)。ミキサーは複数
    int key = NONE; bool inv = false;     // キー入力元と反転
    int mode = 0; double x = 0, y = 0;
    bool on = true; std::string label; int64_t fx = 0; int pos = 1 << 20; // 効果の状態。fx=0 はこれから作る効果
    unsigned used = 0;                    // 表示用: 1=プライマリー 2=カーブ 4=クオリファイアー 8=LUT 16=ビネット 32=ウィンドウ 64=エフェクト (種類は8ビット目から)
    bool mixer() const { return type != 'c'; }
};
struct Graph {
    std::vector<Node> n; int out = NONE; bool bypass = false;
    bool ends = false; double sx = 0, sy = 0, ox = 0, oy = 0; // ソースと出力の位置。ノードを動かしても一緒には動かない
    Node* get(int id) { for (auto& a : n) if (a.id == id) return &a; return nullptr; }
    const Node* get(int id) const { return const_cast<Graph*>(this)->get(id); }
    int fresh() const { int m = 0; for (auto& a : n) m = std::max(m, a.id); return m + 1; }
    int number(int id) const { int k = 0; for (auto& a : n) k += !a.mixer() && a.id <= id; return k; } // 表示番号 (ミキサーは数えない)
};

inline void bounds(const Graph& g, double& x0, double& x1, double& y0, double& y1) { x0 = y0 = 1e9; x1 = y1 = -1e9; for (auto& a : g.n) { x0 = std::min(x0, a.x); x1 = std::max(x1, a.x); y0 = std::min(y0, a.y); y1 = std::max(y1, a.y); } if (x0 > x1) x0 = x1 = y0 = y1 = 0; }
inline void reset_ends(Graph& g) { double y1; bounds(g, g.sx, g.ox, g.sy, y1); g.oy = g.sy; g.ends = true; } // ソースは左端、出力は右端
inline bool default_ends(const Graph& g) { Graph t = g; reset_ends(t); return !g.ends || (fabs(t.sx - g.sx) < 0.02 && fabs(t.sy - g.sy) < 0.02 && fabs(t.ox - g.ox) < 0.02 && fabs(t.oy - g.oy) < 0.02); }
inline void settle_ends(Graph& g, const Graph& was) { // ノードが増減した時だけ、必要なら左右へ広げる
    std::set<int> a, b; for (auto& q : g.n) a.insert(q.id); for (auto& q : was.n) b.insert(q.id); if (!g.ends || (a != b && default_ends(was))) return reset_ends(g); if (a == b) return; double x0, x1, y0, y1; bounds(g, x0, x1, y0, y1); g.sx = std::min(g.sx, x0); g.ox = std::max(g.ox, x1);
}
inline std::string format(const Graph& g, const Node& a) {
    std::string s = "id=" + std::to_string(a.id) + ";t=" + a.type + ";in="; for (size_t i = 0; i < a.in.size(); i++) s += (i ? "," : "") + std::to_string(a.in[i]);
    if (a.key != NONE) s += ";key=" + std::to_string(a.key); if (a.inv) s += ";inv=1"; if (a.mode) s += ";m=" + std::to_string(a.mode);
    char t[64]; snprintf(t, 64, ";x=%.2f;y=%.2f", a.x, a.y); s += t; if (g.out == a.id) s += ";out=1"; if (g.bypass) s += ";byp=1"; if (g.ends) { snprintf(t, 64, ";e=%.2f,%.2f,%.2f,%.2f", g.sx, g.sy, g.ox, g.oy); s += t; } return s;
}
struct Raw { std::string graph; bool on; std::string label; int64_t fx; unsigned used; };
// 効果の一覧 (並び順) からグラフを作る。つながりの情報がない効果は直列に続くものとして扱う
inline Graph load(const std::vector<Raw>& raw) {
    Graph g; std::set<int> ids; std::vector<size_t> lost;
    for (size_t i = 0; i < raw.size(); i++) {
        Node a; a.on = raw[i].on; a.label = raw[i].label; a.fx = raw[i].fx; a.used = raw[i].used; a.pos = (int)i; std::map<std::string, std::string> kv; const std::string& s = raw[i].graph;
        for (size_t p = 0; p < s.size();) { size_t e = std::min(s.find(';', p), s.size()), q = s.find('=', p); if (q < e) kv[s.substr(p, q - p)] = s.substr(q + 1, e - q - 1); p = e + 1; }
        a.id = atoi(kv["id"].c_str());
        if (a.id > 0 && ids.insert(a.id).second) {
            if (kv["t"] == "p" || kv["t"] == "l") a.type = kv["t"][0];
            a.in.clear(); const char* c = kv["in"].c_str(); while (*c && (int)a.in.size() < MAXIN) { char* e; long v = strtol(c, &e, 10); if (e == c) break; a.in.push_back((int)v); c = *e == ',' ? e + 1 : e; }
            if (a.in.empty()) a.in.push_back(NONE); if (!a.mixer()) a.in.resize(1);
            if (kv.count("key")) a.key = atoi(kv["key"].c_str()); a.inv = kv["inv"] == "1"; a.mode = std::clamp(atoi(kv["m"].c_str()), 0, 12); a.x = atof(kv["x"].c_str()); a.y = atof(kv["y"].c_str());
            if (kv["out"] == "1") g.out = a.id; g.bypass |= kv["byp"] == "1"; double e[4]; int en = 0; const char* ec = kv["e"].c_str(); for (; en < 4; en++) { char* z; e[en] = strtod(ec, &z); if (z == ec) break; ec = *z == ',' ? z + 1 : z; } if (en == 4) { g.ends = true; g.sx = e[0]; g.sy = e[1]; g.ox = e[2]; g.oy = e[3]; }
        } else { a.id = 0; lost.push_back(i); }
        g.n.push_back(a);
    }
    if (!lost.empty() && lost.size() == raw.size()) g.out = SOURCE;
    for (size_t i : lost) { // 末尾につなぐ
        Node& a = g.n[i]; int prev = g.out; a.id = g.fresh(); a.in = { prev }; const Node* p = g.get(prev); a.x = p ? p->x + 1 : 0; a.y = p ? p->y : 0; g.out = a.id;
    }
    if (g.out == SOURCE) g.out = NONE; if (!g.ends) reset_ends(g); else for (size_t i : lost) g.ox = std::max(g.ox, g.n[i].x);
    for (auto& a : g.n) { for (int& v : a.in) if (v != SOURCE && (!g.get(v) || v == a.id)) v = NONE; if (!g.get(a.key) || a.key == a.id) a.key = NONE; } // 消えた効果への接続
    return g;
}

inline bool depends(const Graph& g, int from, int on) { // from が on の結果を使っているか
    std::set<int> seen; std::function<bool(int)> f = [&](int id) { if (id == on) return true; const Node* a = g.get(id); if (!a || !seen.insert(id).second) return false; for (int v : a->in) if (f(v)) return true; return a->key != NONE && f(a->key); };
    return f(from);
}
// 無効なノードは素通しにして、実際の入力元を探す
inline int resolve(const Graph& g, int id) {
    for (int k = 0; k < 1000; k++) { const Node* a = g.get(id); if (!a || a->on) return id; int v = a->in[0]; if (a->mixer()) for (int q : a->in) if (q != NONE) { v = q; break; } id = v; }
    return NONE;
}
struct Plan { std::vector<int> order; std::map<int, std::string> exec; bool ok = false; };
inline Plan compile(const Graph& g) {
    Plan p; std::vector<const Node*> rest; for (auto& a : g.n) rest.push_back(&a);
    std::stable_sort(rest.begin(), rest.end(), [](auto a, auto b) { return a->pos < b->pos; });
    std::set<int> done{ SOURCE, NONE }; // 今の順をなるべく保ちつつ、入力元が必ず先に来るように並べる
    while (!rest.empty()) { auto it = std::find_if(rest.begin(), rest.end(), [&](const Node* a) { return done.count(a->key) && std::all_of(a->in.begin(), a->in.end(), [&](int v) { return done.count(v) > 0; }); }); if (it == rest.end()) it = rest.begin(); done.insert((*it)->id); p.order.push_back((*it)->id); rest.erase(it); }
    for (int id : p.order) p.exec[id] = "op=skip";
    int out = resolve(g, g.out); std::set<int> use; bool ok = out != NONE;
    std::function<void(int)> visit = [&](int id) {
        if (id == NONE) { ok = false; return; } if (id == SOURCE || !use.insert(id).second) return; const Node* a = g.get(id); int live = 0;
        for (int v : a->in) if (int r = resolve(g, v); r != NONE || !a->mixer()) { live++; visit(r); }
        if (!live) ok = false; const Node* k = a->mixer() ? nullptr : g.get(a->key); if (k && k->on && !k->mixer()) visit(a->key);
    };
    visit(out); p.ok = ok; if (!ok || g.bypass || out == SOURCE) return p;
    std::vector<int> run; for (int id : p.order) if (use.count(id)) run.push_back(id);
    std::set<int> save, keys; int last = SOURCE;
    for (int id : run) { const Node* a = g.get(id); for (int v : a->in) { int r = resolve(g, v); if (r == NONE) continue; if (r != last) save.insert(r); if (a->mixer() && r != SOURCE && !g.get(r)->mixer()) keys.insert(r); } if (use.count(a->key) && !a->mixer()) keys.insert(a->key); last = id; }
    last = SOURCE;
    for (int id : run) {
        const Node* a = g.get(id); std::string s; auto add = [&](std::string t) { s += (s.empty() ? "" : ";") + t; };
        if (last == SOURCE && id == run[0] && save.count(SOURCE)) add("s0=0");
        if (a->mixer()) {
            std::string l; for (int v : a->in) { int r = resolve(g, v); if (r != NONE) l += (l.empty() ? "" : ",") + (r == last ? "@" : std::to_string(r)) + ":" + (keys.count(r) ? std::to_string(r) : ""); }
            add(std::string("op=mix;t=") + a->type + ";m=" + std::to_string(a->mode) + ";in=" + l);
        } else {
            int r = resolve(g, a->in[0]); if (r != last) add("in=" + std::to_string(r));
            if (a->key != NONE) { add(use.count(a->key) && !g.get(a->key)->mixer() ? "key=" + std::to_string(a->key) : "key=full"); if (a->inv) add("inv=1"); }
            if (keys.count(id)) add("k=" + std::to_string(id));
        }
        if (save.count(id)) add("s=" + std::to_string(id));
        p.exec[id] = s; last = id;
    }
    return p;
}

// ---- 編集。戻り値は新しく選ぶノードのid (0=できなかった)
inline void replace(Graph& g, int from, int to, bool keys = false) { for (auto& a : g.n) { if (a.id != to) for (int& v : a.in) if (v == from) v = to; if (keys && a.key == from) a.key = NONE; } if (g.out == from) g.out = to == SOURCE ? NONE : to; }
inline bool taken(const Graph& g, double x, double y) { for (auto& a : g.n) if (fabs(a.x - x) < 0.6 && fabs(a.y - y) < 0.6) return true; return false; }
inline void make_room(Graph& g, double x, double y) { if (taken(g, x, y)) for (auto& a : g.n) if (a.x > x - 0.5) a.x += 1; }
inline void push(Graph& g, int id, int depth = 0) { // 後ろのノードが必ず右に来るように押し出す
    const Node* a = g.get(id); if (!a || depth > 200) return; double x = a->x + 1;
    for (size_t i = 0; i < g.n.size(); i++) { Node& q = g.n[i]; if (q.x < x - 0.01 && (q.key == id || std::count(q.in.begin(), q.in.end(), id))) { while (taken(g, x, q.y)) x += 1; q.x = x; push(g, q.id, depth + 1); } }
}
inline Node make(const Graph& g, char type, double x, double y) { Node a; a.id = g.fresh(); a.type = type; a.x = x; a.y = y; return a; }
inline int add_serial(Graph& g, int cur) { const Node* c = g.get(cur); if (!c) return 0; double x = c->x + 1, y = c->y; make_room(g, x, y); Node a = make(g, 'c', x, y); replace(g, cur, a.id); a.in = { cur }; g.n.push_back(a); push(g, a.id); return a.id; }
inline int add_before(Graph& g, int cur) { const Node* c = g.get(cur); if (!c) return 0; double x = c->x, y = c->y; int src = c->in[0]; make_room(g, x, y); Node a = make(g, 'c', x, y); a.in = { src }; g.get(cur)->in[0] = a.id; g.n.push_back(a); return a.id; }
inline int add_mix(Graph& g, int cur, char type) { // パラレル・レイヤー
    const Node* c = g.get(cur); if (!c || c->mixer()) return 0; double x = c->x, y = c->y; while (taken(g, x, y)) y += 1; Node a = make(g, 'c', x, y); a.in = { c->in[0] };
    Node* m = nullptr; for (auto& q : g.n) if (q.type == type && std::count(q.in.begin(), q.in.end(), cur)) m = &q;
    if (m) { auto e = std::find(m->in.begin(), m->in.end(), (int)NONE); if (e != m->in.end()) *e = a.id; else if ((int)m->in.size() < MAXIN) m->in.push_back(a.id); else return 0; g.n.push_back(a); return a.id; }
    double mx = c->x + 1, my = c->y; make_room(g, mx, my); Node k = make(g, type, mx, my); k.id++; replace(g, cur, k.id); k.in = { cur, a.id }; g.n.push_back(a); g.n.push_back(k); return a.id;
}
inline int add_outside(Graph& g, int cur) { if (!g.get(cur) || g.get(cur)->mixer()) return 0; int id = add_serial(g, cur); Node* a = g.get(id); a->key = cur; a->inv = true; return id; }
inline int append(Graph& g) { if (g.out != NONE) return add_serial(g, g.out); Node a = make(g, 'c', 0, 0); while (taken(g, a.x, a.y)) a.x += 1; if (g.n.empty()) { a.in = { SOURCE }; g.out = a.id; } g.n.push_back(a); return a.id; }
inline void detach(Graph& g, int id) { // 前後をつなぎ直して切り離す
    Node* a = g.get(id); if (!a) return; int to = a->in[0]; if (a->mixer()) for (int v : a->in) if (v != NONE) { to = v; break; }
    std::vector<int> dead;
    for (auto& m : g.n) if (m.mixer() && m.id != id && std::count(m.in.begin(), m.in.end(), id)) {
        bool shared = to <= 0 || std::count(m.in.begin(), m.in.end(), to); for (int v : m.in) shared |= v > 0 && v != id && depends(g, v, to);
        if (!shared) continue; // 枝の途中なら、手前のノードをミキサーへつなぎ直す。枝がこのノードだけなら入力ごと外す
        m.in.erase(std::remove(m.in.begin(), m.in.end(), id), m.in.end()); if (m.in.size() < 2) dead.push_back(m.id); if (m.in.empty()) m.in.push_back(to); }
    replace(g, id, to, true); a = g.get(id); std::fill(a->in.begin(), a->in.end(), (int)NONE); a->key = NONE; a->inv = false;
    for (int d : dead) { int v = g.get(d)->in[0]; replace(g, d, v, true); g.n.erase(std::find_if(g.n.begin(), g.n.end(), [&](Node& q) { return q.id == d; })); } // 入力が1つになったミキサーは不要
}
inline void renumber(Graph& g) { std::map<int, int> m{ { NONE, NONE }, { SOURCE, SOURCE } }; std::vector<int> v; for (auto& a : g.n) v.push_back(a.id); std::sort(v.begin(), v.end()); for (size_t i = 0; i < v.size(); i++) m[v[i]] = (int)i + 1; for (auto& a : g.n) { a.id = m[a.id]; for (int& i : a.in) i = m[i]; a.key = m[a.key]; } g.out = m[g.out]; }
inline void remove(Graph& g, int id) { if (!g.get(id)) return; detach(g, id); g.n.erase(std::find_if(g.n.begin(), g.n.end(), [&](Node& q) { return q.id == id; })); }
// dst の slot 番目 (キーは slot=-1、出力は dst=0) につなぐ。既存の接続は置き換わる
inline bool connect(Graph& g, int src, int dst, int slot) {
    if (dst == SOURCE) { if (!g.get(src)) return false; g.out = src; return true; }
    Node* d = g.get(dst); if (!d || src == dst || (src != SOURCE && (!g.get(src) || depends(g, src, dst)))) return false;
    if (slot < 0) { if (d->mixer() || src == SOURCE || g.get(src)->mixer()) return false; d->key = src; d->inv = true; return true; } // キー入力は初期状態で反転
    if (slot >= (int)d->in.size()) return false; d->in[slot] = src; return true;
}
inline void disconnect(Graph& g, int dst, int slot) { if (dst == SOURCE) { g.out = NONE; return; } if (Node* d = g.get(dst)) { if (slot < 0) { d->key = NONE; d->inv = false; } else if (slot < (int)d->in.size()) d->in[slot] = NONE; } }
inline bool attached(const Graph& g, int id) { const Node* a = g.get(id); if (!a || g.out == id || a->in[0] != NONE) return true; for (auto& q : g.n) if (q.key == id || std::count(q.in.begin(), q.in.end(), id)) return true; return false; }
inline bool insert(Graph& g, int id, int dst, int slot) { // 切り離されたノードを接続線に差し込む
    if (attached(g, id) || g.get(id)->mixer() || slot < 0) return false; int src; if (dst == SOURCE) { src = g.out; g.out = id; } else { Node* d = g.get(dst); if (!d || d->id == id) return false; src = d->in[slot]; d->in[slot] = id; } g.get(id)->in = { src }; return true;
}
inline bool swap(Graph& g, int a, int b) { Node *p = g.get(a), *q = g.get(b); if (!p || !q || p == q || p->mixer() || q->mixer()) return false; std::swap(p->fx, q->fx); std::swap(p->pos, q->pos); std::swap(p->on, q->on); std::swap(p->label, q->label); std::swap(p->used, q->used); return true; }
inline void cleanup(Graph& g) { // 列 = ソースからの距離、行 = 分岐の順
    std::map<int, int> col; std::function<int(int)> depth = [&](int id) -> int { if (id <= 0) return -1; auto it = col.find(id); if (it != col.end()) return it->second; col[id] = 0; const Node* a = g.get(id); int d = -1; for (int v : a->in) d = std::max(d, depth(v)); return col[id] = d + 1; };
    std::set<int> seen; std::set<std::pair<int, int>> cell;
    std::function<void(int, int)> place = [&](int id, int row) { if (id <= 0 || !seen.insert(id).second) return; Node* a = g.get(id); while (cell.count({ depth(id), row })) row++; cell.insert({ depth(id), row }); a->x = depth(id); a->y = row; std::vector<int> in = a->in; for (size_t i = 0; i < in.size(); i++) place(in[i], row + (int)i); };
    place(g.out, 0); int low = 0; for (auto& c : cell) low = std::max(low, c.second + 1); int k = 0; for (auto& a : g.n) if (!seen.count(a.id)) { a.x = k++; a.y = low; } reset_ends(g);
}
}
