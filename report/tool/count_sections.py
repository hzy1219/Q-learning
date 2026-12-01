# -*- coding: utf-8 -*-
import re
from docx import Document

P = r"D:\Desktop\Q-learning\report\实验报告.docx"
doc = Document(P)

def cjk(s):
    return len(re.findall(r"[\u4e00-\u9fff]", s))

cur = "0 前置"
buf = {}
order = []
for p in doc.paragraphs:
    pPr = p._p.pPr
    lvl = None
    if pPr is not None and pPr.outlineLvl is not None:
        lvl = pPr.outlineLvl.val
    if lvl == 0:
        cur = p.text.strip()
        if cur not in buf:
            order.append(cur)
            buf[cur] = 0
    buf[cur] = buf.get(cur, 0) + cjk(p.text)

tot = 0
for k in order:
    print("%6d  %s" % (buf[k], k))
    tot += buf[k]
for k in buf:
    if k not in order:
        print("%6d  %s" % (buf[k], k))
        tot += buf[k]
print("TOTAL CJK in paragraphs:", tot)
