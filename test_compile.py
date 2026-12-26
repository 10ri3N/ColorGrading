"""シェーダーのコンパイルと Lua の構文だけを確認する(映像の確認はしない)"""
import ctypes as C, re, pathlib
t = (pathlib.Path(__file__).parent/"カラーグレーディング.anm2").read_text("utf-8")
# 本体は警告もエラーとして扱うので、同じ設定 (1 << 18) で確かめる
d = C.WinDLL("d3dcompiler_47"); hr = 0
for name, h in re.findall(r"--\[\[pixelshader@(\w+):\n(.*?)\]\]", t, re.S):
    h = h.encode(); code, err = C.c_void_p(), C.c_void_p()
    e = d.D3DCompile(h, C.c_size_t(len(h)), None, None, None, name.encode(), b"ps_5_0", 1 << 18, 0, C.byref(code), C.byref(err)); hr = hr or e
    if err:
        vt = C.cast(C.cast(err, C.POINTER(C.c_void_p))[0], C.POINTER(C.c_void_p))
        print(C.string_at(C.WINFUNCTYPE(C.c_void_p, C.c_void_p)(vt[3])(err)).decode())
    print("HLSL", name, "OK" if e == 0 else hex(e & 0xffffffff))
L = C.CDLL(r"C:\Program Files\AviUtl2\luaJIT.dll"); L.luaL_newstate.restype = C.c_void_p
L.lua_tolstring.restype = C.c_char_p
s = C.c_void_p(L.luaL_newstate()); r = L.luaL_loadstring(s, t.encode())
print("Lua", "OK" if r == 0 else L.lua_tolstring(s, -1, None))
# 本体は設定項目を1つずつローカル変数にして渡す。LuaJIT の上限(200個)までの余裕を確かめる。超えると映像が真っ黒になる
import re
names = re.findall(r"^--(?:track|check|select|value|text|string|file|color|figure|font|folder|data)\w*@(\w+)", t, re.M); body = t[t.index("local ex = {}"):]
def fits(k):
    s = C.c_void_p(L.luaL_newstate()); r = L.luaL_loadstring(s, ("".join(f"local {n}=0;" for n in names) + "".join(f"local zz{j}=0;" for j in range(k)) + body).encode()); L.lua_close(s); return r == 0
room = max([k for k in range(0, 80) if fits(k)], default=-1); print("ローカル変数の余裕", room, "OK" if room >= 15 else "NG")
print("全体", "NG" if hr or r or room < 15 else "OK")
raise SystemExit(bool(hr or r or room < 15))
