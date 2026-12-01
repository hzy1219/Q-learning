"""P5 选做实验的汇总与出图。

输入：scripts/ext_run_optional.ps1 产出的结果目录
输出：同目录 summary.csv / summary.md，以及 figures/optional/*.pdf|*.png

口径：
  * 同 MDP（base / shaping / sarsa / ε₀ / α）可以用成功率、step_ratio、样本效率同表比较；
  * portal 是新 MDP，step_ratio 的分母是有向 BFS（传送门 5 步），不与主结果比较；
  * 表示 B 只报成功率、旧表覆盖率、单图编码冲突率——Q 值本身与 A 不可比（状态空间不同）；
    单图编码冲突率由构造恒为 0，不能用于跨图结论，跨图冲突另见 --task=repr-conflict。

图的口径（与 generalization 的图一致）：
  * 误差线一律是「均值 ± t 分布半宽」，是按样本单元算的描述性区间，不是置信区间；样本单元 n 写在轴标签里；
  * 学习曲线细线 = 单个 seed，粗线 = 5 seed 均值；
  * 每个图同时导出 pdf（矢量）与 png（600 dpi）。

用法：
    python scripts/ext_plots_optional.py --dir results/optional
"""
import argparse
import csv
import os
import sys
from collections import deque

import matplotlib

matplotlib.use("Agg")
import matplotlib.pyplot as plt  # noqa: E402
import numpy as np  # noqa: E402
from matplotlib.lines import Line2D  # noqa: E402

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import figmap as fm  # noqa: E402
import figstyle as fs  # noqa: E402

WINDOW = 50
LABEL = {
    "base": "Q-learning（绝对坐标）",
    "shaping": "势函数塑形 + Q-learning",
    "sarsa": "SARSA（on-policy）",
    "portal": "单向门 + 传送门",
    "reprb": "表示 B（偏移 + 3×3）",
    "eps005": "ε0=0.05（几乎不探索）",
    "eps05": "ε0=0.5",
    "alpha03": "α=0.3",
    "reprb_l0": "表示 B（原图）",
    "base_l2": "A 绝对坐标 · L2",
    "base_l3": "A 绝对坐标 · L3",
    "reprb_l2": "B 偏移+3×3 · L2",
    "reprb_l3": "B 偏移+3×3 · L3",
}
# 图内短标签（完整名称在 summary.md 的表格里）
SHORT = {
    "base": "Q-learning",
    "shaping": "shaping + Q",
    "sarsa": "SARSA",
    "eps005": "ε0 = 0.05",
    "eps05": "ε0 = 0.5",
    "alpha03": "α = 0.3",
}
COLOR = {
    "base": fs.GRAY,
    "shaping": fs.BLUE,
    "sarsa": fs.ORANGE,
    "eps005": fs.VERMILION,
    "eps05": fs.PURPLE,
    "alpha03": fs.GREEN,
}
LS = {"base": "-", "shaping": "-", "sarsa": (0, (4.0, 1.6)),
      "eps005": "-", "eps05": (0, (4.0, 1.2, 1.0, 1.2)), "alpha03": "-"}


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


def agg(rows, key):
    vals = [as_float(r, key) for r in rows if not np.isnan(as_float(r, key))]
    if not vals:
        return float("nan"), float("nan"), float("nan")
    arr = np.array(vals)
    return float(arr.mean()), float(arr.min()), float(arr.max())


def agg_ratio_success(rows):
    vals = [as_float(r, "step_ratio") for r in rows
            if as_float(r, "success_rate") > 0 and as_float(r, "step_ratio") > 0]
    if not vals:
        return float("nan"), float("nan"), float("nan")
    arr = np.array(vals)
    return float(arr.mean()), float(arr.min()), float(arr.max())


def zero_share(rows):
    return (sum(1 for r in rows if as_float(r, "success_rate") <= 0.0) / len(rows)) if rows else float("nan")


def fmt(v, digits=3):
    return "—" if np.isnan(v) else f"{v:.{digits}f}"


def load_episodes(exp_dir, variant):
    """train/<variant>/seed*/episodes_s*.csv -> [{seed, success, steps}]。"""
    root = os.path.join(exp_dir, "train", variant)
    series = []
    if not os.path.isdir(root):
        return series
    for name in sorted(os.listdir(root), key=lambda s: int("".join(ch for ch in s if ch.isdigit()) or 0)):
        path = os.path.join(root, name)
        if not os.path.isdir(path):
            continue
        files = [f for f in os.listdir(path) if f.startswith("episodes_")]
        if not files:
            continue
        rows = read_csv(os.path.join(path, files[0]))
        series.append({
            "seed": name,
            "success": np.array([int(r["success"]) for r in rows]),
            "steps": np.array([int(r["steps"]) for r in rows]),
        })
    return series


def first_success(series):
    for i, v in enumerate(series["success"]):
        if v == 1:
            return i + 1
    return -1


def episodes_to_threshold(series, window=WINDOW, target=0.9):
    """第一个「最近 window 回合成功率 >= target」的回合号；达不到返回 -1。"""
    s = series["success"]
    if len(s) < window:
        return -1
    roll = np.convolve(s.astype(float), np.ones(window) / window, mode="valid")
    hit = np.nonzero(roll >= target)[0]
    return int(hit[0] + window) if len(hit) else -1


def bfs_plain_map(path):
    """普通网格（# . S G）的 BFS，用来给传送门地图一个「没有特殊格」的对照标尺。"""
    if not os.path.exists(path):
        return -1
    with open(path, "r", encoding="utf-8") as f:
        lines = [ln.rstrip("\n") for ln in f]
    rows, cols = [int(v) for v in lines[0].split()]
    cells = [list(ln.ljust(cols)) for ln in lines[1:1 + rows]]
    start = goal = None
    for r in range(rows):
        for c in range(cols):
            if cells[r][c] in "SB":
                start = (r, c)
            if cells[r][c] in "GB":
                goal = (r, c)
    if start is None or goal is None:
        return -1
    dist = {start: 0}
    q = deque([start])
    while q:
        r, c = q.popleft()
        if (r, c) == goal:
            return dist[(r, c)]
        for dr, dc in ((-1, 0), (1, 0), (0, -1), (0, 1)):
            nr, nc = r + dr, c + dc
            if 0 <= nr < rows and 0 <= nc < cols and cells[nr][nc] != "#" and (nr, nc) not in dist:
                dist[(nr, nc)] = dist[(r, c)] + 1
                q.append((nr, nc))
    return -1


def load_eval(exp_dir):
    ev = os.path.join(exp_dir, "eval")
    out = {}
    if not os.path.isdir(ev):
        return out
    for name in sorted(os.listdir(ev)):
        if name.startswith("eval_") and name.endswith(".csv"):
            out[name[len("eval_"):-4]] = read_csv(os.path.join(ev, name))
    return out


def sample_stats(exp_dir, variant):
    rows = []
    for s in load_episodes(exp_dir, variant):
        last = s["success"][-WINDOW:] if len(s["success"]) >= WINDOW else s["success"]
        rows.append({
            "seed": s["seed"],
            "train_success": float(np.mean(s["success"])) if len(s["success"]) else float("nan"),
            "first_success": first_success(s),
            "ep90": episodes_to_threshold(s),
            "last50": float(np.mean(last)) if len(last) else float("nan"),
        })
    return rows


def mean_of(rows, key, only_positive=False):
    vals = [r[key] for r in rows if not (only_positive and r[key] < 0)]
    return float(np.mean(vals)) if vals else float("nan")


def write_summary(exp_dir, ev, fig_dir):
    lines = [
        "# P5 选做实验汇总（自动生成）",
        "",
        f"数据目录：`{exp_dir}`",
        "",
        "口径：",
        "",
        "- 同 MDP（base / shaping / sarsa / ε₀ / α）可以用同一套指标比较；样本效率取 5 个 seed 的均值；",
        "- ε₀ / α 两组参数敏感性对照：最终评估都饱和到 1.000，差异只能从收敛速度看，"
        "所以必须读逐回合 CSV，而不是只看评估表；",
        "- `达 90% 所需回合` 定义为最近 50 回合成功率首次 ≥ 0.9 的回合号，达不到记 —；",
        "- portal 是新 MDP（有向转移 + 传送），`step_ratio` 的分母是有向 BFS；"
        "`无特殊格 BFS` 是把 T/> 换成 . 后的普通最短路（同墙），只用于说明传送门改变了最短路；",
        "- 表示 B 的 Q 值不可与 A 比较（状态空间不同），只比成功率、旧表覆盖率与单图编码冲突率。",
        "- 旧表覆盖率：可达非墙格中，旧表在该键上存在非零 Q 的比例；单图编码冲突率："
        "1 − 单图不同键数 / 非墙格数，固定目标下由构造恒为 0，只说明编码本身无碰撞，不能衡量跨图冲突。",
        "- 塑形行的 Q 覆盖率记 —：塑形后单步奖励可能为正，`Q = 0` 不再等于「没访问过」。",
        "- 图里的误差线一律是「均值 ± t 分布半宽」，是按样本单元算的描述性区间，不是置信区间；"
        "学习曲线细线 = 单个 seed，粗线 = 5 seed 均值；每张图同时有 pdf 矢量版与 png（600 dpi）版。",
        "",
        "## 1. 同 MDP：更新式 / 奖励塑形 / 探索率与学习率",
        "",
        "| 变体 | 训练成功率 | 首成功回合 | 达 90% 所需回合 | 末 50 回合成功率 | 评估成功率 | step_ratio（成功） | Q 覆盖率 |",
        "|---|---|---|---|---|---|---|---|",
    ]

    csv_rows = []
    for v in ("base", "shaping", "sarsa", "eps005", "eps05", "alpha03"):
        rows = ev.get(v, [])
        samp = sample_stats(exp_dir, v)
        if rows:
            sm, slo, shi = agg(rows, "success_rate")
            rm, _, _ = agg_ratio_success(rows)
            # 塑形后 Q=0 不再等于「未访问」，覆盖率这一格故意留空。
            cov, _, _ = agg(rows, "q_coverage")
            if v == "shaping":
                cov = float("nan")
        else:
            sm = slo = shi = rm = cov = float("nan")
        lines.append(
            f"| {LABEL[v]} | {fmt(mean_of(samp, 'train_success'))} | "
            f"{fmt(mean_of(samp, 'first_success', True), 1)} | {fmt(mean_of(samp, 'ep90', True), 1)} | "
            f"{fmt(mean_of(samp, 'last50'))} | {fmt(sm)} [{fmt(slo, 2)},{fmt(shi, 2)}] | {fmt(rm)} | {fmt(cov)} |"
        )
        csv_rows.append(["same_mdp", v, len(rows), f"{sm:.6f}", f"{slo:.6f}", f"{shi:.6f}",
                         f"{rm:.6f}", f"{mean_of(samp, 'first_success', True):.3f}",
                         f"{mean_of(samp, 'ep90', True):.3f}", f"{mean_of(samp, 'train_success'):.6f}",
                         ("" if np.isnan(cov) else f"{cov:.6f}"), ""])
    lines.append("")

    # portal
    portal = ev.get("portal", [])
    plain_bfs = bfs_plain_map(os.path.join(exp_dir, "maps", "portal_plain.txt"))
    lines += ["## 2. 新 MDP：单向门 + 传送门（不与主结果比较）", "",
              "| 训练成功率 | 评估成功率 | 成功步数 | 有向 BFS | 无特殊格 BFS | step_ratio | Q 覆盖率 |",
              "|---|---|---|---|---|---|---|"]
    if portal:
        samp = sample_stats(exp_dir, "portal")
        sm, slo, shi = agg(portal, "success_rate")
        rm, _, _ = agg_ratio_success(portal)
        steps, _, _ = agg(portal, "avg_steps_on_success")
        bfs, _, _ = agg(portal, "bfs_steps")
        cov, _, _ = agg(portal, "q_coverage")
        lines.append(
            f"| {fmt(mean_of(samp, 'train_success'))} | {fmt(sm)} [{fmt(slo, 2)},{fmt(shi, 2)}] | "
            f"{fmt(steps, 2)} | {fmt(bfs, 1)} | {plain_bfs} | {fmt(rm)} | {fmt(cov)} |"
        )
        csv_rows.append(["portal", "portal", len(portal), f"{sm:.6f}", f"{slo:.6f}", f"{shi:.6f}",
                         f"{rm:.6f}", "", "", f"{mean_of(samp, 'train_success'):.6f}", "", ""])
    lines.append("")

    # representation A vs B
    lines += ["## 3. 表示对照：A（绝对坐标） vs B（偏移 + 3×3 墙位图）", "",
              "| 表示 | 档位 | 图数×seed | 成功率 mean [min,max] | 失败单元占比 | step_ratio（成功） | 旧表覆盖率 | 单图编码冲突率 |",
              "|---|---|---|---|---|---|---|---|"]
    for key in ("base_l2", "reprb_l2", "base_l3", "reprb_l3", "reprb_l0"):
        rows = ev.get(key, [])
        if not rows:
            continue
        sm, slo, shi = agg(rows, "success_rate")
        rm, _, _ = agg_ratio_success(rows)
        cov, _, _ = agg(rows, "q_coverage")
        alias, _, _ = agg(rows, "alias_rate")
        level = key.split("_", 1)[1] if "_" in key else key
        lines.append(
            f"| {LABEL.get(key, key)} | {level} | {len({r['map_id'] for r in rows})}×"
            f"{len({r['seed'] for r in rows})} | {fmt(sm)} [{fmt(slo, 2)},{fmt(shi, 2)}] | "
            f"{zero_share(rows):.2f} | {fmt(rm)} | {fmt(cov)} | {fmt(alias)} |"
        )
        csv_rows.append(["repr", key, len(rows), f"{sm:.6f}", f"{slo:.6f}", f"{shi:.6f}",
                         f"{rm:.6f}", "", "", f"{cov:.6f}", f"{alias:.6f}"])
    lines.append("")

    if os.path.isdir(fig_dir):
        rel = os.path.relpath(fig_dir, exp_dir).replace("\\", "/")
        lines += ["## 图", "", f"图片目录：`{fig_dir}`（每张图 pdf 矢量版 + png 600 dpi 版）", ""]
        for f in sorted(os.listdir(fig_dir)):
            if f.endswith(".png"):
                lines.append(f"- ![{f}]({rel}/{f})　矢量版：`{f[:-4]}.pdf`")
        lines.append("")

    path = os.path.join(exp_dir, "summary.md")
    with open(path, "w", encoding="utf-8", newline="\n") as f:
        f.write("\n".join(lines))

    csv_path = os.path.join(exp_dir, "summary.csv")
    with open(csv_path, "w", encoding="utf-8", newline="") as f:
        w = csv.writer(f)
        w.writerow(["group", "variant", "n_rows", "success_mean", "success_min", "success_max",
                    "step_ratio_success_mean", "first_success_mean", "ep90_mean",
                    "train_success_mean", "coverage_mean", "alias_rate_mean"])
        for row in csv_rows:
            w.writerow(row + [""] * (12 - len(row)))
    return path, csv_path


def rolling(v, k=WINDOW):
    if len(v) < k:
        return np.array([]), np.array([])
    m = np.convolve(v.astype(float), np.ones(k) / k, mode="valid")
    return np.arange(k, len(v) + 1), m


def fig_sample_efficiency(exp_dir, fig_dir):
    """样本效率：左 = 学习曲线（0–420 回合放大），右 = 达 90% 所需回合。"""
    variants = [v for v in ("base", "shaping", "sarsa", "eps005", "eps05", "alpha03")
                if load_episodes(exp_dir, v)]
    if not variants:
        return
    stats = {v: sample_stats(exp_dir, v) for v in variants}
    fig, (ax1, ax2) = plt.subplots(
        1, 2, figsize=(fs.W_REPORT, 3.45),
        gridspec_kw=dict(width_ratios=[1.35, 1.0], wspace=0.55))
    fig.subplots_adjust(bottom=0.26, top=0.82, left=0.09, right=0.98)

    # (a) 学习曲线
    xmax = 420
    for v in variants:
        curves = []
        for s in load_episodes(exp_dir, v):
            x, m = rolling(s["success"])
            if len(x):
                curves.append(m)
        if not curves:
            continue
        x = np.arange(WINDOW, WINDOW + len(curves[0]))
        mat = np.vstack([c[:len(x)] for c in curves]) * 100.0
        for row in mat:                       # 单个 seed：浅色细线
            ax1.plot(x, row, lw=0.5, color=COLOR[v], alpha=0.16, zorder=2)
        mean = mat.mean(axis=0)
        if mat.shape[0] >= 2:                 # 5 seed 的描述性 t 区间带
            half = fs.t975(mat.shape[0] - 1) * mat.std(axis=0, ddof=1) / np.sqrt(mat.shape[0])
            ax1.fill_between(x, mean - half, mean + half, color=COLOR[v],
                             alpha=0.15, lw=0, zorder=3)
        ax1.plot(x, mean, lw=1.7, color=COLOR[v], ls=LS[v], label=SHORT[v], zorder=4)
    ax1.set_xlim(0, xmax)
    ax1.set_ylim(-2, 104)
    ax1.set_yticks([0, 25, 50, 75, 100])
    ax1.set_xlabel("Training episode\n(all 5 seeds ≥ 99% after 420)", labelpad=4)
    ax1.set_ylabel("Training success rate (%)")
    ax1.legend(loc="lower right", ncol=2, fontsize=6.4, columnspacing=0.9,
               handlelength=2.0, labelspacing=0.26)

    # (b) 达 90% 所需回合
    y = np.arange(len(variants))[::-1]
    for yy, v in zip(y, variants):
        vals = [r["ep90"] for r in stats[v] if r["ep90"] > 0]
        if not vals:
            continue
        jitter = np.random.default_rng(11).uniform(-0.13, 0.13, len(vals))
        ax2.scatter(vals, yy + jitter, s=8, color=COLOR[v], alpha=0.5,
                    edgecolor="white", linewidth=0.3, zorder=3)
        m, h, n = fs.mean_ci(vals)
        ax2.errorbar(m, yy, xerr=h, fmt="none", ecolor=fs.INK, elinewidth=0.9,
                     capsize=2.4, capthick=0.9, zorder=5)
        ax2.plot([m], [yy], marker="o", ms=5.0, mfc=COLOR[v], mec="white",
                 mew=0.9, linestyle="none", zorder=6)
        ax2.annotate(f"{m:.0f}", (m + h, yy), xytext=(4, 0),
                     textcoords="offset points", ha="left", va="center",
                     fontsize=5.8, color=COLOR[v], fontweight="normal", zorder=7)
    fs.dashed(ax2, x=WINDOW)
    ax2.text(WINDOW + 4, len(variants) - 0.42, "window start\n= 50 episodes", fontsize=5.8,
             color=fs.MUTED, ha="left", va="top", linespacing=1.3)
    ax2.set_yticks(y)
    ax2.set_yticklabels([SHORT[v] for v in variants])
    ax2.set_ylim(-0.7, len(variants) - 0.25)
    ax2.set_xlim(35, 190)
    ax2.set_xticks([50, 100, 150])
    ax2.set_xlabel("Episodes to 90% success\n(fewer is better; n = 5 seeds)", labelpad=4)

    fs.panel_tag(ax1, "a", x=-0.11)
    fs.panel_tag(ax2, "b", x=-0.19)
    fs.title(fig, "Sample efficiency on the 7×7 baseline map (5 seeds; descriptive t-interval)")
    fs.save(fig, os.path.join(fig_dir, "fig_sample_efficiency"))


def per_map_mean(rows):
    """同图跨 seed 取均值：{map_id: success_rate 均值}。"""
    acc = {}
    for row in rows:
        acc.setdefault(row["map_id"], []).append(as_float(row, "success_rate"))
    return {k: float(np.mean(v)) for k, v in acc.items()}


REPR_PANEL = {
    "base_l2": "L2: 3–5 cells changed (20 maps × 5 seeds)",
    "base_l3": "L3: re-shuffled, same density (20 maps × 5 seeds)",
}


def fig_repr_transfer(ev, fig_dir):
    """表示对照：逐图 A → B 的配对哑铃（同一张图两种表示，直线连接）。"""
    pairs = [("base_l2", "reprb_l2"), ("base_l3", "reprb_l3")]
    pairs = [p for p in pairs if p[0] in ev and p[1] in ev]
    if not pairs:
        return
    fig, axes = plt.subplots(1, len(pairs), figsize=(fs.W_DOUBLE, 3.7),
                             gridspec_kw=dict(wspace=0.45))
    fig.subplots_adjust(top=0.76, bottom=0.13)
    axes = np.atleast_1d(axes)
    for ax, (a, b) in zip(axes, pairs):
        pa, pb = per_map_mean(ev[a]), per_map_mean(ev[b])
        ids = [m for m in pa if m in pb]
        ids.sort(key=lambda m: (pa[m], pb[m]))
        y = np.arange(len(ids))
        up = down = eq = 0
        for yy, m in zip(y, ids):
            va, vb = pa[m] * 100.0, pb[m] * 100.0
            d = vb - va
            if d > 1e-9:
                up += 1
            elif d < -1e-9:
                down += 1
            else:
                eq += 1
            seg = fs.GREEN if d > 1e-9 else (fs.VERMILION if d < -1e-9 else fs.GRAY)
            ax.plot([va, vb], [yy, yy], color=seg, lw=1.0, alpha=0.9, zorder=3)
            # A 画空心圈（在下层），B 画实心点：两值相等时看到「圈里一个点」
            ax.plot([va], [yy], marker="o", ms=4.4, mfc="white", mec=fs.C_REPR_A,
                    mew=1.0, zorder=4)
            ax.plot([vb], [yy], marker="o", ms=3.2, mfc=fs.C_REPR_B, mec="white",
                    mew=0.4, zorder=5)
        ax.set_yticks(y)
        ax.set_yticklabels([m.split("_")[0] for m in ids], fontsize=5.8)
        ax.set_ylim(-0.7, len(ids) - 0.3)
        ax.set_xlim(-2, 104)
        ax.set_xticks([0, 25, 50, 75, 100])
        ax.set_xlabel("Success rate (%, map mean)")
        ax.set_title(f"{REPR_PANEL.get(a, a)}\nB above A: {up} · equal: {eq} · below: {down}",
                     fontsize=6.6, pad=5, linespacing=1.5, loc="left")
    handles = [
        Line2D([0], [0], marker="o", color="none", mfc="white", mec=fs.C_REPR_A,
               mew=1.0, ms=4.4, label="A absolute coords"),
        Line2D([0], [0], marker="o", color="none", mfc=fs.C_REPR_B, mec="white",
               ms=3.2, label="B offset + 3×3"),
        Line2D([0], [0], color=fs.GREEN, lw=1.2, label="B > A"),
        Line2D([0], [0], color=fs.VERMILION, lw=1.2, label="B < A"),
        Line2D([0], [0], color=fs.GRAY, lw=1.2, label="B = A"),
    ]
    # 图例放在 (a) 版心（L2 的点全在 0 与 100 两端，中间是空的）
    axes[0].legend(handles=handles, loc="center", bbox_to_anchor=(0.52, 0.52),
                   fontsize=5.8, handlelength=1.6, labelspacing=0.35,
                   frameon=True, facecolor="white", edgecolor="none", framealpha=0.9)
    fs.title(fig, "Representation control: per-map success, A vs B (20 maps × 5 seeds)")
    fs.save(fig, os.path.join(fig_dir, "fig_repr_transfer"))


def fig_optional_traces(exp_dir, fig_dir):
    """选做诊断轨迹：portal / 表示 A 的 L3 最差图 / 表示 B 的 L3 最差图。"""
    idx_path = os.path.join(exp_dir, "traces", "index.csv")
    if not os.path.exists(idx_path):
        return
    index = {row["level"]: row for row in read_csv(idx_path)}
    want = [lv for lv in ("portal", "base_l3", "reprb_l3") if lv in index]
    if not want:
        return

    fig, axes = plt.subplots(1, len(want), figsize=(fs.W_DOUBLE, 3.25),
                             gridspec_kw=dict(wspace=0.08))
    fig.subplots_adjust(top=0.66, bottom=0.13)
    axes = np.atleast_1d(axes)
    for ax, lv in zip(axes, want):
        row = index[lv]
        grid, rows, cols = fm.read_map(row["map_path"])
        trace = read_csv(row["trace"])
        pts = [(int(t["r"]), int(t["c"])) for t in trace]
        fm.draw_cells(ax, grid, rows, cols)
        fm.mark_cells(ax, grid, rows, cols, text=cols <= 8, size=6.2)
        goal = fm.find_char(grid, rows, cols, "GB")
        nd = fm.trace_stats(pts, goal)
        jumps = fm.draw_trace(ax, pts, curve_jumps=(lv == "portal"))
        fm.finish_map_axes(ax, rows, cols)

        # 轨迹 CSV 记的是「行动前状态 + 动作 + 奖励」：最后一行动作 >= 0 且 reward >= 0
        # 表示这一步走到了终点（终点奖励为 0）；action = -1 表示步数耗尽、没有动作。
        last = trace[-1] if trace else {}
        try:
            reached = int(last.get("action", -1)) >= 0 and float(last.get("reward", -1)) >= 0
        except ValueError:
            reached = False
        n_steps = sum(1 for t in trace if int(t.get("action", -1)) >= 0)

        name = {"portal": "portal map · one-way + portal",
                "base_l3": "A absolute · L3",
                "reprb_l3": "B offset + 3×3 · L3"}.get(lv, lv)
        verdict = "reached" if reached else "truncated at step limit"
        extra = f" · {jumps} portal jump(s)" if jumps else ""
        ax.set_title(
            f"{name} · {row['map_id']}\n{n_steps} steps · {verdict}{extra}\n"
            f"coverage {nd['uniq']} cells · {nd['bumps']} wall hits · max {nd['max_visit']} visits",
            fontsize=6.2, linespacing=1.5, pad=4, loc="center")

    handles, labels = fm.portal_legend()
    fig.legend(handles, labels, loc="lower center", ncol=7, fontsize=5.8,
               bbox_to_anchor=(0.5, -0.02), columnspacing=1.1, handlelength=1.4,
               handletextpad=0.45, frameon=False)
    fs.title(fig, "eps = 0 greedy traces: portal map, and L3 under A vs B")
    fs.save(fig, os.path.join(fig_dir, "fig_optional_traces"))


def main():
    ap = argparse.ArgumentParser(description="P5 选做实验汇总与出图")
    ap.add_argument("--dir", required=True, help="ext_run_optional.ps1 的输出目录")
    ap.add_argument("--figdir", default="", help="图片输出目录（默认 figures/optional）")
    args = ap.parse_args()

    exp_dir = args.dir.rstrip("/\\")
    if not os.path.isdir(exp_dir):
        print(f"[错误] 目录不存在：{exp_dir}")
        return 2

    tag = os.path.basename(exp_dir)
    fig_dir = args.figdir or "figures/optional"
    os.makedirs(fig_dir, exist_ok=True)

    ev = load_eval(exp_dir)
    if not ev:
        print("[错误] eval/ 下没有 eval_*.csv，先跑 scripts/ext_run_optional.ps1")
        return 2

    print(f"[读取] {exp_dir}")
    for k in sorted(ev):
        print(f"  {k:10s} {len(ev[k]):4d} 行")

    fs.apply(base=9.0)
    fig_sample_efficiency(exp_dir, fig_dir)
    fig_repr_transfer(ev, fig_dir)
    fig_optional_traces(exp_dir, fig_dir)

    md, csvp = write_summary(exp_dir, ev, fig_dir)
    print(f"[汇总] {md}")
    print(f"[汇总] {csvp}")
    print(f"[图片] {fig_dir}（每张图 pdf + png@600dpi）")
    return 0


if __name__ == "__main__":
    sys.exit(main())
