"""配布用 zip を 配布 フォルダに作る: panel\\build.bat dll の後に python build_release.py"""
import pathlib, zipfile
VER = "1.8"
here = pathlib.Path(__file__).resolve().parent
assert f"カラーグレーディング v{VER}" in (here / "カラーグレーディング.anm2").read_text("utf-8"), "anm2 の版が違う"
dll = here / "panel/build/ColorGradePanel.aux2"
assert f"パネル v{VER}".encode("utf-16-le") in dll.read_bytes(), "DLL の版が違う"
text = (here / "配布用_はじめにお読みください.txt").read_text("utf-8")
assert f"v{VER} " in text, "説明の版が違う"
crlf = lambda s: s.replace("\n", "\r\n")
out = here / "配布" / f"ColorGrading_v{VER}.zip"          # GitHub では日本語のファイル名が崩れる
out.parent.mkdir(exist_ok=True)
with zipfile.ZipFile(out, "w", zipfile.ZIP_DEFLATED, compresslevel=9) as z:
    z.write(dll, "Plugin/ColorGradePanel.aux2")
    z.write(here / "カラーグレーディング.anm2", "Script/カラーグレーディング.anm2")
    z.write(here / "LICENSE", "licenses/LICENSE.txt")
    z.write(here / "panel/sdk/license.txt", "licenses/AviUtl2_SDK_license.txt")
    z.writestr("package.ini", crlf(f"[package]\nid=ColorGrading.ja\nname=カラーグレーディング\ninformation=カラーグレーディング v{VER}\n").encode("utf-8"))
    z.writestr("package.txt", crlf(text).encode("utf-8"))
    z.writestr("はじめにお読みください.txt", crlf(text).encode("utf-8-sig"))
print(out, out.stat().st_size, "bytes")
