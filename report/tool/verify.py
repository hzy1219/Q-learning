# -*- coding: utf-8 -*-
import os, re
from docx import Document

P = r"D:\Desktop\Q-learning\report\实验报告.docx"
doc = Document(P)

paras = doc.paragraphs
tables = doc.tables
body = []
for p in paras:
    t = p.text.strip()
    if t:
        body.append(t)
alltext = "\n".join(body)
for tb in tables:
    for row in tb.rows:
        for c in row.cells:
            alltext += "\n" + c.text

cjk = len(re.findall(r"[\u4e00-\u9fff]", alltext))
nows = len(re.sub(r"\s", "", alltext))
bad = alltext.count("\ufffd")

inline = doc.inline_shapes

h1, h2 = [], []
for p in paras:
    t = p.text.strip()
    if not t:
        continue
    pPr = p._p.pPr
    lvl = None
    if pPr is not None and pPr.outlineLvl is not None:
        lvl = pPr.outlineLvl.val
    if lvl == 0:
        h1.append(t)
    elif lvl == 1:
        h2.append(t)

print("== file ==")
print("bytes", os.path.getsize(P))
print("paragraphs", len(paras), "| non-empty", len(body))
print("tables", len(tables), "| images", len(inline))
print("cjk_chars", cjk, "| non-space chars", nows)
print("U+FFFD", bad)
print("== h1 (%d) ==" % len(h1))
for x in h1:
    print(" ", x)
print("== h2 (%d) ==" % len(h2))
for x in h2:
    print(" ", x)

# 检查禁用符号
for sym, name in [("“", "curly-quote"), ("—", "emdash-check"), ("**", "bold-markdown"),
                  ("##", "heading-markdown"), ("-->", "arrow")]:
    if sym in alltext:
        print("NOTE symbol present:", name, alltext.count(sym))
for w in ["总之", "值得注意的是", "综上所述"]:
    if w in alltext:
        print("BANNED", w, alltext.count(w))
if "（注" in alltext or "（说明" in alltext:
    print("BANNED parenthetical note")
if re.search(r"^\s*---\s*$", alltext, re.M):
    print("BANNED hr")
