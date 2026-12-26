"""anm2 の Lua を実際に動かして定数を作り、同じ HLSL を GPU で実行して色を数値で確認する"""
import ctypes as C, re, pathlib, struct, sys
import numpy as np
P, U = C.c_void_p, C.c_uint
SRC = (pathlib.Path(__file__).parent/"カラーグレーディング.anm2").read_text("utf-8")
HLSL = dict(re.findall(r"--\[\[pixelshader@(\w+):\n(.*?)\]\]", SRC, re.S))

def call(o, i, *a, hr=True):
    """COM メソッド呼び出し。a は (型, 値) の組"""
    vt = C.cast(C.cast(o, C.POINTER(P))[0], C.POINTER(P))
    r = C.WINFUNCTYPE(C.c_long if hr else None, P, *[t for t, _ in a])(vt[i])(o, *[v for _, v in a])
    if hr and r < 0: raise OSError(f"method {i}: {r & 0xffffffff:#x}")

# --- Lua: 既定値 + 変更値 → 定数配列
DEF = {}
for kind, name, rest in re.findall(r"^--(track|check)@(\w+):[^,\n]*,(.*)$", SRC, re.M):
    f = rest.split(",")
    DEF[name] = float(f[2] if kind == "track" else f[0])
DEF.update({f"cv{i}": "" for i in range(9)}); DEF.update({k: "" for k in ("lut", "nname", "ngraph", "nexec", "win", "fxs")})
BIN = pathlib.Path(__file__).parent/"panel/build"
def lutbin(name): # test_panel.exe が書き出した、モジュールの出力そのもの
    b = (BIN/name).read_bytes(); w, h = struct.unpack("ii", b[:8]); p = np.frombuffer(b, np.float64, 24, 8)
    return w, h, p, np.frombuffer(b, np.uint8, w*h*4, 200).reshape(h, w, 4).astype(np.float32)/255
L = C.CDLL(r"C:\Program Files\AviUtl2\luaJIT.dll")
L.luaL_newstate.restype = P; L.lua_tolstring.restype = C.c_char_p
L.lua_tolstring.argtypes = [P, C.c_int, P]
SIZE = [289, 17]; FRAME = [0]; MOVIE = [None, "pn=0", {}] # 動画のコマ, 動画の設定, その他のバッファ
LIMIT = [118] # MiB。実機で測った値
def lua(live=None, **kw): # 1つの効果を実行し、行われた画像処理の一覧を返す
    assert set(kw) <= set(DEF), kw
    s = P(L.luaL_newstate()); L.luaL_openlibs(s)
    pre = "".join(f"local {k}={v!r}\n" for k, v in {**DEF, **kw}.items())
    mod = ""
    if kw.get("lut"):
        w, h, p, _ = lutbin(kw["lut"]); mod = f"load=function(f) return 1,{w},{h},'cache:lut',{{{','.join(map(repr, p.tolist()))}}} end"
    code = """OUT={} CACHE={} CLOCK=0 LIMIT=""" + str(LIMIT[0]) + """*1048576
-- 本体と同じ: 一時画像の合計が上限を超えると、使っていない古い物から黙って消える
SEEN={} function CUSE(k) if not CACHE[k] then if SEEN[k] or not k:match("_k?%d+$") then return false end CPUT(k,obj.w,obj.h) end CLOCK=CLOCK+1 CACHE[k][3]=CLOCK return true end
function CPUT(k,w,h) SEEN[k]=true CACHE[k]={w,h,0} CUSE(k) while true do local s,o=0,nil for n,v in pairs(CACHE) do s=s+v[1]*v[2]*8 if n~=k and (not o or v[3]<CACHE[o][3]) then o=n end end if s<=LIMIT or not o then return end CACHE[o]=nil end end
obj={frame=""" + str(FRAME[0]) + """,framerate=30,getvalue=function(e,k,...) """ + (f"local pn,sp={MOVIE[1]}; if k=='ファイル' then return 'x' elseif k=='再生速度' then return sp or 100 else return pn end" if MOVIE[0] is not None else "if k=='ファイル' then return nil end") + """ if e=="動画ファイル" then return k=="再生速度" and 100 or 1.7 end end,id=77,index=0,effect_id=5,w=""" + f"{SIZE[0]},h={SIZE[1]}" + """,module=function() return {""" + mod + (("," if mod else "") + f"live=function(id) if id==5 then return {live!r} end end" if live is not None else "") + """} end,putpixeldata=function(k) CPUT(k,64,64) OUT[#OUT+1]="lut|"..k end,
load=function(k,f,t) if k=="movie.info" then return """ + str(len(MOVIE[0]) if MOVIE[0] is not None else 0) + """,30,1 end OUT[#OUT+1]="load|"..math.floor(t*30+0.5).."|"..string.format("%.4f",t) end,
clearbuffer=function(d,w,h) CPUT(d,w,h) OUT[#OUT+1]="clear|"..d.."|"..w.."|"..h end,
getinfo=function() return false end,
copybuffer=function(d,s) if s~="object" and not CUSE(s) then return false end; local w,h=obj.w,obj.h; if s~="object" then w,h=CACHE[s][1],CACHE[s][2] end; if d=="object" then obj.w,obj.h=w,h else CPUT(d,w,h) end OUT[#OUT+1]="copy|"..d.."|"..s return true end,
pixelshader=function(n,t,r,c) if type(r)=="string" then r={r} end; for _,k in ipairs(r) do if k~="object" and not CUSE(k) then error("消えた画像を使っている: "..k.." "..n) end end if t~="object" and not CUSE(t) then error("消えた画像へ書いている: "..t.." "..n) end OUT[#OUT+1]="ps|"..n.."|"..t.."|"..table.concat(r,",").."|"..table.concat(c," ") end}
local function main()
""" + pre + SRC + "\nend\nmain()\nreturn table.concat(OUT,'\\n')"
    if L.luaL_loadstring(s, code.encode()) or L.lua_pcall(s, 0, 1, 0): raise RuntimeError(L.lua_tolstring(s, -1, None))
    out = L.lua_tolstring(s, -1, None).decode(); L.lua_close(s); return [x.split("|") for x in out.split("\n") if x]
def constants(**kw):
    v = np.array(lua(**kw)[-1][4].split(), np.float32); assert len(v) == 44 + 128*4 + 96*4 + 24 + 48 + 64*4, len(v); return v

# --- D3D11
dev, ctx = P(), P()
if C.WinDLL("d3d11").D3D11CreateDevice(None, 1, None, 0, None, 0, 7, C.byref(dev), None, C.byref(ctx)) < 0: raise OSError("device")
def compute(name, args):
    src = (HLSL[name] + "RWTexture2D<float4> dst : register(u0);\n[numthreads(8,8,1)] void main(uint3 i : SV_DispatchThreadID) { float w, h; dst.GetDimensions(w, h); dst[i.xy] = " + name + "(" + args + "); }").encode()
    blob, err = P(), P()
    if C.WinDLL("d3dcompiler_47").D3DCompile(src, C.c_size_t(len(src)), None, None, None, b"main", b"cs_5_0", 0, 0, C.byref(blob), C.byref(err)): raise RuntimeError("compile " + name)
    get = lambda i, t: C.WINFUNCTYPE(t, P)(C.cast(C.cast(blob, C.POINTER(P))[0], C.POINTER(P))[i])(blob)
    cs = P(); call(dev, 18, (P, get(3, P)), (C.c_size_t, get(4, C.c_size_t)), (P, None), (P, C.addressof(cs))); return cs
CS = {k: compute(k, "float4(i.xy + 0.5, 0, 1)") for k in ("gauss", "clean", "nrycc", "nrdown", "nrmove", "nrwarp", "nrtime", "nrjoin", "nrspace", "nrrgb", "fxpick", "fxray", "fx", "fxend", "fxlens", "fxhole", "fxdust")} | {"grade": compute("grade", "float4(i.xy + 0.5, 0, 1), (i.xy + 0.5) / float2(w, h)"), "mix": compute("mix", "float4(i.xy + 0.5, 0, 1)"), "wmask": compute("wmask", "float4(i.xy + 0.5, 0, 1)")}
def gpu(name, imgs, cb, size=None):
    h, w = size or imgs[0].shape[:2]; cb = np.ascontiguousarray(cb, np.float32); free = []
    def tex(usage, bind, cpu, data=None, w=w, h=h):
        d = (U*11)(w, h, 1, 1, 2, 1, 0, usage, bind, cpu, 0); t = P()
        init = (P*2)(data.ctypes.data, w*16) if data is not None else None
        call(dev, 5, (P, C.addressof(d)), (P, C.addressof(init) if init else None), (P, C.addressof(t))); free.append(t); return t
    b, st, uav, buf = tex(0, 0x80, 0), tex(3, 0, 0x20000), P(), P(); call(dev, 8, (P, b), (P, None), (P, C.addressof(uav)))
    done = {}; views = (P*16)()
    for i, m in enumerate(imgs):
        if id(m) not in done:
            m2 = np.ascontiguousarray(m, np.float32); v = P(); call(dev, 7, (P, tex(0, 8, 0, m2, m2.shape[1], m2.shape[0])), (P, None), (P, C.addressof(v))); free.append(v); done[id(m)] = v
        views[i] = done[id(m)]
    bd = (U*6)(cb.nbytes, 0, 4, 0, 0, 0); bi = (P*2)(cb.ctypes.data, None)
    call(dev, 3, (P, C.addressof(bd)), (P, C.addressof(bi)), (P, C.addressof(buf))); free += [uav, buf]
    call(ctx, 67, (U, 0), (U, 16), (P, C.addressof(views)), hr=False)
    call(ctx, 68, (U, 0), (U, 1), (P, C.addressof(uav)), (P, None), hr=False)
    call(ctx, 69, (P, CS[name]), (P, None), (U, 0), hr=False); call(ctx, 71, (U, 0), (U, 1), (P, C.addressof(buf)), hr=False)
    call(ctx, 41, (U, (w+7)//8), (U, (h+7)//8), (U, 1), hr=False); call(ctx, 47, (P, st), (P, b), hr=False)
    m = (C.c_uint64*2)(); call(ctx, 14, (P, st), (U, 0), (U, 1), (U, 0), (P, C.addressof(m)))
    pitch = m[1] & 0xffffffff
    out = np.frombuffer(C.string_at(m[0], pitch*h), np.float32).reshape(h, pitch//4)[:, :w*4].reshape(h, w, 4).copy()
    call(ctx, 15, (P, st), (U, 0), hr=False)
    for o in free: call(o, 2, hr=False)
    return out
def chain(img, fx): # 効果を順に実行する。AviUtl2のバッファの代わりに辞書を使う
    buf = {"object": np.ascontiguousarray(img, np.float32)}
    for kw in fx:
        for c in lua(**kw):
            if c[0] == "copy": buf[c[1]] = buf[c[2]]
            elif c[0] == "lut": buf[c[1]] = np.ascontiguousarray(lutbin(kw["lut"])[3])
            elif c[0] == "load": buf["object"] = np.ascontiguousarray(MOVIE[0][int(c[1])], np.float32)
            elif c[0] == "clear": buf[c[1]] = np.zeros((int(c[3]), int(c[2]), 4), np.float32)
            else: buf[c[2]] = gpu(c[1], [buf[r] for r in c[3].split(",")], np.array(c[4].split(), np.float32), buf[c[2]].shape[:2] if c[2] in buf else None)
    return buf["object"]
class Tex: # 本体と同じ16bit浮動小数点の画像。GPUに置いたまま次の処理へ渡す
    def __init__(s, w, h, data=None):
        s.w, s.h, s.t, s.srv, s.uav = w, h, P(), P(), P(); d = (U*11)(w, h, 1, 1, 10, 1, 0, 0, 0x88, 0, 0); i = None
        if data is not None: s.d = np.ascontiguousarray(data, np.float16); i = (P*2)(s.d.ctypes.data, w*8)
        call(dev, 5, (P, C.addressof(d)), (P, C.addressof(i) if i else None), (P, C.addressof(s.t)))
        call(dev, 7, (P, s.t), (P, None), (P, C.addressof(s.srv))); call(dev, 8, (P, s.t), (P, None), (P, C.addressof(s.uav)))
    def __del__(s):
        for o in (s.srv, s.uav, s.t): call(o, 2, hr=False)
    def read(s):
        d = (U*11)(s.w, s.h, 1, 1, 10, 1, 0, 3, 0, 0x20000, 0); st = P(); call(dev, 5, (P, C.addressof(d)), (P, None), (P, C.addressof(st))); call(ctx, 47, (P, st), (P, s.t), hr=False)
        m = (C.c_uint64*2)(); call(ctx, 14, (P, st), (U, 0), (U, 1), (U, 0), (P, C.addressof(m))); p = m[1] & 0xffffffff
        o = np.frombuffer(C.string_at(m[0], p*s.h), np.float16).reshape(s.h, p//2)[:, :s.w*4].reshape(s.h, s.w, 4).astype(np.float32); call(ctx, 15, (P, st), (U, 0), hr=False); call(st, 2, hr=False); return o
_smp = P(); _sd = (U*13)(0x15, 3, 3, 3, 0, 1, 1, 0, 0, 0, 0, 0, 0x7f7fffff); call(dev, 23, (P, C.addressof(_sd)), (P, C.addressof(_smp)))
def chain16(img, kw, movie=None, times=None, keep=None): # 大きな映像用。movie は Tex の並び
    buf = {} if keep is None else keep; buf["object"] = img if isinstance(img, Tex) else Tex(img.shape[1], img.shape[0], img); SIZE[:] = buf["object"].w, buf["object"].h
    call(ctx, 70, (U, 0), (U, 1), (P, C.addressof(_smp)), hr=False)
    for c in lua(**kw):
        if c[0] == "copy": buf[c[1]] = buf[c[2]]
        elif c[0] == "load": buf["object"] = movie[int(c[1])]
        elif c[0] == "clear": buf[c[1]] = Tex(int(c[2]), int(c[3]), np.zeros((int(c[3]), int(c[2]), 4), np.float16))
        else:
            src = [buf[r] for r in c[3].split(",")]; old = buf.get(c[2], src[0]); out = Tex(old.w, old.h); cb = np.array(c[4].split(), np.float32); b = P()
            bd = (U*6)(cb.nbytes, 0, 4, 0, 0, 0); bi = (P*2)(cb.ctypes.data, None); call(dev, 3, (P, C.addressof(bd)), (P, C.addressof(bi)), (P, C.addressof(b)))
            v = (P*16)(*[s.srv for s in src]); n = (P*16)(); z = P()
            call(ctx, 68, (U, 0), (U, 1), (P, C.addressof(out.uav)), (P, None), hr=False); call(ctx, 67, (U, 0), (U, 16), (P, C.addressof(v)), hr=False)
            call(ctx, 69, (P, CS[c[1]]), (P, None), (U, 0), hr=False); call(ctx, 71, (U, 0), (U, 1), (P, C.addressof(b)), hr=False); call(ctx, 41, (U, (out.w+7)//8), (U, (out.h+7)//8), (U, 1), hr=False)
            call(ctx, 68, (U, 0), (U, 1), (P, C.addressof(z)), (P, None), hr=False); call(ctx, 67, (U, 0), (U, 16), (P, C.addressof(n)), hr=False); call(b, 2, hr=False); buf[c[2]] = out
            if times is not None: buf[c[2]].read(); times.append(c[1])
    r = buf["object"].read(); del buf["object"]; call(ctx, 111, hr=False); return r
def run(img, **kw): SIZE[:] = img.shape[1], img.shape[0]; return chain(img, [kw])

fails = 0
def check(name, ok, info=""):
    global fails; fails += not ok; print("OK  " if ok else "NG  ", name, info)

FXS = dict(glow="60;35;70;0;100", rays="70;50;80;50;20", haze="40;50;15", gauss="25;0", line="30;0", zoom="25;50;50", mosaic="20", chroma="25", grain="30;25;0", flare="25;25;70;50;0", ghost="70;60;30;50;50", star="70;40;80;6;15", box="25;0", lens="30;6;30;0")
def scene(w, h): # 夜景ふうの絵: 暗い背景、明るい丸、縞、斜めの境目
    y, x = np.mgrid[0:h, 0:w].astype(np.float32); u, v = x/w, y/h; a = np.stack([.10 + .15*u, .12 + .1*v, .2 + .1*(1 - v)], -1)
    a[(v > .7) & (np.floor(u*40) % 2 == 0)] = [.55, .5, .4]; a[v > .95 - u*.5] *= .7
    for cx, cy, rr, c in ((.25, .3, .03, (1, .9, .7)), (.6, .25, .05, (1, 1, 1)), (.8, .5, .02, (.5, .8, 1))): a[(x - cx*w)**2 + (y - cy*h)**2 < (rr*h)**2] = c
    return np.concatenate([a, np.ones((h, w, 1), np.float32)], -1).astype(np.float32)
def effect_tests():
    img = scene(480, 270); go = lambda s, im=img, **kw: chain16(im, dict(fxs=s, **kw)); base = go(""); d = lambda a, b: np.abs(a[..., :3] - b[..., :3]); full = {k: go(k + ";" + v) for k, v in FXS.items()}
    for k, o in full.items(): check(f"{k}: 効く。おかしな値が出ない", d(o, base).max() > .02 and np.isfinite(o).all() and o.min() >= 0 and o.max() <= 1.001 and np.allclose(o[..., 3], 1, atol=1e-3), f"平均の差 {d(o, base).mean():.4f}")
    zero = dict(glow="60;35;0;0;100", rays="70;50;0;50;20", haze="0;50;15", gauss="0;0", line="0;0", zoom="0;50;50", chroma="0", grain="0;25;0", flare="25;25;0;50;0", ghost="70;0;30;50;50", star="70;40;0;6;15", box="0;0", lens="0;6;30;0")
    for k, v in zero.items(): check(f"{k}: 強さ0で元のまま", d(go(k + ";" + v), base).max() < 3e-3)
    fl = go("flare;25;25;100;0;0", np.concatenate([np.zeros((270, 480, 3)), np.ones((270, 480, 1))], -1).astype(np.float32))[..., :3].sum(-1); py, px = np.unravel_index(fl.argmax(), fl.shape); check("レンズフレア: 指定した場所が一番明るい", abs(px - 120) < 4 and abs(py - 67) < 4, f"{px},{py}"); check("知らない名前は何もしない", d(go("abc;1"), base).max() == 0); check("色調整と一緒に使える", d(go("glow;" + FXS["glow"], sat=0), go("", sat=0)).max() > .02)
    g = full["glow"]; dark = np.ones((270, 480), bool); dark[20:140] = False; near = d(g, base)[40:100, 300:330].mean(); check("グロー: 明るい所の周りほど明るくなる", near > 3*d(g, base)[200:, :60].mean() and (g[..., :3] - base[..., :3]).min() > -3e-3, f"{near:.3f}")
    warm = go("glow;60;35;70;100;100"); check("グロー: 温かさで赤が増え青が減る", (warm - g)[..., 0].mean() > 0 > (warm - g)[..., 2].mean())
    flat = np.full((270, 480, 4), .5, np.float32); flat[..., 3] = 1; F = go("", flat)
    for k in ("gauss", "line", "zoom", "mosaic", "chroma", "haze", "box", "lens"): check(f"{k}: 一色の画面は端まで均一", np.ptp(go(k + ";" + FXS[k], flat)[..., :3], (0, 1)).max() < 3e-3)
    for k in ("gauss", "line", "zoom", "mosaic", "box"): check(f"{k}: 明るさの平均は保つ", abs(full[k][..., :3].mean() - base[..., :3].mean()) < .012, f"{full[k][..., :3].mean() - base[..., :3].mean():.4f}")
    hv = go("gauss;60;-100"), go("gauss;60;100"); dx = lambda a: np.abs(np.diff(a[..., :3], axis=1)).mean(); dy = lambda a: np.abs(np.diff(a[..., :3], axis=0)).mean(); check("ガウス: 横だけ、縦だけにできる", dx(hv[0]) < dx(hv[1]) and dy(hv[1]) < dy(hv[0]))
    s = [go(f"gauss;{v};0") for v in range(5, 101, 5)]; e = [dx(a) for a in s]; check("ガウス: 強くするほどなめらかで、途中で跳ばない", all(a >= b - 1e-5 for a, b in zip(e, e[1:])) and max(d(a, b).mean() for a, b in zip(s, s[1:])) < .03, f"{max(d(a, b).mean() for a, b in zip(s, s[1:])):.4f}")
    FRAME[0] = 1; n1 = go("grain;" + FXS["grain"]); FRAME[0] = 0; check("粒子: コマごとに変わり、同じコマでは同じ", d(n1, full["grain"]).mean() > .005 and d(go("grain;" + FXS["grain"]), full["grain"]).max() == 0); check("粒子: 全体の明るさは変わらない", abs((go("grain;60;25;0", flat) - F)[..., :3].mean()) < .003)
    tr = img.copy(); tr[:, 240:] = 0
    for k, v in FXS.items(): o = go(k + ";" + v, tr); check(f"{k}: 透明な所は透明のまま。縁が黒ずまない", o[:, 240:].max() == 0 and (k not in ("gauss", "line", "zoom", "haze", "mosaic", "box", "lens") or o[60:120, 236:240, :3].mean() > base[60:120, 236:240, :3].mean()*.8))
    W = "c,1,0,1,0.25,0.5,0.3,0.3,0,0,0,0"
    half = d(go("glow;" + FXS["glow"], mixv=50), base).mean()/d(g, base).mean(); check("適用度50で半分", .45 < half < .55, f"{half:.3f}"); check("適用度0で元のまま", d(go("glow;" + FXS["glow"], mixv=0), base).max() < 2e-3)
    q = go("grain;80;25;0", qon=1, qhn=0, qsn=0, l1=30); lum = img[..., :3] @ np.array([.2126, .7152, .0722]); hit = d(q, img).max(-1); check("範囲を絞ると、外には効かない", hit[lum > .8].max() < 3e-3 and hit[lum < .2].mean() > .01, f"{hit[lum > .8].max():.4f} {hit[lum < .2].mean():.4f}")
    def two(a, b, im=img, **k2): SIZE[:] = im.shape[1], im.shape[0]; return multi16(im, [a, b])
    r = two(dict(nexec="s0=0;s=1", fxs="gauss;80;0"), dict(nexec="op=mix;t=p;m=0;in=1:,0:")); check("枝分かれのノードにも使える", np.isfinite(r).all() and d(r, base).max() > .02)
    r = two(dict(nexec="k=1", fxs="grain;80;25;0", qon=1, qhn=0, qsn=0, l1=30), dict(nexec="key=1", expo=1)); h2 = d(r, img).max(-1); check("範囲を次のノードへ渡せる", h2[lum > .8].max() < 3e-3 and h2[lum < .2].mean() > .03, f"{h2[lum > .8].max():.4f} {h2[lum < .2].mean():.4f}")
    check("ドラッグ中の値で描ける", np.array_equal(chain16(img, dict(live="fxs\tglow;" + FXS["glow"] + "\n")), g))
    big = {}
    for w, h in ((1920, 1080), (3840, 2160)):
        for k, v in FXS.items():
            o = go(k + ";" + v, scene(w, h)); big[w, k] = o; ok = np.isfinite(o).all(); m = o.reshape(270, h//270, 480, w//480, 4).mean((1, 3)); e = d(m, full[k]).mean(); check(f"{k}: {w}x{h}でも小さい絵と同じ見た目", ok and e < (.03 if k in ("grain", "mosaic") else .015), f"{e:.4f}")
            for extra in (dict(qon=1, l1=80), dict(blur=30)): lua(fxs=k + ";" + v, **extra) if all(x in DEF for x in extra) else None
    repair_tests()
    if "sheet" in sys.argv:
        from PIL import Image; b = scene(1920, 1080); c = [b] + [big[1920, k] for k in FXS]; c = [np.pad(x[::3, ::3, :3], ((0, 6), (0, 6), (0, 0))) for x in c] + [np.zeros((366, 646, 3))]*(-(len(c)) % 3); Image.fromarray((np.concatenate([np.concatenate(c[i:i + 3], 1) for i in range(0, len(c), 3)])*255).clip(0, 255).astype(np.uint8)).save("panel/build/fx_sheet.png")
def repair_tests():
    one = lambda a: np.concatenate([a, np.ones(a.shape[:2] + (1,))], -1).astype(np.float32); d = lambda a, b: np.abs(a[..., :3] - b[..., :3]); g = np.random.default_rng(7); H, W = 270, 480; y, x = np.mgrid[0:H, 0:W]
    tex = np.zeros((H, W, 3)); 
    for _ in range(40): a, b, c = g.uniform(-.25, .25, 2).tolist() + [g.uniform(0, 6.28)]; tex += np.sin(x[..., None]*a + y[..., None]*b + c + np.array([0, .3, .6]))
    tex = .45 + .1*x[..., None]/W + tex/np.abs(tex).max()*.12; clean = one(tex); hole = ((x - 200)**2 + (y - 130)**2) < 26**2; dirty = clean.copy(); dirty[hole, :3] = [.95, .1, .1]
    win = "t=c;s=50;x=41.7;y=51.9;s1=2"; go = lambda s, im=dirty, **kw: chain16(im, {**dict(fxs=s, win=win), **kw}); m = go("", qview=1)[..., 0]; check("除去の試験: 囲みが物を覆っている", m[hole].min() > .99 and (m > 0).mean() < .15, f"{m[hole].min():.2f} {(m > 0).mean():.3f}")
    smooth = one(np.stack([.2 + .5*x/W, .3 + .3*y/H, .5 - .2*x/W], -1)); sd = smooth.copy(); sd[hole, :3] = 0; o = go("remove;0;0;0;100", sd); check("除去: まわりの色で埋めると、なだらかな背景では跡が残らない", d(o, smooth).max() < .02, f"最大の差 {d(o, smooth).max():.4f}")
    o = go("remove;30;0;0;100"); edge = (m > 0) & (m < 1); out = m == 0; jump = np.abs(np.diff(o[..., :3], axis=1)).max(); check("除去: 隣から写しても、赤い物が消え、境目に段差が出ない", (o[..., 0] - o[..., 1])[m > 0].max() < .2 and jump < 1.6*np.abs(np.diff(clean[..., :3], axis=1)).max() and d(o, dirty)[out].max() < 2e-3, f"境目 {jump:.3f} / 元の絵 {np.abs(np.diff(clean[..., :3], axis=1)).max():.3f}")
    check("除去: 模様の細かさが残る", np.std(np.diff(o[..., 1], axis=1)[hole[:, 1:]]) > .6*np.std(np.diff(clean[..., 1], axis=1)[hole[:, 1:]]))
    o = go("remove;-80;0;0;100"); check("除去: 写す場所が画面の外でも壊れない", np.isfinite(o).all() and (o[..., 0] - o[..., 1])[m > .5].max() < .25); check("除去: 囲みが無ければ何もしない", d(go("remove;20;0;0;100", win=""), dirty).max() < 1e-3); check("除去: 適用度0で元のまま", d(go("remove;20;0;0;100", mixv=0), dirty).max() < 1e-3)
    o = go("remove;30;0;0;100", expo=.5); q = go("", go("remove;30;0;0;100"), expo=.5); check("除去: 同じノードの色調整は、消した後の絵にかかる", d(o, q).max() < 4e-3, f"{d(o, q).max():.4f}")
    def movie(fr, i, kw, inp=None): MOVIE[0], MOVIE[1], FRAME[0] = fr, "0", i; T = [Tex(f.shape[1], f.shape[0], f) for f in fr]; r = chain16(T[i] if inp is None else inp, kw, T); MOVIE[0] = None; FRAME[0] = 0; return r
    fr = [clean]*3 + [dirty] + [clean]*3; o = movie(fr, 3, dict(fxs="remove;20;0;2;100", win=win)); check("除去: 別のコマから写すと元の背景に戻る", d(o, clean).max() < .01, f"{d(o, clean).max():.4f}")
    o = movie(fr, 3, dict(fxs="remove;20;0;2;100", win=win), one(dirty[..., :3]*.8 + .05)); check("除去: 前のノードで明るさを変えていても境目がなじむ", d(o, one(tex*.8 + .05)).max() < .05, f"{d(o, one(tex*.8 + .05)).max():.4f}")
    o = movie(fr, 3, dict(fxs="remove;20;0;50;100", win=win)); check("除去: 無いコマを指定しても元のまま", d(o, dirty).max() < 1e-3)
    big = np.concatenate([tex, tex[:, ::-1]], 1); seq = [big[:, 4*k + 60:4*k + 60 + W].copy() for k in range(7)]; ref = [s.copy() for s in seq]
    for k in range(7): seq[k][90:150, 60 + 22*k:100 + 22*k] = ref[k][90:150, 60 + 22*k:100 + 22*k] = [.15, .2, .7] # 速く動く物
    spots = [(60, 380, 3), (200, 90, 4), (30, 200, 2), (230, 330, 3)]
    for a, b, rr in spots: seq[3][(x - b)**2 + (y - a)**2 <= rr*rr] = .02 if rr % 2 else .98
    seq[3][170:240, 420:421] = .97; nz = lambda a: one((a + g.normal(0, .008, a.shape)).clip(0, 1)); S = [nz(a) for a in seq]; K = dict(fxs="dust;50;60"); o = movie(S, 3, K); bad = np.abs(seq[3] - ref[3]).max(-1) > .05
    e0, e1 = d(S[3], one(ref[3]))[bad].mean(), d(o, one(ref[3]))[bad].mean(); check("ゴミ取り: 動く映像で、1コマだけの点と傷が消える", e1 < e0*.12, f"{e0:.3f} → {e1:.3f}"); ch = d(o, S[3]).max(-1); check("ゴミ取り: 動く物や模様を傷めない", ch[~bad].mean() < 1e-3 and (ch[~bad] > .05).mean() < 1e-3, f"{(ch[~bad] > .05).mean():.5f}")
    check("ゴミ取り: ゴミの無いコマは変わらない", (d(movie(S, 1, K), S[1]).max(-1) > .05).mean() < 1e-3); check("ゴミ取り: 最初のコマと、動画でない物は元のまま", d(movie(S, 0, K), S[0]).max() < 1e-3 and d(chain16(S[3], K), S[3]).max() < 1e-3); check("ゴミ取り: 感度0と適用度0で元のまま", d(movie(S, 3, dict(fxs="dust;0;20")), S[3]).max() < 1e-3 and d(movie(S, 3, dict(K, mixv=0)), S[3]).max() < 1e-3)
    o = movie(S, 3, dict(K, win=win)); check("ゴミ取り: 囲みの外は変わらない", d(o, S[3])[m == 0].max() < 2e-3); o = movie(S, 3, K, one(S[3][..., :3]*.7)); check("ゴミ取り: 前のノードで色を変えていても、ゴミは薄くなる", d(o, one(ref[3]*.7))[bad].mean() < e0*.35, f"{d(o, one(ref[3]*.7))[bad].mean():.3f}")
    still = [one(tex.repeat(8, 0).repeat(8, 1)) for _ in range(3)]; still[1] = still[1].copy(); still[1][800:824, 1600:1624, :3] = .02; still[1][400:600, 3000:3004, :3] = .98; ref4 = still[0]; b4 = d(still[1], ref4).max(-1) > .05
    for kw in (K, dict(K, win=win), dict(K, qon=1, qhn=0, qsn=0)): o = movie(still, 1, kw); check(f"ゴミ取り: 4Kでも動く {list(kw)[1:]}", np.isfinite(o).all() and (len(kw) > 1 and "win" in kw or d(o, ref4)[b4].mean() < .1), f"{d(o, ref4)[b4].mean():.4f}")
    dk = still[0].copy(); hb = hole.repeat(8, 0).repeat(8, 1); dk[hb, :3] = 0
    for s in ("remove;0;0;0;100", "remove;30;0;0;100", "remove;0;0;1;100"): o = movie([still[0], dk, still[0]], 1, dict(fxs=s, win=win)); check(f"除去: 4Kでも動く {s}", np.isfinite(o).all() and o[hb][:, :3].min() > .1, f"{o[hb][:, :3].min():.3f}")
    if "sheet" in sys.argv:
        from PIL import Image; pic = [dirty, go("remove;0;0;0;100"), go("remove;30;0;0;100"), movie(fr, 3, dict(fxs="remove;20;0;2;100", win=win)), S[3], movie(S, 3, K)]; Image.fromarray((np.concatenate([np.concatenate([p[..., :3] for p in pic[i:i + 2]], 1) for i in (0, 2, 4)])*255).clip(0, 255).astype(np.uint8)).save("panel/build/fx_sheet2.png")
def multi16(img, fx): # 一時画像を引き継いで、効果を順に実行する
    buf = {}; im = img
    for kw in fx: im = chain16(im, kw, keep=buf)
    return im

def noise_tests():
    g = np.random.default_rng(5); H, W, N = 270, 480, 7
    def smooth(a, n):
        for _ in range(n): a = (a + np.roll(a, 1, 0) + np.roll(a, 1, 1) + np.roll(a, (1, 1), (0, 1)))/4
        return (a - a.min((0, 1)))/np.ptp(a, (0, 1))
    back, man = smooth(g.random((H, W + 60, 3)), 150), smooth(g.random((80, 80, 3)), 3)*[.9, .3, .3]; clean = []
    for k in range(N): # 背景は横に1コマ3画素、手前の物は斜めに動く
        f = back[:, 3*k:3*k + W].copy(); x, y = 100 + 9*k, 60 + 4*k; f[y:y + 80, x:x + 80] = man; clean.append(f*.7 + .15)
    clean = np.stack(clean); one = np.ones(clean.shape[:3] + (1,)); nz = clean + g.normal(0, .035, clean.shape); full = lambda a: np.concatenate([a, one], -1).astype(np.float32); C0, N0 = full(clean), full(nz)
    db = lambda a, b: -10*np.log10(np.mean((a[..., :3] - b[..., :3])**2)); up = lambda a: [Tex(f.shape[1], f.shape[0], f) for f in a]
    def go(fr, i=3, mv="0", start=None, inp=None, **kw): MOVIE[0] = fr; MOVIE[1] = mv; FRAME[0] = i if start is None else start; m = up(fr); r = chain16(m[i] if inp is None else inp, kw, m); MOVIE[0] = None; MOVIE[1] = "0"; FRAME[0] = 0; return r
    b = db(N0[3], C0[3]); T2 = dict(ntn=2, nty=60, ntc=60); S2 = dict(nsy=45, nsc=45); t2, s2 = go(N0, **T2), go(N0, **S2); ts = go(N0, **T2, nsy=12, nsc=20)
    check("時間方式でノイズが減る", db(t2, C0[3]) > b + 4, f"{b:.1f} → {db(t2, C0[3]):.1f}dB"); check("空間方式でノイズが減る", db(s2, C0[3]) > b + 3, f"{db(s2, C0[3]):.1f}dB"); check("両方使うとさらに減る", db(ts, C0[3]) > max(db(t2, C0[3]), db(s2, C0[3])) + .5, f"{db(ts, C0[3]):.1f}dB")
    r2 = np.random.default_rng(8); tx = np.repeat(r2.random((H, W, 1)), 3, 2)*.6 + .2; tn = tx + r2.normal(0, .01, tx.shape); one = one[0]; x = go([full(tn)]*N, **dict(nsy=15, nsc=15)); check("空間方式で、似た所の無い細かい模様を崩さない", db(x, full(tx)) > db(full(tn), full(tx)) - 9, f"{db(full(tn), full(tx)):.1f} → {db(x, full(tx)):.1f}dB")
    cl = np.full((H, W, 3), .4); cl[100:104, 200:204] = [.8, .2, .2]; x = go([full(cl)]*N, **S2); check("小さな色の点がにじまない", np.abs(x[..., :3] - cl).max() < .045, f"{np.abs(x[..., :3] - cl).max():.3f}")
    lw = np.array([.2126, .7152, .0722]); yy = lambda a: np.repeat(a[..., :3] @ lw[:, None], 3, -1); cc = lambda a: a[..., :3] - yy(a); p, q = go(N0, nsy=45), go(N0, nsc=45); s = [db(yy(p), yy(C0[3])) - db(yy(N0[3]), yy(C0[3])), db(cc(q), cc(C0[3])) - db(cc(N0[3]), cc(C0[3]))]; check("輝度だけ・色だけの空間方式も効く", min(s) > 3, " ".join(f"+{k:.1f}dB" for k in s))
    e = db(go(C0, **T2), C0[3]); check("ノイズの無い動く映像を傷めない", e > 38, f"{e:.1f}dB")
    x = go(N0, ntn=2); check("強さ0では何も変わらない", np.abs(x - N0[3]).max() < 1e-3); x = go(N0, ntb=0, nsb=0, **T2, **S2); check("適用度0では何も変わらない", np.abs(x - N0[3]).max() < 1e-3)
    y = lambda a: a[..., :3] @ np.array([.2126, .7152, .0722]); x = go(N0, ntn=2, ntc=60, nsc=45); check("色だけを選ぶと輝度は変わらない", np.abs(y(x) - y(N0[3])).max() < 4e-3, f"{np.abs(y(x) - y(N0[3])).max():.1e}")
    for i, n in ((0, "最初"), (N - 1, "最後")): x = go(N0, i, **T2); check(f"{n}のコマでも動く", np.isfinite(x).all() and db(x, C0[i]) > b + 2, f"{db(x, C0[i]):.1f}dB")
    x = go(N0, 4, "2/30", 2, **T2); check("頭を切り詰めた動画でも正しいコマを読む", np.array_equal(x, go(N0, 4, **T2)))
    cut = N0.copy(); cut[4:] = cut[4:][:, ::-1, ::-1]; x = go(cut, **T2); check("場面の切り替わりをまたいで混ざらない", db(x, C0[3]) > b + 1.5, f"{db(x, C0[3]):.1f}dB")
    other = N0[3].copy(); other[..., :3] += .02; x = go(N0, inp=other, **T2); check("前のノードで色が変わっていても、元の色が混ざらない", np.abs(x - other).max() < 3e-3, f"{np.abs(x - other).max():.1e}")
    MOVIE[0] = None; x = chain16(N0[3], dict(T2)); check("動画以外では時間方式を飛ばす", np.abs(x - N0[3]).max() < 1e-3)
    al = N0[3].copy(); al[:, :240] *= .5; al[:60] = 0; x = chain16(al, dict(S2)); check("半透明と透明な部分を保つ", np.abs(x[..., 3] - al[..., 3]).max() < 1e-3 and np.all(x[:60] == 0) and db(x[80:, 20:200]*2, C0[3][80:, 20:200]) > b + 1.5, f"{db(x[80:, 20:200]*2, C0[3][80:, 20:200]):.1f}dB")
    x = go(N0, nrv=1, **T2); check("除いたノイズの表示は灰色が基準", abs(x[..., :3].mean() - .5) < .02 and x[..., :3].std() > .05, f"{x[..., :3].mean():.3f}")
    SIZE[:] = 3840, 2160; MOVIE[0] = N0 # 4K: 一時画像が足りない時は時間方式だけを飛ばし、黒くならない
    seen = lambda **k: [q[1] for q in lua(**k) if q[0] == "ps"]; p = seen(**T2, **S2); check("4Kで場所が足りない時は時間方式だけを飛ばす", "nrjoin" not in p and "nrspace" in p and p[-1] == "grade", " ".join(p))
    LIMIT[0] = 320; check("4Kでも場所を増やせば時間方式が動く", "nrjoin" in seen(**T2, **S2)); LIMIT[0] = 118; SIZE[:] = 2560, 1440; check("1440pでは時間方式が動く", "nrjoin" in seen(**T2, **S2)); SIZE[:] = 1920, 1080; check("1080pでは一番重い設定でも動く", "nrjoin" in seen(ntn=3, nty=60, ntc=60, nrv=1, **S2)); MOVIE[0] = None
    W1 = "t=c;s=60;a=50;x=50;y=50;r=0;o=100;s1=2;s2=2;s3=2;s4=2"; A = dict(bs=-40, md=40, qon=1, qkr=20, qcb=20, dl=30, win=W1); bad = []
    for sz in ((1920, 1080), (2560, 1440), (3840, 2160), (7680, 4320)):
        for k in ({**A}, dict(bs=40), dict(bs=3), dict(md=40), dict(qon=1, qkr=20), dict(win=W1), dict(win=W1, bs=40, nexec="k=1"), {**A, "nexec": "k=1"}):
            SIZE[:] = sz
            try: lua(**(k if sz[0] < 7000 or "nexec" not in k else dict(bs=40)))
            except RuntimeError as e: bad.append((sz, list(k)))
    check("4Kや8Kでも一時画像が足りなくならない", not bad, bad[:3])
    yy, xx = np.mgrid[0:1080, 0:1920]; f = np.stack([.5 + .3*np.sin(xx/90), .5 + .3*np.sin(yy/70), .5 + .2*np.sin((xx + yy)/50), np.ones(xx.shape)], -1).astype(np.float32)
    p = chain16(f, A); LIMIT[0] = 50; src = SRC
    globals()["SRC"] = src.replace("113 * 131072", "40 * 131072"); q = chain16(f, A); globals()["SRC"] = src; LIMIT[0] = 118; check("小さく作った一時画像でも、ほぼ同じ見た目", 0 < np.abs(p - q).max() and db(p, q) > 45, f"{db(p, q):.1f}dB 最大差 {np.abs(p - q).max():.3f}")
    for w, h in ((1, 1), (70, 65), (33, 200)): fr = N0[:, :h, :w]; x = go(fr, **T2, **S2); check(f"{w}x{h}でも動く", x.shape == (h, w, 4) and np.isfinite(x).all())
if __name__ == "__main__":
    if "fx" in sys.argv: effect_tests(); print("異常", fails); raise SystemExit(bool(fails)) # エフェクトだけ別に走らせる
    if "noise" in sys.argv: noise_tests(); print("異常", fails); raise SystemExit(bool(fails)) # ノイズ除去だけ別に走らせる
    g = np.linspace(0, 1, 17); r, gg, b = np.meshgrid(g, g, g, indexing="ij")
    cube = np.stack([r, gg, b, np.ones_like(r)], -1).reshape(17, 289, 4)
    lum = lambda x: x[..., :3] @ np.array([.2126, .7152, .0722])
    ramp = np.ones((1, 256, 4)); ramp[0, :, :3] = np.linspace(0, 1, 256)[:, None]
    e = np.abs(run(cube) - cube).max(); check("初期値で色が変わらない", e < 1e-3, f"最大誤差 {e:.2e}")
    half = cube*0.5; e = np.abs(run(half) - half).max(); check("半透明でも変わらない", e < 1e-3, f"{e:.2e}")
    check("完全透明はそのまま", np.all(run(cube*0) == 0))
    e = np.abs(run(cube, mixv=0, expo=2, sat=0) - cube).max(); check("適用度0で元の色", e < 1e-6, f"{e:.2e}")
    x = run(cube, qon=1); check("選択範囲ONだけでは変わらない", np.abs(x-cube).max() < 1e-3, f"{np.abs(x-cube).max():.2e}")
    x = run(cube, sat=0); check("彩度0で無彩色", np.ptp(x[..., :3], -1).max() < 1e-4)
    check("彩度0で輝度維持", np.abs(lum(x)-lum(cube)).max() < 1e-3)
    x = run(ramp, ly=.2)[0, :, 0]; check("リフトは黒を上げ白を保つ", abs(x[0]-.2) < 1e-3 and abs(x[-1]-1) < 1e-3, f"{x[0]:.3f} {x[-1]:.3f}")
    x = run(ramp, gy=.5)[0, :, 0]; check("ゲインは白を下げ黒を保つ", x[0] == 0 and abs(x[-1]-.5) < 1e-3, f"{x[-1]:.3f}")
    x = run(ramp, my=.3)[0, :, 0]; check("ガンマは端を保ち中間を上げる", x[0] < 1e-3 and x[-1] > .999 and x[128] > .6, f"{x[128]:.3f}")
    x = run(ramp, cont=1.5)[0, :, 0]; check("コントラストはピボットを保つ", abs(np.interp(.435, ramp[0, :, 0], x)-.435) < 2e-3)
    mono = lambda **k: np.diff(run(ramp, **k)[0, :, 0]).min()
    for k in ("shad", "high"):
        for v in (-100, 100): check(f"{k}={v} で階調が逆転しない", mono(**{k: v}) >= -1e-5, f"最小差 {mono(**{k: v}):.4f}")
    x = run(ramp, temp=50)[0, 128]; check("色温度+で赤>青", x[0] > x[2], str(x[:3]))
    x = run(ramp, tint=50)[0, 128]; check("ティント+でマゼンタ", x[1] < min(x[0], x[2]), str(x[:3]))
    x = run(cube, hue=360/3*1.0); 
    prim = np.array([[[1, 0, 0, 1], [0, 1, 0, 1], [0, 0, 1, 1], [.5, .5, .5, 1]]], float)
    x = run(prim*[.5, .5, .5, 1], hue=90, dh=0)[0]; check("色相は灰色に影響しない", np.abs(x[3, :3]-.25).max() < 1e-3)
    x = run(prim, qon=1, qview=1)[0, :, 0]; check("緑だけ選択", x[1] > .99 and x[0] < .01 and x[2] < .01 and x[3] < .01, str(x))
    x = run(prim, qon=1, qview=1, qinv=1)[0, :, 0]; check("範囲の反転", x[1] < .01 and x[0] > .99, str(x))
    x = run(prim, qon=1, qh=0, qview=1)[0, :, 0]; check("赤の0/360度境界", x[0] > .99 and x[1] < .01, str(x))
    x = run(prim, qon=1, ds=0)[0]; check("緑だけ彩度を抜く", np.ptp(x[1, :3]) < 1e-3 and np.abs(x[0]-prim[0, 0]).max() < 1e-3)
    flat = np.full((101, 101, 4), .5); flat[..., 3] = 1
    x = run(flat, vig=-100)[..., 0]; check("ビネットは中央を保ち四隅を暗く", abs(x[50, 50]-.5) < 1e-3 and x[0, 0] < .05, f"{x[50,50]:.3f} {x[0,0]:.3f}")
    # --- カーブ
    x = run(cube, cv0="0 0;1 1", cv1="0 0;0.5 0.5;1 1", cv4="0 0.5", cv5="0.3 0.5", cv6="0.1 0.5;0.6 0.5"); check("変化なしのカーブで色が変わらない", np.abs(x-cube).max() < 1e-3, f"{np.abs(x-cube).max():.2e}")
    x = run(ramp, cv0="0 0;0.25 0.15;0.75 0.85;1 1")[0]; check("S字カーブが点を通り、階調が逆転しない", abs(np.interp(.25, ramp[0, :, 0], x[:, 0])-.15) < 2e-3 and abs(np.interp(.75, ramp[0, :, 0], x[:, 0])-.85) < 2e-3 and np.diff(x[:, 0]).min() >= 0 and np.ptp(x[:, :3], 1).max() < 1e-6)
    x = run(ramp, cv1="0 1;1 0")[0]; check("Rカーブだけで赤だけ反転", np.abs(x[:, 0]-(1-ramp[0, :, 0])).max() < 1e-3 and np.abs(x[:, 1:3]-ramp[0, :, 1:3]).max() < 1e-3)
    x = run(ramp, expo=1, cv0="0 0;0.5 0.6;1 1")[0, :, 0]; check("1を超える明るさでも破綻しない", np.diff(x).min() >= 0 and x[-1] == 1)
    P6 = np.array([[[.8, .2, .2, 1], [.8, .8, .2, 1], [.2, .8, .2, 1], [.2, .8, .8, 1], [.2, .2, .8, 1], [.8, .2, .8, 1], [.5, .5, .5, 1]]]); A = "0 {0};0.1667 0.5;0.3333 0.5;0.5 0.5;0.6667 0.5;0.8333 0.5"
    for n, k, v in (("色相", "cv4", .7), ("彩度", "cv5", 0), ("輝度", "cv6", .3)):
        x = run(P6, **{k: A.format(v)})[0]; e = np.abs(x-P6[0]).max(1); check(f"色相→{n}: 赤だけ変わる", e[0] > .05 and e[1:].max() < 2e-3, " ".join(f"{q:.3f}" for q in e))
    x = run(P6, cv5=A.format(0))[0]; check("色相→彩度0で赤が無彩色", np.ptp(x[0, :3]) < 1e-3)
    f = pathlib.Path(__file__).parent/"panel/build/curve_samples.txt"; e = 0; n = 0
    for l in f.read_text().splitlines():
        s, hue, vals = l.split("|"); hue = int(hue); vals = np.array(vals.split(), float); c = constants(**{"cv5" if hue else "cv0": s})
        got = c[44+512+1::4][:96] if hue else c[44:44+512:4]; e = max(e, np.abs(got-vals).max()); n += 1
    check("編集画面の線と実際の処理が一致", n >= 100 and e < 1e-5, f"{n}本 最大差 {e:.1e}")
    # --- LUT: .cube を Python で独自に読み、四面体補間した結果と比べる
    def ref(path, c):
        S = {"3": 0, "1": 0}; lo, hi, r1, r3 = np.zeros(3), np.ones(3), (0, 1), (0, 1); rows = []
        for l in path.read_text("utf-8-sig", errors="replace").splitlines():
            t = l.split()
            if not t or t[0][0] == "#": continue
            if t[0] in ("LUT_3D_SIZE", "LUT_1D_SIZE"): S[t[0][4]] = int(t[1])
            elif t[0] == "DOMAIN_MIN": lo = np.array(t[1:4], float)
            elif t[0] == "DOMAIN_MAX": hi = np.array(t[1:4], float)
            elif t[0] == "LUT_1D_INPUT_RANGE": r1 = tuple(map(float, t[1:3]))
            elif t[0] == "LUT_3D_INPUT_RANGE": r3 = tuple(map(float, t[1:3]))
            elif t[0][0] in "-+.0123456789": rows.append(t[:3])
        v = np.array(rows, float); n, m = S["3"], S["1"]; c = c.astype(float)
        if m:
            a, b = (np.full(3, r1[0]), np.full(3, r1[1])) if n else (lo, hi)
            c = np.stack([np.interp((c[..., k]-a[k])/(b[k]-a[k])*(m-1), np.arange(m), v[:m, k]) for k in range(3)], -1)
        if n:
            if r3 != (0, 1): lo, hi = np.full(3, r3[0]), np.full(3, r3[1])
            T = v[m:].reshape(n, n, n, 3); t = np.clip((c-lo)/(hi-lo), 0, 1)*(n-1); i = np.minimum(t.astype(int), n-2); f = t-i
            order = np.argsort(-f, -1, kind="stable"); fs = np.take_along_axis(f, order, -1); w = [1-fs[..., 0], fs[..., 0]-fs[..., 1], fs[..., 1]-fs[..., 2], fs[..., 2]]
            p = i.copy(); out = 0
            for k in range(4):
                out = out + w[k][..., None]*T[p[..., 2], p[..., 1], p[..., 0]]
                if k < 3: np.put_along_axis(p, order[..., k:k+1], np.take_along_axis(p, order[..., k:k+1], -1)+1, -1)
            c = out
        return np.clip(c, 0, 1)
    rgb = np.ones((64, 256, 4), np.float32); rgb[..., :3] = np.random.default_rng(3).random((64, 256, 3))
    x = run(rgb, lut="lut_identity.bin"); check("何もしないLUTで色が変わらない", np.abs(x-rgb).max() < 1e-4, f"{np.abs(x-rgb).max():.1e}")
    for l in (BIN/"lut_list.txt").read_text("utf-8").splitlines():
        b, f = l.split("|"); f = pathlib.Path(f) if ":" in f else BIN/f; e = np.abs(run(rgb, lut=b)[..., :3]-ref(f, rgb[..., :3])).max(); check(f"LUTの結果が独立した計算と一致: {f.name}", e < (5e-4 if "shaper" in f.name else 2e-4), f"最大差 {e:.1e}") # 1D→3Dの2段は16bitの丸めが3Dの傾き(約12倍)で増える
    a, b = run(rgb, lut="lut_random33.bin"), run(rgb, lut="lut_random33.bin", lutmix=50); m = (a > 0) & (a < 1); check("適用度50%は中間の色", np.abs(b-(a+rgb)/2)[m].max() < 1e-4) # 切り捨てられた色は比べられない
    check("適用度0%は元の色", np.abs(run(rgb, lut="lut_random33.bin", lutmix=0)-rgb).max() < 1e-4)
    # --- ノード: test_node.exe が作った接続を実行し、接続どおりに再帰で計算した色と比べる
    PAR = [dict(expo=.4, sat=60), dict(temp=60, qon=1, qh=120, qw=90, qs=40), dict(gr=1.4, lb=.1, qon=1, qh=0, qw=140, qinv=1), dict(cont=1.4, mixv=60), dict(hue=60, qon=1, qh=240, qw=120, qs=60, s0=0)]
    def blend(a, b, m):
        lu = lambda c: (c @ np.array([.2126, .7152, .0722]))[..., None]
        return [b, a+b, a-b, a*b, 1-(1-a)*(1-b), np.where(a < .5, 2*a*b, 1-2*(1-a)*(1-b)), (1-2*b)*a*a+2*b*a, np.where(b < .5, 2*a*b, 1-2*(1-a)*(1-b)), np.minimum(a, b), np.maximum(a, b), np.abs(a-b), b+lu(a)-lu(b), a+lu(b)-lu(a)][m]
    pic = np.ones((24, 64, 4), np.float32); pic[..., :3] = np.random.default_rng(9).random((24, 64, 3)); worst = 0; cnt = 0; mixes = 0
    for line in (BIN/"nodes.txt").read_text().splitlines():
        head, *ns = line.split("|"); out, ok = map(int, head.split()); N = {}; fx = []
        for q in ns:
            i, t, k, inv, mode, on, ins, ex = q.split(" ", 7); i = int(i); par = {} if t != "c" else PAR[i % len(PAR)]
            N[i] = dict(t=t, key=int(k), inv=int(inv), mode=int(mode), on=int(on), ins=list(map(int, ins.split(","))), par=par); fx.append(dict(par, nexec=ex[1:-1]))
        memo = {}
        def full(i): # (結果, 限定前の色, キー)
            if i == 0: return pic[..., :3], pic[..., :3], np.ones((24, 64, 1))
            if i in memo: return memo[i]
            n = N[i]; src = [v for v in n["ins"] if v != -1]
            if not n["on"]: return full(src[0])
            if n["t"] == "c":
                o = full(src[0])[0]; im = np.dstack([o, pic[..., 3:]]); q = {k: v for k, v in n["par"].items() if k[0] == "q" or k == "s0"}
                g = run(im, **{k: v for k, v in n["par"].items() if k not in q})[..., :3]; k = run(im, **q, qview=1)[..., :1] if q else np.ones((24, 64, 1))
                if n["key"] != -1: e = full(n["key"])[2] if N[n["key"]]["on"] and N[n["key"]]["t"] == "c" else 1; k = k*(1-e if n["inv"] else e)
                r = o+(g-o)*k, g, k
            else:
                z = [full(v) for v in src]
                if n["t"] == "p": w = sum(q[2] for q in z); a = np.where(w > 1e-3, sum(q[0]*q[2] for q in z)/np.maximum(w, 1e-3), sum(q[0] for q in z)/len(z))
                else:
                    a = z[0][0]
                    for q in z[1:]: a = a+(np.clip(blend(a, q[1], n["mode"]), 0, 1)-a)*q[2]
                r = np.clip(a, 0, 1), np.clip(a, 0, 1), np.ones((24, 64, 1)); 
            memo[i] = r; return r
        want = full(out)[0] if ok else pic[..., :3]; e = np.abs(chain(pic, fx)[..., :3]-want).max(); worst = max(worst, e); cnt += 1; mixes += any(n["t"] != "c" for n in N.values())
    check("ノードの処理が、接続どおりの計算と一致", worst < 2e-3 and cnt == 60 and mixes > 20, f"{cnt}通り(分岐あり{mixes}) 最大差 {worst:.1e}")
    # --- ウィンドウ: test_window.exe が計算したマスクと比べる
    worst = 0; n = 0; pic = np.ones((36, 64, 4), np.float32); pic[..., :3] = np.random.default_rng(4).random((36, 64, 3))
    for l in (BIN/"windows.txt").read_text("utf-8").splitlines():
        at, s, m, used, v = l.split("#"); FRAME[0] = int(at); m = dict(zip(("wx", "wy", "wz", "wr"), map(float, m.split()))); v = np.array(v.split(), float).reshape(36, 64)
        x = run(pic, win=s, qview=1, **m)[..., 0] if used == "1" else v; e = np.abs(x-v).max(); worst = max(worst, e); n += 1; e > 5e-3 and print("  差", e, s[:200])
    FRAME[0] = 0; check("ウィンドウのマスクが編集画面の計算と一致", n == 160 and worst < 5e-3, f"{n}通り 最大差 {worst:.1e}")
    x = run(pic, win="t=c;s=50;s1=0", sat=0); m = np.ptp(x[..., :3], -1) < 1e-4; d = np.hypot(np.arange(64)+.5-32, (np.arange(36)+.5-18)[:, None])/36; check("円の中だけ調整される", m[d < .18].all() and np.abs(x-pic)[d > .22].max() < 1e-6)
    a = run(pic, win="t=c;s=55", qview=1)[..., 0]; b = run(pic, qon=1, qh=120, qw=120, qview=1)[..., 0]; c = run(pic, win="t=c;s=55", qon=1, qh=120, qw=120, qview=1)[..., 0]; check("クオリファイアーとは重なった部分だけ", np.abs(a*b-c).max() < 1e-3)
    check("描きかけのカーブや無効なウィンドウは影響しない", np.abs(run(pic, win="t=b;open=1;p=0 0 0 0 0 0|t=c;on=0", sat=0)-run(pic, sat=0)).max() < 1e-6)
    # --- ドラッグ中の値: 設定に書いた場合と同じ結果になるか
    d = dict(ly=.1, lr=-.05, lg=.03, lb=.2, my=.1, mr=.2, mg=-.1, mb=.05, gy=1.1, gr=.9, gg=1.2, gb=1.05, oy=.01, or_=.02, og=-.03, ob=.04, temp=20.0, tint=-10.0, expo=.3, cont=1.2, pivot=.4, sat=130.0, boost=20.0, hue=15.0, shad=10.0, high=-20.0, lutmix=60.0,
        cv0="0 0;0.4 0.5;1 1", cv1="0 0.1;1 1", cv2="0 0;1 0.9", cv3="0 0;0.5 0.4;1 1", cv4="0.2 0.6", cv5="0.5 0.3", cv6="0.7 0.6", win="t=c;s=52;x=45;n=a%7Cb|t=l;s=40;sub=1;p=-0.2 -0.1 0.2 -0.1 0.2 0.1 -0.2 0.1")
    d |= dict(cv7="0.3 0.6", cv8="0.2 0.4;0.8 0.7", lsy=.02, lsr=.03, lsg=-.02, lsb=.01, lmy=.04, lmr=-.03, lmg=.02, lmb=.05, lhy=-.02, lhr=.03, lhg=.01, lhb=-.04, lr0=.3, lr1=.6, bs=20.0, md=15.0, vig=-10.0, x11=.9, x12=.1, x13=.05, x21=.02, x22=.95, x23=.03, x31=-.1, x32=.2, x33=1.1, xm=0.0, xmr=.3, xmg=.5, xmb=.2, xpl=1.0,
        sch=95.0, scs=20.0, scl=3.0, sct=10.0, qon=1.0, qinv=1.0, qh=30.0, qw=80.0, qs=12.0, s0=5.0, s1=90.0, l0=4.0, l1=96.0, qhn=1.0, qsn=0.0, qln=1.0, fh0=3.0, fh1=-4.0, fs0=5.0, fs1=6.0, fl0=7.0, fl1=8.0, qkb=5.0, qkw=90.0, qcb=10.0, qcw=20.0, qkr=5.0, qio=30.0)
    text = "".join(f"{k}\t{v}\n" for k, v in d.items()); check("ドラッグ中の値が全項目で設定値と同じ処理になる", lua(live=text) == lua(**d) and lua(live=text) != lua(), len(d))
    check("一部だけ渡した時、残りは設定値のまま", lua(live="lr\t0.25\n", sat=50.0, lr=.1) == lua(lr=.25, sat=50.0)); check("途中の値が無い時は設定値のまま", lua(live="", lr=.1) == lua(lr=.1))
    # --- v1.0: ログ、ミキサー、クリップ、輝度・彩度カーブ、ぼかし・シャープ、マットの仕上げ
    x = run(ramp, lsy=.05)[0, :, 0]-ramp[0, :, 0]; check("ログのシャドウは暗部だけを動かす", x[20] > .045 and abs(x[200]) < 1e-3, f"{x[20]:.3f} {x[200]:.3f}")
    x = run(ramp, lhy=-.05)[0, :, 0]-ramp[0, :, 0]; check("ログのハイライトは明部だけを動かす", x[230] < -.045 and abs(x[60]) < 1e-3); x = run(ramp, lmy=.05)[0, :, 0]-ramp[0, :, 0]; check("ログのミッドトーンは中間だけを動かす", x[112] > .03 and abs(x[10]) < 1e-3 and abs(x[245]) < 1e-3, f"{x[112]:.3f}")
    x = run(cube, x11=0, x12=1, x22=0, x21=1); check("ミキサーで赤と緑を入れ替え", np.abs(x[..., :3]-cube[..., [1, 0, 2]]).max() < 1e-3); x = run(cube*[.6, .6, .6, 1], x12=.3, xpl=1); check("輝度を維持", np.abs(lum(x)-lum(cube*[.6, .6, .6, 1])).max() < 2e-2); x = run(cube, xm=1, xmr=1, xmg=0, xmb=0); check("モノクロ", np.abs(x[..., :3]-cube[..., :1]).max() < 1e-3)
    x = run(ramp, sch=80, scl=10)[0, :, 0]; check("クリップ", abs(x.max()-.8) < 1e-3 and abs(x.min()-.1) < 1e-3 and abs(x[128]-ramp[0, 128, 0]) < 1e-3); x = run(ramp, expo=1, sch=100, scs=50)[0, :, 0]; check("ソフトクリップで明部の階調が残る", np.diff(x).min() >= 0 and x[200] < 1 and x[250]-x[150] > .03, f"{x[150]:.3f} {x[250]:.3f}")
    x = run(cube, cv7="0 0;1 0"); check("輝度→彩度0で無彩色", np.ptp(x[..., :3], -1).max() < 1e-3); x = run(P6, cv8="0.3 0.5;0.9 0.5;1 0.5"); check("変化なしの彩度→彩度", np.abs(x-P6).max() < 1e-3)
    rs = np.random.default_rng(8); ns = np.ones((108, 192, 4), np.float32); ns[..., :3] = .5+rs.normal(0, .05, (108, 192, 3)); fl = np.full((108, 192, 4), .5, np.float32); fl[..., 3] = 1
    im = np.dstack([np.random.default_rng(2).random((108, 192, 3)), np.ones((108, 192))]).astype(np.float32); s0 = SRC; j = [run(im, bs=v) for v in (1, 10, 26)]; globals()["SRC"] = s0.replace("if r <= 0 or r > 15.9", "if true"); k = [run(im, bs=v) for v in (1, 10, 26)]; globals()["SRC"] = s0; check("ぼかしの点をまとめても答えが同じ", s0.count("if r <= 0 or r > 15.9") == 1 and max(np.abs(p - q).max() for p, q in zip(j, k)) < 4e-3, f"{max(np.abs(p - q).max() for p, q in zip(j, k)):.1e}")
    check("ぼかしでざらつきが減り、平らな所は変わらない", run(ns, bs=50)[..., 0].std() < .02 and np.abs(run(fl, bs=50, md=50)-fl).max() < 1e-3); check("シャープでざらつきが増える", run(ns, bs=-50)[..., 0].std() > .06); gx = np.ones((108, 192, 4), np.float32); gx[..., :3] = (.5+.08*np.sin(np.arange(192)/3))[None, :, None]
    a, b, c = (run(gx, md=m)[54, 40:150, 0].std() for m in (-80, 0, 80)); check("ミッドトーンディテール: 正で細部が強く、負で弱く", a < b*.9 < b*1.1 < c, f"{a:.3f} {b:.3f} {c:.3f}")
    key = np.zeros((108, 192, 4), np.float32); key[..., 3] = 1; key[..., 2] = .5; key[20:90, 30:120, :3] = [.1, .7, .1]; hole = [(40, 60), (55, 80), (70, 100)]; spot = [(30, 150), (60, 160), (95, 20)]
    for y, z in hole: key[y, z, :3] = [0, 0, .5]
    for y, z in spot: key[y, z, :3] = [.1, .7, .1]
    q = dict(qon=1, qview=1); m0 = run(key, **q)[..., 0]; m1 = run(key, **q, qcb=30)[..., 0]; m2 = run(key, **q, qcw=30)[..., 0]
    check("クリーンブラックで黒い所の点が消え、形は残る", all(m0[p] > .9 and m1[p] < .05 for p in spot) and m1[30:80, 45:58].min() > .95 and all(m1[p] < .5 for p in hole)); check("クリーンホワイトで白い所の穴が埋まる", all(m0[p] < .1 and m2[p] > .95 for p in hole) and m2[5:15].max() < .05)
    key2 = key.copy(); key2[20:90, 30:120, :3] = [.1, .7, .1]; [key2.__setitem__((y, z, slice(0, 3)), [0, 0, .5]) for y, z in spot]; e0 = run(key2, **q, qkr=100)[55, :, 0]; e1 = run(key2, **q, qkr=100, qio=-100)[55, :, 0]; e2 = run(key2, **q, qkr=100, qio=100)[55, :, 0]
    check("マットのぼかし: 0で両側、-100で内側だけ、+100で外側だけ", .4 < e0[29:31].mean() < .6 and .02 < e0[25] < .5 and e1[:29].max() < .02 and e2[31:60].min() > .98 and e2[25] > .05, f"{e0[25]:.2f} {e0[34]:.2f} {e1[28]:.2f} {e2[31]:.2f}")
    x = run(prim, qon=1, qview=1, qgray=1)[0]; check("灰色表示: 選んだ色だけ残る", np.abs(x[1]-prim[0, 1]).max() < 1e-3 and np.abs(x[0, :3]-.42).max() < 1e-3); x = run(prim, qon=1, qview=1, qhn=0, qsn=0, qln=0)[0, :, 0]; check("色相・彩度・輝度を全部切ると全体が選ばれる", x.min() > .999)
    x = run(key2, qon=1, qkr=20, sat=0); check("仕上げたマットの範囲だけに調整がかかる", np.ptp(x[55, 70, :3]) < 1e-3 and np.abs(x[5, 5]-key2[5, 5]).max() < 1e-3)
    rng = np.random.default_rng(0); bad = 0
    tr = {n: (float(a), float(z)) for n, a, z in re.findall(r"^--track@(\w+):[^,\n]*,([^,]+),([^,]+)", SRC, re.M)}
    for i in range(200):
        x = run(cube, qon=i % 2, **{f"cv{j}": ";".join(f"{a:.4f} {b:.4f}" for a, b in zip(np.sort(rng.random(5)), rng.random(5))) for j in range(9) if rng.random() < .4}, **{n: float(rng.uniform(*q)) for n, q in tr.items()}); bad += not (np.isfinite(x).all() and x.min() >= 0 and x.max() <= 1)
    check("乱数設定200通りで異常値なし", bad == 0, f"異常 {bad}")
    # 書き出したLUT: 同じ設定をGPUで計算した色と比べる
    names = {l: (n, k) for k, n, l in re.findall(r"^--(track|check|string|file)@(\w+):([^,\n]*)", SRC, re.M)}; bins = {"2_日本語.cube": "lut_random33.bin", "10_shaper.cube": "lut_shaper.bin"}; worst = []
    for i, block in enumerate(re.split(r"^\[\d+\]\n", (BIN/"bake.txt").read_text("utf-8"), flags=re.M)[1:]):
        fx = []
        for one in block.split("*\n")[1:]:
            d = {}
            for line in one.splitlines():
                l, v = line.split("\t"); n, k = names[l]; d[n] = bins[v.split("\\")[-1]] if n == "lut" else v if k in ("string", "file") else float(v)
            fx.append(d)
        q = np.loadtxt([l for l in (BIN/f"bake_{i}.cube").read_text().splitlines() if l[0] in "0123456789"]).reshape(17, 17, 17, 3).transpose(2, 1, 0, 3); SIZE[:] = 289, 17
        worst.append(float(np.abs(chain(cube, fx)[..., :3] - q.reshape(17, 289, 3)).max()))
    check("書き出したLUTがGPUの色と一致する", len(worst) == 20 and max(worst) < 2e-3, f"{len(worst)}通り 最大誤差 {max(worst):.1e} {[round(w, 4) for w in worst if w >= 2e-3]}")
    raise SystemExit(bool(fails))
