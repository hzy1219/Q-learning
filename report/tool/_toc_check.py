# -*- coding: utf-8 -*-
"""两遍生成：从 PDF 实测各标题所在页，回填 _toc_pages.json。

用法：
    python _toc_check.py            # 只比对
    python _toc_check.py --update   # 回填页码（之后再重跑 gen_report.py 与 PDF 转换）
"""
import json
import os
import re
import subprocess
import sys

PT = r"C:\Users\LENOVO\tools\poppler\poppler-25.07.0\Library\bin\pdftotext.exe"
ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
PDF = os.path.join(ROOT, "report", "实验报告.pdf")
TOC = os.path.join(ROOT, "report", "tool", "_toc_pages.json")


def read_pages():
    pages = []
    for p in range(1, 61):
        out = subprocess.run([PT, "-layout", "-f", str(p), "-l", str(p), PDF, "-"],
                             capture_output=True)
        txt = out.stdout.decode("utf-8", "replace")
        if not txt.strip():
            break
        pages.append((p, txt))
    return pages


def footer(txt):
    lines = [l.strip() for l in txt.splitlines() if l.strip()]
    for l in reversed(lines[-3:]):
        if re.fullmatch(r"\d{1,2}", l):
            return int(l)
    return None


def norm(s):
    return s.replace(" ", "").replace("\u3000", "")


def locate(pages, names):
    """标题首次出现页（用页脚印刷页码）；跳过封面与目录页。

    目录页靠点线（dot leaders）识别，不用固定页码，正文页里不会出现长串点。
    """
    body = [(p, t) for p, t in pages if p > 1 and "......" not in t]
    actual = {}
    for name in names:
        key = norm(name)
        for p, txt in body:
            if key in norm(txt):
                actual[name] = footer(txt) or p
                break
    return actual


def main():
    update = "--update" in sys.argv
    pages = read_pages()
    with open(TOC, encoding="utf-8") as fh:
        toc = json.load(fh)
    with open(os.path.join(ROOT, "report", "tool", "_toc_entries.json"), encoding="utf-8") as fh:
        names = [text for _, text in json.load(fh)]
    toc = {name: toc.get(name, 0) for name in names}
    actual = locate(pages, list(toc.keys()))
    bad = []
    print("%-42s %5s %5s %s" % ("标题", "目录", "实际", "判定"))
    for name, want in toc.items():
        got = actual.get(name)
        ok = got == want
        if not ok:
            bad.append(name)
        print("%-42s %5s %5s %s" % (name, want, got, "OK" if ok else "MISMATCH"))
    print("total pages:", len(pages), "mismatch:", len(bad))
    if update and bad:
        changed = 0
        for name in bad:
            if actual.get(name) is not None and actual[name] != toc[name]:
                toc[name] = actual[name]
                changed += 1
        with open(TOC, "w", encoding="utf-8") as fh:
            json.dump(toc, fh, ensure_ascii=False, indent=1)
        print("updated %d entries in _toc_pages.json" % changed)
    return 0 if update or not bad else 1


if __name__ == "__main__":
    sys.exit(main())
