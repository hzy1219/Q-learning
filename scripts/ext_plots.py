"""P5 扩展实验出图与汇总。

输入：scripts/ext_run.ps1 产出的结果目录
输出：同目录 summary.csv / summary.md，以及 figures/generalization/*.pdf + *.png

单个数字都不在这里"造"：所有统计量都从 eval/*.csv 与 train/**/episodes_*.csv 读出来的原始行算，
图上每个点都能在 CSV 里找到对应行（见 docs/reproduce.md）。

绘图口径（详见 figures/README.md）：
  * 成功率、步数比一律「点 = 单个评估单元，横线 = 均值 ± t 分布半宽（描述性区间）」，不用柱状图长短编码均值；
  * step_ratio = -1 的失败行不参与步数比统计，图上也不画；
  * L3 在 perturb.cpp 里不统计 changed_on_path（恒为 0），因此不做「堵旧路径格数」的坐标轴；
  * 每个图同时输出 pdf（矢量）与 png（600 dpi）。

用法：
    python scripts/ext_plots.py --dir results/generalization
"""
import argparse
import csv
import os
import re
import sys

import matplotlib

matplotlib.use("Agg")
import matplotlib.pyplot as plt  # noqa: E402
import numpy as np  # noqa: E402
from matplotlib.lines import Line2D  # noqa: E402
from matplotlib.patches import Patch, Rectangle  # noqa: E402
from matplotlib.ticker import FuncFormatter  # noqa: E402

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import figmap as fm  # noqa: E402
import figstyle as fs  # noqa: E402

# 动作编号与主程序一致：0=U 1=D 2=L 3=R
ARROW = {0: (0, -0.34), 1: (0, 0.34), 2: (-0.34, 0), 3: (0.34, 0)}
ARROW_HEAD = {0: (0, -0.18), 1: (0, 0.18), 2: (-0.18, 0), 3: (0.18, 0)}
LEVEL_LABEL = {
    "l0": "L0 original",
    "l0b": "L0b 15×15 generated",
    "g1a": "G1-a mid-path",
    "g1b": "G1-b near old start",
    "g1c": "G1-c far from old path",
    "g1a15": "G1-a (15×15) mid-path",
    "g1b15": "G1-b (15×15) near start",
    "g1c15": "G1-c (15×15) far from path",
    "l1": "L1: 1–2 cells",
    "l2": "L2: 3–5 cells",
    "l3": "L3: re-shuffled",
}
SHORT = {
    "l0": "baseline\nunchanged",
    "l0b": "baseline\nunchanged",
    "g1a": "G1-a\nmid-path",
    "g1b": "G1-b\nnear start",
    "g1c": "G1-c\nfar path",
    "g1a15": "G1-a\nmid-path",
    "g1b15": "G1-b\nnear start",
    "g1c15": "G1-c\nfar path",
}
G1_COLOR = {
    "l0": fs.C_BASE, "l0b": fs.C_BASE,
    "g1a": fs.C_ON_PATH, "g1a15": fs.C_ON_PATH,
    "g1b": fs.C_NEAR_START, "g1b15": fs.C_NEAR_START,
    "g1c": fs.C_FAR, "g1c15": fs.C_FAR,
}
G2_COLOR = {"l1": fs.C_L1, "l2": fs.C_L2, "l3": fs.C_L3}
G2_SHORT = {"l1": "L1", "l2": "L2", "l3": "L3"}
G2_DESC = {
    "l1": "L1: 1–2 cells changed (off old path)",
    "l2": "L2: 3–5 cells (≥1 on old path)",
    "l3": "L3: re-shuffled, same density (≥8 cells)",
}


def read_csv(path):
    if not os.path.exists(path):
        return []
    with open(path, "r", encoding="utf-8-sig", newline="") as f:
        return list(csv.DictReader(f))


def as_float(row, key, default=float("nan")):
    try:
        return float(row[key])
    except (KeyError, ValueError):
        return default


def load_eval(exp_dir):
    """读 eval/ 下合并后的 CSV，返回 {level: [row, ...]}（行里补上数值字段）。"""
    out = {}
    ev = os.path.join(exp_dir, "eval")
    for name in sorted(os.listdir(ev)) if os.path.isdir(ev) else []:
        if not (name.startswith("eval_") and name.endswith(".csv")):
            continue
        for row in read_csv(os.path.join(ev, name)):
            row["success_rate"] = as_float(row, "success_rate")
            row["step_ratio"] = as_float(row, "step_ratio")
            row["q_coverage"] = as_float(row, "q_coverage")
            row["changed_cells"] = as_float(row, "changed_cells", 0.0)
            row["funnel_steps"] = as_float(row, "funnel_steps")
            out.setdefault(row["level"], []).append(row)
    return out


def load_manifests(exp_dir):
    """manifest.csv -> 以 (level, map_id) 为键的元数据（改动格数、是否落在旧路径上）。"""
    meta = {}
    md = os.path.join(exp_dir, "maps_manifest")
    if not os.path.isdir(md):
        return meta
    for name in os.listdir(md):
        if not name.endswith(".csv"):
            continue
        for row in read_csv(os.path.join(md, name)):
            level = row.get("level") or row.get("map_id")
            meta[(level.lower(), row["map_id"])] = row
    return meta


def load_episodes(exp_dir):
    """训练曲线数据：每个 seed 一份 episodes_s<n>.csv。"""
    td = os.path.join(exp_dir, "train")
    series = []
    if not os.path.isdir(td):
        return series
    for seed_dir in sorted(os.listdir(td), key=lambda s: int(re.sub(r"\D", "", s) or 0)):
        path = os.path.join(td, seed_dir)
        if not os.path.isdir(path):
            continue
        files = [f for f in os.listdir(path) if f.startswith("episodes_")]
        if not files:
            continue
        rows = read_csv(os.path.join(path, files[0]))
        series.append(
            {
                "seed": seed_dir,
                "episode": np.array([int(r["episode"]) for r in rows]),
                "success": np.array([int(r["success"]) for r in rows]),
                "steps": np.array([int(r["steps"]) for r in rows]),
                "epsilon": np.array([float(r["epsilon"]) for r in rows]),
                "td": np.array([float(r["td_mean"]) for r in rows]),
            }
        )
    return series


def load_qmap(path):
    """qmap_s<n>.csv -> (rows, cols, maxQ 矩阵, argmax 矩阵, wall 矩阵)。"""
    rows = read_csv(path)
    rmax = max(int(r["r"]) for r in rows) + 1
    cmax = max(int(r["c"]) for r in rows) + 1
    q = np.full((rmax, cmax), np.nan)
    a = np.full((rmax, cmax), -1, dtype=int)
    w = np.zeros((rmax, cmax), dtype=bool)
    for row in rows:
        r, c = int(row["r"]), int(row["c"])
        q[r, c] = float(row["maxQ"])
        a[r, c] = int(row["argmax"])
        w[r, c] = row["wall"] == "1"
    return rmax, cmax, q, a, w


def agg(rows, key):
    vals = [r[key] for r in rows if not np.isnan(r[key])]
    if not vals:
        return float("nan"), float("nan"), float("nan")
    arr = np.array(vals)
    return float(arr.mean()), float(arr.min()), float(arr.max())


def agg_step_ratio_success(rows):
    """step_ratio 只在成功行上有意义：失败行 CSV 记 -1 是哨兵，混进均值会把成功率问题伪装成步数问题。"""
    vals = [r["step_ratio"] for r in rows
            if r["success_rate"] > 0 and not np.isnan(r["step_ratio"]) and r["step_ratio"] > 0]
    if not vals:
        return float("nan"), float("nan"), float("nan")
    arr = np.array(vals)
    return float(arr.mean()), float(arr.min()), float(arr.max())


def zero_success_share(rows):
    if not rows:
        return float("nan")
    return sum(1 for r in rows if r["success_rate"] <= 0.0) / len(rows)


def agg_funnel(rows):
    """漏斗入口步数：-1 表示整张图没有已训练状态，不能参与均值，单独计数。"""
    vals = [r["funnel_steps"] for r in rows if not np.isnan(r["funnel_steps"]) and r["funnel_steps"] >= 0]
    missing = sum(1 for r in rows if np.isnan(r["funnel_steps"]) or r["funnel_steps"] < 0)
    if not vals:
        return float("nan"), missing
    return float(np.mean(vals)), missing


# figures


def fig_g1(by_level, fig_dir, out_name, levels, scale_note):
    """G1：只挪起点、墙不动。左 = 成功率，右 = 成功回合的步数比（均不用柱高编码均值）。"""
    levels = [lv for lv in levels if lv in by_level]
    if not levels:
        return
    fig, axes = plt.subplots(1, 2, figsize=(fs.W_REPORT, 3.45))
    fig.subplots_adjust(wspace=0.38, top=0.84, bottom=0.27)
    x = np.arange(len(levels))
    n_total = len(by_level[levels[0]])

    labels = []
    for lv in levels:
        ok = sum(1 for r in by_level[lv] if r["success_rate"] > 0)
        labels.append(f"{SHORT[lv]}\n{ok}/{n_total}")

    ax = axes[0]
    for i, lv in enumerate(levels):
        color = G1_COLOR[lv]
        vals = [r["success_rate"] * 100.0 for r in by_level[lv]]
        fs.strip(ax, i, vals, color, seed=i, half=0.13, size=7.5, alpha=0.32)
        fs.mean_point(ax, i, vals, color, label_fmt="{:.1f}", size=4.2, label_size=5.6)
    ax.set_ylim(0, 111)
    ax.set_yticks([0, 25, 50, 75, 100])
    ax.set_ylabel("Success rate (%)")
    ax.set_xlim(-0.55, len(levels) - 0.45)
    ax.set_xticks(x)
    ax.set_xticklabels(labels)
    ax.set_xlabel(f"Start cell ({scale_note})\nk/n = units with ≥1 success / total")
    fs.panel_tag(ax, "a", x=-0.09)

    ax = axes[1]
    ratios = []
    for i, lv in enumerate(levels):
        rows = [r for r in by_level[lv] if r["success_rate"] > 0 and r["step_ratio"] > 0]
        if not rows:
            ax.text(i, 0.30, "no successes", ha="center", va="center", fontsize=5.8,
                    color=fs.MUTED, style="italic",
                    transform=ax.get_xaxis_transform())
            continue
        vals = [r["step_ratio"] for r in rows]
        ratios.extend(vals)
        fs.strip(ax, i, vals, G1_COLOR[lv], seed=10 + i, half=0.13, size=7.5, alpha=0.32)
        fs.mean_point(ax, i, vals, G1_COLOR[lv], label_fmt="{:.3f}", size=4.2,
                      label_size=5.6, label_bbox=True)
    if ratios and max(ratios) - min(ratios) < 1e-9:
        lo, hi = 0.98, 1.02
    else:
        lo = min(0.90, (min(ratios) - 0.04) if ratios else 0.90)
        hi = max(1.10, (max(ratios) + 0.04) if ratios else 1.10)
    ax.set_ylim(lo, hi)
    if hi - lo < 0.05:
        ax.set_yticks([0.98, 1.00, 1.02])
    elif hi - lo <= 0.45:
        ax.set_yticks([0.9, 0.95, 1.0, 1.05, 1.1])
    else:
        ax.set_yticks([1.0, 1.5, 2.0, 2.5, 3.0, 3.5, 4.0])
    fs.dashed(ax, y=1.0)
    ax.text(0.015, 0.04, "dashed: R = 1 (BFS optimum)", transform=ax.transAxes,
            ha="left", va="bottom", fontsize=5.8, color=fs.MUTED)
    ax.set_ylabel("Step ratio R = steps / new-map BFS")
    ax.set_xlim(-0.55, len(levels) - 0.45)
    ax.set_xticks(x)
    ax.set_xticklabels(labels)
    ax.set_xlabel(f"Start cell ({scale_note}; successful runs only)")
    fs.panel_tag(ax, "b", x=-0.09)

    fs.title(fig, f"G1 · Start-cell shift only — {scale_note} (5 seeds × 100 episodes; mean ± t interval (descriptive))")
    fs.save(fig, os.path.join(fig_dir, out_name))


def fig_g2(by_level, meta, fig_dir):
    """G2：布局扰动。三格分别是总体成功率、逐图成功率、成功回合步数比。"""
    levels = [lv for lv in ("l1", "l2", "l3") if lv in by_level]
    if not levels:
        return
    fig = plt.figure(figsize=(fs.W_REPORT, 4.55))
    gs = fig.add_gridspec(1, 3, width_ratios=[1.0, 1.30, 0.95], wspace=0.52,
                          top=0.85, bottom=0.29)
    ax0 = fig.add_subplot(gs[0, 0])
    ax1 = fig.add_subplot(gs[0, 1])
    ax2 = fig.add_subplot(gs[0, 2])

    n_total = len(by_level[levels[0]])
    for i, lv in enumerate(levels):
        vals = [r["success_rate"] * 100.0 for r in by_level[lv]]
        fs.strip(ax0, i, vals, G2_COLOR[lv], seed=100 + i, half=0.16, size=6.5, alpha=0.30)
        fs.mean_point(ax0, i, vals, G2_COLOR[lv], label_fmt="{:.1f}", size=4.0,
                      label_size=6.2)
    ax0.set_ylim(-2, 109)
    ax0.set_yticks([0, 20, 40, 60, 80, 100])
    ax0.set_ylabel("Success rate (%)")
    ax0.set_xlim(-0.55, len(levels) - 0.45)
    ax0.set_xticks(range(len(levels)))
    ax0.set_xticklabels([G2_SHORT[lv] for lv in levels])
    ax0.set_xlabel(f"Perturbation level (n = {n_total} units each)")
    fs.panel_tag(ax0, "a", x=-0.24)

    # 逐图成功率：20 张图连成小哑铃，看「同一档内部差多少」
    maps = sorted({r["map_id"] for r in by_level[levels[0]]})

    def map_mean(lv, mid):
        vals = [r["success_rate"] * 100.0 for r in by_level[lv] if r["map_id"] == mid]
        return float(np.mean(vals)) if vals else float("nan")

    succ = {lv: {m: map_mean(lv, m) for m in maps} for lv in levels}
    order = sorted(maps, key=lambda m: (succ["l2"][m], succ["l3"][m]), reverse=True)
    ys = np.arange(len(order))[::-1]
    markers = {"l1": "o", "l2": "s", "l3": "^"}
    for y, m in zip(ys, order):
        vals = [succ[lv][m] for lv in levels if np.isfinite(succ[lv][m])]
        if len(vals) > 1:
            ax1.plot([min(vals), max(vals)], [y, y], color="#D4D4D4", lw=1.4,
                     solid_capstyle="round", zorder=1)
        # L1 在所有图上都是 100%，与成功档的 L2 完全重合：画成空心圈压在最上层，
        # 否则会被实心方块盖住（数据没有丢失，只是看不清）。
        for lv in ("l2", "l3"):
            ax1.plot([succ[lv][m]], [y], marker=markers[lv], ms=3.4,
                     mfc=G2_COLOR[lv], mec="white", mew=0.6, linestyle="none", zorder=3)
        ax1.plot([succ["l1"][m]], [y], marker=markers["l1"], ms=4.6,
                 mfc="none", mec=G2_COLOR["l1"], mew=0.9, linestyle="none", zorder=4)
    ax1.set_yticks(ys)
    ax1.set_yticklabels(order, fontsize=5.6)
    ax1.set_ylim(-0.8, len(order) - 0.2)
    ax1.set_xlim(-3, 103)
    ax1.set_xticks([0, 25, 50, 75, 100])
    ax1.grid(True, axis="x", color="#F1F1F1", lw=0.6)
    ax1.set_xlabel("Success rate (%)")
    ax1.set_ylabel("Map ID (sorted by L2, L3 success)")

    pass_n = sum(1 for m in order if succ["l2"][m] > 0)
    if 0 < pass_n < len(order):
        y_sep = ys[pass_n - 1] - 0.5
        ax1.axhline(y_sep, color=fs.MUTED, lw=0.6, ls=(0, (2.4, 2.0)), zorder=2)
        ax1.set_title(f"L2 success {pass_n}/20 · failure {len(order) - pass_n}/20",
                      fontsize=5.8, pad=5, color=fs.MUTED, loc="center")
    fs.panel_tag(ax1, "b", x=-0.13)

    # 步数比：只统计有成功的行；失败行（-1）不画，避免「假 0 步」
    allv = []
    for i, lv in enumerate(levels):
        vals = [r["step_ratio"] for r in by_level[lv]
                if r["success_rate"] > 0 and r["step_ratio"] > 0]
        allv.extend(vals)
        if not vals:
            ax2.text(i, 0.30, "no successes", ha="center", va="center", fontsize=5.6,
                     color=fs.MUTED, style="italic",
                     transform=ax2.get_xaxis_transform())
            continue
        fs.strip(ax2, i, vals, G2_COLOR[lv], seed=200 + i, half=0.15, size=6.0, alpha=0.28)
        fs.mean_point(ax2, i, vals, G2_COLOR[lv], label_fmt="{:.2f}", size=4.0,
                      label_size=5.4, label_bbox=True)
    hi = max([4.0] + [v + 0.25 for v in allv])
    ax2.set_ylim(0.50 if hi >= 3.0 else 0.90, hi)
    ax2.set_yticks([1, 2, 3, 4] if hi <= 4.5 else [1, 2, 3, 4, 5, 6])
    fs.dashed(ax2, y=1.0)
    ax2.text(0.02, 0.97, "dashed: R = 1 (BFS optimum)", transform=ax2.transAxes,
             ha="left", va="top", fontsize=5.6, color=fs.MUTED)
    ax2.set_ylabel("Step ratio R = steps / new-map BFS")
    ax2.set_xlim(-0.55, len(levels) - 0.45)
    ax2.set_xticks(range(len(levels)))
    ax2.set_xticklabels([f"{G2_SHORT[lv]}\n {sum(1 for r in by_level[lv] if r['success_rate'] > 0)}"
                         for lv in levels])
    ax2.set_xlabel("Perturbation level (units with success)", labelpad=4)
    fs.panel_tag(ax2, "c", x=-0.26)

    handles = [Line2D([0], [0], marker=markers[lv], color="none",
                      markerfacecolor="none" if lv == "l1" else G2_COLOR[lv],
                      markeredgecolor=G2_COLOR[lv] if lv == "l1" else "white",
                      markeredgewidth=1.3 if lv == "l1" else 0.6,
                      markersize=4.8 if lv == "l1" else 4.2,
                      label=G2_DESC[lv]) for lv in levels]
    fig.legend(handles=handles, loc="lower center", ncol=1, bbox_to_anchor=(0.5, 0.005),
               fontsize=6.6, handletextpad=0.5, labelspacing=0.32, frameon=False)
    fs.title(fig, "G2 · Layout perturbation — 20 maps × 5 seeds × 100 episodes per level (mean ± t interval (descriptive))")
    fs.save(fig, os.path.join(fig_dir, "fig_g2_perturb"))


def fig_qmap(qmap_path, fig_dir, map_path=None, title=None):
    """Q 值热力图 + 贪心动作箭头。色标固定 0（终点侧）→ 最远格。"""
    if not os.path.exists(qmap_path):
        return
    rows, cols, q, a, w = load_qmap(qmap_path)
    if title is None:
        title = "baseline (7×7): learned max Q and greedy action"
    grid = None
    if map_path and os.path.exists(map_path):
        grid, mrows, mcols = fm.read_map(map_path)
        if (mrows, mcols) != (rows, cols):
            grid = None

    vals = q[~w]
    vmin, vmax = float(np.nanmin(vals)), float(np.nanmax(vals))
    if not np.isfinite(vmin) or not np.isfinite(vmax) or vmax <= vmin:
        vmin, vmax = vmin - 1.0, vmax

    fig, ax = plt.subplots(figsize=(fs.W_SINGLE + 0.45, 4.15))
    masked = np.ma.masked_where(w, q)
    # Blues_r：Q 越负（离终点越远）越深，终点侧留白，箭头永远有对比度
    im = ax.imshow(masked, cmap="Blues_r", vmin=vmin, vmax=vmax, origin="upper",
                   interpolation="nearest")
    for r in range(rows):
        for c in range(cols):
            if w[r, c]:
                ax.add_patch(Rectangle((c - 0.5, r - 0.5), 1, 1, facecolor="#D8D8D8",
                                       edgecolor="white", linewidth=0.8, zorder=2))
    for r in range(rows):
        for c in range(cols):
            if w[r, c] or a[r, c] < 0:
                continue
            # 终点是终止态：Q 表在这一格没有「下一步」，画箭头会误导
            if grid is not None and grid[r][c] in "GB":
                continue
            dx, dy = ARROW_HEAD.get(int(a[r, c]), (0, 0))
            rgba = im.cmap(im.norm(q[r, c]))          # 按实际填色亮度选箭头颜色
            lum = 0.299 * rgba[0] + 0.587 * rgba[1] + 0.114 * rgba[2]
            ax.annotate("", xy=(c + dx, r + dy), xytext=(c - dx * 0.35, r - dy * 0.35),
                        arrowprops=dict(arrowstyle="-|>",
                                        color="white" if lum < 0.45 else fs.INK,
                                        lw=1.0, mutation_scale=6.5), zorder=5)
    if grid is not None:
        for r in range(rows):
            for c in range(cols):
                ch = grid[r][c]
                if ch in "SB":
                    ax.plot([c], [r], marker="o", ms=4.6, mfc=fm.START, mec="white",
                            mew=0.7, zorder=7)
                elif ch in "GB":
                    ax.plot([c], [r], marker="s", ms=4.6, mfc=fm.GOAL, mec="white",
                            mew=0.7, zorder=7)
    ax.set_xticks(range(cols))
    ax.set_yticks(range(rows))
    ax.set_xticks(np.arange(-0.5, cols, 1), minor=True)
    ax.set_yticks(np.arange(-0.5, rows, 1), minor=True)
    ax.grid(False)
    ax.grid(which="minor", color="white", lw=0.9)
    ax.tick_params(which="minor", length=0)
    ax.set_xlabel("column c")
    ax.set_ylabel("row r")
    ax.set_title(title, fontsize=7.2, pad=8, loc="left")
    cb = fig.colorbar(im, ax=ax, fraction=0.046, pad=0.03)
    cb.set_label(r"$\max_a Q(s,a)$", fontsize=7.0)
    cb.outline.set_visible(False)
    cb.ax.tick_params(labelsize=6.0, width=0.5)
    fs.save(fig, os.path.join(fig_dir, "fig_qmap_policy"))


def _roll(v, k):
    v = np.asarray(v, dtype=float)
    c = np.cumsum(np.insert(v, 0, 0.0))
    return (c[k:] - c[:-k]) / k


def _band(ax, x, mat, color, alpha=0.20):
    """多 seed 曲线：画描述性区间带（均值 ± t 半宽）+ 均值线。mat 形状 (n_seed, n_episode)。"""
    n = mat.shape[0]
    mean = mat.mean(axis=0)
    if n > 1:
        half = fs.t975(n - 1) * mat.std(axis=0, ddof=1) / np.sqrt(n)
        ax.fill_between(x, mean - half, mean + half, color=color, alpha=alpha, lw=0, zorder=2)
    ax.plot(x, mean, color="#1A1A1A", lw=1.3, zorder=4)
    return mean


def _log_fmt(v, _pos):
    if v == 0:
        return "0"
    e = int(np.round(np.log10(abs(v))))
    return rf"$10^{{{e}}}$"


def fig_learning(series, fig_dir, window=50, bfs=7):
    if not series:
        return
    fig, axes = plt.subplots(2, 2, figsize=(fs.W_REPORT, 5.00))
    fig.subplots_adjust(wspace=0.50, hspace=0.46, top=0.87, bottom=0.10)
    eps_curve = series[0]
    x = eps_curve["episode"]

    # (a) 探索率：只画 seed1（五个 seed 完全相同）
    ax = axes[0][0]
    ax.plot(x, eps_curve["epsilon"], color=fs.GRAY, lw=1.0)
    ax.set_ylim(0, 1.06)
    ax.set_yticks([0, 0.25, 0.5, 0.75, 1.0])
    ax.set_xlim(0, len(x))
    ax.set_ylabel("Exploration rate ε")
    ep_min = int(x[np.argmax(eps_curve["epsilon"] <= 0.05 + 1e-9)])
    ax.plot([ep_min], [0.05], "o", ms=3.0, mfc=fs.BLUE, mec="white", mew=0.6, zorder=5)
    ax.text(0.97, 0.72,
            f"ε: 1.000 → ε_min = 0.05\nfloor reached at episode {ep_min} (blue dot)",
            transform=ax.transAxes, ha="right", va="center", fontsize=5.8,
            color=fs.MUTED, linespacing=1.6)
    fs.panel_tag(ax, "a")

    def stack(key):
        mats = []
        for s in series:
            v = s[key]
            if len(v) >= window:
                mats.append(_roll(v, window))
        n = min(len(m) for m in mats)
        return np.arange(window, window + n), np.vstack([m[:n] for m in mats])

    # (b) 训练成功率
    ax = axes[0][1]
    xb, mat = stack("success")
    for row in mat:
        ax.plot(xb, 100 * row, color=fs.LIGHT_GRAY, lw=0.5, alpha=0.5, zorder=1)
    _band(ax, xb, 100 * mat, fs.BLUE)
    ax.set_ylim(-2, 103)
    ax.set_yticks([0, 25, 50, 75, 100])
    ax.set_xlim(0, len(x))
    ax.set_ylabel("Training success rate (%)")
    fs.panel_tag(ax, "b")

    # (c) 每回合步数：对 BFS 最短路收敛
    ax = axes[1][0]
    xc, matc = stack("steps")
    for row in matc:
        ax.plot(xc, row, color=fs.LIGHT_GRAY, lw=0.5, alpha=0.5, zorder=1)
    _band(ax, xc, matc, fs.ORANGE)
    fs.dashed(ax, y=bfs)
    ax.text(0.02, bfs + 2.4, f"BFS shortest path = {bfs} steps", ha="left", va="bottom",
            fontsize=5.8, color=fs.MUTED)
    ax.set_ylim(0, 38)
    ax.set_xlim(0, len(x))
    ax.set_xlabel("Episode")
    ax.set_ylabel("Steps per episode")
    fs.panel_tag(ax, "c")

    # (d) TD 误差：收敛后逐回合 |TD| 恒为 0，symlog 才能同时画出 0 与四个数量级的衰减
    ax = axes[1][1]
    xd, matd = stack("td")
    for row in matd:
        ax.plot(xd, row, color=fs.LIGHT_GRAY, lw=0.5, alpha=0.5, zorder=1)
    ax.plot(xd, matd.mean(axis=0), color="#1A1A1A", lw=1.2, zorder=4)
    ax.set_yscale("symlog", linthresh=1e-5)
    ax.set_ylim(0, 1.2)
    ax.set_yticks([0, 1e-4, 1e-3, 1e-2, 1e-1, 1])
    ax.yaxis.set_major_formatter(FuncFormatter(_log_fmt))
    ax.set_xlim(0, len(x))
    ax.set_xlabel("Episode")
    ax.set_ylabel("Mean TD error")
    ax.annotate("0 = no Q-table update in this window",
                xy=(0.98, 0.06), xycoords="axes fraction", ha="right", va="bottom",
                fontsize=5.6, color=fs.MUTED)
    fs.panel_tag(ax, "d")

    handles = [
        Line2D([0], [0], color=fs.LIGHT_GRAY, lw=0.7, label="single seed"),
        Line2D([0], [0], color="#1A1A1A", lw=1.3, label="5-seed mean"),
        Patch(facecolor=fs.BLUE, alpha=0.14, edgecolor="none", label="mean ± t interval"),
    ]
    axes[0][1].legend(handles=handles, loc="lower right", fontsize=5.6, handlelength=1.8)
    fs.title(fig, "Training on the 7×7 baseline map (5 seeds; 50-episode moving average)")
    fs.save(fig, os.path.join(fig_dir, "fig_learning_curve"))


def fig_traces(exp_dir, fig_dir, want=("l0", "g1c", "g1c15", "l2", "l3")):
    """诊断轨迹：一回合 eps=0 贪心实际走过的格（含撞墙、原地循环）。

    布局 3+2：上排 7×7 的基准 / G1-c / 15×15 的 G1-c，下排 L2 / L3。
    """
    idx_path = os.path.join(exp_dir, "traces", "index.csv")
    if not os.path.exists(idx_path):
        return
    index = {row["level"]: row for row in read_csv(idx_path)}
    levels = [lv for lv in want if lv in index]
    if not levels:
        return

    fig = plt.figure(figsize=(fs.W_REPORT, 4.55))
    spots = [(0, 0), (0, 2), (0, 4), (1, 1), (1, 3)]
    gs = fig.add_gridspec(2, 6, left=0.012, right=0.988, top=0.845, bottom=0.13,
                          hspace=0.30, wspace=0.05)

    for (rr, cc), lv in zip(spots, levels):
        row = index[lv]
        grid, rows, cols = fm.read_map(row["map_path"])
        trace_path = row["trace"]
        if not os.path.isfile(trace_path):
            trace_path = os.path.join(exp_dir, "traces", os.path.basename(trace_path))
        trace = read_csv(trace_path)
        pts = [(int(t["r"]), int(t["c"])) for t in trace]

        ax = fig.add_subplot(gs[rr, cc:cc + 2])
        big = rows > 9
        fm.draw_cells(ax, grid, rows, cols, lw=0.45 if big else 0.7)
        fm.mark_cells(ax, grid, rows, cols, text=not big, size=6.0 if not big else 5.0)
        goal = fm.find_char(grid, rows, cols, "GB")
        jumps = fm.draw_trace(ax, pts, lw=1.0 if big else 1.2,
                              dot_size=2.0 if big else 3.0, end_mark=False)
        st = fm.trace_stats(pts, goal)
        fm.finish_map_axes(ax, rows, cols)

        verdict = "reached" if st["reached"] else "truncated"
        loop = f"loop {st['uniq']}" if (not st["reached"] and st["max_visit"] >= 3) else ""
        if st["max_visit"] >= 3 and st["reached"]:
            loop = f"{st['max_visit']} visits"
        sub = f"{row['map_id']} · {st['steps']} steps"
        line3 = " · ".join(x for x in (verdict, loop) if x)
        if jumps:
            line3 += f" · {jumps} portal jumps"
        ax.set_title(f"{LEVEL_LABEL.get(lv, lv)}\n{sub}\n{line3}", fontsize=7.0, pad=3,
                     linespacing=1.4, loc="center")

    handles, labels = fm.map_legend(trace_label="greedy trace (eps = 0)")
    fig.legend(handles, labels, loc="lower center", ncol=4, bbox_to_anchor=(0.5, 0.0),
               fontsize=6.0, handletextpad=0.5, columnspacing=1.8, frameon=False)
    fs.title(fig, "eps = 0 greedy traces: one Q-table, different maps")
    fs.save(fig, os.path.join(fig_dir, "fig_traces"))


# summary


def read_map(path):
    with open(path, "r", encoding="utf-8") as f:
        lines = [ln.rstrip("\n") for ln in f]
    r, c = [int(v) for v in lines[0].split()]
    return [list(ln.ljust(c)) for ln in lines[1: 1 + r]]


def write_summary(exp_dir, by_level, meta, fig_dir):
    lines = [
        "# P5 扩展实验汇总（自动生成）",
        "",
        f"数据目录：`{exp_dir}`",
        "",
        "指标口径：",
        "",
        "- `success_rate`：100 回合评估里到达终点的比例（评估 eps=0、Q 冻结）；",
        "- `step_ratio`：只在成功的行上取均值，= 成功回合平均步数 / 新图 BFS 最短路；失败行的 -1 是哨兵，"
        "不参与均值（旧版把它混进均值，L2 会算出 -0.200 这种没有意义的数）；",
        "- `失败占比`：该档中 `success_rate = 0` 的 (图, seed) 行比例——成功率和步数必须分开读；",
        "- `Q 覆盖率`：从起点可达的非墙格中 Q 非零的比例（用 Q=0 近似「没学过」，前提是 step_reward < 0）；",
        "- `漏斗步数`：起点到最近「Q 非零」格的最短步数，0 表示起点本身已有 Q；-1 不在均值里，单独计「缺失」；",
        "- 图上的误差线统一为均值 ± t 分布半宽（描述性区间），样本单元与 n 标注在坐标轴刻度或轴标签里；每张图另有同名 `.pdf` 矢量版。",
        "",
        "| 组 | 档位 | 图数 | seed 数 | BFS(均值) | 成功率 mean [min,max] | 失败占比 | step_ratio mean [min,max]（仅成功） | Q 覆盖率 mean | 漏斗步数 mean（缺失） |",
        "|---|---|---|---|---|---|---|---|---|---|",
    ]
    order = ["l0", "g1a", "g1b", "g1c", "l0b", "g1a15", "g1b15", "g1c15", "l1", "l2", "l3"]

    def fmt(v, digits=3):
        return "—" if np.isnan(v) else f"{v:.{digits}f}"

    for lv in order:
        rows = by_level.get(lv)
        if not rows:
            continue
        sm, slo, shi = agg(rows, "success_rate")
        rm, rlo, rhi = agg_step_ratio_success(rows)
        cov, _, _ = agg(rows, "q_coverage")
        funnel, missing = agg_funnel(rows)
        bfs = np.mean([as_float(r, "bfs_steps") for r in rows])
        maps = len({r["map_id"] for r in rows})
        seeds = len({r["seed"] for r in rows})
        lines.append(
            f"| {rows[0]['group']} | {LEVEL_LABEL.get(lv, lv)} | {maps} | {seeds} | {bfs:.1f} | "
            f"{sm:.3f} [{slo:.2f},{shi:.2f}] | {zero_success_share(rows):.2f} | "
            f"{fmt(rm)} [{fmt(rlo, 2)},{fmt(rhi, 2)}] | {cov:.3f} | {fmt(funnel, 2)}（{missing}） |"
        )
    lines.append("")

    # 关键派生：按「旧路径被堵格数」分箱看成功率。
    # 只用 L1/L2：这两档的定义就是「改了几格、有没有压在旧路径上」；
    # L3 是全图同密度重排（改动格数 ≥8），放在这条轴上会把「路径没被堵但整张图变了」混进来。
    g2 = [r for lv in ("l1", "l2") for r in by_level.get(lv, [])]
    if g2:
        bins = {}
        for r in g2:
            k = int(float(meta.get((r["level"], r["map_id"]), {}).get("changed_on_path", 0) or 0))
            bins.setdefault(k, []).append(r)
        lines += ["## 派生：旧最优路径被堵格数与成功率（仅 L1/L2）", "",
                  "| 旧路径被改成墙的格数 | 样本数 | 失败行数 | 成功率 mean | step_ratio mean（仅成功行） |",
                  "|---|---|---|---|---|"]
        for k in sorted(bins):
            rows = bins[k]
            sm, _, _ = agg(rows, "success_rate")
            rm, _, _ = agg_step_ratio_success(rows)
            zeros = sum(1 for r in rows if r["success_rate"] <= 0.0)
            lines.append(f"| {k} | {len(rows)} | {zeros} | {sm:.3f} | {fmt(rm)} |")
        lines.append("")

    if os.path.isdir(fig_dir):
        rel = os.path.relpath(fig_dir, exp_dir).replace("\\", "/")
        lines += ["## 图", "", f"图片目录：`{fig_dir}`（每张图另有同名 `.pdf` 矢量版）", ""]
        for f in sorted(os.listdir(fig_dir)):
            if f.endswith(".png"):
                lines.append(f"- ![{f}]({rel}/{f})")
        lines.append("")

    path = os.path.join(exp_dir, "summary.md")
    with open(path, "w", encoding="utf-8", newline="\n") as f:
        f.write("\n".join(lines))

    # summary.csv：一行一个档位，字段与表格一一对应
    csv_path = os.path.join(exp_dir, "summary.csv")
    with open(csv_path, "w", encoding="utf-8", newline="") as f:
        writer = csv.writer(f)
        writer.writerow(["level", "group", "n_maps", "n_seeds", "bfs_mean", "success_mean",
                         "success_min", "success_max", "zero_success_share",
                         "step_ratio_success_mean", "step_ratio_success_min",
                         "step_ratio_success_max", "coverage_mean", "funnel_mean",
                         "funnel_missing"])
        for lv in order:
            rows = by_level.get(lv)
            if not rows:
                continue
            sm, slo, shi = agg(rows, "success_rate")
            rm, rlo, rhi = agg_step_ratio_success(rows)
            cov, _, _ = agg(rows, "q_coverage")
            funnel, missing = agg_funnel(rows)
            writer.writerow([lv, rows[0]["group"], len({r["map_id"] for r in rows}),
                             len({r["seed"] for r in rows}),
                             f"{np.mean([as_float(r, 'bfs_steps') for r in rows]):.3f}",
                             f"{sm:.6f}", f"{slo:.6f}", f"{shi:.6f}",
                             f"{zero_success_share(rows):.6f}",
                             f"{rm:.6f}", f"{rlo:.6f}", f"{rhi:.6f}",
                             f"{cov:.6f}", f"{funnel:.6f}", missing])
    return path, csv_path


def main():
    ap = argparse.ArgumentParser(description="P5 扩展实验出图与汇总")
    ap.add_argument("--dir", required=True, help="ext_run.ps1 的输出目录")
    ap.add_argument("--figdir", default="", help="图片输出目录（默认 figures/generalization）")
    args = ap.parse_args()

    exp_dir = args.dir.rstrip("/\\")
    if not os.path.isdir(exp_dir):
        print(f"[错误] 目录不存在：{exp_dir}")
        return 2

    fig_dir = args.figdir or "figures/generalization"
    os.makedirs(fig_dir, exist_ok=True)

    fs.apply(base=9.0)
    by_level = load_eval(exp_dir)
    meta = load_manifests(exp_dir)
    series = load_episodes(exp_dir)

    print(f"[读取] {exp_dir}")
    for lv in sorted(by_level):
        print(f"  {lv:4s} {len(by_level[lv]):3d} 行")
    print(f"[清单] {len(meta)} 条变体元数据")

    fig_g1(by_level, fig_dir, "fig_g1_start", ("l0", "g1a", "g1b", "g1c"),
           "7×7 baseline, 3 maps")
    fig_g1(by_level, fig_dir, "fig_g1_start_15", ("l0b", "g1a15", "g1b15", "g1c15"),
           "15×15 generated, 3 maps")
    fig_g2(by_level, meta, fig_dir)
    idx = os.path.join(exp_dir, "traces", "index.csv")
    l0_map = next((r["map_path"] for r in read_csv(idx) if r["level"] == "l0"), None)
    fig_qmap(os.path.join(exp_dir, "train", "seed1", "qmap_s1.csv"), fig_dir, map_path=l0_map)
    fig_learning(series, fig_dir)
    fig_traces(exp_dir, fig_dir)

    md, csvp = write_summary(exp_dir, by_level, meta, fig_dir)
    print(f"[汇总] {md}")
    print(f"[汇总] {csvp}")
    print(f"[图片] {fig_dir}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
