// ノイズ除去のページの試験 (test_panel.cpp から読み込む)
{
    enum { PAGE = 16, TOGGLE = 18, CHOICE = 19, NRN = 62, NRT = 63, NRR = 67, NRS = 68, NRV = 71 }; auto ch = [](int i, int v) { return (i - 62) * 8 + v; };
    movie = true; objid = 92; fx.clear(); fx.push_back({ NAME, {}, true, 9701 }); notify(); shot(L"tmp.png", 760, 340); click(PAGE, 4); shot(L"noise0.png", 760, 340);
    check("コマ数が「なし」の間は時間の強さを触れない", pos(NAMEK, NRT).x == 0 && pos(NAMEK, NRS).x > 0);
    undos.clear(); click(CHOICE, ch(NRN, 2)); check("コマ数を選ぶと控えめな強さが入り、取り消しは1回分", val(L"前後のコマ数") == 2 && val(L"時間 輝度") == 25 && val(L"時間 色") == 25 && undos.size() == 1, std::to_string(undos.size()).c_str()); shot(L"noise1.png", 760, 340);
    POINT c = pos(NAMEK, NRT); undos.clear(); dragto(c.x, c.y, c.x + 72, c.y); check("時間の輝度をドラッグ", fabs(val(L"時間 輝度") - 45) < 1 && undos.size() == 1, std::to_string(val(L"時間 輝度")).c_str());
    click(CHOICE, ch(NRN, 3)); check("強さが入っていれば上書きしない", val(L"前後のコマ数") == 3 && fabs(val(L"時間 輝度") - 45) < 1);
    click(CHOICE, ch(NRR, 3)); c = pos(NAMEK, NRS + 1); dragto(c.x, c.y, c.x + 108, c.y); check("空間の範囲と色", val(L"空間 範囲") == 3 && fabs(val(L"空間 色") - 30) < 1, std::to_string(val(L"空間 色")).c_str());
    { SCRIPT_MODULE_FUNCTION* sf = nullptr; for (auto* q = mod->functions; q->name; q++) if (!wcscmp(q->name, L"short")) sf = q; static int flag; static double who; SCRIPT_MODULE_PARAM q{}; q.get_param_double = [](int) { return who; }; q.get_param_int = [](int) { return flag; }; who = 9701;
      auto bytes = [](const wchar_t* n) { std::string s; if (FILE* f = _wfopen(n, L"rb")) { char b[4096]; size_t k; while ((k = fread(b, 1, sizeof b, f)) > 0) s.append(b, k); fclose(f); } return s; };
      shot(L"noise_4k0.png", 760, 340); flag = 1; if (sf) sf->func(&q); shot(L"noise_4k.png", 760, 340); check("4Kで時間方式を飛ばした時に知らせる", sf && !bytes(L"noise_4k0.png").empty() && bytes(L"noise_4k.png") != bytes(L"noise_4k0.png")); flag = 0; if (sf) sf->func(&q); shot(L"tmp4k.png", 760, 340); check("足りたら知らせを消す", bytes(L"tmp4k.png") == bytes(L"noise_4k0.png")); }
    click(TOGGLE, NRV); check("除いたノイズの表示", val(L"除いたノイズを表示") == 1); shot(L"noise2.png", 760, 340); shot(L"noise_s.png", 300, 420); shot(L"noise_520.png", 520, 330); shot(L"noise_1.png", 1, 1); movie = false; notify(); shot(L"noise3.png", 760, 340); movie = true;
    click(RESETALL); shot(L"tmp.png", 760, 340); check("全てリセットで戻る", val(L"前後のコマ数") == 0 && val(L"時間 輝度") == 0 && val(L"空間 範囲") == 2 && val(L"除いたノイズを表示") == 0 && (val(L"動きの許容") == 50 || val(L"動きの許容") == -999), (std::to_string(val(L"前後のコマ数")) + " " + std::to_string(val(L"時間 輝度")) + " " + std::to_string(val(L"空間 範囲")) + " " + std::to_string(val(L"除いたノイズを表示")) + " " + std::to_string(val(L"動きの許容"))).c_str()); click(PAGE, 0); movie = false;
}
