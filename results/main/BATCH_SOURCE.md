# 主实验批次来源说明

本目录的数字**已由当前源码重新生成**（2026-12-01），不再是 2026-11-15 那一批的产物。
旧批次的 summary.md 头部写着当时的批次目录 `D:\Desktop\cpp大作业\results\main-20261115-160014`，
这份旧路径已随本轮重跑消失。

## 本轮（2026-12-01）重新生成

- 生成命令：`scripts\sweep.ps1 -Config .\configs\baseline.txt -MapDir .\data\maps -Seeds "1,2,3,4,5" -Tag main`
  产出批次目录，随后把产物平移到本目录，再用 `scripts\summarize.ps1 -BatchDir results\main` 汇总。
- 生成工具：`build\robot.exe`（MinGW-W64 g++ 8.1.0，`-std=c++11 -O2 -static`）。
- 机器可读的运行记录见同目录 `run_meta.txt`：源码 commit、当次 exe 的 SHA-256、四张地图的 SHA-256 前 16 位、
  生成命令与评估口径都在里面，不需要从本文件转述。`summarize.ps1` 是汇总步骤，命令写在本文件上一节。
- 规模：4 张地图 × 5 个 seed = 20 份 `result_s*.csv`，4 组汇总。

## 与旧归档的关系

重跑前先做过逐字节比对：20 份 `result_s*.csv` 与旧归档**完全一致**，`summary.csv` 也一致；
差异只在 `stdout_s*.txt` 的编码（旧文件是 UTF-16LE 带 BOM，新文件是 UTF-8）、`config_source.txt`
的注释文字，以及 `maps.txt` 是否带 BOM。也就是说这次刷新只更新了元信息与文本编码，数值没有任何变化。

## 为什么可以整目录替换

主实验只依赖 `configs\baseline.txt` 与 `data\maps\*.txt` 两处输入，两者本轮都未改动；
`sweep.ps1` 的循环顺序（config × map × seed）与 `--seed` 语义也未变，所以同参数重跑必然同结果，
上面的逐字节比对就是它的实证。

## 与其它批次的分界

`results/optional/` 仍是**混合来源**（见该目录的 BATCH_SOURCE.md）；`results/generalization/` 是
2026-12-01 用当前源码全量重跑的（见其 `run_meta.txt`）。本目录的 `summary.md` 已记录当前生成时间与批次目录，
不再指向旧路径。
