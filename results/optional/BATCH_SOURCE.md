# 选做实验批次来源说明

本目录是**混合来源**：不同变体的数据来自不同批次，必须分开读。

## 本轮（2026-12-01）重新生成

- `repr_controls/`：400 份全零表评估 + 40 份跨图冲突明细 + summary.csv，
  由 `scripts/gen_repr_controls.ps1` 用当前 `build\robot_ext.exe` 一次性生成（空目录，不复用旧文件）。
  当次 exe 的 SHA-256：`104FE7869B6CC968FFF8BFD0D451019E7D41661F62CD340E364E721F703396DF`。
  汇总脚本 `scripts/repr_controls.py` 会先校验 400+40 份齐全再写 summary。

## 历史批次（2026-11-15）

- `eval/`、`train/`、`traces/` 下除 SARSA 之外的全部变体数据；
- `run_meta.txt` 记录的 exe 路径与 SHA-256 都属于那个批次（DC8294DE…），
  不是当前 `build\robot_ext.exe` 的哈希，不要拿它验证当前二进制。

## 本轮替换过的部分

- SARSA 的 5 个 seed 的逐回合 CSV、Q 表、raw 评估与合并评估已用当前源码重跑
  （报告表 9 的 118.4 等数字来自这批），但它们嵌在 `eval/`、`train/` 里，
  与同目录的历史文件混放，因此本文件单独声明来源，而不是改 `run_meta.txt` 里的历史哈希。

## 结论边界

报告 7.9 节的表示 B 对照与 8.2 节的表示 B 相关数字，全部来自本轮 `repr_controls/`；
表 9 的其余变体（塑形、ε 组、α 组、portal）来自历史批次，其 exe 与当前版本不同，
复现时应按 `docs/reproduce.md` 的扩展实验命令重跑，而不是用当前二进制逐字节比对。