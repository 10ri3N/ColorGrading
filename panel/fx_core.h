#pragma once
// ノードに付けるエフェクトの一覧と、設定の文字列。映像の処理は カラーグレーディング.anm2 の fx の部分。名前の並びは両方で合わせること
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <algorithm>
#include <string>
namespace fx {
struct Param { const wchar_t* name; double lo, hi, def; bool whole = false; }; // whole=整数だけ
struct Kind { const char* id; const wchar_t *name, *group; int n; Param p[5]; const wchar_t* note = nullptr; };
static const Kind kKind[] = {
    { "glow", L"グロー", L"ライト", 5, { { L"しきい値", 0, 100, 60 }, { L"広がり", 0, 100, 35 }, { L"強さ", 0, 200, 70 }, { L"色の温かさ", -100, 100, 0 }, { L"光の彩度", 0, 200, 100 } } },
    { "rays", L"光線", L"ライト", 5, { { L"しきい値", 0, 100, 70 }, { L"長さ", 0, 100, 50 }, { L"強さ", 0, 200, 80 }, { L"光源の位置 X", 0, 100, 50 }, { L"光源の位置 Y", 0, 100, 20 } } },
    { "haze", L"もや", L"ライト", 3, { { L"強さ", 0, 100, 40 }, { L"広がり", 0, 100, 50 }, { L"白さ", 0, 100, 15 } } },
    { "flare", L"レンズフレア", L"ライト", 5, { { L"光源の位置 X", 0, 100, 25 }, { L"光源の位置 Y", 0, 100, 25 }, { L"強さ", 0, 200, 70 }, { L"大きさ", 0, 100, 50 }, { L"色の温かさ", -100, 100, 0 } } },
    { "ghost", L"レンズ反射", L"ライト", 5, { { L"しきい値", 0, 100, 70 }, { L"強さ", 0, 200, 60 }, { L"ぼかし", 0, 100, 30 }, { L"広がり", 0, 100, 50 }, { L"色づき", 0, 100, 50 } } },
    { "star", L"光の筋（回折）", L"ライト", 5, { { L"しきい値", 0, 100, 70 }, { L"長さ", 0, 100, 40 }, { L"強さ", 0, 200, 80 }, { L"羽根の枚数", 4, 9, 6, true }, { L"角度", -180, 180, 15 } } },
    { "gauss", L"ブラー（ガウス）", L"ブラー", 2, { { L"強さ", 0, 100, 25 }, { L"横 ← → 縦", -100, 100, 0 } } },
    { "box", L"ブラー（ボックス）", L"ブラー", 2, { { L"強さ", 0, 100, 25 }, { L"横 ← → 縦", -100, 100, 0 } } },
    { "lens", L"ブラー（レンズ）", L"ブラー", 4, { { L"大きさ", 0, 100, 30 }, { L"羽根の枚数", 3, 9, 6, true }, { L"光の強調", 0, 100, 30 }, { L"角度", -180, 180, 0 } } },
    { "line", L"ブラー（方向）", L"ブラー", 2, { { L"長さ", 0, 100, 30 }, { L"角度", -180, 180, 0 } } },
    { "zoom", L"ブラー（放射）", L"ブラー", 3, { { L"強さ", 0, 100, 25 }, { L"中心 X", 0, 100, 50 }, { L"中心 Y", 0, 100, 50 } } },
    { "mosaic", L"モザイク", L"ブラー", 1, { { L"大きさ", 1, 100, 20 } } },
    { "chroma", L"色ずれ（色収差）", L"レンズ・質感", 1, { { L"強さ", -100, 100, 25 } } },
    { "grain", L"フィルム粒子", L"レンズ・質感", 3, { { L"強さ", 0, 100, 30 }, { L"粒の大きさ", 0, 100, 25 }, { L"色つき", 0, 100, 0 } } },
    { "remove", L"オブジェクト除去", L"修復", 4, { { L"写す場所 横", -100, 100, 20 }, { L"写す場所 縦", -100, 100, 0 }, { L"別のコマから", -120, 120, 0, true }, { L"なじませ", 0, 100, 100 } }, L"消したい物を「ウィンドウ」で囲んでください。横・縦を0にすると、まわりの色で埋めます" },
    { "dust", L"ゴミ取り（自動）", L"修復", 2, { { L"感度", 0, 100, 50 }, { L"最大の大きさ", 0, 100, 30 } }, L"1コマだけの小さなゴミや傷を消します。動画ファイル専用。最初のノードに付けるのがおすすめです" },
};
constexpr int KINDS = (int)(sizeof(kKind) / sizeof(kKind[0]));
struct Set { int kind = -1; double v[5]{}; };
inline Set make(int k) { Set s; if (k < 0 || k >= KINDS) return s; s.kind = k; for (int i = 0; i < kKind[k].n; i++) s.v[i] = kKind[k].p[i].def; return s; }
inline Set parse(const std::string& s) { // "名前;値;値..."
    size_t e = std::min(s.find(';'), s.size()); Set r; for (int k = 0; k < KINDS; k++) if (s.compare(0, e, kKind[k].id) == 0 && strlen(kKind[k].id) == e) r = make(k); if (r.kind < 0) return r;
    const Kind& k = kKind[r.kind]; for (int i = 0; i < k.n && e < s.size(); i++) { size_t p = e + 1; e = std::min(s.find(';', p), s.size()); std::string t = s.substr(p, e - p); char* q; double v = strtod(t.c_str(), &q); if (q != t.c_str() && isfinite(v)) r.v[i] = std::clamp(k.p[i].whole ? round(v) : v, k.p[i].lo, k.p[i].hi); } return r;
}
inline std::string format(const Set& s) { if (s.kind < 0) return ""; std::string r = kKind[s.kind].id; for (int i = 0; i < kKind[s.kind].n; i++) { char t[32]; snprintf(t, 32, ";%.1f", round(s.v[i] * 10) / 10 + 0.0); r += t; } return r; }
}
