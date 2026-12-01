"""给 PowerShell 脚本补 UTF-8 BOM（PS 5.1 没有 BOM 会把中文注释当 ANSI 读）。

用法: python scripts/tools_add_bom.py scripts/ext_run.ps1 [more.ps1 ...]
"""
import sys

for path in sys.argv[1:]:
    with open(path, "rb") as f:
        data = f.read()
    if data.startswith(b"\xef\xbb\xbf"):
        print(f"[skip] {path}")
        continue
    with open(path, "wb") as f:
        f.write(b"\xef\xbb\xbf" + data)
    print(f"[bom ] {path}")
