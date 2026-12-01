# 复现记录

## 环境

- 编译器：MinGW-W64 g++ 8.1.0，`-std=c++11`（基线标准；源码不依赖 C++14/17，老版本 GCC 也能编译）。这套发行包的 libstdc++ 没有 `<filesystem>`，程序只用 `<fstream>` 读写文件。
- 构建：CMake 4.4.4 + Ninja 1.13.2 + MinGW-w64 g++ 8.1.0，三者取自 `PATH`；`build.bat` 只有一条路径（`cmake -S . -B build -G Ninja` 然后 `cmake --build build`），无编译器探测、无生成器回退、无 g++ 直编分支。`Makefile` 里的 `mingw32-make` 也是调用 `build.bat`。
- 编译选项：`-Wall -Wextra -Wpedantic`；本机验收时用 `set ROBOT_WERROR=1` 打开 `-Werror`，要求零警告。默认不把警告当错误。
- 链接选项：`-static -static-libgcc -static-libstdc++`，产物只依赖 `KERNEL32.dll` / `msvcrt.dll`，换机器不缺 MinGW DLL。
- `scripts/*.ps1` 存为 UTF-8 with BOM，`build.bat` 存为 CRLF。Windows PowerShell 5.1 会把无 BOM 的脚本按 GBK 解码，中文注释会拆出非法字符导致解析失败。
- 出图脚本 `scripts/ext_plots*.py` 需要 Python 3 与 matplotlib；样式与地图绘制在 `scripts/figstyle.py`、`scripts/figmap.py`，每张图同时写出 pdf（矢量）与 png（600 dpi），误差线统一为「均值 ± t 分布半宽」的描述性区间（不是置信区间），图内文字一律用英文。
- 历史批次图（`figures/archive/`）用 `scripts/redraw_archive.py` 按当前样式重绘：它只写图片，不触碰 `results/archive/*/summary.md|csv`。

所有命令都在工程根目录执行，程序按相对路径读取 `config.txt` 与 `data/maps/`。双击 `build\robot.exe` 或用根目录的 `run.bat` 启动时，程序会按 exe 位置自动切回工程根目录（`src/launch.h`），效果与在根目录执行一致。

## 构建

```bat
build.bat
```

或手工执行：

```powershell
cmake -S . -B build -G Ninja
cmake --build build
```

产出 `build\robot.exe`、`build\mapgen.exe`、`build\robot_ext.exe`。

## 主程序

```powershell
.\build\robot.exe --print-config
.\build\robot.exe --map=data\maps\baseline.txt --bfs
.\build\robot.exe --map=data\maps\baseline.txt --train --seed=1
.\build\robot.exe --map=data\maps\baseline.txt --batch --seed=1 --out=results\main\config_s1.txt
```

`--bfs` 在 baseline 图上打印 7×7 ASCII 地图，最短路 7 步，动作序列 `D;D;D;D;R;R;R`。`--out` 的上级目录要先建好。

baseline 参数、seed=1、训练 2000 回合的实测结果：训练成功率 97.9%（1958/2000），评估 100 回合成功率 100%，成功回合平均步数 7.000，等于 BFS 步数，`step_ratio = 1.000`。CSV 20 列，`path` 列为 `D;D;D;D;R;R;R`。

Q 表存档往返：

```powershell
.\build\robot.exe --map=data\maps\baseline.txt --train --seed=1 --save-q=q_table.txt
.\build\robot.exe --map=data\maps\baseline.txt --demo --load-q=q_table.txt
```

加载与当前地图不匹配的存档会被拒绝（退出码 1）。参数快照可以用 `--config` 原样读回，两次 `--print-config` 输出逐字一致。

## 地图与 BFS 基准

| 地图 | 规模 | BFS | 用途 |
| :--- | :--- | ---: | :--- |
| `data/maps/baseline.txt` | 7×7 | 7 | 主图，含拐弯与窄道 |
| `data/maps/corridor.txt` | 3×11 | 8 | 唯一解长走廊 |
| `data/maps/dead_ends.txt` | 7×7 | 13 | 死胡同支路 |
| `data/maps/open_field.txt` | 5×5 | 4 | 多条最优路 |
| `_edge/unreachable.txt` | 7×7 | -1 | 终点被围死 |
| `_edge/start_is_goal.txt` | 3×3 | 0 | 起点与终点同格 |

`data/maps/_bad/` 下 10 个非法用例逐个载入应返回退出码 1，并在 stderr 给出「地图载入失败」。

单回合步数上限是 `min(max_steps, max_steps_multiplier × BFS)`，不可达时用 `max_steps`；起终点同格时为 0。随机策略（`--episode`）在 baseline 上 20 回合基本全部截断，这是预期行为。

地图生成器：

```powershell
.\build\mapgen.exe --rows=7 --cols=7 --density=0.30 --count=10 --seed=100 --min-detour=1.2 --connect=all --tag=detour
```

输出 `data/maps/ext/gen-<tag>/` 下的地图与 `manifest.csv`。同一 seed 与同一组参数重复运行，产物逐字一致。

## 自测

```powershell
powershell -ExecutionPolicy Bypass -File scripts\selftest_p1.ps1
powershell -ExecutionPolicy Bypass -File scripts\selftest_p2.ps1
powershell -ExecutionPolicy Bypass -File scripts\selftest_p3.ps1
powershell -ExecutionPolicy Bypass -File scripts\selftest_p4.ps1
powershell -ExecutionPolicy Bypass -File scripts\selftest_p5.ps1
powershell -ExecutionPolicy Bypass -File scripts\selftest_p6.ps1
```

分别覆盖地图校验与 BFS 基准（29 条）、单回合语义（13 条）、训练与存档（13 条）、评估协议与统计汇总（16 条）、扩展实验（28 条）、本轮修复项（43 条：训练记录语义校验、配置失败路径、参数快照精度、SARSA 撞墙更新、表示 B 的跨图冲突与三口径、P6 删除边界、训练来源的 known/unknown 往返与非默认参数、含空格路径、CSV 与 sidecar 的内容绑定、近似并列候选集合、奖励尺度上限）。六个脚本合计 142 条断言，全部通过时退出码 0；P5 脚本会重新生成 `docs/selftest-p5-report.md`。

原生 exe 的菜单输入建议用文件重定向，不要用 PowerShell 5.1 管道，管道会在 stdin 开头带 BOM。

## 主实验批次

```powershell
powershell -ExecutionPolicy Bypass -File scripts\sweep.ps1 -Config .\configs\baseline.txt -MapDir .\data\maps -Seeds 1,2,3,4,5 -Tag main
powershell -ExecutionPolicy Bypass -File scripts\summarize.ps1 -BatchDir <上一步输出的批次目录>
```

`sweep.ps1` 按「配置 × 地图 × seed」三层循环产出带时间戳的批次目录，目录里的 `run_meta.txt` 记录源码 commit、exe 与每张输入图的 SHA-256、完整命令行；`summarize.ps1` 把 `result_s*.csv` 聚合成 `summary.csv` 与 `summary.md`。已归档的正式结果在 `results/main/`（把批次目录的产物平移过去后再汇总一次）：4 张图 × 5 个 seed，成功率全部 100.00%，`step_ratio` 全部 1.000，该目录同时有 `run_meta.txt` 与 `BATCH_SOURCE.md` 说明批次来源。

`-Seeds` 既接受 `1,2,3,4,5`（多个参数值）也接受 `"1,2,3,4,5"`（一个字符串），两种写法等价。

边界图另开批次，不混进主表均值：

```powershell
powershell -ExecutionPolicy Bypass -File scripts\sweep.ps1 -MapDir .\data\maps\_edge -Tag edge
```

参数扫描用 `-ConfigDir .\configs`，4 份配置 × 4 图 × 5 seed 的最终评估全部 100%，差异体现在收敛速度（ε0=0.05 达到 90% 约需 50 回合，baseline 约 110 回合）。这个结论只在 7×7 小图上成立，不能外推到大图。

## 扩展实验

```powershell
.\build\robot_ext.exe --task=perturb --level=g1a
.\build\robot_ext.exe --task=perturb --level=l3 --count=20 --seed=1
powershell -ExecutionPolicy Bypass -File scripts\ext_run.ps1
powershell -ExecutionPolicy Bypass -File scripts\ext_run_optional.ps1
python -X utf8 scripts\ext_plots.py --dir <ext_run 的输出目录>
python -X utf8 scripts\ext_plots_optional.py --dir <ext_run_optional 的输出目录>
```

归档的正式结果在 `results/generalization/` 与 `results/optional/`，图在 `figures/` 对应目录下。扩展结果不与主实验同表比较。

批次来源要分开读：`results/generalization/run_meta.txt` 是 2026-12-01 用当前源码重跑时写的，记录了源码 commit、当次 exe 的 SHA-256、六张基准图的 SHA-256 前 16 位与重跑命令（`src_commit` 由脚本从 `git rev-parse HEAD` 取，不在仓库里时写 `unavailable`，不猜）；`results/main/BATCH_SOURCE.md` 说明主实验批次已在 2026-12-01 用当前源码整目录重跑（重跑前逐字节比对过 20 份 CSV，与旧归档完全一致，只有日志编码与注释文字不同），`results/optional/BATCH_SOURCE.md` 说明该目录仍是混合来源（只有 SARSA 与表示 B 对照在本轮被替换）。重跑泛化批次：

```powershell
powershell -ExecutionPolicy Bypass -File scripts\ext_run.ps1 -OutDir results\ext-gen-rerun
python -X utf8 scripts\ext_plots.py --dir results\ext-gen-rerun
```

本轮用这条路径重跑后，420 份 raw 评估与归档逐项比较（除 `init_q` 路径列）无差异；`results/generalization/eval/raw/g1b15_b3_s1.csv` 与 `g1b15_b3_s5.csv` 这两个 seed 的成败在本轮源码下已与归档对调，归档已按当前版本重生成。这两个单元留在自测里做回归：`selftest_p5.ps1` 的 A6 按当前源码重训重评 g1b15c 的 seed 1 与 seed 5，与归档 raw 逐列对账（seed1 成功率 0.000、平均步数 125；seed5 成功率 1.000、平均步数 25）。之所以要逐单元比对而不是看图或组均值，是因为这两项对调后 15×15 组的均值不变，汇总层面看不出差异。

`run_meta.txt` 里的 exe SHA-256 是**当次构建的存档标记**，不是复现校验值：PE 头含编译时间戳，同一份源码连续编译两次得到的二进制就不相同（已实测）。判断「数据是否可复现」要看 CSV 是否逐字节一致，不要拿 exe 哈希比对；`python -X utf8 scripts\repr_controls.py --ctrl ...` 与 P5 的 A2/A4 断言做的就是这件事。

主要数字（5 个 seed、每 seed 评估 100 回合、eps=0）：G1 换起点落在旧路径上时成功率 1.000，移到远处时 7×7 组降到 0.667、15×15 组降到 0.000；G2 改墙的 L2 组成功率 0.400、L3 组 0.201。L3 成功回合的 `step_ratio` 为 3.227，即能到终点但要多绕约两倍路。

失败案例的痕迹在轨迹里：L2 的某张图上，贪心策略在 (1,1) 与 (2,1) 之间往返 45 步后被截断，全程撞墙 0 次，属于旧值函数上的确定性死锁，不是随机走散。这类案例用于报告里的「效果不理想」分析。

传送门标尺：

```powershell
.\build\robot_ext.exe --task=bfs --env=portal --map=data/maps/ext/portal/portal.txt
.\build\robot.exe --map=data/maps/ext/portal/portal_plain.txt --bfs
```

有向 BFS 为 5 步，去掉特殊格后的普通 BFS 为 8 步；传送仍消耗 1 步。

表示 B 的对照实验（全零 Q 表评估 + 跨图键冲突）原始记录可用一条命令从空目录重生成：

```powershell
# 空目录生成 400 份全零表评估 + 40 份冲突明细（目录非空会直接报错）
powershell -ExecutionPolicy Bypass -File scripts\gen_repr_controls.ps1 `
    -Exe build\robot_ext.exe -OutDir results\optional\repr_controls_new

# 汇总：先校验 400+40 份齐全与字段一致性，缺任何一份都非零退出
python -X utf8 scripts\repr_controls.py --ctrl results\optional\repr_controls_new
```

归档的 `results/optional/repr_controls/` 就是这套流程的产物，口径说明见该目录的 `README.md`。三种冲突率必须分开命名：合并键比例（L2 87/202 = 0.430693、L3 12/13 = 0.923077）、条件图均值（只在有共同 key 的图上平均，L2 0.439015、L3 0.952381，L3 只有 7/20 张图有分母）、以及「有共同键图数」这一列本身；零交集图的条件比例是 0/0，不适用，不记 0。

## 报告

报告由脚本生成，不手工编辑 docx：

```powershell
python -X utf8 report\tool\gen_report.py                  # 写 report\实验报告.docx
soffice --headless --convert-to pdf --outdir report report\实验报告.docx
python -X utf8 report\tool\_toc_check.py --update         # 回填目录页码到 report\tool\_toc_pages.json
python -X utf8 report\tool\gen_report.py                  # 用真实页码再生成一遍
soffice --headless --convert-to pdf --outdir report report\实验报告.docx
python -X utf8 report\tool\_toc_check.py                  # 应输出 mismatch: 0
```

目录页码来自上一遍 PDF 的实测页脚，所以必须两遍；`_toc_check.py` 会逐个标题比对目录页码与正文首现页，任一不符即列出并返回非零退出码。页数以重新生成后的 PDF 为准。

### 2026-12-01 报告补充实验

`scripts/report_review_experiments.py` 调用当前 C++ 程序复核基线、塑形、SARSA，并补充同墙体普通图、仅门、仅传送门和组合四组训练对照，各 5 个种子。它不改动原始地图和已有历史批次。

```powershell
& 'C:\Users\LENOVO\dsh-venv\Scripts\python.exe' -X utf8 scripts/report_review_experiments.py
```

结果位于 `results/report-review-20261201`，字段、数据来源、结论及限制见该目录的 `README.md`，环境和完整复现方法另见 `notes/repro.md`。生成报告后运行 `report/tool/verify_review.py`，核对新表格、CSV 汇总、禁用措辞及撞墙验证数据。

## 已知边界

- 程序不自动创建输出目录，`--out`、`--csv`、`--save-q` 的上级目录需要事先存在。
- Windows 的 `argv` 是 ANSI 编码，中文绝对路径写进参数快照会变成乱码，因此脚本一律传相对路径。
- 主实验的 4 张图 × 5 个 seed 全部收敛，没有天然失败样本；报告里的失败案例来自扩展实验与边界图。
- 扩展实验里表示 B 的旧表覆盖率在 L3 只有 0.030；B 比全零表高 0.033，该差值未做显著性检验，既不能写成「迁移成功」，也不能断言它一定为零。
- 奖励绝对值上限 1e6（`validateConfig`）：超过即报错退出，避免回合回报溢出成 inf 后仍当作成功结果。
- `QTable` 的非法下标在 Release 下仍容错（读 0 / 忽略写），调试构建（未定义 `NDEBUG`）会触发断言，便于发现状态编码错误。
