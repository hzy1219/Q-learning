"""figmap.py —— 网格地图与贪心轨迹的绘制（ext_plots / ext_plots_optional 共用）。

只读地图文本与轨迹 CSV，不改任何结果。约定与主程序一致：
    '#' 墙  '.' 空地  'S' 起点  'G' 终点  'T' 传送门  '>' '<' 单向门
轨迹 CSV 由评估器输出，列 step,r,c,action,reward；r/c 为 0 基坐标。
"""

from __future__ import annotations

from dataclasses import dataclass

import numpy as np
from matplotlib.patches import FancyArrowPatch, Rectangle
from matplotlib.lines import Line2D

import figstyle as fs

WALL = "#3A3A3A"
FLOOR = "#FAFAF8"
START = "#009E73"
GOAL = "#D55E00"
PORTAL = "#56B4E9"
TRACE = "#1F4E79"


def read_map(path):
    """读地图文本 -> (grid, rows, cols)。grid[r][c] 为单字符。"""
    with open(path, "r", encoding="utf-8") as f:
        lines = [ln.rstrip("\n") for ln in f]
    rows, cols = [int(v) for v in lines[0].split()]
    grid = [list(ln.ljust(cols)) for ln in lines[1:1 + rows]]
    return grid, rows, cols


def draw_cells(ax, grid, rows, cols, *, wall_color=WALL, floor_color=FLOOR,
               edge="white", lw=0.6):
    """画墙体与空地；先画再叠轨迹，zorder 保证轨迹在上层。"""
    for r in range(rows):
        for c in range(cols):
            is_wall = grid[r][c] == "#"
            ax.add_patch(Rectangle(
                (c - 0.5, r - 0.5), 1, 1,
                facecolor=wall_color if is_wall else floor_color,
                edgecolor=edge, linewidth=lw, zorder=1 if is_wall else 2,
            ))


def mark_cells(ax, grid, rows, cols, *, text=True, size=6.4):
    """标注 S / G / T / 单向门。text=False 时不写字（格子太小）。"""
    for r in range(rows):
        for c in range(cols):
            ch = grid[r][c]
            if ch in "SB":
                ax.add_patch(Rectangle((c - 0.5, r - 0.5), 1, 1, facecolor=START,
                                       edgecolor="white", linewidth=0.6, zorder=3))
                if text:
                    ax.text(c, r, "S", ha="center", va="center", color="white",
                            fontsize=size, fontweight="bold", zorder=6)
            elif ch in "GB":
                ax.add_patch(Rectangle((c - 0.5, r - 0.5), 1, 1, facecolor=GOAL,
                                       edgecolor="white", linewidth=0.6, zorder=3))
                if text:
                    ax.text(c, r, "G", ha="center", va="center", color="white",
                            fontsize=size, fontweight="bold", zorder=6)
            elif ch == "T":
                ax.add_patch(Rectangle((c - 0.5, r - 0.5), 1, 1, facecolor="#CFE8F3",
                                       edgecolor="white", linewidth=0.6, zorder=3))
                if text:
                    ax.text(c, r, "T", ha="center", va="center", color="#0B4A6F",
                            fontsize=size - 0.4, fontweight="bold", zorder=6)
            elif ch in "<>":
                # 单向门：用三角标记朝向（不做箭头，格子小，箭头会糊）
                ax.scatter([c], [r], marker=">" if ch == ">" else "<", s=24,
                           color="#0B4A6F", edgecolor="white", linewidth=0.5, zorder=6)


def finish_map_axes(ax, rows, cols):
    ax.set_xlim(-0.5, cols - 0.5)
    ax.set_ylim(rows - 0.5, -0.5)   # 行号向下增大，与地图文本一致
    ax.set_aspect("equal")
    ax.grid(False)
    ax.set_xticks([])
    ax.set_yticks([])
    for s in ax.spines.values():
        s.set_visible(False)


def trace_arrays(pts):
    xs = np.array([c for _, c in pts], dtype=float)
    ys = np.array([r for r, _ in pts], dtype=float)
    return xs, ys


def draw_trace(ax, pts, *, color=TRACE, lw=1.25, jump_lw=1.0, dot_size=3.0,
               end_mark=True, alpha=0.95, curve_jumps=False):
    """逐段画轨迹：相邻格为实线；传送/滑道造成的长跳为虚线。

    curve_jumps=True 时长跳画成带弧度的虚线（传送门不是「穿墙走」，直线会被误读）。
    返回跳跃段数（曼哈顿距离 > 1 的段数），用于图注。
    """
    if len(pts) < 2:
        return 0
    xs, ys = trace_arrays(pts)
    jumps = 0
    last_jump = False
    for i in range(1, len(pts)):
        r0, c0 = pts[i - 1]
        r1, c1 = pts[i]
        last_jump = abs(r1 - r0) + abs(c1 - c0) > 1
        jumps += int(last_jump)
        if last_jump and curve_jumps:
            ax.add_patch(FancyArrowPatch(
                (c0, r0), (c1, r1), arrowstyle="-", color=color, lw=jump_lw,
                linestyle=(0, (2.0, 1.5)), connectionstyle="arc3,rad=0.28",
                zorder=5, alpha=alpha,
            ))
            continue
        ax.plot([c0, c1], [r0, r1], color=color,
                lw=jump_lw if last_jump else lw,
                ls=(0, (2.0, 1.5)) if last_jump else "-",
                solid_capstyle="round", zorder=5, alpha=alpha)
    # 所有落点（含重复访问）画小点：循环时能看出「反复踩同几格」
    ax.scatter(xs[1:], ys[1:], s=dot_size, color=color, edgecolor="none",
               alpha=0.55, zorder=6)
    # 末段加箭头，交代方向（末段是传送跳变时不加，避免在弦上画箭头）
    if not last_jump:
        ax.annotate("", xy=(xs[-1], ys[-1]), xytext=(xs[-2], ys[-2]),
                    arrowprops=dict(arrowstyle="-|>", color=color, lw=0,
                                    mutation_scale=7, shrinkA=0, shrinkB=3), zorder=7)
    if end_mark:
        ax.scatter([xs[-1]], [ys[-1]], s=26, marker="x", color=color,
                   linewidths=1.1, zorder=8)
    return jumps


def trace_stats(pts, goal=None):
    """轨迹诊断：步数、是否到达、撞墙（原地）次数、覆盖格数、单格最多踩几次。"""
    if not pts:
        return dict(steps=0, reached=False, bumps=0, uniq=0, max_visit=0)
    bumps = sum(1 for i in range(1, len(pts)) if pts[i] == pts[i - 1])
    counts = {}
    for p in pts:
        counts[p] = counts.get(p, 0) + 1
    return dict(
        steps=len(pts) - 1,
        reached=goal is not None and pts[-1] == goal,
        bumps=bumps,
        uniq=len(counts),
        max_visit=max(counts.values()),
    )


def map_legend(start_label="start S", goal_label="goal G", trace_label="greedy trace",
               extra=()):
    """底图 + 轨迹的通用图例句柄。extra 为 (句柄, 标签) 列表。"""
    handles = [
        (Rectangle((0, 0), 1, 1, facecolor=WALL, edgecolor="none"), "walls"),
        (Rectangle((0, 0), 1, 1, facecolor=START, edgecolor="none"), start_label),
        (Rectangle((0, 0), 1, 1, facecolor=GOAL, edgecolor="none"), goal_label),
        (Line2D([0], [0], color=TRACE, lw=1.3, marker="o", ms=2.2,
                markerfacecolor=TRACE, markeredgewidth=0), trace_label),
    ]
    labels = [h[1] for h in handles] + [lbl for _, lbl in extra]
    hh = [h[0] for h in handles] + [h for h, _ in extra]
    return hh, labels


def portal_legend(extra=()):
    """带传送门 / 单向门的地图图例句柄。"""
    return map_legend(extra=[
        (Rectangle((0, 0), 1, 1, facecolor="#CFE8F3", edgecolor="none"), "portal T"),
        (Line2D([0], [0], marker=">", color="#0B4A6F", ms=4.2, lw=0,
                markeredgecolor="none"), "one-way >"),
        (Line2D([0], [0], color=TRACE, lw=1.0, ls=(0, (2.0, 1.5))), "portal jump (dashed)"),
    ] + list(extra))


@dataclass
class TracePanel:
    title: str
    grid: list
    rows: int
    cols: int
    pts: list
    subtitle: str = ""


def find_char(grid, rows, cols, chars):
    for r in range(rows):
        for c in range(cols):
            if grid[r][c] in chars:
                return (r, c)
    return None
