// カラグレのコピーと貼り付け
{
    printf("-- コピーと貼り付け\n"); keys(false, false); auto fx0 = fx; auto f0 = focus; focus = true; state = 0;
    check("メニューに2つ登録される", clipcopy && clippaste);
    auto ends = [](const std::wstring& s) { Fx f; f.name = s; f.on = true; f.id = nextid++; return f; };
    auto same_grade = [](const std::vector<Fx>& a, const std::vector<Fx>& b) { std::vector<const Fx*> x, y; for (auto& f : a) if (f.name == NAME) x.push_back(&f); for (auto& f : b) if (f.name == NAME) y.push_back(&f); if (x.size() != y.size()) return false; for (size_t i = 0; i < x.size(); i++) { if (x[i]->on != y[i]->on) return false; for (auto k : { L"ノード接続", L"ノード処理", L"ノード名", L"リフト R", L"彩度", L"カーブ R" }) { auto g = [&](const Fx* f) { auto it = f->v.find(k); return it == f->v.end() ? std::string() : it->second; }; if (g(x[i]) != g(y[i])) return false; } } return true; };
    fx.clear(); for (auto n : { L"動画ファイル", L"標準描画", NAME, NAME, NAME }) fx.push_back(ends(n));
    fx[2].v = { { L"ノード接続", "id=1;t=c;in=0;x=0.00;y=0.00" }, { L"リフト R", "0.1000" }, { L"ノード名", "肌" } }; fx[3].v = { { L"ノード接続", "id=2;t=c;in=1;x=1.00;y=0.00;out=1" }, { L"彩度", "10.0,60.0,直線移動" }, { L"カーブ R", "0,0;0.5,0.7;1,1" } }; fx[4].v = { { L"ノード接続", "id=3;t=c;in=2" } }; fx[4].on = false;
    { pw::Win w = pw::make('c'); w.pan = 0.2; w.tk.v.resize(3); w.tk.keys = { 0, 2 }; fx[2].v[L"ウィンドウ"] = pw::format({ w }); }
    auto src = fx; for (auto& o : more) o.clear();
    more[0] = { ends(L"動画ファイル"), ends(L"標準描画") }; more[1] = { ends(L"動画ファイル"), ends(L"ぼかし"), ends(NAME), ends(L"縁取り"), ends(NAME) }; more[1][2].v[L"彩度"] = "99"; more[2] = { ends(L"音声ファイル"), ends(L"音声再生") };
    auto m2 = more[2]; auto at = [&](int f, std::vector<int> s) { focused = f; selected = s; };
    auto popup = [](bool) { HMENU m = CreatePopupMenu(), in = CreatePopupMenu(); AppendMenuW(in, MF_STRING, 501, L"カラグレ専用画面の切り替え"); AppendMenuW(in, MF_STRING, 502, L"カラグレをコピー"); AppendMenuW(in, MF_STRING, 503, L"カラグレを貼り付け"); AppendMenuW(m, MF_STRING, 9, L"切り取り"); AppendMenuW(m, MF_POPUP, (UINT_PTR)in, L"プラグイン");
        TrackPopupMenu(m, 0, 0, 0, 0, nullptr, nullptr); TrackPopupMenu(m, 0, 0, 0, 0, nullptr, nullptr); std::string s; for (int i = 0, n = GetMenuItemCount(m); i < n; i++) { UINT id = GetMenuItemID(m, i); s += id == (UINT)-1 ? "P" : id == 0 ? "-" : std::to_string(id); if (id && !GetSubMenu(m, i) && GetMenuState(m, i, MF_BYPOSITION) & MF_GRAYED) s += "x"; s += " "; } DestroyMenu(m); return s; }; // 持ち主の窓が無いので、画面には出ない
    { auto s = popup(false); check("右クリックの一番上に3つ並び、コピー前は貼り付けが灰色", s == "501 502 503x - 9 P ", s.c_str()); }
    at(2, { 2 }); auto m0 = more[0]; int e0 = edits; clippaste(nullptr); check("コピーする前の貼り付けは何もしない", edits == e0 && same(m0, more[0]));
    at(1, { 1 }); clipcopy(nullptr); check("コピーは設定を変えない", same(src, fx) && edits == e0); { auto s = popup(true); check("コピーすると貼り付けを選べる", s == "501 502 503 - 9 P ", s.c_str()); }
    at(2, { 2, 3, 4 }); clippaste(nullptr); check("複数にまとめて貼れて、編集は1回", edits == e0 + 1 && same_grade(src, more[0]) && same_grade(src, more[1]));
    check("元からあるノードは残らない", std::none_of(more[1].begin(), more[1].end(), [](const Fx& f) { auto it = f.v.find(L"彩度"); return it != f.v.end() && it->second == "99"; }));
    { std::wstring s; for (auto& f : more[1]) s += f.name == NAME ? L"N" : f.name.substr(0, 1); check("他の効果の順番は変わらず、前のノードの位置に入る", s == L"動ぼNNN縁", narrow8(s).c_str()); }
    check("付けられない物は元のまま", same(m2, more[2]) && same(src, fx));
    { auto l = pw::parse(more[0][2].v[L"ウィンドウ"]); check("ウィンドウは写り、追跡の動きは写らない", l.size() == 1 && l[0].tk.empty() && fabs(l[0].pan - 0.2) < 1e-6 && !pw::parse(src[2].v[L"ウィンドウ"])[0].tk.empty()); }
    more[0] = m0; sections[1] = 3; clippaste(nullptr); check("中間点の数が違う相手には、止めた値を入れる", more[0][3].v[L"彩度"] == "0.2500" && more[0][3].v[L"カーブ R"] == "0,0;0.5,0.7;1,1", more[0][3].v[L"彩度"].c_str()); sections[1] = 1;
    more[0] = m0; auto m1 = more[1]; at(2, { 3 }); clippaste(nullptr); check("右クリックした物が選択の外なら、それだけに貼る", same_grade(src, more[0]) && same(m1, more[1]));
    auto b0 = more[0]; brokenset = true; clippaste(nullptr); brokenset = false; check("途中で失敗したら元のノードを残す", same(b0, more[0]));
    state = 1; e0 = edits; clippaste(nullptr); check("再生中は貼らない", edits == e0); state = 0;
    at(4, { 4 }); clipcopy(nullptr); more[0] = m0; at(2, { 2 }); clippaste(nullptr); check("ノードの無い物をコピーしても、前の分は消えない", same_grade(src, more[0]));
    at(1, { 1 }); clippaste(nullptr); check("自分自身に貼ってもノードは増えない", same_grade(src, fx) && fx.size() == src.size());
    // ---- ノードエディターのコピペ
    {
        auto NK = [&](UINT vk, bool shift = false) { keys(true, shift); SendMessageW(nw, WM_KEYDOWN, vk, 0); keys(false, false); notify(); shot(L"tmp.png", 700, 300, nw); };
        auto NP = [&](int id) { UpdateWindow(nw); LRESULT r = SendMessageW(nw, WM_APP + 99, id, 0); return POINT{ (short)LOWORD(r), (short)HIWORD(r) }; };
        auto pick = [&](int id, bool add = false) { shot(L"tmp.png", 700, 300, nw); POINT q = NP(id); LPARAM l = MAKELPARAM(q.x, q.y); WPARAM k = add ? MK_CONTROL : 0; SendMessageW(nw, WM_LBUTTONDOWN, k, l); SendMessageW(nw, WM_LBUTTONUP, k, l); notify(); };
        auto shape = [&](std::vector<Fx>& l) { std::vector<ng::Raw> r; for (auto& f : l) if (f.name == NAME) r.push_back({ f.v[L"ノード接続"], f.on, f.v[L"ノード名"], f.id, 0 }); auto g = ng::load(r); std::sort(g.n.begin(), g.n.end(), [](auto& a, auto& b) { return a.id < b.id; }); std::string s; for (auto& a : g.n) { s += std::to_string(a.id) + a.type; for (int v : a.in) s += "," + std::to_string(v); if (a.key > 0) s += "k" + std::to_string(a.key); s += " "; } return s + ">" + std::to_string(g.out); };
        auto node = [&](std::vector<Fx>& l, int id) -> Fx& { for (auto& f : l) if (f.name == NAME && f.v[L"ノード接続"].find("id=" + std::to_string(id) + ";") == 0) return f; static Fx none; return none; };
        at(1, { 1 }); fx = src; fx[3].v[L"ノード接続"] = "id=2;t=c;in=1;x=1.00;y=0.00"; fx[4].v[L"ノード接続"] = "id=3;t=c;in=2;x=2.00;y=0.00;out=1"; fx[4].on = true; objid++; notify(); pick(1); auto n0 = fx; int e1 = edits; NK('C'); check("ノードのコピーは設定を変えない", same(n0, fx) && edits == e1);
        pick(2); NK('V'); check("Ctrl+Vで、選んだノードの調整を置き換える", node(fx, 2).v[L"リフト R"] == "0.1000" && node(fx, 2).v[L"ウィンドウ"] == node(fx, 1).v[L"ウィンドウ"] && node(fx, 2).v[L"ノード名"] != "肌" && shape(fx) == "1c,0 2c,1 3c,2 >3", shape(fx).c_str()); check("貼り付けは編集1回", edits == e1 + 1);
        fx = n0; notify(); pick(2); e1 = edits; NK('V', true); check("Ctrl+Shift+Vで、後ろに新しいノードとして足す", shape(fx) == "1c,0 2c,1 3c,4 4c,2 >3" && node(fx, 4).v[L"リフト R"] == "0.1000" && node(fx, 4).v[L"ノード名"] == "肌" && edits == e1 + 1, shape(fx).c_str());
        fx = n0; notify(); pick(1); pick(2, true); NK('C'); pick(3); NK('V'); check("複数のノードは、つながりごと貼れる", shape(fx) == "1c,0 2c,1 3c,2 4c,3 5c,4 >5" && node(fx, 5).v[L"カーブ R"] == node(fx, 2).v[L"カーブ R"], shape(fx).c_str()); shot(L"node_paste.png", 700, 300, nw);
        more[0] = m0; at(2, { 2 }); objid++; notify(); shot(L"tmp.png", 700, 300, nw); NK(86); check("ノードの無い別の動画へも貼れる", shape(more[0]) == "1c,0 2c,1 >2" && pw::parse(node(more[0], 1).v[L"ウィンドウ"])[0].tk.empty(), shape(more[0]).c_str());
        // 枝分かれごと写す
        at(1, { 1 }); fx = src; fx[2].v[L"ノード接続"] = "id=1;t=c;in=0;x=0.00;y=0.00"; fx[3].v[L"ノード接続"] = "id=2;t=c;in=0;x=0.00;y=1.00"; fx[4].v = { { L"ノード接続", "id=3;t=p;in=1,2;x=1.00;y=0.00;out=1" } }; fx[4].on = true; objid++; notify(); pick(1); pick(2, true); pick(3, true); NK('C'); more[0] = m0; at(2, { 2 }); objid++; notify(); shot(L"tmp.png", 700, 300, nw); NK('V'); check("パラレルの枝分かれごと写る", shape(more[0]) == "1c,0 2c,0 3p,1,2 >3", shape(more[0]).c_str());
        // 4Kなどで途中の結果が消えた時の知らせ
        SCRIPT_MODULE_FUNCTION* sf = nullptr; for (auto* q = mod->functions; q->name; q++) if (!wcscmp(q->name, L"short")) sf = q; static double who; static int onoff; SCRIPT_MODULE_PARAM sp{}; sp.get_param_double = [](int) { return who; }; sp.get_param_int = [](int) { return onoff; };
        at(1, { 1 }); objid++; notify(); who = -(double)fx[3].id; onoff = 1; sf->func(&sp); notify(); shot(L"node_lost.png", 860, 300, nw); onoff = 0; sf->func(&sp); notify();
        fx = src;
    }
    { at(1, { 1 }); clipcopy(nullptr); HWND w = nullptr; EnumThreadWindows(GetCurrentThreadId(), [](HWND h, LPARAM q) -> BOOL { wchar_t c[32]; GetClassNameW(h, c, 32); if (!wcscmp(c, L"ColorGradeTip")) *(HWND*)q = h; return TRUE; }, (LPARAM)&w); RECT k{}; if (w) GetClientRect(w, &k); check("お知らせの札がある", w && k.right > 150); if (w) shot(L"clip_tip.png", k.right, k.bottom, w); }
    at(1, {}); fx = fx0; focus = f0; notify();
}
