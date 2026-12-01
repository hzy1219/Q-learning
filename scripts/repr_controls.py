#!/usr/bin/env python
# -*- coding: utf-8 -*-
"""汇总表示 B 的两组对照：全零 Q 表评估 + 跨图键冲突。

输入（随仓库归档）：
    results/optional/repr_controls/zero_eval/{A,B}_{L2,L3}_g*_s*.csv
    results/optional/repr_controls/conflict/{L2,L3}_g*.csv

输出：
    results/optional/repr_controls/summary.csv

冲突率的三种口径必须分开命名，不能混用：
    pooled      —— 合并全部共同键后的比例（微平均）：任一冲突总数 / 共同键总数
    macro_all   —— 对全部图取「逐图比例」的算术平均（无共同 key 的图不参与，
                   因为它们没有条件比例；本脚本额外报告这类图的张数）
    macro_cond  —— 只在有共同 key 的图上取逐图比例均值（条件图均值）

零分母不记 0：没有共同 key 的图，其条件冲突比例是"不适用"，用空值写入
summary，并在终端单独报告张数。把 0/0 当 0 再平均会显著压低 L3 的数值。

用法（工程根目录）：
    python -X utf8 scripts/repr_controls.py
    python -X utf8 scripts/repr_controls.py --ctrl <目录>
"""

from __future__ import annotations

import argparse
import csv
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DEFAULT_CTRL = os.path.join(ROOT, "results", "optional", "repr_controls")

LEVELS = ("L2", "L3")
REPRS = ("A", "B")
# 每档 20 张图 × 5 个 seed = 100 个评估单元，两种表示各一份。
ZERO_UNITS_PER_LEVEL = 20 * 5
ZERO_FILES_PER_LEVEL = 2 * ZERO_UNITS_PER_LEVEL
CONFLICT_FILES_PER_LEVEL = 20

ZERO_RE = re.compile(r"^([AB])_(L[23])_g(\d+)_s(\d+)\.csv$")
CONFLICT_RE = re.compile(r"^(L[23])_g(\d+)\.csv$")


class InputError(Exception):
    """输入不完整或自相矛盾：必须非零退出，不能写出半成品汇总。"""


def read_csv(path):
    with open(path, newline="", encoding="utf-8") as f:
        return list(csv.DictReader(f))


def collect_zero(base):
    """读取并校验全零表评估明细，返回 {(表示, 档位): [记录]}。"""
    if not os.path.isdir(base):
        raise InputError(f"缺少目录 {base}")

    groups = {(r, lv): [] for r in REPRS for lv in LEVELS}
    seen = set()
    for name in sorted(os.listdir(base)):
        if not name.endswith(".csv"):
            continue
        m = ZERO_RE.match(name)
        if not m:
            raise InputError(f"无法识别的全零表文件名：{name}")
        rep, level, gid, seed = m.group(1), m.group(2), int(m.group(3)), int(m.group(4))
        key = (rep, level, gid, seed)
        if key in seen:
            raise InputError(f"重复的评估单元：{name}")
        seen.add(key)

        recs = read_csv(os.path.join(base, name))
        if len(recs) != 1:
            raise InputError(f"{name} 应只有 1 行数据，实际 {len(recs)} 行")
        rec = recs[0]
        for col in ("success_rate", "avg_steps_on_success", "step_ratio"):
            if col not in rec:
                raise InputError(f"{name} 缺少列 {col}")
            try:
                float(rec[col])
            except ValueError:
                raise InputError(f"{name} 的 {col} 不是数值：{rec[col]!r}")
        groups[(rep, level)].append(
            {
                "图": gid,
                "seed": seed,
                "成功率": float(rec["success_rate"]),
                "平均步数": float(rec["avg_steps_on_success"]),
                "步数比值": float(rec["step_ratio"]),
            }
        )

    for (rep, level), rows in groups.items():
        if len(rows) != ZERO_UNITS_PER_LEVEL:
            raise InputError(
                f"全零表 {rep}/{level} 应有 {ZERO_UNITS_PER_LEVEL} 个评估单元，"
                f"实际 {len(rows)}"
            )
        gids = sorted({r["图"] for r in rows})
        seeds = sorted({r["seed"] for r in rows})
        if gids != list(range(1, 21)):
            raise InputError(f"全零表 {rep}/{level} 的图号不是 1..20：{gids}")
        if seeds != [1, 2, 3, 4, 5]:
            raise InputError(f"全零表 {rep}/{level} 的 seed 不是 1..5：{seeds}")
    return groups


def collect_conflict(base):
    """读取并校验跨图冲突明细，返回 {档位: [记录]}。"""
    if not os.path.isdir(base):
        raise InputError(f"缺少目录 {base}")

    groups = {lv: [] for lv in LEVELS}
    for name in sorted(os.listdir(base)):
        if name.endswith(".txt") and not name.endswith(".csv"):
            raise InputError(
                f"发现旧的 .txt 冲突明细 {name}：本脚本只读 --out 产出的 .csv，"
                "请先用 scripts/gen_repr_controls.ps1 重新生成"
            )
        if not name.endswith(".csv"):
            continue
        m = CONFLICT_RE.match(name)
        if not m:
            raise InputError(f"无法识别的冲突明细文件名：{name}")
        level, gid = m.group(1), int(m.group(2))

        recs = read_csv(os.path.join(base, name))
        if len(recs) != 1:
            raise InputError(f"{name} 应只有 1 行数据，实际 {len(recs)} 行")
        rec = recs[0]
        ints = {}
        for col in ("shared_keys", "any_conflict", "legal_conflicts",
                    "successor_conflicts", "best_action_conflicts"):
            try:
                ints[col] = int(rec[col])
            except (KeyError, ValueError):
                raise InputError(f"{name} 的 {col} 不是整数：{rec.get(col)!r}")
        if rec.get("has_shared_key") not in ("0", "1"):
            raise InputError(f"{name} 的 has_shared_key 只能是 0/1：{rec.get('has_shared_key')!r}")
        has_shared = rec["has_shared_key"] == "1"
        if has_shared != (ints["shared_keys"] > 0):
            raise InputError(f"{name} 的 has_shared_key 与 shared_keys 不一致")
        if ints["any_conflict"] > ints["shared_keys"]:
            raise InputError(f"{name} 的任一冲突数大于共同键数")

        rate = None
        if has_shared:
            raw = rec.get("conditional_conflict_rate", "")
            try:
                rate = float(raw)
            except ValueError:
                raise InputError(f"{name} 有共同 key 但条件冲突率不是数值：{raw!r}")
            expected = ints["any_conflict"] / ints["shared_keys"]
            if abs(rate - expected) > 5e-7:
                raise InputError(
                    f"{name} 的条件冲突率 {rate} 与 任一冲突/共同键={expected:.6f} 不一致"
                )
        elif rec.get("conditional_conflict_rate", "") not in ("", None):
            raise InputError(f"{name} 没有共同 key，条件冲突率必须是空值")

        groups[level].append({"图": gid, "共同键": ints["shared_keys"], "任一冲突": ints["any_conflict"],
                              "合法动作冲突": ints["legal_conflicts"],
                              "后继冲突": ints["successor_conflicts"],
                              "最优动作冲突": ints["best_action_conflicts"],
                              "有条件比例": rate})

    for level, rows in groups.items():
        if len(rows) != CONFLICT_FILES_PER_LEVEL:
            raise InputError(
                f"冲突明细 {level} 应有 {CONFLICT_FILES_PER_LEVEL} 张图，实际 {len(rows)}"
            )
        gids = sorted(r["图"] for r in rows)
        if gids != list(range(1, 21)):
            raise InputError(f"冲突明细 {level} 的图号不是 1..20：{gids}")
    return groups


def mean(vals):
    vals = list(vals)
    return sum(vals) / len(vals) if vals else None


def fmt(value, digits=6):
    return "" if value is None else f"{value:.{digits}f}"


def main(argv=None):
    ap = argparse.ArgumentParser(description="汇总表示 B 的对照实验")
    ap.add_argument("--ctrl", default=DEFAULT_CTRL, help="repr_controls 目录")
    args = ap.parse_args(argv)

    ctrl = args.ctrl
    try:
        zero = collect_zero(os.path.join(ctrl, "zero_eval"))
        conflict = collect_conflict(os.path.join(ctrl, "conflict"))
    except InputError as exc:
        print(f"[错误] 输入校验失败：{exc}")
        print("       未写出 summary.csv（避免用缺样本的输入产出看似完整的汇总）。")
        return 1

    out_path = os.path.join(ctrl, "summary.csv")

    rows_out = []
    print("[全零表对照] 每档 20 图 × 5 seed × 100 次评估")
    for rep in REPRS:
        for level in LEVELS:
            rs = zero[(rep, level)]
            steps = [r["平均步数"] for r in rs if r["步数比值"] > 0]
            rows_out.append(
                {
                    "对照": "全零表", "表示": rep, "档位": level,
                    "图数": len({r["图"] for r in rs}), "有共同键图数": "", "共同键": "",
                    "任一冲突": "", "合并键比例": "", "条件图均值": "",
                    "成功率": fmt(mean(r["成功率"] for r in rs)),
                    "平均步数": fmt(mean(steps) if steps else None),
                }
            )
            print(
                f"  表示 {rep} {level}: n={len(rs)} 成功率={mean(r['成功率'] for r in rs):.4f}"
                + (f" 成功步数={mean(steps):.3f}" if steps else "")
            )

    print("[跨图键冲突] 基线图 vs 每张扰动图")
    for level in LEVELS:
        rs = conflict[level]
        shared = sum(r["共同键"] for r in rs)
        anyc = sum(r["任一冲突"] for r in rs)
        cond = [r["有条件比例"] for r in rs if r["有条件比例"] is not None]
        n_shared_img = sum(1 for r in rs if r["共同键"] > 0)
        pooled = (anyc / shared) if shared else None
        macro_cond = mean(cond)
        rows_out.append(
            {
                "对照": "跨图冲突", "表示": "", "档位": level,
                "图数": len(rs), "有共同键图数": n_shared_img,
                "共同键": shared, "任一冲突": anyc,
                "合并键比例": fmt(pooled), "条件图均值": fmt(macro_cond),
                "成功率": "", "平均步数": "",
            }
        )
        print(
            f"  {level}: 图数={len(rs)} 有共同键={n_shared_img} 共同键={shared} "
            f"任一冲突={anyc} 合并键比例={fmt(pooled)} "
            f"条件图均值={fmt(macro_cond)}（仅 {len(cond)} 张图有分母）"
        )
        if n_shared_img < len(rs):
            print(
                f"        注意：{len(rs) - n_shared_img} 张图没有共同 key，"
                "条件冲突比例不适用，已排除在条件图均值之外"
            )

    with open(out_path, "w", newline="", encoding="utf-8") as f:
        w = csv.DictWriter(
            f,
            fieldnames=["对照", "表示", "档位", "图数", "有共同键图数", "共同键",
                        "任一冲突", "合并键比例", "条件图均值", "成功率", "平均步数"],
        )
        w.writeheader()
        w.writerows(rows_out)
    print(f"[汇总] {out_path}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
