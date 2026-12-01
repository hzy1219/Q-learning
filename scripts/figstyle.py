"""figstyle.py —— 论文级出图样式与统计小工具（ext_plots* 共用）。

设计口径
--------
* 版式：宽画布 + 小字号（相对字号 ≈ 参考图的 1:1.2），留白多、墨量少；
* 骨架：四边框线（浅灰 0.6 pt）+ 极浅网格，刻度短、朝外；
* 配色：低饱和冷调 + 一个强调色，色盲友好，灰度打印仍靠标记形状区分；
* 误差线：统一为「均值 ± 描述性区间（t 分布，按样本单元算）」，n 写在轴标签或刻度上；
  单元不独立时（同一张 Q 表被多张图共享）只作描述，不当成总体均值的置信区间；
* 导出：每个图同时写 pdf（矢量，嵌入 TrueType 子集）与 png（600 dpi）。

用法
----
    import figstyle
    figstyle.apply()
    fig, ax = plt.subplots(figsize=(figstyle.W_DOUBLE, 3.0))
    figstyle.save(fig, "figures/generalization/fig_g1_start")
"""

from __future__ import annotations

import os

import matplotlib

matplotlib.use("Agg")
import matplotlib as mpl  # noqa: E402
import matplotlib.pyplot as plt  # noqa: E402
import numpy as np  # noqa: E402

# 版式常量

W_DOUBLE = 9.0   # 通栏（屏幕 / 单页宽图）
W_SINGLE = 4.2   # 单栏小图
# 报告正文插图宽度：A4 版心 15.0 cm ≈ 5.906 in。按这个宽度设计，插图 1:1 落版，
# 7 pt 的字在纸上仍是 7 pt；若按 9 in 设计再缩到 15 cm，字会只剩 4.6 pt。
W_REPORT = 6.8

# 低饱和配色（同色系内深浅拉开，避免"高亮标签"的观感）
BLUE = "#3A6B9B"
SKY = "#7FA6C8"
GREEN = "#4C8C70"
ORANGE = "#CE9A45"
VERMILION = "#B4553F"
PURPLE = "#7B6A9B"
YELLOW = "#C9B458"
GRAY = "#6E6E6E"
LIGHT_GRAY = "#C9C9C9"

INK = "#2E2E2E"       # 正文
MUTED = "#7C7C7C"     # 次要注释
GRID = "#EDEDED"      # 网格
SPINE = "#333333"     # 轴线
PANEL_BG = "#FFFFFF"

# 各图的语义色（同一含义在所有图里保持同色）
C_BASE = GRAY
C_ON_PATH = BLUE
C_NEAR_START = GREEN
C_FAR = VERMILION
C_L1 = SKY
C_L2 = ORANGE
C_L3 = VERMILION
C_REPR_A = GRAY
C_REPR_B = PURPLE

# 学生 t 分布双侧 97.5% 分位（避免为出图引入 scipy 依赖）
_T975 = {
    1: 12.706, 2: 4.303, 3: 3.182, 4: 2.776, 5: 2.571, 6: 2.447, 7: 2.365,
    8: 2.306, 9: 2.262, 10: 2.228, 11: 2.201, 12: 2.179, 13: 2.160, 14: 2.145,
    15: 2.131, 16: 2.120, 17: 2.110, 18: 2.101, 19: 2.093, 20: 2.086,
    21: 2.080, 22: 2.074, 23: 2.069, 24: 2.064, 25: 2.060, 30: 2.042,
    40: 2.021, 50: 2.009, 60: 2.000, 100: 1.984, 120: 1.980,
}


def apply(base: float = 7.0) -> None:
    """套用统一 rcParams。调用一次即可，后续所有图共用。"""
    mpl.rcParams.update({
        # font.family 用具体字体名列表：matplotlib 3.6+ 会逐字形回退（Arial 缺的中文交给雅黑）
        "font.family": ["Arial", "Microsoft YaHei", "DejaVu Sans"],
        "axes.unicode_minus": False,
        "mathtext.fontset": "stix",
        "font.size": base,
        "axes.titlesize": base,
        "axes.labelsize": base,
        "axes.titleweight": "normal",
        "axes.titlelocation": "left",
        "axes.titlepad": 6.0,
        "xtick.labelsize": base - 0.7,
        "ytick.labelsize": base - 0.7,
        "legend.fontsize": base - 0.8,
        "axes.linewidth": 0.8,
        "axes.edgecolor": SPINE,
        "axes.labelcolor": "#222222",
        "axes.facecolor": PANEL_BG,
        "text.color": "#222222",
        "xtick.color": SPINE,
        "ytick.color": SPINE,
        "xtick.labelcolor": "#222222",
        "ytick.labelcolor": "#222222",
        "xtick.major.width": 0.8,
        "ytick.major.width": 0.8,
        "xtick.major.size": 3.0,
        "ytick.major.size": 3.0,
        "xtick.minor.size": 1.2,
        "ytick.minor.size": 1.2,
        "xtick.direction": "out",
        "ytick.direction": "out",
        # 四边框线 + 极浅网格：参考图那种「安静的框」
        "axes.spines.top": True,
        "axes.spines.right": True,
        "axes.spines.left": True,
        "axes.spines.bottom": True,
        "axes.grid": False,
        "grid.color": GRID,
        "grid.linewidth": 0.6,
        "grid.alpha": 1.0,
        "axes.axisbelow": True,
        "lines.linewidth": 0.8,
        "lines.markersize": 3.0,
        "patch.linewidth": 0.6,
        "legend.frameon": True,
        "legend.facecolor": "white",
        "legend.edgecolor": "#CCCCCC",
        "legend.framealpha": 1.0,
        "legend.fancybox": False,
        "legend.handlelength": 1.9,
        "legend.handletextpad": 0.5,
        "legend.labelspacing": 0.3,
        "legend.borderpad": 0.35,
        "legend.borderaxespad": 0.45,
        "figure.dpi": 110,
        "savefig.dpi": 600,
        "savefig.bbox": "tight",
        "savefig.pad_inches": 0.03,
        "pdf.fonttype": 42,   # TrueType 子集：PDF 里文字可选中、可用字体嵌入检查
        "ps.fonttype": 42,
    })


# 统计


def t975(df: int) -> float:
    """双侧 97.5% 分位的 t 值；表外按最近自由度取值。"""
    if df <= 0:
        return 0.0
    if df in _T975:
        return _T975[df]
    keys = sorted(_T975)
    for k in keys:
        if df <= k:
            return _T975[k]
    return 1.960


def mean_ci(values, conf_df: int | None = None):
    """返回 (均值, 区间半宽, n)。n < 2 或方差为 0 时半宽为 0。

    区间按「样本单元」计算（G1 为 15 个 图×seed 行，G2 为 100 行，
    表示对照为 20 张图），对应图注里写明的 n。

    这里给的是**描述性区间**：对 n 个观测取均值 ± t 区间，数值只反映这批
    单元之间的波动。当单元并不同分布、也不独立时（例如 G2 的 100 个单元
    只来自 5 次训练、同一张 Q 表被 20 张图共享），它不是对某个总体均值的
    置信区间，不能按 95% 置信水平作推断。图注里统一写成「描述性区间」，
    不写 95% 置信区间。
    """
    a = np.asarray([v for v in values if np.isfinite(v)], dtype=float)
    if a.size == 0:
        return float("nan"), float("nan"), 0
    m = float(a.mean())
    if a.size < 2:
        return m, 0.0, int(a.size)
    sd = float(a.std(ddof=1))
    if sd == 0.0:
        return m, 0.0, int(a.size)
    df = a.size - 1 if conf_df is None else conf_df
    half = t975(df) * sd / np.sqrt(a.size)
    return m, float(half), int(a.size)


def pct(v: float, digits: int = 1) -> str:
    return "—" if not np.isfinite(v) else f"{v:.{digits}f}"


# 画图小件


def title(fig, text, *, y=0.995, x=0.012, size=8.0):
    """图级标题：左对齐、常规字重、灰黑，紧跟参考图的抬头样式。"""
    fig.suptitle(text, x=x, y=y, ha="left", va="top", fontsize=size,
                 fontweight="normal", color="#333333")


def strip(ax, x, values, color, *, seed=0, half=0.13, size=8.0, alpha=0.34,
          edge="white", lw=0.25, zorder=3):
    """在类别 x 上画抖动散点（每个样本单元一个点）。抖动只为避让，不改变数值。"""
    vals = np.asarray([v for v in values if np.isfinite(v)], dtype=float)
    if vals.size == 0:
        return
    rng = np.random.default_rng(seed)
    jx = x + rng.uniform(-half, half, size=vals.size)
    ax.scatter(jx, vals, s=size, color=color, alpha=alpha, edgecolor=edge,
               linewidth=lw, zorder=zorder)


def mean_point(ax, x, values, color, *, marker="o", size=4.2, zorder=6,
               capsize=2.0, label=True, label_fmt="{:.1f}", label_dy=2.6,
               label_size=5.8, label_bbox=False):
    """画「均值点 + 95% CI」并可在点上方标注数值。返回 (mean, half, n)。"""
    m, h, n = mean_ci(values)
    if n == 0:
        return m, h, n
    if h > 0:
        ax.errorbar(x, m, yerr=h, fmt="none", ecolor="#4A4A4A", elinewidth=0.7,
                    capsize=capsize, capthick=0.7, zorder=zorder - 1)
    ax.plot([x], [m], marker=marker, ms=size, mfc=color, mec="white", mew=0.6,
            zorder=zorder, linestyle="none")
    if label and np.isfinite(m):
        bbox = dict(facecolor="white", edgecolor="none", pad=0.8) if label_bbox else None
        ax.annotate(label_fmt.format(m), (x, m + h), xytext=(0, label_dy),
                    textcoords="offset points", ha="center", va="bottom",
                    fontsize=label_size, color=color, fontweight="normal",
                    alpha=0.95, zorder=zorder + 1, bbox=bbox)
    return m, h, n


def panel_tag(ax, tag, *, x=-0.08, y=1.03, size=7.6):
    """左上角面板编号（a/b/c），小号常规字重、灰色。"""
    ax.text(x, y, tag, transform=ax.transAxes, fontsize=size, fontweight="normal",
            va="bottom", ha="left", color="#6F6F6F")


def dashed(ax, y=None, x=None, *, color="#333333", lw=1.1, zorder=2):
    if y is not None:
        ax.axhline(y, color=color, lw=lw, ls=(0, (5.0, 2.6)), zorder=zorder)
    if x is not None:
        ax.axvline(x, color=color, lw=lw, ls=(0, (5.0, 2.6)), zorder=zorder)


def annotate(ax, text, *, xy, xytext=None, color=MUTED, size=6.0, ha="center",
             va="center", arrow=False, transform=None):
    kw = dict(fontsize=size, color=color, ha=ha, va=va, zorder=8)
    if transform is not None:
        kw["transform"] = transform
    if arrow and xytext is not None:
        ax.annotate(text, xy=xy, xytext=xytext, textcoords="offset points",
                    arrowprops=dict(arrowstyle="-", color=color, lw=0.5,
                                    shrinkA=1, shrinkB=1), **kw)
    else:
        if xytext is None:
            ax.text(xy[0], xy[1], text, **kw)
        else:
            ax.annotate(text, xy=xy, xytext=xytext, textcoords="offset points", **kw)


def style_axis(ax, *, grid_axis=None, minor=False):
    """统一收尾：可选浅网格、细边框、外向刻度。"""
    if grid_axis:
        ax.grid(True, axis=grid_axis, color=GRID, lw=0.6, zorder=0)
    ax.tick_params(which="both", direction="out", color=SPINE)
    for side in ("left", "bottom", "top", "right"):
        ax.spines[side].set_linewidth(0.8)
        ax.spines[side].set_color(SPINE)


def set_xtick_labels(ax, labels, size=None):
    ax.set_xticks(np.arange(len(labels)))
    ax.set_xticklabels(labels, fontsize=size)


# 导出


def save(fig, stem, *, formats=("pdf", "png"), dpi=600):
    """保存矢量 + 位图两种格式，返回写出的路径列表。stem 不带扩展名。"""
    stem = os.fspath(stem)
    os.makedirs(os.path.dirname(stem) or ".", exist_ok=True)
    written = []
    for fmt in formats:
        out = f"{stem}.{fmt}"
        kwargs = {"dpi": dpi} if fmt == "png" else {}
        fig.savefig(out, format=fmt, facecolor="white", **kwargs)
        written.append(out)
    plt.close(fig)
    return written
