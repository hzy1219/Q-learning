# -*- coding: utf-8 -*-
"""生成 report/实验报告.docx（python-docx）。"""

import io
import json
import os
import sys
from docx import Document
from docx.shared import Pt, Cm, RGBColor
from docx.enum.text import WD_ALIGN_PARAGRAPH, WD_TAB_ALIGNMENT, WD_TAB_LEADER
from docx.enum.table import WD_TABLE_ALIGNMENT
from docx.oxml.ns import qn
from docx.oxml import OxmlElement

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
OUTDIR = os.path.join(ROOT, "report")
# 本脚本位于 report/tool/ 下，代码截图与目录页码缓存都随脚本摆放，不能按 OUTDIR 找。
TOOLDIR = os.path.dirname(os.path.abspath(__file__))
os.makedirs(OUTDIR, exist_ok=True)
OUT = os.path.join(OUTDIR, "实验报告.docx")

# 目录页码由两遍生成得到：第一遍写出 0，转成 PDF 后回填真实页码再生成一遍。
# 页码表存在 _toc_pages.json，不存在时按 0 生成。
TOC_PAGES_PATH = os.path.join(TOOLDIR, "_toc_pages.json")
TOC_PAGES = {}
if os.path.exists(TOC_PAGES_PATH):
    with io.open(TOC_PAGES_PATH, "r", encoding="utf-8") as fh:
        TOC_PAGES = json.load(fh)

INFO = {"name": "贺镇宇", "sid": "2026302011010",
        "teacher": "高戈", "date": "2026 年 12 月 1 日"}

SONG, HEI, MONO = "宋体", "黑体", "Consolas"

doc = Document()

sec = doc.sections[0]
sec.page_width, sec.page_height = Cm(21.0), Cm(29.7)
sec.top_margin = sec.bottom_margin = Cm(2.54)
sec.left_margin = sec.right_margin = Cm(2.54)

normal = doc.styles["Normal"]
normal.font.name = SONG
normal.font.size = Pt(12)
normal._element.rPr.rFonts.set(qn("w:eastAsia"), SONG)
normal.paragraph_format.line_spacing = 1.5
normal.paragraph_format.space_before = Pt(0)
normal.paragraph_format.space_after = Pt(0)


def _style_font(style, font, size, bold):
    """把内置样式改成中文报告用的字体，并去掉默认的蓝色。"""
    style.font.name = font
    style.font.size = Pt(size)
    style.font.bold = bold
    style.font.italic = False
    style.font.color.rgb = RGBColor(0, 0, 0)
    rPr = style.element.get_or_add_rPr()
    rFonts = rPr.find(qn("w:rFonts"))
    if rFonts is None:
        rFonts = OxmlElement("w:rFonts")
        rPr.append(rFonts)
    for attr in ("w:ascii", "w:hAnsi", "w:eastAsia", "w:cs"):
        rFonts.set(qn(attr), font)


def _style_par(style, before, after, spacing=1.5):
    pf = style.paragraph_format
    pf.space_before = Pt(before)
    pf.space_after = Pt(after)
    pf.line_spacing = spacing
    pf.keep_with_next = True
    pf.first_line_indent = Pt(0)


# 用 Word 内置的 Heading 1/2，导航窗格、目录域、交叉引用才认得出章节
h1s = doc.styles["Heading 1"]
_style_font(h1s, HEI, 16, True)
_style_par(h1s, 18, 10)
h2s = doc.styles["Heading 2"]
_style_font(h2s, HEI, 14, True)
_style_par(h2s, 12, 6)

TOC_ENTRIES = []


def set_run(run, font=SONG, size=12, bold=False):
    run.font.name = font
    run.font.size = Pt(size)
    run.bold = bold
    rPr = run._element.get_or_add_rPr()
    rFonts = rPr.find(qn("w:rFonts"))
    if rFonts is None:
        rFonts = OxmlElement("w:rFonts")
        rPr.append(rFonts)
    for attr in ("w:ascii", "w:hAnsi", "w:eastAsia", "w:cs"):
        rFonts.set(qn(attr), font)


def set_outline(par, lvl):
    pPr = par._p.get_or_add_pPr()
    o = OxmlElement("w:outlineLvl")
    o.set(qn("w:val"), str(lvl))
    pPr.append(o)


def _run_with(elem):
    r = OxmlElement("w:r")
    r.append(elem)
    return r


def build_toc(anchor):
    """在 anchor 位置插入两级目录。目录是真 TOC 域，条目与页码是域的缓存结果。"""
    if not TOC_ENTRIES:
        return
    cursor = anchor._p
    first = None
    last = None
    for lvl, text in TOC_ENTRIES:
        p = doc.add_paragraph()
        pf = p.paragraph_format
        pf.line_spacing = 1.25
        pf.space_before = Pt(0)
        pf.space_after = Pt(0)
        pf.left_indent = Pt(24 if lvl == 2 else 0)
        pf.first_line_indent = Pt(0)
        pf.tab_stops.add_tab_stop(Cm(15.9), WD_TAB_ALIGNMENT.RIGHT, WD_TAB_LEADER.DOTS)
        set_run(p.add_run(text), HEI if lvl == 1 else SONG, 12, lvl == 1)
        set_run(p.add_run("\t"), SONG, 12)
        set_run(p.add_run(str(TOC_PAGES.get(text, ""))), SONG, 12)
        cursor.addnext(p._p)
        cursor = p._p
        if first is None:
            first = p
        last = p
    # 首段前放 begin + 域代码 + separate，末段后放 end，整串条目即成为 TOC 域
    b = OxmlElement("w:fldChar")
    b.set(qn("w:fldCharType"), "begin")
    tin = OxmlElement("w:instrText")
    tin.set(qn("xml:space"), "preserve")
    tin.text = 'TOC \\o "1-2" \\h \\z \\u'
    s = OxmlElement("w:fldChar")
    s.set(qn("w:fldCharType"), "separate")
    base = 1 if first._p.find(qn("w:pPr")) is not None else 0
    for k, e in enumerate((b, tin, s)):
        first._p.insert(base + k, _run_with(e))
    e = OxmlElement("w:fldChar")
    e.set(qn("w:fldCharType"), "end")
    last._p.append(_run_with(e))


def h1(text):
    p = doc.add_paragraph(style="Heading 1")
    set_run(p.add_run(text), HEI, 16, True)
    TOC_ENTRIES.append((1, text))
    return p


def h2(text):
    p = doc.add_paragraph(style="Heading 2")
    set_run(p.add_run(text), HEI, 14, True)
    TOC_ENTRIES.append((2, text))
    return p


def para(text):
    p = doc.add_paragraph()
    p.paragraph_format.line_spacing = 1.5
    p.paragraph_format.first_line_indent = Pt(24)
    p.alignment = WD_ALIGN_PARAGRAPH.JUSTIFY
    set_run(p.add_run(text), SONG, 12)
    return p


def code(text):
    p = doc.add_paragraph()
    p.paragraph_format.line_spacing = 1.0
    p.paragraph_format.space_before = Pt(6)
    p.paragraph_format.space_after = Pt(6)
    p.paragraph_format.left_indent = Pt(24)
    for i, ln in enumerate(text.split("\n")):
        if i:
            p.add_run().add_break()
        set_run(p.add_run(ln), MONO, 10)
    return p


def caption(text, keep_next=False):
    p = doc.add_paragraph()
    p.paragraph_format.space_before = Pt(3)
    p.paragraph_format.space_after = Pt(9)
    p.paragraph_format.line_spacing = 1.0
    p.alignment = WD_ALIGN_PARAGRAPH.CENTER
    p.paragraph_format.keep_with_next = bool(keep_next)
    set_run(p.add_run(text), SONG, 10.5, True)
    return p


def _borders(tbl):
    tblPr = tbl._tbl.tblPr
    for old in tblPr.findall(qn("w:tblBorders")):
        tblPr.remove(old)
    b = OxmlElement("w:tblBorders")
    for edge, sz, val in [("top", "12", "single"), ("left", "0", "none"),
                          ("bottom", "12", "single"), ("right", "0", "none"),
                          ("insideH", "0", "none"), ("insideV", "0", "none")]:
        e = OxmlElement("w:" + edge)
        e.set(qn("w:val"), val)
        e.set(qn("w:sz"), sz)
        e.set(qn("w:space"), "0")
        e.set(qn("w:color"), "000000")
        b.append(e)
    tblPr.append(b)


def _cell(cell, text, bold=False, align=WD_ALIGN_PARAGRAPH.CENTER):
    cell.vertical_alignment = 1
    p = cell.paragraphs[0]
    p.alignment = align
    p.paragraph_format.line_spacing = 1.0
    p.paragraph_format.space_before = Pt(2)
    p.paragraph_format.space_after = Pt(2)
    p.paragraph_format.first_line_indent = Pt(0)
    set_run(p.add_run(text), SONG, 10.5, bold)


def table(cap, header, rows, widths=None):
    caption(cap, keep_next=True)
    t = doc.add_table(rows=1 + len(rows), cols=len(header))
    t.alignment = WD_TABLE_ALIGNMENT.CENTER
    t.autofit = True
    _borders(t)
    t.rows[0]._tr.get_or_add_trPr().append(OxmlElement("w:tblHeader"))
    # 每一行都不允许在本行内部分页，避免数据行被切成两半
    for row in t.rows:
        row._tr.get_or_add_trPr().append(OxmlElement("w:cantSplit"))
    for j, h in enumerate(header):
        _cell(t.rows[0].cells[j], h, bold=True)
        tcPr = t.rows[0].cells[j]._tc.get_or_add_tcPr()
        tb = OxmlElement("w:tcBorders")
        bo = OxmlElement("w:bottom")
        bo.set(qn("w:val"), "single")
        bo.set(qn("w:sz"), "6")
        bo.set(qn("w:space"), "0")
        bo.set(qn("w:color"), "000000")
        tb.append(bo)
        tcPr.append(tb)
    for i, row in enumerate(rows):
        for j, val in enumerate(row):
            al = WD_ALIGN_PARAGRAPH.LEFT if j == 0 else WD_ALIGN_PARAGRAPH.CENTER
            _cell(t.rows[i + 1].cells[j], val, align=al)
    if widths:
        for j, w in enumerate(widths):
            for row in t.rows:
                row.cells[j].width = Cm(w)
    # 小表整块不跨页：Word / LibreOffice 都按「本行段落 keep_with_next」把下一行黏住，
    # 因此除最后一行外全部设上，标题又已 keep_with_next，三者一起保证标题、表头、
    # 数据行不会分落在相邻两页。行数多的长表不套用，否则会整块被推到下一页。
    if len(t.rows) <= 11:
        for row in t.rows[:-1]:
            for cell in row.cells:
                for par in cell.paragraphs:
                    par.paragraph_format.keep_with_next = True
    p = doc.add_paragraph()
    p.paragraph_format.line_spacing = 1.0
    p.paragraph_format.space_before = Pt(0)
    p.paragraph_format.space_after = Pt(0)
    set_run(p.add_run(""), SONG, 6)
    return t


def figure(relpath, cap, width_cm=15.0):
    p = doc.add_paragraph()
    p.alignment = WD_ALIGN_PARAGRAPH.CENTER
    p.paragraph_format.space_before = Pt(6)
    p.paragraph_format.space_after = Pt(3)
    p.paragraph_format.line_spacing = 1.0
    p.paragraph_format.keep_with_next = True
    p.add_run().add_picture(os.path.join(ROOT, relpath), width=Cm(width_cm))
    caption(cap)


CODE_N = [0]


def codeimg(name, cap, width_cm=14.4):
    """插入代码截图（report/tool/<name>.png），编号为「代码 N」。"""
    CODE_N[0] += 1
    p = doc.add_paragraph()
    p.alignment = WD_ALIGN_PARAGRAPH.CENTER
    p.paragraph_format.space_before = Pt(6)
    p.paragraph_format.space_after = Pt(2)
    p.paragraph_format.line_spacing = 1.0
    p.paragraph_format.first_line_indent = Pt(0)
    p.paragraph_format.keep_with_next = True
    p.add_run().add_picture(os.path.join(TOOLDIR, name + ".png"), width=Cm(width_cm))
    caption("代码 %d　%s" % (CODE_N[0], cap))


fp = sec.footer.paragraphs[0]
fp.alignment = WD_ALIGN_PARAGRAPH.CENTER
# 封面不显示页码，正文从第 2 页开始显示
sec.different_first_page_header_footer = True
r = fp.add_run()
set_run(r, SONG, 10.5)
f1 = OxmlElement("w:fldChar")
f1.set(qn("w:fldCharType"), "begin")
it = OxmlElement("w:instrText")
it.set(qn("xml:space"), "preserve")
it.text = " PAGE "
f2 = OxmlElement("w:fldChar")
f2.set(qn("w:fldCharType"), "end")
for e in (f1, it, f2):
    r._r.append(e)

# ---------------- 封面 ----------------
def blank(n=1, size=12):
    for _ in range(n):
        p = doc.add_paragraph()
        p.paragraph_format.space_before = Pt(0)
        p.paragraph_format.space_after = Pt(0)
        p.paragraph_format.line_spacing = 1.0
        set_run(p.add_run(""), SONG, size)


def page_break():
    p = doc.add_paragraph()
    p.paragraph_format.space_before = Pt(0)
    p.paragraph_format.space_after = Pt(0)
    p.paragraph_format.line_spacing = 1.0
    r = p.add_run()
    br = OxmlElement("w:br")
    br.set(qn("w:type"), "page")
    r._r.append(br)


blank(3)
tp = doc.add_paragraph()
tp.alignment = WD_ALIGN_PARAGRAPH.CENTER
tp.paragraph_format.space_after = Pt(10)
tp.paragraph_format.line_spacing = 1.0
set_run(tp.add_run("高级语言程序设计综合实验报告"), HEI, 26, True)

tp2 = doc.add_paragraph()
tp2.alignment = WD_ALIGN_PARAGRAPH.CENTER
tp2.paragraph_format.space_after = Pt(6)
tp2.paragraph_format.line_spacing = 1.0
set_run(tp2.add_run("选题 15　网格机器人强化学习系统"), HEI, 16, True)

tp3 = doc.add_paragraph()
tp3.alignment = WD_ALIGN_PARAGRAPH.CENTER
tp3.paragraph_format.space_after = Pt(0)
tp3.paragraph_format.line_spacing = 1.0
set_run(tp3.add_run("表格型 Q-learning 的实现、评估与跨布局测试"), SONG, 14)

blank(6)
for label, value in (("姓　　名", INFO["name"]), ("学　　号", INFO["sid"]),
                     ("指导教师", INFO["teacher"]), ("日　　期", INFO["date"])):
    p = doc.add_paragraph()
    p.alignment = WD_ALIGN_PARAGRAPH.CENTER
    p.paragraph_format.space_after = Pt(8)
    p.paragraph_format.line_spacing = 1.0
    set_run(p.add_run(label + "　"), HEI, 14)
    set_run(p.add_run(value), SONG, 14)
page_break()

# ---------------- 摘要 ----------------
h1("摘要")
para("本实验实现了一个网格机器人的表格型 Q-learning 系统。机器人在带静态障碍的二维网格中从起点出发，"
     "只能上下左右移动，撞墙时位置不变并扣奖励，通过多回合试错学习一条到终点的路线。程序用一张按状态乘动作"
     "索引的 Q 表存放动作价值，采用 ε-greedy 在随机尝试与按价值选择之间权衡，探索率由 1.0 指数衰减到 0.05；"
     "到达终点时不参与后续价值自举，每回合的步数上限取绝对上限与最短路的若干倍中的较小者。工程上分为地图、"
     "配置、Q 表、训练、评估、存档与菜单七部分，Q 表与训练记录都可保存并重新加载，加载时逐项校验。")
para("评估协议固定为探索率归零、Q 表只读、每个种子 100 回合。主实验在 4 张地图上各跑 5 个固定种子，共 20 次"
     "完整训练，成功率全部为 100.00%，成功回合平均步数与广度优先搜索求得的最短路完全相等，步数比值全为 1.000，"
     "截断数为 0。训练探索率从 1.0 衰减到 0.05，成功率落在 0.975 到 0.9935 之间，低于评估阶段的 100%。"
     "拓展部分比较了探索率与学习率的影响、奖励塑形、SARSA、传送门与一种相对坐标状态表示；并做了跨布局测试，"
     "只移动起点时 7 乘 7 上三档成功率为 1.000、1.000、0.667，15 乘 15 生成图上为 1.000、0.467、0.000，"
     "整图重排后降到 0.201。同墙体的补充对照中，传送门把最短路从 8 步缩至 5 步，但训练成功率达到阈值所需回合更多。"
     "报告结合轨迹分析了跨图失效的原因，并说明实验范围与文件一致性问题。")
p = doc.add_paragraph()
p.paragraph_format.line_spacing = 1.5
p.paragraph_format.space_before = Pt(12)
set_run(p.add_run("关键词："), HEI, 12, True)
set_run(p.add_run("强化学习；Q-learning；ε-greedy；广度优先搜索；可复现性"), SONG, 12)
page_break()

# ---------------- 目录 ----------------
th = doc.add_paragraph()
th.alignment = WD_ALIGN_PARAGRAPH.CENTER
th.paragraph_format.space_before = Pt(0)
th.paragraph_format.space_after = Pt(12)
th.paragraph_format.line_spacing = 1.5
set_run(th.add_run("目　　录"), HEI, 16, True)

toc_anchor = doc.add_paragraph()
toc_anchor.paragraph_format.space_before = Pt(0)
toc_anchor.paragraph_format.space_after = Pt(0)
toc_anchor.paragraph_format.line_spacing = 1.0
page_break()

# ---------------- 1 ----------------
h1("1　选题与需求分析")
h2("1.1　题目背景")
para("本实验对应综合实验大作业的选题 15“网格机器人强化学习系统”。机器人在带静态障碍的二维网格中从起点 S 出发，"
     "通过反复试错学习一条到达终点 G 的路线，求解方法为自行实现的表格型 Q-learning，不引入第三方强化学习库。"
     "路线好坏不用主观观察评价，而以广度优先搜索求出的最短路为标尺，比较关闭探索后策略所需步数与最短路步数的比值。")

h2("1.2　基本要求")
para("系统需要支持地图、奖励和训练参数设置，显示逐回合训练结果，并保存和加载 Q 表及训练记录。核心算法自行实现；撞墙、到达终点及步数耗尽分别处理。表 1 列出各项功能及实现位置，评估方法见 1.4 节。")
table("表 1　必做条目与实现位置",
      ["需求条目", "实现位置", "落实情况"],
      [["地图、奖励与训练参数可设置", "config.txt、config.cpp", "13 个配置键，带范围校验与跨键约束"],
       ["多回合训练，显示每回合步数与成败", "trainer.cpp 的 train()", "逐回合打印步数、成败、回报与当前 ε"],
       ["训练后演示路线", "菜单 3、--demo", "ε=0 贪心走一回合，逐步打印坐标与动作"],
       ["Q 表与训练记录可保存、可加载", "storage.cpp", "Q 表文本存档（带来源 meta）加 7 列 CSV（带 sidecar），加载逐项校验"],
       ["自行实现表格型 Q-learning", "trainer.cpp", "不使用第三方库，更新式手写"],
       ["兼顾随机尝试与按价值选动作", "pickAction()", "ε-greedy，ε 由 1.0 衰减到 0.05"],
       ["规定撞到障碍的处理方式", "Grid::step()", "位置不变、扣奖励、回合不结束、消耗 1 步"],
       ["到达终点不再计算后续价值", "runEpisodeCore()", "done 为真时不 bootstrap，目标只取即时奖励"],
       ["规定每回合最大步数", "stepLimitFor()", "取绝对上限与倍数乘最短路步数的较小者"],
       ["验收：关闭探索、多固定种子、统计并与 BFS 比较", "evaluator.cpp、scripts/*.ps1", "ε=0 冻结 Q 表，每 seed 100 回合，见 1.4 与第 7 节"]],
      widths=[5.0, 4.4, 6.6])

h2("1.3　扩展实验安排")
para("扩展实验围绕学习速度和地图变化展开。探索率与学习率扫描包含 4 份配置、4 张地图和 5 个种子，共 80 次运行。奖励参数在这些实验中保持不变，便于比较参数变化的影响。奖励设置也可以另做对照，但应比较成功率和路径长度，不能直接把不同奖励尺度下的累计回报作为优劣依据。")
para("地图变化实验包括只移动起点的 G1 和改变墙体的 G2。G2 每档有 20 张图，按改动格数及旧路径是否受阻分组。训练后的 Q 表直接用于变体图，评估期间不再更新，用来检验旧策略的适用范围。本实验没有测量换图后重新训练的恢复速度，相关结论仅限于不重训时的表现。")
para("算法对照包括势函数奖励塑形和 SARSA，二者均在 baseline 图上训练、评估。环境对照在同一墙体布局上分别使用普通空地、单向门、传送门及两者组合；状态表示对照则比较绝对坐标和相对目标偏移加局部墙位图的编码。各组分别讨论学习速度、路径长度和跨图复用效果。")

h2("1.4　评估方法")
para("正式评估关闭随机探索，冻结 Q 表，每个训练种子评估 100 回合，记录成功率、成功回合平均步数及其与 BFS 最短路的比值。训练和评估使用独立的随机数发生器，评估种子取训练种子的两倍加一。报告同时说明功能、程序结构和关键算法，并保留异常测试、失败案例及已知限制。")

# ---------------- 2 ----------------
h1("2　开发环境与运行说明")
h2("2.1　开发环境")
para("开发环境见表 2。工程保持 C++11，以满足现有实现的需要；文件读写使用 fstream，不依赖 filesystem。本机 GCC 8.1.0 的 filesystem 存在兼容性问题，这与 C++17 本身是否可用是两件事。")
table("表 2　开发环境",
      ["项目", "版本或配置"],
      [["操作系统", "Windows 10 64 位"],
       ["编译器", "MinGW-W64 g++ 8.1.0"],
       ["语言标准", "C++11"],
       ["构建系统", "CMake 4.4.4 与 Ninja 1.13.2"],
       ["编译选项", "-Wall -Wextra -Wpedantic，验收时另加 -Werror 要求零警告"],
       ["链接方式", "-static -static-libgcc -static-libstdc++，只依赖系统 DLL"],
       ["辅助工具", "PowerShell 5.1、Python 3 加 matplotlib 出图、Git"]],
      widths=[4.0, 11.2])

h2("2.2　构建方式")
para("工程根目录执行 build.bat 完成一键构建。脚本只有一条路径：用 PATH 上的 CMake 以 Ninja 生成器配置 build 目录，"
     "再调用 cmake --build 构建，不做编译器探测、不做生成器回退、也不再单独维护一份源文件清单。"
     "产物为 build 目录下的 robot、mapgen、robot_ext 三个可执行文件。")

h2("2.3　运行方式")
para("双击 run.bat 打开演示菜单，带参数时把参数转发给主程序。直接运行且不带参数时，程序按可执行文件所在位置向上"
     "最多三层寻找含 config.txt 的工程根目录并切换过去，因此在资源管理器中双击也能正确读到相对路径。三个程序都"
     "把控制台切到 UTF-8，中文菜单在 cmd 与 PowerShell 下都不乱码。退出码为 0 成功、1 运行期失败、2 参数错误，"
     "批量脚本据此判断，单个错例不会中断整批实验。")

# ---------------- 3 ----------------
h1("3　系统功能")
h2("3.1　主程序菜单")
para("不带参数启动进入交互菜单，共 12 项（编号 0 至 11），见表 3。菜单编号的上界与读取范围引用同一个常量，"
     "避免加了菜单项却忘了改范围这类两处失配。")
table("表 3　主程序菜单",
      ["编号", "功能", "说明"],
      [["1", "载入地图并求最短路", "打印网格，给出最短路步数、动作序列与逐格路径"],
       ["2", "训练并评估", "按当前参数训练，结束后关闭探索评估 100 回合"],
       ["3", "演示", "贪心走一回合，逐格打印动作与新位置"],
       ["4", "保存 Q 表", "写出带版本号、尺寸、布局哈希与训练来源 meta 的文本存档"],
       ["5", "加载 Q 表", "校验通过才替换内存中的表，并显示存档自带的来源"],
       ["6", "统计", "用当前 Q 表重新评估，输出成功率与平均步数"],
       ["7", "选择地图路径", "先试载入，成功后改动配置，失败不改动状态"],
       ["8", "修改参数", "按键值形式修改并立即校验"],
       ["9", "保存训练记录", "写出 7 列逐回合 CSV，并在旁写 x.meta.txt（含 CSV 的 SHA-256）"],
       ["10", "加载训练记录", "校验表头、列数、回合号连续性与布尔取值；旁文件匹配才恢复来源"],
       ["11", "清除当前训练记录", "确认后清空内存中的逐回合记录（不影响已落盘文件）"],
       ["0", "退出", "正常返回退出码 0"]],
      widths=[1.6, 4.4, 9.2])

h2("3.2　三个可执行文件与命令行")
table("表 4　构建目标与用途",
      ["目标", "用途"],
      [["robot", "主程序，提供菜单与全部命令行功能"],
       ["mapgen", "受控随机地图生成器，只产出地图与清单，不参与训练"],
       ["robot_ext", "扩展实验入口，与主程序共用核心实现"]],
      widths=[3.2, 12.0])
para("拆成三个目标是让主程序保持课程作业可读的面貌，扩展实验的代码与参数只属于 robot_ext；两者共用 grid、qtable、"
     "trainer、evaluator、storage 五个模块，自测断言已验证两者的 Q 表与 20 列 CSV 逐字一致。命令行还提供 --config、"
     "--map、--set、--seed、--out、--print-config、--bfs、--episode、--train、--demo、--csv、--save-q、--load-q、"
     "--batch 与 --help，其中 --set 遇到未知键直接报错退出，因为拼错键名会静默污染整批实验。")

h2("3.3　输入健壮性")
para("菜单读取整数时在闭区间内循环，非数字、夹带多余字符、超出范围都提示后重读，标准输入到达末尾时正常退出。"
     "未训练时保存 Q 表会被拒绝而不是写出全零表。地图载入失败时内存中已有的地图保持不变，选错地图不会毁掉现场。")

# ---------------- 4 ----------------
h1("4　程序结构")
h2("4.1　模块划分")
para("源码按环境、容器、算法、存档、交互五层切分，每个模块成对给出头文件与实现文件，职责与规模见表 5。")
table("表 5　模块划分与职责",
      ["文件", "行数", "职责"],
      [["grid.h, grid.cpp", "125 / 510", "地图载入与 11 项校验、打印、状态编码、邻居与转移、BFS"],
       ["qtable.h, qtable.cpp", "40 / 43", "Q 表容器，一维连续存储承载二维表"],
       ["config.h, config.cpp", "59 / 358", "键值解析、范围校验、跨键约束、参数快照"],
       ["trainer.h, trainer.cpp", "84 / 222", "ε-greedy、单回合循环、Q-learning 更新、步数上限"],
       ["actionselect.h", "98", "合法动作枚举、按 Q 取最大与平局容差，主程序与扩展共用"],
       ["evaluator.h, evaluator.cpp", "29 / 50", "评估协议，成功率与平均步数"],
       ["storage.h, storage.cpp", "132 / 814", "Q 表存档、20 列结果 CSV、7 列训练记录、布局哈希"],
       ["main.cpp", "1193", "命令行解析、菜单、演示、参数快照输出"],
       ["mapgen 三个文件", "33 / 384 / 225", "随机地图生成器与清单输出"],
       ["src/ext 目录", "3715", "扰动、传送门、塑形、SARSA、表示 B、Q 值导出"]],
      widths=[5.4, 2.8, 7.0])

h2("4.2　依赖关系")
para("依赖方向单向，底层模块绝不引用 main。config 被所有模块只读引用；grid 与 qtable 被 trainer、evaluator、storage "
     "引用；三者被 main 引用。grid 是只读环境，qtable 是纯容器，两者都不知道谁在训练，换更新规则只需改 trainer，"
     "SARSA 版本即复用同一套 grid 与 qtable、替换动作推进与更新式，而产出仍被同一套评估代码读取。")

h2("4.3　交互层与算法层的分离")
para("菜单、命令行解析、路径拼接全部留在 main.cpp；训练、评估、存档各自成对存在，不引用菜单代码，只通过输出流"
     "参数打印进度，因此同一套算法能被三个可执行文件共用。另一处刻意设计是 QTable 不提供只按 Q 值取最大的方法："
     "这样的方法看不到动作是否合法，而非法动作初值为 0、正常动作因每步扣分而为负，取最大会选到 0，智能体会主动撞墙。"
     "取动作一律走 actionselect.h 里只枚举界内非墙动作的共享函数，主程序与扩展程序共用同一份合法性判断与平局容差。")

# ---------------- 5 ----------------
h1("5　关键数据结构")
h2("5.1　Q 表")
para("Q 表逻辑上是行数为格数、列数为动作数的二维表，每格占一行，四列分别对应上、下、左、右。物理上用一个连续的 "
     "double 向量存放，容量为格数乘四，按“状态乘四加动作编号”寻址，与二维数组行主序一维化完全等价，"
     "区别只在分配次数与访存局部性。")
codeimg("code_qtable", "Q 表的分配与寻址（src/qtable.cpp）")
para("动作编号固定为 0 上、1 下、2 左、3 右，配套的行增量与列增量各四个值全工程只此一份，状态的一维下标取"
     "“行乘列数加列”、反解用整除与取余。这个顺序同时被存档格式、结果 CSV 与演示路径共用，改动会让旧数据整体失效，"
     "因此作为契约固定。选一维连续存储而不选向量的向量，是一次分配完成、读写没有二次指针解引用、存档与加载都是"
     "一次线性遍历；墙格占行不做压缩，即使 100 乘 100 全表也只有约 320 KB。")

h2("5.2　网格 Grid")
para("Grid 持有行数、列数、字符向量与起点终点下标，字符集为 # 墙、. 空地、S 起点、G 终点、B 起终同格，只认大写。"
     "邻居函数返回 −1 表示越界或撞墙，两种情形在语义上合并处理；单步转移返回含下一状态、即时奖励、是否终止、"
     "是否截断四个字段的结构体。把截断单独作为布尔量而不并入失败是关键：截断只是人为打断，环境本身并未终止，"
     "那一步仍要按贝尔曼目标自举，若当作失败并压低价值，学到的表会系统性偏离真实价值。")
codeimg("code_step", "单步转移：撞墙时位置不变、回合不结束（src/grid.cpp）")

h2("5.3　配置 Config")
para("配置共 13 个键，主实验取值为 alpha 0.1、gamma 0.9、epsilon 1.0、epsilon_min 0.05、epsilon_decay 0.995、"
     "train_episodes 2000、max_steps 200、max_steps_multiplier 5、seed 1、step_reward −1、goal_reward 0、"
     "wall_reward −1，地图为 baseline。数值项逐个做范围校验，探索率下限不得大于初值这类跨键约束在所有键读完后"
     "统一检查。重复键打印行号警告后由后值覆盖，未知键在配置文件里只警告并忽略、在 --set 里报错退出；"
     "地图属于环境输入而非可扫描超参数，因此不参与参数扫描。")

h2("5.4　训练记录")
para("每回合产生一条记录，含回合号、实际步数、是否成功、是否截断、累计回报、该回合实际使用的探索率，以及该回合"
     "所有更新项绝对 TD 误差的均值。撞墙且状态未变的那一步在 Q-learning 里既不存也不读 Q，不计入误差均值；"
     "SARSA 对实际执行的每个动作都更新，撞墙自环那一步也写表，因此会计入均值，这一差别在 6.8 节说明。"
     "探索率记的是衰减前的值，即这一回合真正掷骰子时用的数，与训练汇总里的末回合 ε 同源。")

h2("5.5　结果 CSV 的列")
para("每次运行写一份 20 列的结果 CSV，单看一份就能还原这次实验的完整条件，关键列见表 6。")
table("表 6　结果 CSV 关键列",
      ["列名", "含义"],
      [["train_success_rate", "训练阶段成功回合数除以训练回合数"],
       ["eval_success_rate", "评估阶段成功率，分母固定为 100"],
       ["avg_steps_on_success", "评估阶段只对成功回合取平均步数，无成功回合时为 0"],
       ["avg_steps_all", "评估阶段含截断回合的平均步数，截断按上限计入"],
       ["truncated_count", "评估阶段步数耗尽的回合数，取值 0 到 100"],
       ["bfs_steps", "最短路步数，作为标尺，不可达为 −1，起终同格为 0"],
       ["path", "评估中第一个成功回合的动作序列，分号分隔"]],
      widths=[4.6, 10.6])

h2("5.6　Q 表存档格式")
codeimg("code_qfile", "Q 表存档的首部与数据行（q_table.txt）", 12.0)
para("首行是版本标识，第二行记录尺寸与布局哈希，第三行是动作数，之后是元信息注释与逐行数据。第二行末尾的 16 位"
     "十六进制数是地图布局的 FNV-1a 64 位哈希，偏移基为 14695981039346656037、质数为 1099511628211。加载时依次校验"
     "版本号、尺寸、布局哈希、动作数、数据行数与序号，任一项不符就拒绝并返回退出码 1；数据按 "
     "std::numeric_limits<double>::max_digits10 输出，双精度下即 17 位有效数字，保证往返无损；"
     "解析先写入临时对象，全部通过才替换内存中的表。")
para("存档首部另有一行 # meta，记录训练时的 alpha、gamma、seed、回合数与来源，这组值在训练结束时就绑定到该表，"
     "之后在菜单里改参数不会改写它；加载没有 meta 的旧存档时，界面显示“来源未知”，而不是拿当前参数冒充训练条件。"
     "逐回合记录旁会写一份 .meta.txt 附注，记下生成它的表与训练条件，7 列 CSV 主体保持与旧版逐字兼容。")
para("结果 CSV 的参数列（第 4 至 13 列）是复现实验条件的输入，用最短可往返写法输出：0.1 仍写作 0.1，"
     "只有最短写法不足以还原原值时，才按需要展开到最多 17 位有效数字；速率与步数列是测量结果，沿用默认精度，"
     "逐回合记录仍是固定 6 位小数。")

# ---------------- 6 ----------------
h1("6　核心算法")
h2("6.1　Q-learning 更新式")
para("表格型 Q-learning 的更新式为：当前状态动作对的价值，加上学习率乘以“即时奖励加上折扣后的后继最大价值，"
     "再减去当前价值”这一增量。到达终点时后继最大价值取 0，公式退化为只保留即时奖励。代码对应关系如代码块。")
codeimg("code_update", "Q-learning 的更新与终止自举（src/trainer.cpp）")
para("更新用的是执行动作之前查到的旧值，先改表再算目标相当于用已经被污染的基准做增量，程序不会报错，只会学得慢或"
     "学偏。撞墙那一步的下一状态等于当前状态，其价值既不存也不读，条件里显式排除（这是 Q-learning 的写法；"
     "SARSA 会更新实际执行的撞墙动作，见 6.8 节）。到达终点不做自举，"
     "因为终态没有后继可执行动作，后继最大价值在数学上取 0。")

h2("6.2　取最大值只枚举合法动作")
para("计算后继最大价值时只遍历邻居函数返回值不小于 0 的动作，越界与撞墙的动作完全不进入枚举。屏蔽靠的是不枚举，"
     "而不是把非法动作写成负无穷：−inf 与有限值相加仍是 −inf，本身不会出错；但 −inf 减 −inf 这类不定式会得到非数，"
     "整条更新链上很难保证不出现这种组合，因此不在数值层面做屏蔽。这同时解释了"
     "容器类为何不提供按值取最大的接口：看不到合法性的取最大，正是撞墙的诱因。")

h2("6.3　ε-greedy 与平局处理")
codeimg("code_egreedy", "ε-greedy 选动作（src/trainer.cpp）")
para("探索率不小于 1 时直接随机；否则先掷一个均匀随机数，小于探索率就随机，否则按价值选。按价值选时做两趟扫描："
     "第一趟只在合法动作里求最大 Q，第二趟收集与最大值相差不超过 10 的负 12 次方（1e-12）的候选动作，"
     "再用均匀整数分布在候选里挑一个。必须先求最大再收集：若边扫边比较、遇到更大就清空候选，先出现的近似并列值"
     "会被后出现的挤掉，结果依赖动作的枚举顺序。容差取 1e-12，是因为 Q 的量级在 1 到 200 之间、双精度相对误差约 "
     "1e-16，这个量级能吸收同一次训练里不同累加顺序造成的末位差异，又不会把真正不同的动作并进来。若候选里有多个"
     "完全相等的值而只固定取第一个，智能体会永远偏向上，路线会带方向偏置，所以候选内还要再随机挑。"
     "四周全是墙时返回 −1，交给回合循环按撞墙处理，不抛异常。")
para("探索率在每回合结束时乘以衰减系数并夹到下限，baseline 从 1.000 衰减到 0.05，第 599 回合触底。早期接近 1，"
     "几乎全随机，负责把状态空间走一遍；后期降到 0.05，95% 的动作按价值选，负责把好路线走稳。下限留 0.05 而不降到 0，"
     "是为了训练结束后仍保留少量探索，避免锁死在某个次优策略上。")

h2("6.4　撞墙语义")
para("邻居函数返回 −1 时，下一状态等于当前状态、奖励取撞墙奖励、终止标志为假，也就是位置不变、回合不结束、仍消耗"
     "一步并计入步数上限。若让撞墙直接结束回合，智能体会通过反复撞墙规避后续扣分，形成刷分漏洞，因此撞墙必须仍"
     "计入步数并照常扣分。撞墙消耗交互预算（每一步都算进回合步数上限），并把这份奖励计入回合回报日志。"
     "但本实现的主 Q-learning 在撞墙那一步跳过更新：更新分支要求下一状态不等于当前状态，撞墙自环因此既不写入该动作的 Q，"
     "也不参与下一步自举；贪心阶段的避障靠的是取最大值时只枚举合法动作，而不是靠这条负奖励学出来。")
para("主实验里撞墙奖励与普通移动奖励都是 −1，Q 表上体现不出差别，这一点可以用定向实验直接看到：只把 wall_reward "
     "从 −1 改成 −100，在 baseline 图上固定种子 1 和其他参数跑 10 回合，Q 表全部数值与原设置相同，首回合回报却从 −35 变成 −1916。"
     "逐回合记录与两张 Q 表保存在 results/report-review-20261201 下的 wall_* 文件中。"
     "这说明撞墙代价进入了回报统计，没有进入这个实现里合法动作的 TD 目标。SARSA 不同：它用实际执行的动作自举，"
     "撞墙自环那一步照常写表，因此撞墙奖励会直接进入 Q 值（见 6.8 节与第 7.8 节）。这是两个更新式的实现差异，"
     "不能推广成「所有 Q-learning 都不会让撞墙代价影响价值」。")

h2("6.5　每回合最大步数与按最短路缩放")
para("每回合步数上限取两个值的较小者：绝对上限 200，以及倍数 5 乘以该图最短路步数。地图不可达时退回绝对上限，"
     "起点与终点同格时立即判定成功并返回 0 步。固定 200 在 2 乘 2 的小图上会让智能体多走一百九十多步、多承受大量"
     "负奖励，按最短路缩放能让上限随地图自适应；取较小者是写死的规则，倍数 5 是可扫描的参数。这个上限只依赖地图、"
     "与回合无关，训练与评估都在循环之外算一次并传入；只有单回合演示没有外层循环，仍按图算一次。")

h2("6.6　BFS 最短路基准")
para("最短路由广度优先搜索实现，借助父节点数组回溯完整路径，邻居枚举顺序固定为上、下、左、右，保证同一张图每次"
     "得到同一条路径，演示输出与 CSV 里的动作序列因此可复现。起点与终点同格返回 0 步、路径只含起点；不可达返回 −1。"
     "baseline 图返回 7 步，动作序列是向下四步接向右三步，逐格路径为 (1,1) 到 (2,1) 到 (3,1) 到 (4,1) 到 (5,1) 到 "
     "(5,2) 到 (5,3) 到 (5,4)。最短路为步数上限提供缩放基准、为步数比值提供分母、在演示时给出可对照的最优路线，"
     "三个用途共用同一个函数。")
codeimg("code_bfs", "BFS 主循环与父节点回溯（src/grid.cpp）")

h2("6.7　可复现性")
para("训练与评估各用一个梅森旋转发生器，评估的种子取配置值的两倍加一，两次互不干扰：共用同一实例会让评估次数变成"
     "影响训练结果的隐性变量，全局的 rand 与 srand 也被禁用，因为那是全局状态、无法多实例分离。同一份配置与同一个"
     "种子重复训练得到逐字相同的 CSV，自测脚本对此有专门断言。")

h2("6.8　拓展部分的机制与指标定义")
para("势函数奖励塑形取 Phi(s)=−w·d(s,G)，其中 d 为曼哈顿距离，实验取 w=1，实际训练奖励为 r′=r+γPhi(s′)−Phi(s)。Ng 等人的方法表明，在满足势函数形式和终止处理条件时，这种变换保留原任务的最优策略（表 14，文献 4）；本实现终点势为 0，步数截断时仍自举。它提供了与目标距离有关的反馈，但曼哈顿距离不反映绕墙代价，不能保证每张地图上都加快学习。塑形组的回报和 Q 值尺度发生变化，因而比较成功率、路径长度及达到成功率阈值所需回合，不直接比较平均回报。Q 是否为零也不能可靠地用作访问标记。")
para("SARSA 使用 Q(s,a)←Q(s,a)+α[r+γQ(s′,a′)−Q(s,a)]，其中 a′ 由实际执行的 ε-greedy 策略选出；终态不自举。Q-learning 则使用下一状态的最大合法动作值。本项目还有一项实现差别：Q-learning 跳过撞墙自环的更新，SARSA 更新所有实际执行的动作，包括撞墙。因此，两组差异同时涉及自举目标和撞墙更新处理，不能全部归因于 on-policy 与 off-policy 的区别。固定 α=0.1、ε 下限 0.05、2000 回合的结果只能说明有限预算下的表现，不能据此声称满足理论收敛条件。")
para("单向门与传送门。单向门记为箭头字符，离开该格只能沿箭头方向，进入该格也只能从箭头方向进入，"
     "其余方向一律按撞墙处理，即位置不变、仍消耗一步、扣撞墙奖励。传送门记为 T、必须成对出现，"
     "踏上任意一端立即被送到另一端，整段只算 1 步，BFS 在这张图上按有向边搜索，因此第 7.10 节传送门组的步数比值"
     "分母是有向最短路而不是普通最短路。")
para("状态表示 B。每个状态的键由两段拼成：第一段是相对终点的偏移与尺寸，第二段是 3 乘 3 邻域墙位图，共 9 个比特，"
     "越界按墙计。键的公式是先算行偏移 dr 等于终点行减当前行加上行数减 1、列偏移 dc 等于终点列减当前列加上列数减 1，"
     "再算 (dr 乘 (2 乘列数减 1) 加 dc) 乘 512 加墙位图位掩码，状态空间因此是 (2 乘行数减 1) 乘 (2 乘列数减 1) 乘 512。"
     "指标定义如下。单图编码冲突率等于 1 减去单张地图上不同键的个数除以非墙格数；dr、dc 与墙位图合起来能唯一反解"
     "出格子坐标，同一张固定目标的地图上不同非墙格不会共键，因此这个量由构造恒为 0，只能说明编码在单图内无碰撞，"
     "不能用来衡量跨图冲突。旧表覆盖率是加载旧表后、可达非墙格里该键上存在非零 Q 值的比例，衡量旧表的知识有多少"
     "落到了新图的格子上，L2 档为 0.701、L3 档为 0.030。跨图键冲突取两张图的共同键，逐一比较合法动作集合、后继键"
     "集合与按 BFS 距离选出的最优动作，任一项不一致即记为冲突。这里必须区分两种汇总方式，详见 7.9 节表 11："
     "以共同键为权重的合并键比例，L2 为 87/202 = 0.430693、L3 为 12/13 = 0.923077；"
     "对每张图先算自己的比例再平均的条件图均值，L2 为 0.439015（20 张图都有共同键）、"
     "L3 为 0.952381（只有 7 张图有共同键）；L3 另 13 张图没有共同 key，其条件冲突比例是 0/0，不适用、不参与平均。")

# ---------------- 7 ----------------
h1("7　主要测试结果")
h2("7.1　实验设置")
para("主实验为 baseline 参数乘 4 张地图乘 5 个随机种子，共 20 次完整运行。每次训练 2000 回合，结束后关闭探索评估 "
     "100 回合，Q 表在评估期间冻结。四张地图为 baseline（7 乘 7，最短路 7 步）、corridor（3 乘 11，8 步）、"
     "dead_ends（7 乘 7，13 步）、open_field（5 乘 5，4 步），前三张覆盖拐弯、窄道与死胡同支路，第四张有多条等长最优路。")

h2("7.2　主实验结果")
para("四张地图五个种子的汇总结果见表 7。20 次运行成功率全部为 100.00%，没有一个种子出现失败；步数比值全部为 "
     "1.000，即每个种子学到的路线步数都精确等于最短路步数；截断数全部为 0。由于 20 次运行全部成功、没有任何失败"
     "样本，成功率的两端区间都落在 100.00%，不具区分度，因此表中不单列区间，只保留成功率一列。主表按组等权取均值，"
     "成功率 100.00%，步数比值 1.000。")
table("表 7　主实验结果",
      ["地图", "规模", "BFS", "成功率", "step_ratio", "平均步数", "截断"],
      [["baseline", "7×7", "7", "100.00%", "1.000", "7.000", "0"],
       ["corridor", "3×11", "8", "100.00%", "1.000", "8.000", "0"],
       ["dead_ends", "7×7", "13", "100.00%", "1.000", "13.000", "0"],
       ["open_field", "5×5", "4", "100.00%", "1.000", "4.000", "0"]],
      widths=[2.6, 1.8, 1.6, 2.4, 2.4, 2.4, 1.6])

h2("7.3　训练阶段成功率")
para("训练阶段的随机动作比例由 100% 逐步衰减至 5%，这些动作造成少量绕路与撞墙，进而导致截断；评估阶段探索归零，成功率升到 100%。"
     "两阶段的差别不只来自探索噪声：评估用的是训练结束时的 Q 表，而训练成功率是整个 2000 回合的平均，"
     "早期还包括尚未形成有效路线的回合。因此这条差值只能说明训练全程的平均水平低于训练结束时的策略，"
     "不能把它单独归因于探索噪声的代价。若要把两者分开，需要对固定回合号分段统计，本实验没有做这一步。"
     "逐种子结果见表 8。")
table("表 8　训练阶段成功率（逐种子）",
      ["地图", "种子 1", "种子 2", "种子 3", "种子 4", "种子 5"],
      [["baseline", "0.979", "0.976", "0.975", "0.979", "0.979"],
       ["corridor", "0.985", "0.9815", "0.982", "0.987", "0.984"],
       ["dead_ends", "0.979", "0.978", "0.980", "0.982", "0.9785"],
       ["open_field", "0.9935", "0.9895", "0.9915", "0.989", "0.992"]],
      widths=[3.2, 2.5, 2.5, 2.5, 2.5, 2.5])
para("20 个种子落在 0.975 到 0.9935 之间，没有一个达到 1.000。corridor 与 open_field 更高，因为前者是唯一解的"
     "长走廊、后者有多条等长最优路，随机动作造成的偏离更容易被纠正；dead_ends 的死胡同支路会把随机探索带进死路，"
     "成功率因此与 baseline 接近。")

h2("7.4　学习过程")
figure("figures/generalization/fig_learning_curve.png",
       "图 1　baseline 训练过程（5 个种子，50 回合滑动平均）。来源：figures/generalization/fig_learning_curve.png")
para("四个子图依次为探索率、训练成功率、每回合步数与绝对 TD 误差均值。探索率从 1.000 指数衰减到 0.05，第 599 回合"
     "触底；滑动窗口成功率在 200 回合前后饱和到 100%；每回合步数从约 32 步降到 7 步并贴住最短路虚线；误差均值从 10 的"
     "0 次方量级降到 10 的 −3 到 −4 次方量级。步数曲线的形态从侧面验证了奖励设置：每步 −1、终点 0 时最优策略等价于"
     "步数最少，学到的策略与最短路标尺天然对齐。误差曲线在 750 回合之后不再单调下降，而在 10 的 −3 到 −4 次方之间"
     "波动，因为此时大部分回合已走最优路，只剩探索掷骰子造成的偶发更新。")

h2("7.5　Q 值与贪心策略")
figure("figures/generalization/fig_qmap_policy.png",
       "图 2　baseline 每格的最大 Q 值与贪心动作。来源：figures/generalization/fig_qmap_policy.png",
       width_cm=12.0)
para("每格底色是该格四个合法动作中的最大 Q 值，箭头是贪心动作，绿圈为起点，橙块为终点。颜色从起点一侧到终点一侧"
     "逐渐变浅，这个梯度由每步 −1、终点 0 与折扣因子共同决定：从某格沿最优路走 k 步到达终点时，前 k−1 步各落在"
     "一个非终点格、每次拿 −1，第 k 步进入终点拿 0，折扣回报为 −(1 + γ + … + γ 的 k 减 2 次方)，也就是 "
     "−(1 − γ 的 k 减 1 次方) 除以 (1 − γ)。它不等于 −k，只有 γ 取 1 时才退化为 −(k−1)。baseline 图上从起点 "
     "(1,1) 到终点 (5,4) 共 7 次移动，前 6 次各拿 −1，代入 k 等于 7 得 −(1 − γ 的 6 次方) 除以 (1 − γ)，γ 为 0.9 "
     "时为 −4.68559，与存档里该格向下的 Q 值 −4.685589999999989 一致（差 1.15e-14，是双精度累加的末位误差）。"
     "所有箭头都指向下一跳，没有一支指向墙，这是取最大值只枚举合法动作的外在表现。")

h2("7.6　数据保存与重新加载")
para("Q 表的往返用两条命令验证：先训练并保存，再加载并演示。加载时第二行记录的尺寸与布局哈希会与当前地图比对，"
     "不匹配就拒绝并返回退出码 1，防止把为甲图训好的表当成乙图结果上报；扩展实验里为观察旧策略在新图上的表现主动"
     "放宽过一次校验，这次放宽直接产生了第 8 节的第一个失败案例。7 列逐回合记录同样支持保存后重新加载，加载时校验"
     "表头逐字匹配、恰为 7 列、回合号从 1 连续递增、成功与截断两个字段只接受 0 或 1，主程序与扩展程序写出的格式完全"
     "相同、可以互相读取，参数快照也能被配置文件解析器原样读回。逐回合记录还会拒绝三类语义矛盾的记录："
     "success 与 truncated 同时为 1、epsilon 不在 [0,1]、td_mean 为负或非有限值；引号按 RFC 4180 严格解析，"
     "未闭合或闭合后夹带字符都会整行拒绝，坏行不会留下半截记录。Q 表首部的 meta 与表绑定，加载时显示训练条件，"
     "不随当前菜单参数变化。")

h2("7.7　异常输入测试")
para("data/maps/_bad 目录下准备了 10 个非法地图用例，逐个载入全部返回退出码 1 并报地图载入失败：空文件、首行不是"
     "两个整数、实际行数少于声明、实际行数多于声明、某行长度与列数不符、含非法字符、无起点、多起点、无终点、多终点；"
     "另有尺寸超限一类由行列乘积上界挡下。校验共 11 项，并且先解析到临时对象、全部通过才替换内存中的地图。"
     "两个边界图单独处理：终点被墙完全围死的图最短路返回 −1、步数上限退回绝对上限 200；起点与终点同格的图最短路返回 "
     "0、训练与评估都立即判定成功。这两类行不进入主表均值，前者没有标尺可比，后者步数比值会除零。")

h2("7.8　参数敏感性")
para("参数扫描为 4 份配置乘 4 张地图乘 5 个种子，共 80 次运行、16 个汇总组。四份配置只在单个键上不同：学习率 0.3、"
     "baseline、初始探索率 0.05、初始探索率 0.5。最终评估成功率全部为 100.00%，步数比值全部为 1.000，成功平均步数仍是 "
     "7、8、13、4，截断全部为 0；学习过程的差异见表 9。")
table("表 9　各变体在 baseline 图上的学习速度（5 个种子）",
      ["变体", "首成功回合", "达 90% 所需回合", "训练成功率"],
      [["Q-learning（baseline）", "6.8", "110.2", "0.978"],
       ["初始探索率 0.05", "1.6", "50.0", "0.998"],
       ["初始探索率 0.5", "3.2", "62.8", "0.993"],
       ["学习率 0.3", "6.4", "99.6", "0.981"],
       ["势函数塑形加 Q-learning", "7.6", "98.6", "0.982"],
       ["SARSA（on-policy）", "11.8", "118.4", "0.976"]],
      widths=[5.4, 3.0, 3.6, 3.0])
para("表中三个指标的口径如下。首成功回合是该种子第一次成功到达终点的回合号，5 个种子取算术平均。达 90% 所需回合"
     "定义为最近 50 回合的滑动成功率首次达到或超过 0.90 的回合号，同样取 5 个种子的平均；它是首次跨过阈值，"
     "不要求此后一直保持，且回合号小于 50 的窗口不参与判断，因此该指标的理论下界就是 50。达不到的种子记为缺失，"
     "不计入该列平均。训练成功率是整个 2000 回合里成功回合所占比例，先按种子算再取平均。"
     "三列都来自 results/optional 下各变体的逐回合记录，可由第 10.2 节所述脚本重算。")
para("在本次 baseline 小图上，较低初始探索率更早达到滑动成功率阈值。这个结果不能直接外推到大图：已有 15×15 数据只使用同一套 baseline 探索计划，没有进行不同探索率的配对扫描。ε0=0.05 组的 5 个种子均在第 50 回合达标，恰好等于窗口宽度，只能说明第一个完整窗口已经达到阈值，不能把 50 回合当作精确的收敛时间。")
figure("figures/optional/fig_sample_efficiency.png",
       "图 3　各变体的样本效率（5 个种子，误差线为按样本单元计算的描述性区间）。来源：figures/optional/fig_sample_efficiency.png")
para("图 3 比较了同一地图上的学习过程。2026-12-01 用当前源码重跑 Q-learning、塑形与 SARSA，各 5 个种子，得到与表 9 相同的均值。达到 90% 成功率所需回合分别为 110.2、98.6、118.4，种子间样本标准差分别为 7.26、3.44、6.80。塑形组比基线平均提前 11.6 回合，SARSA 平均晚 8.2 回合；三组最终评估成功率均为 1.000、步数比值均为 1.000。塑形增加了距离反馈，SARSA 的更新会计入探索动作及撞墙自环，这些机制与观察到的差异相符，但 5 个种子的均值不足以确立普遍优劣。重跑的命令、逐回合记录和汇总保存在 results/report-review-20261201。")

h2("7.9　换地图后的表现")
para("扰动档位同时改变了改动格数和旧路径受阻情况，不能把 1.000、0.400、0.201 当作只由格数决定的剂量关系。表 13 中被堵 2 至 5 格的成功率并不单调，说明改动的位置和新图的连通结构同样关键。现有实验适合说明不同扰动条件下的失效程度；若要单独估计每增加一格的影响，还需在匹配路径受影响程度的地图上做配对设计。")
para("同一尺寸下改动墙体的三档各 20 张图乘 5 个种子。第一档只改 1 至 2 格且不压旧路径，成功率 1.000；第二档改 3 至 "
     "5 格且至少一格压在旧最短路上，成功率 0.400；第三档整图重排、改动不少于 8 格，成功率 0.201。图 4 三栏依次为"
     "成功率、逐图成功率排序与成功回合的步数比值。")
figure("figures/generalization/fig_g2_perturb.png",
       "图 4　布局扰动三档的评估结果（每档 20 张图乘 5 个种子）。来源：figures/generalization/fig_g2_perturb.png")
para("图 3、图 4 的误差线是按样本单元计算的描述性区间（均值 ± t 区间半宽），不是独立训练次数的置信区间。"
     "图 3 每组只有 5 个独立训练，区间可以读作训练之间的波动；图 4 每档 100 个单元只来自 5 次训练"
     "（train/seed1 到 seed5），同一张 Q 表被 20 张图共享，单元之间既不独立也不一定同分布，"
     "这个区间既不是对总体均值的 95% 置信区间，也不能按 100 个独立样本解读；它只描述这 100 个观测的离散程度。"
     "要给出可作推断的区间，需要按图与训练 seed 两层做层次估计，本实验没有做，因此不给出推断性结论。")
para("只移动起点、墙体逐字符不变的另一组，7 乘 7 上三档为 1.000、1.000、0.667；15 乘 15 的三张生成图上为 1.000、"
     "0.467、0.000。图 5 是 15 乘 15 组的完整结果，右栏成功行步数比值全部落在 1.000，说明只要能到终点走的就是新图的"
     "最短路，失效方式是彻底走不到而不是走弯路。")
figure("figures/generalization/fig_g1_start_15.png",
       "图 5　只移动起点在 15×15 生成图上的结果（3 张图乘 5 个种子）。来源：figures/generalization/fig_g1_start_15.png")
para("状态表示 B 用相对偏移加 3 乘 3 墙位图替代绝对坐标批量编码状态，在 L2、L3 两档扰动图上做了跨图对照。"
     "实现上并没有尺寸拒绝：robot_ext 不会因为图大于 7 乘 7 就报错，表示 B 的状态空间是 (2 行减 1) 乘 (2 列减 1) 乘 512，"
     "15 乘 15 时为 29 乘 29 乘 512 约 43 万个槽位，按每个槽位四个 double 计约 13.1 MiB，表格法完全放得下；"
     "本实验只在不超过 7 乘 7 的图上跑表示 B，是实验范围的选择，不是容量限制。")
para("L2 档上表示 A 与 B 的成功率都是 0.400，旧表覆盖率 0.701；L3 档上 B 为 0.363、A 为 0.201，旧表覆盖率只有 "
     "0.030。为了判断 B 的成功率里有多少来自旧表知识，增加全零表对照：同一批图、同一评估协议，把 Q 表所有项置 0，"
     "贪心在等值动作之间随机。这是一组逐单元可配对的对照——同一个图、同一个种子、同一套评估回合，两种初值表各自跑一遍，"
     "样本单位是「图×种子」的 100 个单元，不是 100 个独立训练。")
table("表 10　表示 B 与全零表的逐单元配对结果（100 个图×种子单元）",
      ["档位", "表示 B 成功率", "全零表成功率", "配对平均差（B − 零表）", "旧表覆盖率"],
      [["L2", "0.400", "0.253", "+0.147", "0.701"],
       ["L3", "0.363", "0.330", "+0.033", "0.030"]],
      widths=[1.8, 3.2, 3.2, 4.6, 3.0])
para("配对平均差先在同一图与种子内计算，再取均值。L2 上 B 与全零表相差 0.147，旧表覆盖率为 0.701；L3 上只相差 0.033，覆盖率降至 0.030。较低覆盖率意味着大多数新图状态无法命中旧表中的非零值，与 L3 上差距较小的观察相符。由于未做考虑图和训练种子相关性的推断分析，这些差值只描述本批样本，不据此判断迁移收益是否稳定。")
para("A 在 L3 的平均成功率为 0.201，低于同协议全零表的 0.330。这说明本批重排地图上，旧坐标表的贪心偏好可能比等值动作间随机选择更不利。为检查状态键在换图后是否仍表示相近局面，表 11 分别统计共同键的冲突比例和逐图平均冲突比例。")
table("表 11　跨图键冲突的两种汇总方式",
      ["档位", "共同键总数", "任一冲突数", "合并键比例（任一冲突 ÷ 共同键）", "有共同键的图数", "条件图均值（仅这些图）"],
      [["L2", "202", "87", "0.430693", "20 / 20", "0.439015"],
       ["L3", "13", "12", "0.923077", "7 / 20", "0.952381"]],
      widths=[1.6, 2.6, 2.4, 5.6, 3.2, 3.8])
para("合并键比例以共同键数加权；条件图均值则先算每张图的冲突比例，再对有共同键的图取平均。L3 有 13 张图没有共同键，这些图的比例无定义，不作为零值参与平均。后继键、最优动作及合法动作的冲突可以同时出现，因此分项之和可能超过发生任一冲突的键数。")
para("跨图键冲突用于描述局面变化，尚不能解释成功率差异的因果关系：后继键不同不一定使当前动作失效，单个 BFS 首选动作不同也不等于最优动作集合互不相容。本批数据中，B 相对全零表在 L2 的成功率差较大，在 L3 的差较小；是否稳定仍需在更多地图和种子上检验。")


# Report review 2026-12-01
h2("7.10　单向门、传送门与普通地图的学习对照")
para("为区分门与传送机制的影响，在同一张 7×7 墙体布局和相同起终点上设置四组：普通空地、仅单向门、仅传送门、两者同时存在。四组均使用 robot_ext 的 portal 环境与相同 Q-learning 更新方式；普通组只是没有特殊字符，奖励仍为普通步 −1、撞墙 −1、终点 0。每组用种子 1 至 5 从零训练 2000 回合，再冻结 Q 表、关闭探索评估 100 回合。除特殊格外参数一致；但转移结构及最短路不同，不能把原始步数直接解释为算法学习能力。")
table("表 12　同墙体地图的特殊格对照（各 5 个训练种子）", ["地图版本", "训练成功率", "达90%回合", "BFS步数", "评估成功步数", "评估成功率"], [['普通空地', '0.9815', '99.4', '8', '8.0', '1.000'], ['仅单向门', '0.9836', '95.6', '8', '8.0', '1.000'], ['仅传送门', '0.9689', '151.4', '5', '5.0', '1.000'], ['单向门与传送门', '0.9717', '137.6', '5', '5.0', '1.000']], widths=[3.0, 2.4, 2.8, 2.0, 2.8, 2.4])
para("四组最终均学到各自地图的最短路，步数比值均为 1.000。仅单向门组与普通组的最短路都是 8 步，达到 90% 阈值平均为 95.6 和 99.4 回合，相差 3.8 回合；在这张图上，门没有增加最短路线长度，但会改变可行动作和探索轨迹。差距较小，不能据此得出单向门普遍有利的结论。")
para("仅传送门组和组合组将最短路从 8 步缩至 5 步，最终路线缩短了 37.5%，但达到 90% 成功率分别需要 151.4 和 137.6 回合，均晚于普通组的 99.4 回合。各种子阈值回合数的样本标准差依次为普通组 5.41、仅门组 5.77、仅传送组 16.65、组合组 5.59。传送缩短了最优路线，却没有在本实验中加快早期学习。一个相关因素是步数上限也随 BFS 从 40 步降为 25 步，随机探索更容易被截断；传送还改变了局部动作的后继状态。这里没有固定上限的独立对照，因而不能分离这两种因素的贡献。")
para("本组数据来自 2026-12-01 的独立补充批次，地图和结果保存在 results/report-review-20261201。它补充了普通地图实际训练的结果，而不只是比较两种地图的 BFS 长度；结论范围限于这张布局及所用训练预算。")

# ---------------- 8 ----------------
h1("8　出错或效果不理想的案例分析")
h2("8.1　案例一：两格之间往返直到截断的确定性死锁")
para("现象。布局扰动的第二档共 100 个图×种子评估单元，成功率 0.400，失败单元占比 0.60。取其中一张做 ε=0 的单回合"
     "轨迹。轨迹文件共 46 行：前 45 行是 45 个动作，第 46 行是截断标记（动作 −1、奖励 0）。第 0 步在 (1,1) 向下到 "
     "(2,1)，第 1 步在 (2,1) 向上回 (1,1)，此后 43 个动作严格交替；46 行状态记录中 (1,1) 出现 23 次、(2,1) 出现 "
     "23 次。每步奖励都是 −1，撞墙 0 次。")
figure("figures/generalization/fig_traces.png",
       "图 6　五条探索率为 0 的贪心轨迹。来源：figures/generalization/fig_traces.png")
para("原因。这条轨迹用的 Q 表是为原图训练的，加载时布局哈希不符，程序打印“布局哈希不符：Q 表 b9766efac14f9587，"
     "当前图 b63171279ff058a2”，为观察旧策略在新图上的表现而放过了校验。表里每格的四个动作值按原图墙分布算出，"
     "新图在旧最短路上加了墙，原本通向空地的向下现在通向墙的侧面，于是 (1,1) 的向下值与 (2,1) 的向上值恰好互为最大，"
     "两个状态各自认为对方是最优后继，形成长度为 2 的确定性环。关键在于评估时 ε=0，动作完全由 Q 值决定；这条轨迹上"
     "两个动作的值互不相等，平局随机数没有介入，一旦进入环就只是重复同一个判断，直到步数上限耗尽。这张新图最短路 "
     "9 步，5 乘 9 小于绝对上限 200，"
     "因此上限取 45。这不是没学好，而是学到了一个在原图上正确、在新图上自相矛盾的局部策略。同批另外两条轨迹结构"
     "相同：15 乘 15 上在 (1,11) 与 (1,12) 之间往返，(1,11) 出现 41 次、(1,12) 出现 40 次，80 步截断；7 乘 7 的死胡同图上"
     "轨迹先从 (1,5) 走到 (2,5)，之后在 (2,5) 与 (3,5) 之间往返，(2,5) 出现 13 次、(3,5) 出现 12 次，25 步截断，"
     "三条轨迹撞墙次数都是 0。")
para("主程序保留严格的布局哈希校验，拒绝把错配 Q 表作为当前地图的策略。扩展程序为诊断保留放宽校验的选项，打印警告，并在结果中记录 layout_match。后续可以检测重复状态环并单独统计，也可以比较换图后从零训练与旧表初始化的恢复速度。仅替换为 SARSA 并冻结旧表仍不能修复这个环，必须通过新的交互更新价值。")

h2("8.2　案例二：整图重排后成功率 0.201、成功步数是最短路的三倍多")
para("现象。整图重排档同尺寸、同墙密度，但墙体位置全部变化，改动不少于 8 格。20 张图乘 5 个种子共 100 个单元，"
     "成功率 0.201，区间 0.00 到 0.66；其中有成功的 55 个单元，按单元算的 step_ratio 再取行均值是 3.227，"
     "区间 2.48 到 3.75，即使到达终点也要走最短路的 3 倍多。图 4 第三栏把这批点画在全为 1.000 的另外两档旁边，"
     "偏离非常明显。这里要区分三个不同的量：完全失败单元（成功率恰为 0 的单元）占比 0.45，即 45/100；"
     "失败回合占比 0.7986，即 10000 个评估回合里有 7986 个没有到达终点；以及「有过失败回合的单元」占比 "
     "1.00——这一档没有任何一个单元做到 100 回合全成功。0.799 是失败回合比例的舍入，不能写成「失败单元占比」。")
para("原因分析。整图重排改变了许多位置的后继关系，而绝对坐标表仍按原坐标读取价值，无法自动识别这些价值是否过期。成功的 55 个单元平均也需要最短路的 3.227 倍步数，说明旧表在部分图上仍能到达终点，但路线效率较低。未访问或近似等值动作之间的随机选择也可能帮助脱离局部环；因此，现有结果不能把成功全部解释为旧知识迁移。L2 成功单元的步数比值为 1.000，表示那些成功回合走了最短路，并不说明所有 L2 地图都容易学习。")
para("派生统计只对前两档做，因为整图重排放在“旧路径被堵格数”这条轴上会把“路径没被堵但整张图变了”混进来。表 13 "
     "给出被堵格数与成功率的关系：0 格的 100 个单元全部成功，1 格的 5 个单元全部失败，2 到 5 格在 0.167 到 0.667 之间"
     "波动且各档样本数不等。这个非单调形态本身说明堵了几格不足以预测成败，堵在哪一格更关键。改进方向是跨图复用必须"
     "重新训练，要做迁移需要与坐标无关的状态表示；表示 B 是一次尝试，但它在 L3 档的旧表覆盖率只有 0.030，"
     "且全零表对照的成功率 0.330 与 B 的 0.363 只差 0.033，这一差距没有经过显著性检验，现有证据不足以判断它是否稳定——"
     "既不能据此宣称迁移有效，也不能断言它一定没有。")
table("表 13　旧最优路径被改成墙的格数与成功率（仅前两档）",
      ["被堵格数", "样本数", "失败单元数", "成功率", "步数比值（仅成功单元）"],
      [["0", "100", "0", "1.000", "1.000"],
       ["1", "5", "5", "0.000", "—"],
       ["2", "15", "10", "0.333", "1.000"],
       ["3", "30", "25", "0.167", "1.000"],
       ["4", "35", "15", "0.571", "1.000"],
       ["5", "15", "5", "0.667", "1.000"]],
      widths=[2.6, 2.4, 2.4, 2.6, 4.6])

h2("8.3　案例三：15×15 起点远置后成功率归零")
para("现象。只移动起点的那组，7 乘 7 三个基准上起点落在原最短路上时为 1.000，落在起点附近为 1.000，落在离旧路径"
     "最远的空地为 0.667。同样三档换到 15 乘 15 的三张生成图上为 1.000、0.467、0.000，远置那一档 15 个单元全部失败，"
     "图 5 左栏对应位置标注无成功样本。原因同样是一个长度为 2 的环，这次出现在 (1,11) 与 (1,12) 之间，"
     "截断上限按公式取 5 乘 16 等于 80 步，与该图的最短路 16 步对应。")
para("Q 覆盖率给出另一半解释。15 乘 15 组的覆盖率是 0.993，看起来几乎全覆盖，但覆盖率只说明这些格子被访问过，"
     "不说明从新起点出发的那条路被学好过。旧表的训练从旧起点出发、最短路 24 步，起点远置后新起点区域虽被随机探索"
     "扫到过，贪心策略从那里出发时面对的仍是一张局部值互相矛盾的表。7 乘 7 上还能保住 0.667 而 15 乘 15 归零，"
     "与状态规模有关：训练图的 7 乘 7 有 19 个非墙格（连同墙格共 49 个槽位），15 乘 15 生成图有 225 个槽位，"
     "同样的 2000 回合摊到更大的表面上，平均每格被更新的次数更少。这是一种可能的解释，本实验没有做分格更新次数的"
     "统计，因此不作为结论。可以核实的是训练预算固定 2000 回合以及三张 15 乘 15 生成图的训练成功率本身只有 "
     "0.877、0.906、0.901，三组等权均值 0.895，远没有到 7 乘 7 的 0.978。起点变更改变了初始状态分布，"
     "但这不是“必须重训”的数学结论：如果旧表在新起点邻域恰好自洽，复用本可以成功，这里的失败是经验结果。"
     "工程上更稳妥的做法是重新训练，或在复用前检查新起点可达区域是否被旧策略覆盖。")

h2("8.4　三个案例的共同点")
para("三条诊断轨迹都没有撞墙，而是在两个状态之间反复往返，直至步数耗尽。失败来自旧表与当前布局或起点区域不匹配；冻结 Q 表后，评估本身不会纠正价值。主实验中同图评估的 100% 成功率因此不能说明跨图可用。跨图结果应同时报告成功率、截断情况和仅在成功回合上计算的路径长度。")

# ---------------- 9 ----------------
h1("9　已知问题")
para("下面记录已知的文件一致性问题及实验范围。")

h2("9.1　结果 CSV 与参数快照的换行符与仓库属性不一致")
para("现象。storage.cpp 里写结果 CSV 的函数用文本模式打开 ofstream，没有指定二进制标志；main.cpp 里写参数快照的 "
     "--out 分支同样如此。Windows 下文本模式会把换行写成回车加换行两个字节，而仓库根的 .gitattributes 规定所有文本"
     "文件入库时统一归一为 LF。")
para("影响。工作区里刚生成的文件是 CRLF，仓库里的是 LF。全新克隆之后重跑同样的命令，产物与仓库中的文件不是逐字节"
     "相同，依赖逐字节比对的自测断言——打印生效参数与主实验快照逐字一致、重跑 5 个种子的 CSV 与主实验结果逐字一致"
     "——在全新克隆的环境里会失败。开发机上不会暴露，因为工作区文件本来就是 CRLF，只有干净克隆才会触发。")
para("修法。把这两个写入点改成显式的输出、截断、二进制三个标志组合，与已有的逐回合记录写入函数对齐，后者已是"
     "二进制模式且注释写明了理由。改动只涉及两行，不影响数据格式与数值。")

h2("9.2　需要限定的边界")
para("本实验没有测量地图改变后的重新学习速度。G1、G2 都是冻结旧表直接评估，不能回答重新训练多少回合才能恢复。若继续研究，可在同一批变体图上比较从零初始化与旧表初始化，并在训练过程中定期关闭探索评估。")
para("奖励数值没有单独扫描；现有参数实验比较了探索率与学习率。表示 B 的跨图实验只覆盖 7×7 上的 L2、L3，不能外推到更大地图。代码本身没有 7×7 的尺寸上限，15×15 时约需 13.1 MiB 的 Q 值存储，但容量可容纳不等于训练效果有保证。算法对照已包含 SARSA，本次未增加双 Q 学习，以免扩大研究范围而缺少相应分析。")
para("主实验与泛化实验的来源见各目录的 run_meta 和 BATCH_SOURCE.md。results/optional 包含历史数据及后续重跑数据，不能只凭目录名判断构建版本。本次新增的 results/report-review-20261201 单独保存 35 次训练和 35 次评估，包含基线、塑形、SARSA 复核及四种特殊格对照；run_meta.json 记录源码与地图哈希、可执行文件哈希和完整命令，metrics.csv 与 summary.json 保存可重算指标。历史文件保持原样，新增结果不覆盖旧批次。")
para("报告中的结果来自同一套 Windows/MinGW-W64 g++ 8.1.0 环境。更换编译器或随机数分布实现后，不保证逐字节复现。跨图评估使用扩展程序主动放宽布局校验，仅用于测试旧策略失效，主程序仍拒绝错配存档。")

# ---------------- 10 ----------------
h1("10　参考资料与工具说明")
h2("10.1　算法与方法")
refs_table = table("表 14　算法与方法参考资料",
      ["序号", "文献", "用途"],
      [["1", "Sutton R S, Barto A G. Reinforcement Learning: An Introduction. 2nd ed. Cambridge: MIT Press, 2018，第 6 章，https://mitpress.mit.edu/9780262039246/reinforcement-learning/", "时序差分与 Q-learning 的表述"],
       ["2", "Watkins C J C H, Dayan P. Q-learning. Machine Learning, 1992, 8(3-4): 279-292. https://cml.rhul.ac.uk/qlearning.html", "Q-learning 的原始文献"],
       ["3", "Sutton R S. Learning to Predict by the Methods of Temporal Differences. Machine Learning, 1988, 3: 9-44. DOI: 10.1007/BF00115009", "时序差分学习的提出"],
       ["4", "Ng A Y, Harada D, Russell S. Policy Invariance under Reward Transformations: Theory and Application to Reward Shaping. In: Proceedings of the 16th International Conference on Machine Learning, 1999: 278-287", "势函数奖励塑形的依据"],
       ["5", "Russell S, Norvig P. Artificial Intelligence: A Modern Approach. 4th ed. Hoboken: Pearson，第 3 章，https://aima.cs.berkeley.edu/", "广度优先搜索与最短路"],
       ["6", "Fowler G, Noll L C, Vo P. FNV Hash，算法作者维护页面，https://www.isthe.com/chongo/tech/comp/fnv/（访问日期：2026-12-01）", "布局哈希的算法定义"]],
      widths=[1.4, 9.6, 4.2])
refs_table.autofit = False
for column, width in zip(refs_table.columns, [1.4, 9.6, 4.2]):
    column.width = Cm(width)

h2("10.2　工具与数据位置")
para("编译使用 MinGW-W64 g++ 8.1.0，构建使用 CMake 4.4.4 与 Ninja 1.13.2，脚本使用 PowerShell 5.1，出图使用 "
     "Python 3 与 matplotlib，每张图同时写出矢量 PDF 与 600 dpi 的 PNG，误差线统一为均值加减按样本单元计算的"
     "描述性区间（t 分布，不声称置信水平）；程序本身"
     "不依赖任何第三方库，只用 C++ 标准库。源代码在 src 目录，扩展实验在 src/ext 目录；主实验数据在 results/main，"
     "扩展数据在 results/generalization 与 results/optional，参数扫描在 results/param-sweep，图片在 figures 下对应"
     "子目录。results/archive 保存早期批次，其统计口径与最终版本不同，例如旧版把失败行的哨兵值混进步数比值均值，"
     "不作为结论依据。表示 B 的全零表对照与跨图键冲突明细保存在 results/optional/repr_controls/ 目录下，"
     "汇总脚本 repr_controls.py 把它们汇成同目录的 summary.csv，逐项对应 7.9 节的数字。"
     "完整的环境、命令与期望输出见 docs/reproduce.md。")

h2("10.3　AI 辅助说明")
para("本项目使用了 AI 编程助手辅助代码审查、文档编辑、实验脚本编写及结果核对。本次补充实验由脚本调用项目内 C++ 程序运行，原始输出、逐回合 CSV、Q 表和命令记录一并保留。报告中的结果以这些记录为依据；对失败原因的推测与直接观察分别说明。")

build_toc(toc_anchor)

with io.open(os.path.join(TOOLDIR, "_toc_entries.json"), "w", encoding="utf-8") as fh:
    json.dump([[lv, tx] for lv, tx in TOC_ENTRIES], fh, ensure_ascii=False, indent=1)

doc.save(OUT)
print("saved:", OUT)
