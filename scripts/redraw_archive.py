"""按当前样式重绘 figures/archive/ 下的历史批次图（只出图，不碰 results/archive/*/summary.*）。

用法：
    python -X utf8 scripts/redraw_archive.py
"""
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
sys.path.insert(0, HERE)

import figstyle as fs  # noqa: E402
import ext_plots as gp  # noqa: E402
import ext_plots_optional as op  # noqa: E402

FIG_ROOT = os.path.join(ROOT, "figures", "archive")
RES_ROOT = os.path.join(ROOT, "results", "archive")

G1_7 = ("l0", "g1a", "g1b", "g1c")
G1_15 = ("l0b", "g1a15", "g1b15", "g1c15")


def redraw_generalization(exp_dir, fig_dir):
    by_level = gp.load_eval(exp_dir)
    meta = gp.load_manifests(exp_dir)
    series = gp.load_episodes(exp_dir)
    print(f"  levels: {sorted(by_level)}   manifests: {len(meta)}   seeds: {len(series)}")

    gp.fig_g1(by_level, fig_dir, "fig_g1_start", G1_7, "7×7 baseline, 3 maps")
    gp.fig_g1(by_level, fig_dir, "fig_g1_start_15", G1_15, "15×15 generated, 3 maps")
    gp.fig_g2(by_level, meta, fig_dir)

    idx = os.path.join(exp_dir, "traces", "index.csv")
    l0_map = None
    if os.path.exists(idx):
        l0_map = next((r["map_path"] for r in gp.read_csv(idx) if r["level"] == "l0"), None)
    gp.fig_qmap(os.path.join(exp_dir, "train", "seed1", "qmap_s1.csv"),
                fig_dir, map_path=l0_map)
    gp.fig_learning(series, fig_dir)
    gp.fig_traces(exp_dir, fig_dir)


def redraw_optional(exp_dir, fig_dir):
    ev = op.load_eval(exp_dir)
    print(f"  variants: {sorted(ev)}")
    if not ev:
        return
    op.fig_sample_efficiency(exp_dir, fig_dir)
    op.fig_repr_transfer(ev, fig_dir)
    op.fig_optional_traces(exp_dir, fig_dir)


def main():
    if not os.path.isdir(FIG_ROOT):
        print("[错误] 没有 figures/archive/")
        return 2

    fs.apply()
    for name in sorted(os.listdir(FIG_ROOT)):
        fig_dir = os.path.join(FIG_ROOT, name)
        exp_dir = os.path.join(RES_ROOT, name)
        if not os.path.isdir(fig_dir):
            continue
        if not os.path.isdir(exp_dir):
            print(f"[跳过] {name}：没有对应的 results/archive/{name}")
            continue
        print(f"[重绘] {name}")
        if name.startswith("ext-gen"):
            redraw_generalization(exp_dir, fig_dir)
        elif name.startswith("ext-opt"):
            redraw_optional(exp_dir, fig_dir)
        else:
            print(f"  [跳过] 未知批次类型")
    print("[完成] figures/archive/ 已按当前样式重绘")
    return 0


if __name__ == "__main__":
    sys.exit(main())
