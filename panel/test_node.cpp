// ノードの編集操作と、処理順への変換のテスト。nodes.txt は test_grade.py が実際の色で照合する
#include <math.h>
#include <stdio.h>
#include <random>
#include "node_core.h"
using namespace ng;
static int fails = 0; static void check(const char* n, bool ok, const std::string& i = "") { fails += !ok; printf("%s  %s %s\n", ok ? "OK" : "NG", n, i.c_str()); }
static std::string dump(const Graph& g) { std::string s; for (auto& a : g.n) { s += std::to_string(a.id) + a.type + "("; for (int v : a.in) s += std::to_string(v) + " "; s += a.key != NONE ? "k" + std::to_string(a.key) + ")" : ")"; } return s + "->" + std::to_string(g.out); }
static Graph reload(const Graph& g, const Plan& p) { std::vector<Raw> r; for (int id : p.order) { const Node* a = g.get(id); r.push_back({ format(g, *a), a->on, a->label, a->fx, a->used }); } return load(r); }
int main() {
    system("chcp 65001 >nul");
    Graph g = load({ { "", true, "", 11, 0 }, { "", true, "", 12, 0 } }); Plan p = compile(g);
    check("従来の効果は直列として読む", dump(g) == "1c(0 )2c(1 )->2", dump(g)); check("直列だけなら指示は不要", p.ok && p.exec[1].empty() && p.exec[2].empty());
    Graph a = g; int n = add_serial(a, 1); check("シリアル", dump(a) == "1c(0 )2c(3 )3c(1 )->2" && compile(a).order == std::vector<int>{ 1, 3, 2 }, dump(a));
    a = g; add_before(a, 1); check("前に追加", dump(a) == "1c(3 )2c(1 )3c(0 )->2", dump(a));
    a = g; n = add_mix(a, 1, 'p'); check("パラレル: 同じ入力から分岐しミキサーへ", dump(a) == "1c(0 )2c(4 )3c(0 )4p(1 3 )->2" && n == 3, dump(a));
    add_mix(a, 1, 'p'); check("さらに足すと同じミキサーに入る", a.get(4)->in == std::vector<int>{ 1, 3, 5 }, dump(a)); add_mix(a, 2, 'l'); check("最後のノードにレイヤーを足すとミキサーが出力になる", a.get(a.out)->type == 'l', dump(a));
    a = g; add_outside(a, 1); check("アウトサイド: キーを反転して受け取る", a.get(3)->key == 1 && a.get(3)->inv && a.get(3)->in[0] == 1); { auto q = compile(a); check("アウトサイドの指示", q.exec[1] == "k=1" && q.exec[3] == "key=1;inv=1", q.exec[1] + " / " + q.exec[3]); }
    a = g; add_mix(a, 1, 'p'); remove(a, 3); check("枝を消すと不要なミキサーも消える", dump(a) == "1c(0 )2c(1 )->2", dump(a)); a = g; add_mix(a, 2, 'l'); add_outside(a, 3); remove(a, 5); check("枝の途中を消すと手前がミキサーにつながる", dump(a) == "1c(0 )2c(1 )3c(1 )4l(2 3 )->4", dump(a)); a = g; remove(a, 2); check("最後のノードを消すと前が出力になる", dump(a) == "1c(0 )->1");
    a = g; n = add_serial(a, 1); detach(a, n); check("抽出: 前後がつながり、本体は残る", dump(a) == "1c(0 )2c(1 )3c(-1 )->2" && compile(a).ok && !attached(a, 3)); check("接続線へ差し込む", insert(a, 3, 2, 0) && dump(a) == "1c(0 )2c(3 )3c(1 )->2");
    check("循環する接続を拒否", !connect(a, 2, 1, 0) && !connect(a, 1, 1, 0)); disconnect(a, 3, 0); check("途中が切れたらグレード全体を止める", !compile(a).ok && compile(a).exec[1] == "op=skip");
    a = g; a.n[0].on = false; check("無効なノードは素通し", compile(a).exec[1] == "op=skip" && compile(a).exec[2].empty()); a.bypass = true; check("全バイパス", compile(a).exec[2] == "op=skip" && reload(a, compile(a)).bypass);
    a = g; swap(a, 1, 2); check("入れ替え: つながりはそのままで中身が替わる", a.get(1)->fx == 12 && dump(a) == dump(g)); check("壊れた文字列・重複idで落ちない", load({ { "id=1;in=99,,x;key=7", true, "", 1, 0 }, { "id=1;t=p;in=", true, "", 2, 0 }, { ";;==;id=-5", true, "", 3, 0 } }).n.size() == 3);
    { Graph q = load({ { "id=4;t=c;in=0;out=1", true, "", 1, 0 }, { "", true, "", 2, 0 } }); check("AviUtl2側で足した効果は末尾につながる", q.get(q.out)->fx == 2 && q.get(q.out)->in[0] == 4, dump(q)); }
    std::mt19937 rg(7); auto R = [&](int k) { return (int)(rg() % k); }; bool rt = true, ord = true, lay = true; FILE* f = nullptr; fopen_s(&f, "nodes.txt", "w"); if (!f) return 1;
    for (int c = 0; c < 400; c++) {
        Graph q = load({ { "", true, "", 1, 0 } }); int fx = 2, ops = 1 + R(9);
        for (int i = 0; i < ops; i++) {
            int id = q.n[R((int)q.n.size())].id; switch (R(12)) { case 0: case 1: add_serial(q, id); break; case 2: add_before(q, id); break; case 3: case 4: add_mix(q, id, 'p'); break; case 5: case 6: add_mix(q, id, 'l'); break; case 7: add_outside(q, id); break; case 8: if (q.n.size() > 2) { remove(q, id); if (R(2)) renumber(q); } break; case 9: q.get(id)->on ^= 1; break; case 10: connect(q, q.n[R((int)q.n.size())].id, id, R(3) - 1); break; case 11: if (q.get(id)->mixer()) q.get(id)->mode = R(13); else append(q); break; }
            for (auto& z : q.n) if (!z.fx) z.fx = fx++; Plan z = compile(q); Graph back = reload(q, z); q = back; }
        Plan z = compile(q); std::set<int> seen{ 0, -1 }; for (int id : z.order) { for (int v : q.get(id)->in) ord &= seen.count(v) > 0; ord &= seen.count(q.get(id)->key) > 0; seen.insert(id); } rt &= dump(reload(q, z)).size() == dump(q).size() && reload(q, z).out == q.out;
        Graph u = q; cleanup(u); std::set<std::pair<double, double>> xy; for (auto& v : u.n) lay &= xy.insert({ v.x, v.y }).second;
        if (c < 60) { fprintf(f, "%d %d", q.out, z.ok); for (int id : z.order) { const Node* v = q.get(id); fprintf(f, "|%d %c %d %d %d %d ", id, v->type, v->key, v->inv, v->mode, v->on); for (size_t i = 0; i < v->in.size(); i++) fprintf(f, "%s%d", i ? "," : "", v->in[i]); fprintf(f, " [%s]", z.exec[id].c_str()); } fputs("\n", f); }
    }
    fclose(f); check("ランダムな編集400通り: 入力元が必ず先に処理される", ord); check("保存と読み直しで変わらない", rt); check("整列で重ならない", lay); printf("異常 %d\n", fails); return fails;
}
