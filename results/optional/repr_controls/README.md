# 表示 B 的对照实验原始记录

本目录只保存报告 7.9 节用到的两组对照。全部记录由 `build/robot_ext.exe` 在
**当前源码版本**下重新生成，评估协议与 `results/optional/eval/` 相同：每张图 ×
每个 seed 评估 100 回合，评估时 ε=0、Q 表冻结。

## 目录内容

- `zero_eval/`：全零 Q 表对照，文件名 `{A,B}_{L2,L3}_g{图号}_s{seed}.csv`，共 400 份。
  - `A` 用绝对坐标存档 `tables/zero_abs.txt`（v1 格式，默认 `--repr=abs`）；
    `B` 用相对偏移存档 `tables/zero_relpat.txt`（v2 格式，`--repr=relpat`）；
  - 两份表的所有 Q 值都是 0，因此两组的成功率完全相同（L2 = 0.2531、L3 = 0.3299）。
    这一步是「评估流程不依赖具体表」的合法性检查，不是两种表示的比较。
- `conflict/`：跨图键冲突明细，文件名 `{L2,L3}_g{图号}.csv`，共 40 份，由
  `robot_ext.exe --task=repr-conflict --out=...` 直接写出（一行汇总，不是手工
  重定向 stdout）。基线图 `data/maps/baseline.txt` 与每张扰动图逐键比较合法动作
  集合、后继键与 BFS 最优动作。
- `tables/`：上面用到的两份全零表，可直接作为 `--init-q` 输入。
- `summary.csv`：由 `scripts/repr_controls.py` 汇总。

## 重新生成（空目录 → 400 + 40 份 → 汇总）

```powershell
# 1) 生成全部原始记录。输出目录必须为空或不存在，脚本拒绝复用旧文件。
powershell -ExecutionPolicy Bypass -File scripts\gen_repr_controls.ps1 `
    -Exe build\robot_ext.exe -OutDir results\optional\repr_controls_new

# 2) 汇总。脚本先校验完备性：400 份零表（2 表示 × 2 档 × 20 图 × 5 seed）、
#    40 份冲突明细（2 档 × 20 图），并核对图号/seed 集合、重复单元、字段取值。
#    缺任何一份都非零退出，不写出 summary.csv。
python -X utf8 scripts\repr_controls.py --ctrl results\optional\repr_controls_new
```

单条命令的形状（脚本内部就是这么调的，只列一个例子）：

```powershell
.\build\robot_ext.exe --task=eval --init-q results\optional\repr_controls\tables\zero_abs.txt `
    --allow-layout-mismatch --map=data\maps\ext\g2\L2\g1.txt --seed=1 `
    --group=zeroA --level=zeroA_L2 --eval-runs=100 `
    --out=results\optional\repr_controls_new\zero_eval\A_L2_g1_s1.csv

.\build\robot_ext.exe --task=repr-conflict --base=data\maps\baseline.txt `
    --map=data\maps\ext\g2\L2\g1.txt `
    --out=results\optional\repr_controls_new\conflict\L2_g1.csv
```

`--allow-layout-mismatch` 是必要的：全零表是按 baseline 的布局写的，评估却在扰动图上进行；
它只放宽布局哈希校验，不改地图尺寸校验。报告把这一放宽明确列为「结论只用于说明失效机制、
不能当作可用策略」的原因之一。`--task=repr-conflict` 只接受同尺寸的两张图（key 里的相对
偏移按各自尺寸编码，跨尺寸比较没有意义），尺寸不同会以退出码 2 报错。

## 口径说明（三种冲突率必须分开命名）

`summary.csv` 里跨图冲突一行同时给出三个数，含义不同，不能互相替代：

| 列 | 定义 | L2 | L3 |
| :--- | :--- | ---: | ---: |
| 共同键 | 20 张图共同 key 的总数 | 202 | 13 |
| 任一冲突 | 20 张图至少一项冲突的共同 key 总数 | 87 | 12 |
| 合并键比例 | 任一冲突 ÷ 共同键（微平均、键为权重） | 0.430693 | 0.923077 |
| 有共同键图数 | 共同 key 非空的图数 | 20 | 7 |
| 条件图均值 | 只在有共同 key 的图上取逐图比例的算术平均 | 0.439015 | 0.952381 |

L3 的 20 张图里只有 7 张有共同 key，另外 13 张 `0/0` 没有条件冲突比例。脚本把这类图的
「条件冲突比例」记为空值（不记 0），因此：

- 「合并键比例 0.923」回答的是「全部共同键里有多大比例存在冲突」；
- 「条件图均值 0.952」回答的是「在一张有共同 key 的图上，平均冲突比例是多少」；
- 不能把 13 张无交集图按 0 计入再平均——那会得到 0.333，是把「没有分母」误当成「没有冲突」。

分项（合法动作 / 后继 / BFS 最优动作）可以同时命中，分项之和可能大于「任一冲突」数。

全零表的成功率是**随机水平**的近似：所有 Q 相等，ε=0 时在等值动作之间随机取。
L2 约 0.253、L3 约 0.330，与逐档图数、墙的疏密有关。
