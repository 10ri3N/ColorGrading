// ウィンドウの形の計算と保存形式を確認し、GPUの結果と比べるための見本を書き出す
#include <stdio.h>
#include <random>
#include "window_core.h"
#include "page_core.h"
using namespace pw;
static int fails = 0;
static void check(const char* n, bool ok, double v = 0) { fails += !ok; printf("%s  %s %g\n", ok ? "OK" : "NG", n, v); }
int main() {
    std::mt19937 g(5); auto R = [&](double a, double b) { return std::uniform_real_distribution<double>(a, b)(g); }; const int W = 64, H = 36; FILE* f = fopen("windows.txt", "w"); double worst = 0; bool same = true;
    for (int k = 0; k < 160; k++) {
        std::vector<Win> l; int n = k < 60 ? 1 : 1 + g() % 5; for (int i = 0; i < n; i++) {
            Win w = make("lcpbg"[k < 60 ? k % 5 : g() % 5]); w.size = R(30, 66); w.asp = R(30, 70); w.pan = R(10, 90); w.tilt = R(10, 90); w.rot = R(-180, 180); w.op = g() % 3 ? 100 : R(0, 100); w.inv = g() % 4 == 0; w.sub = i && g() % 3 == 0; w.on = k < 60 || g() % 6; for (double& s : w.soft) s = g() % 4 ? R(0, 40) : 0;
            if (w.t == 'l' || w.t == 'p') for (auto& q : w.p) q.p = q.p + V{ R(-.15, .15), R(-.15, .15) }; if (w.t == 'l' && g() % 5 == 0) std::swap(w.p[1], w.p[2]); // 交差した四角
            if (w.t == 'p') for (int j = 0; j < 4; j++) split(w, g() % w.p.size(), R(.1, .9)), w.p[g() % w.p.size()].p = { R(-.3, .3), R(-.3, .3) };
            if (w.t == 'b') { int c = 2 + g() % 7; for (int j = 0; j < c; j++) w.p.push_back({ { R(-.3, .3), R(-.3, .3) }, g() % 3 ? V{ R(-.1, .1), R(-.1, .1) } : V{}, g() % 3 ? V{ R(-.1, .1), R(-.1, .1) } : V{} }); w.closed = g() % 6 != 0; } if (k >= 80 && g() % 2) { w.tk.start = (int)(g() % 9) - 4; w.tk.pos = 1.5; for (int j = 0; j < 12; j++) w.tk.v.push_back(tk::snap({ R(-.3, .3), R(-.3, .3), R(-.6, .6), R(-90, 90) })); w.tk.keys = { w.tk.start }; } l.push_back(w);
        }
        Motion m; if (k % 2) m = { R(-10, 10), R(-10, 10), R(50, 180), R(-90, 90) }; std::string s = format(l); l = parse(s); same &= format(l) == s; bool any = false; for (auto& w : l) any |= usable(w);
        std::vector<Win> e; int at = (int)(g() % 14); for (auto& w : l) e.push_back(moved(w, w.tk.at(at + 6), m, W, H)); /* 頭を0.2秒(30コマ/秒で6コマ)切り詰めた動画 */ fprintf(f, "%d#%s#%.10g %.10g %.10g %.10g#%d#", at, s.c_str(), m.x, m.y, m.zoom, m.rot, any); for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) fprintf(f, "%.5f ", combined(e, m, W, H, { (x + .5 - W / 2.) / H, (y + .5 - H / 2.) / H })); fprintf(f, "\n");
    }
    fclose(f); check("保存した文字列を読み直しても同じ", same);
    { Win w = make('c'); w.name = "顔|a;b=50%\\n"; auto l = parse(format({ w, make('g') })); check("名前の記号が形式を壊さない", l.size() == 2 && l[0].name == w.name && l[1].t == 'g'); }
    { bool ok = true; for (int k = 0; k < 300; k++) { Win w = make("lcpg"[k % 4]); w.pan = R(20, 80); w.tilt = R(20, 80); w.rot = R(-90, 90); w.size = R(40, 60); w.tk.start = 0; for (int j = 0; j < 20; j++) w.tk.v.push_back(tk::snap({ R(-.3, .3), R(-.3, .3), R(-.6, .6), R(-90, 90) })); w.tk.keys = { 0 }; Motion m{ R(-50, 50), R(-50, 50), R(50, 150), R(-40, 40) }; int f = 1 + (int)(g() % 18); tk::Sim t = w.tk.at(f); Win e = moved(w, t, m, 1920, 1080), n = e; n.pan += R(-9, 9); n.tilt += R(-9, 9); n.size += R(-3, 3); n.rot += R(-20, 20); bool fr = k & 1; if (!fr) n.soft[0] = R(0, 9); edit(w, e, n, t, m, 1920, 1080, fr, f); Win z = moved(w, w.tk.at(f), m, 1920, 1080); ok &= fabs(z.pan - n.pan) < .01 && fabs(z.tilt - n.tilt) < .01 && fabs(z.size - n.size) < .01 && fabs(z.rot - n.rot) < .01 && (fr || fabs(z.soft[0] - n.soft[0]) < .01); } check("追跡中の図形を直すと、見た目どおりに反映される", ok); }
    check("壊れた文字列でも落ちない", parse("t=;;|p=1 2|t=l;p=1 2|xx|t=c;s=abc|").size() == 1);
    auto diff = [&](Win a, Win b) { double d = 0; for (int i = 0; i < 4000; i++) { V p{ R(-.9, .9), R(-.5, .5) }; d = std::max(d, fabs(mask(a, {}, 1920, 1080, p) - mask(b, {}, 1920, 1080, p))); } return d; };
    { Win a = make('b'); a.closed = true; a.pan = 60; a.asp = 60; a.rot = 30; a.soft[0] = a.soft[1] = 8; for (int i = 0; i < 6; i++) a.p.push_back({ { .25 * cos(i * 1.047) + .05, .2 * sin(i * 1.047) }, { .06 * sin(i * 1.047), -.06 * cos(i * 1.047) }, { -.06 * sin(i * 1.047), .06 * cos(i * 1.047) } }); Win b = a; recenter(b, 1920, 1080); check("基準点を移しても形が変わらない", diff(a, b) < 1e-3, diff(a, b)); b = a; split(b, 2, .3); check("曲線に点を足しても形が変わらない", diff(a, b) < .02, diff(a, b)); }
    { Win a = make('c'); a.soft[0] = 10; a.asp = 60; Win b = a; to_bezier(b); double d = diff(a, b); check("円をカーブに変えてもほぼ同じ", d < .05, d); a = make('l'); a.soft[0] = a.soft[1] = a.soft[2] = a.soft[3] = 0; b = a; to_bezier(b); d = 0; for (int i = 0; i < 4000; i++) { V p{ R(-.2, .2), R(-.14, .14) }; d = std::max(d, fabs(mask(a, {}, 1920, 1080, p) - mask(b, {}, 1920, 1080, p))); } check("四角をカーブに変えても中は同じ", d < 1e-9, d); }
    { std::string now = "[Window.preview]\r\nleft=0.1\r\nhide=0\r\narea=2\r\n[Window.scene.list]\r\nhide=0\r\n[Window.edit]\r\nhide=0\r\n", c = page::make(now); auto s = page::parse(c); int shown = 0; bool scene = false; for (auto& a : s) for (auto& k : a.v) if (k.first == "hide") { shown += k.second == "0"; if (a.name == "Window.scene.list") scene = k.second == "1"; } check("専用画面は必要な窓だけを表示", shown == 6 && scene && s.size() == 10, shown);
      check("専用画面のまま終わったことを配置から見分ける", page::stuck(c, c, now) && !page::stuck(now, c, now) && !page::stuck(c, c, c) && !page::stuck("", c, now) && !page::stuck(c + "[Window.new]\r\nhide=0\r\n", "", now) && page::stuck(c + "[Window.new]\r\nhide=0\r\n", c, now));
      { std::string moved = c; size_t k = moved.find("left=0.550000"); moved.replace(k, 13, "left=0.600000"); check("専用画面の配置は、専用画面で終えた時だけ写す", page::sync(c, now, now) == c && page::sync(c, moved, now) == moved && page::broken(now) && page::broken("") && !page::broken(c)); }
      std::string m = page::merge(c, now + "[Window.new]\r\nhide=0\r\n"); check("後から増えた窓は専用画面では隠す", m.find("[Window.new]\r\nhide=1") != m.npos && page::merge(c, now) == c); }
    printf("異常 %d\n", fails); return fails != 0;
}
