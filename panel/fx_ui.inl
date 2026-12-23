// エフェクトのページ (panel.cpp から読み込む)。左=種類、右=選んだエフェクトの設定
static void fx_value(int i, double v) { if (g_fx.kind < 0) return; auto& p = fx::kKind[g_fx.kind].p[i]; v = std::clamp(p.whole ? round(v) : round(v * 10) / 10, p.lo, p.hi) + 0.0; if (v == g_fx.v[i]) return; g_fx.v[i] = v; g_xdirty = true; InvalidateRect(g_hwnd, nullptr, FALSE); }
static float fx_page(Graphics& g, const Font& f, float x, float y, float w, bool on, float s) {
    const float row = 23 * s; const bool wide = w >= 430 * s; const float lw = wide ? (w >= 640 * s ? 312 : 200) * s : w, bh = 21 * s; auto head = [&](const wchar_t* t, float px, float py, float pw) { text(g, f, t, RectF(px, py, pw, 20 * s), gray(on ? 200 : 90), StringAlignmentNear); Pen p(gray(62), 1); g.DrawLine(&p, px, py + 20 * s, px + pw, py + 20 * s); };
    y += 3 * s; float py = y; const int cols = std::max(1, (int)(lw / (99 * s))); const float bw = lw / cols;
    for (int k = 0; k < fx::KINDS;) { // 種類の一覧。押すとこのノードに付く
        const wchar_t* gr = fx::kKind[k].group; text(g, f, gr, RectF(x, py, lw, 17 * s), gray(on ? 140 : 80), StringAlignmentNear); py += 18 * s; int n = 0;
        for (; k < fx::KINDS && fx::kKind[k].group == gr; k++, n++) button(g, f, fx::kKind[k].name, RectF(x + bw * (n % cols), py + (bh + 2 * s) * (n / cols), bw - 3 * s, bh), XPICK, k, on, g_fx.kind == k); py += (bh + 2 * s) * ((n + cols - 1) / cols) + 3 * s;
    }
    float rx = wide ? x + lw + 14 * s : x, ry = wide ? y : py + 6 * s, rw = wide ? w - lw - 14 * s : w;
    if (g_fx.kind < 0) { head(L"設定", rx, ry, rw); text(g, f, on ? L"エフェクトを選ぶと、ここに設定が出ます" : L"補正ノードを選んでください", RectF(rx, ry + 26 * s, rw, row), gray(on ? 150 : 90), StringAlignmentNear); return std::max(py, ry + 54 * s); }
    const fx::Kind& k = fx::kKind[g_fx.kind]; head(k.name, rx, ry, rw); button(g, f, L"外す", RectF(rx + rw - 40 * s, ry, 40 * s, 18 * s), XOFF, 0, on); button(g, f, L"↺", RectF(rx + rw - 62 * s, ry, 20 * s, 18 * s), XRESET, 0, on);
    const float nw = std::min(100 * s, rw * .34f), vw = 48 * s, sw = std::min(rw, 460 * s);
    for (int i = 0; i < k.n; i++) {
        const fx::Param& p = k.p[i]; RectF r(rx, ry + 25 * s + row * i, sw, row), rn(r.X, r.Y, nw, row), rv(r.GetRight() - vw, r.Y + 2 * s, vw, row - 4 * s), rb(rn.GetRight() + 7 * s, r.Y + row / 2 - 2 * s, rv.X - rn.GetRight() - 15 * s, 4 * s); SolidBrush b(gray(on ? 22 : 34)), q(gray(on ? 150 : 60)), kn(gray(on ? 215 : 95));
        text(g, f, p.name, rn, gray(on ? 170 : 90), StringAlignmentFar); g.FillRectangle(&b, rv); g.FillRectangle(&b, rb); auto at = [&](double v) { return rb.X + rb.Width * (float)((v - p.lo) / (p.hi - p.lo)); }; float z0 = at(std::clamp(0.0, p.lo, p.hi)), z = at(g_fx.v[i]); g.FillRectangle(&q, std::min(z0, z), rb.Y, fabsf(z - z0), rb.Height); g.FillEllipse(&kn, z - 4.5f * s, rb.Y - 2.5f * s, 9 * s, 9 * s);
        wchar_t t[32]; swprintf(t, 32, p.whole ? L"%.0f" : L"%.1f", g_fx.v[i]); text(g, f, t, rv, gray(on ? 235 : 90)); if (on) { add_hit(XSLIDE, i, RectF(r.X, r.Y, rv.X - r.X - 2 * s, row)); add_hit(XVALUE, i, rv); }
    }
    float end = ry + 28 * s + row * k.n; if (k.note) { Gdiplus::StringFormat sf; SolidBrush b(gray(on ? 150 : 90)); g.DrawString(k.note, -1, &f, RectF(rx, end, sw, 36 * s), &sf, &b); end += 38 * s; }
    return std::max(py, end);
}
static void fx_press(const Hit& h, POINT p, bool dbl) {
    float s = ui_scale(g_edit); int i = h.i;
    if (h.kind == XPICK || h.kind == XRESET) { g_fx = fx::make(h.kind == XPICK ? i : g_fx.kind); g_xdirty = true; InvalidateRect(g_hwnd, nullptr, FALSE); flush(); refresh(); return; }
    if (h.kind == XOFF) { g_fx = {}; g_xdirty = true; InvalidateRect(g_hwnd, nullptr, FALSE); flush(); refresh(); return; }
    if (g_fx.kind < 0 || i >= fx::kKind[g_fx.kind].n) return; auto& q = fx::kKind[g_fx.kind].p[i];
    if (dbl && h.kind == XSLIDE) { fx_value(i, q.def); flush(); return; }
    if (dbl) { int64_t id = g_effect; int kind = g_fx.kind; wchar_t t[32]; swprintf(t, 32, q.whole ? L"%.0f" : L"%.1f", g_fx.v[i]); RECT r = h.rc; r.left -= (LONG)(4 * s); r.right += (LONG)(4 * s); r.top -= 2; r.bottom += 2; edit_text(g_hwnd, r, t, s, [=](const std::wstring& x) { wchar_t* e; double v = wcstod(x.c_str(), &e); if (e == x.c_str() || !std::isfinite(v) || g_effect != id || g_fx.kind != kind) return; fx_value(i, v); flush(); refresh(); }); return; }
    g_drag.kind = h.kind; g_drag.i = i; g_drag.last = p; g_drag.x = g_fx.v[i]; g_drag.mean = (q.hi - q.lo) / (300 * s); SetCapture(g_hwnd); live_begin();
}
static void fx_drag(double dx) { int i = g_drag.i; if (g_fx.kind < 0) return; auto& q = fx::kKind[g_fx.kind].p[i]; g_drag.x = std::clamp(g_drag.x + dx * g_drag.mean, q.lo, q.hi); fx_value(i, g_drag.x); }
