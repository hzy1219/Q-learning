# -*- coding: utf-8 -*-
"""
CodeSnap 风格代码截图渲染器。

直接读取源文件的行，避免手抄代码出错。渲染成带 Mac 交通灯按钮的暗色窗口。
只依赖 Pillow。
"""
import argparse
import os
import re

from PIL import Image, ImageDraw, ImageFilter, ImageFont

MONO = r"C:\Windows\Fonts\consola.ttf"
CJK = r"C:\Windows\Fonts\msyh.ttc"

BG_WINDOW = (40, 44, 52)      # #282C34 code panel
BG_BAR = (33, 37, 43)         # #21252B title bar
FG = (171, 178, 191)          # #ABB2BF
C_COMMENT = (92, 99, 112)     # #5C6370
C_KEYWORD = (198, 120, 221)   # #C678DD
C_TYPE = (229, 192, 123)      # #E5C07B
C_STRING = (152, 195, 121)    # #98C379
C_NUMBER = (209, 154, 102)    # #D19A66
C_FUNC = (97, 175, 239)       # #61AFEF
C_PREPROC = (86, 182, 194)    # #56B6C2
C_LINENO = (75, 82, 99)       # #4B5263
C_BAR_TITLE = (150, 157, 170)

TRAFFIC = [(255, 95, 86), (255, 189, 46), (39, 201, 63)]

KEYWORDS = {
    "alignas", "alignof", "and", "asm", "auto", "bool", "break", "case", "catch",
    "char", "class", "const", "constexpr", "continue", "decltype", "default",
    "delete", "do", "double", "else", "enum", "explicit", "export", "extern",
    "false", "float", "for", "friend", "goto", "if", "inline", "int", "long",
    "mutable", "namespace", "new", "noexcept", "not", "nullptr", "operator",
    "or", "private", "protected", "public", "register", "return", "short",
    "signed", "sizeof", "static", "static_cast", "struct", "switch", "template",
    "this", "throw", "true", "try", "typedef", "typename", "union", "unsigned",
    "using", "virtual", "void", "volatile", "while", "override", "final",
}

TYPES = {
    "std", "size_t", "mt19937", "vector", "string", "ofstream", "ifstream",
    "ostringstream", "uniform_int_distribution", "uniform_real_distribution",
    "QTable", "Grid", "Config", "EpisodeResult", "StepResult", "TrainLog", "EvalStats",
}

IDENT = re.compile(r"[A-Za-z_][A-Za-z0-9_]*")
NUM = re.compile(r"\d+\.?\d*[fFuUlL]*")


def tokenize(line, in_block_comment):
    """把一行切成 (文本, 颜色) 片段。返回 (片段列表, 行尾是否仍在块注释内)。"""
    out = []
    i = 0
    n = len(line)

    if in_block_comment:
        end = line.find("*/")
        if end < 0:
            return [(line, C_COMMENT)], True
        out.append((line[: end + 2], C_COMMENT))
        i = end + 2
        in_block_comment = False

    stripped = line.lstrip()
    if i == 0 and stripped.startswith("#"):
        # 预处理行整行同色，但注释部分仍按注释处理
        pos = line.find("//")
        if pos >= 0:
            return [(line[:pos], C_PREPROC), (line[pos:], C_COMMENT)], False
        return [(line, C_PREPROC)], False

    buf = []

    def flush():
        if buf:
            out.append(("".join(buf), FG))
            buf.clear()

    while i < n:
        ch = line[i]

        if ch == "/" and i + 1 < n and line[i + 1] == "/":
            flush()
            out.append((line[i:], C_COMMENT))
            return out, False

        if ch == "/" and i + 1 < n and line[i + 1] == "*":
            flush()
            end = line.find("*/", i + 2)
            if end < 0:
                out.append((line[i:], C_COMMENT))
                return out, True
            out.append((line[i: end + 2], C_COMMENT))
            i = end + 2
            continue

        if ch in "\"'":
            flush()
            j = i + 1
            while j < n:
                if line[j] == "\\":
                    j += 2
                    continue
                if line[j] == ch:
                    j += 1
                    break
                j += 1
            out.append((line[i:j], C_STRING))
            i = j
            continue

        m = NUM.match(line, i)
        if m and (i == 0 or not (line[i - 1].isalnum() or line[i - 1] == "_")):
            flush()
            out.append((m.group(0), C_NUMBER))
            i = m.end()
            continue

        m = IDENT.match(line, i)
        if m:
            word = m.group(0)
            flush()
            if word in KEYWORDS:
                out.append((word, C_KEYWORD))
            elif word in TYPES:
                out.append((word, C_TYPE))
            else:
                k = m.end()
                while k < n and line[k] == " ":
                    k += 1
                if k < n and line[k] == "(":
                    out.append((word, C_FUNC))
                else:
                    out.append((word, FG))
            i = m.end()
            continue

        buf.append(ch)
        i += 1

    flush()
    return out, False


def is_wide(ch):
    return ord(ch) >= 0x1100


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--file", required=True)
    ap.add_argument("--start", type=int, required=True)
    ap.add_argument("--end", type=int, required=True)
    ap.add_argument("--out", required=True)
    ap.add_argument("--title", default=None)
    ap.add_argument("--font-size", type=int, default=30)
    ap.add_argument("--ss", type=int, default=3, help="超采样倍数")
    ap.add_argument("--hide-lineno", action="store_true")
    args = ap.parse_args()

    with open(args.file, "r", encoding="utf-8") as f:
        all_lines = f.read().split("\n")

    lines = all_lines[args.start - 1: args.end]

    title = args.title or os.path.basename(args.file).replace("\\", "/")

    S = args.ss
    fs = args.font_size * S
    mono = ImageFont.truetype(MONO, fs)
    cjk = ImageFont.truetype(CJK, fs, index=0)

    cw = mono.getlength("M")
    line_h = int(fs * 1.62)
    pad_x = int(fs * 1.1)
    pad_top = int(fs * 0.55)
    pad_bottom = int(fs * 0.85)
    bar_h = int(fs * 1.9)
    radius = int(fs * 0.75)

    gutter = 0 if args.hide_lineno else int(cw * (len(str(args.end)) + 1.6))

    # 逐行切词
    rows = []
    in_bc = False
    for ln in lines:
        toks, in_bc = tokenize(ln, in_bc)
        rows.append(toks)

    # 计算正文宽度（单元格数：ASCII 1，CJK 2）
    max_cells = 0
    for toks in rows:
        cells = 0
        for text, _color in toks:
            for ch in text:
                cells += 2 if is_wide(ch) else 1
        max_cells = max(max_cells, cells)

    code_w = int(max_cells * cw)
    content_w = gutter + code_w + pad_x * 2
    body_h = len(rows) * line_h
    content_h = body_h + pad_top + pad_bottom
    W = max(content_w, int(fs * 9))
    H = bar_h + content_h

    img = Image.new("RGB", (W, H), BG_WINDOW)
    d = ImageDraw.Draw(img)

    # 标题栏
    d.rectangle([0, 0, W, bar_h], fill=BG_BAR)

    # 交通灯
    r = int(fs * 0.40)
    cy = bar_h // 2
    x = int(fs * 0.85)
    for color in TRAFFIC:
        d.ellipse([x, cy - r, x + 2 * r, cy + r], fill=color)
        x += int(fs * 1.35)

    # 标题文字
    tfont = ImageFont.truetype(CJK, int(fs * 0.72), index=0)
    tw = tfont.getlength(title)
    d.text(((W - tw) / 2, cy), title, font=tfont, fill=C_BAR_TITLE, anchor="lm")

    # 上下分隔线，比纯色更利落
    d.line([0, bar_h, W, bar_h], fill=(24, 27, 32), width=max(1, S))

    # 代码
    digits = len(str(args.end))
    base = bar_h + pad_top + int(fs * 0.80)
    for idx, toks in enumerate(rows):
        y = base + idx * line_h

        if gutter:
            num = str(args.start + idx)
            d.text(
                (pad_x + gutter - int(cw * 1.2), y),
                num,
                font=mono,
                fill=C_LINENO,
                anchor="rs",
            )

        cx = pad_x + gutter
        for text, color in toks:
            if text.isascii():
                d.text((cx, y), text, font=mono, fill=color, anchor="ls")
                cx += cw * len(text)
            else:
                for ch in text:
                    if is_wide(ch):
                        wch = cjk.getlength(ch)
                        d.text((cx + (2 * cw - wch) / 2, y), ch, font=cjk, fill=color, anchor="ls")
                        cx += 2 * cw
                    else:
                        d.text((cx, y), ch, font=mono, fill=color, anchor="ls")
                        cx += cw

    # 圆角遮罩
    mask = Image.new("L", (W, H), 0)
    ImageDraw.Draw(mask).rounded_rectangle([0, 0, W - 1, H - 1], radius=radius, fill=255)
    img.putalpha(mask)

    # 降采样
    out_w = W // S
    out_h = H // S
    img = img.resize((out_w, out_h), Image.LANCZOS)

    # 阴影 + 留边（不透明白底：Word 渲染带 alpha 的 PNG 时会在图片边界留一条浅灰描边）
    margin = max(12, int(out_h * 0.030))
    canvas = Image.new("RGBA", (out_w + margin * 2, out_h + margin * 2), (255, 255, 255, 255))

    shadow = Image.new("RGBA", canvas.size, (255, 255, 255, 255))
    ImageDraw.Draw(shadow).rounded_rectangle(
        [margin, margin + int(margin * 0.34), margin + out_w, margin + out_h + int(margin * 0.34)],
        radius=radius // S,
        fill=(223, 225, 229, 255),
    )
    shadow = shadow.filter(ImageFilter.GaussianBlur(margin * 0.42))
    canvas = Image.alpha_composite(canvas, shadow)
    canvas.paste(img, (margin, margin), img)
    canvas = canvas.convert("RGB")

    canvas.save(args.out, format="PNG")
    print("wrote %s  %dx%d" % (args.out, canvas.size[0], canvas.size[1]))


if __name__ == "__main__":
    main()
