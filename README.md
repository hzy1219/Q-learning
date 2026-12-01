# 网格机器人 Q-learning

高级语言程序设计综合实验大作业（选题 15）。

程序在带静态障碍的网格里训练一个机器人从 `S` 走到 `G`。算法是自行实现的表格型 Q-learning，用 BFS 最短路作为标尺，判断学到的路线是否最短。参数、地图、Q 表和结果都存在文件里，可以存盘后重新加载。

## 功能

- 从文件载入地图，按 ASCII 打印，载入时校验行列数、非法字符、起终点数量等 11 项；非法地图报错，且不影响内存里已有的地图。
- BFS 求最短路，不可达返回 -1，起终点同格返回 0。
- ε-greedy 训练，每回合打印步数、是否成功、累计回报；ε 按回合衰减到下限。
- 训练结束后关闭探索，用 100 回合评估，统计成功率、成功回合平均步数、截断数，并与 BFS 步数比较。
- Q 表存为文本，加载时校验版本号、尺寸、动作数和地图布局哈希，不匹配就拒绝。
- 每次运行把生效参数写成快照，把评估结果写成 20 列 CSV；改参数不需要重新编译。
- 控制台菜单 12 项（编号 0–11）：载入/显示地图、训练、贪心演示、保存/加载 Q 表、统计、选择地图路径、修改参数、保存/加载训练记录、清除当前训练记录、退出。非数字、越界、EOF 输入都不会崩溃或死循环；未训练时保存 Q 表会被拒绝。
- 扩展实验：把同一张 Q 表放到改过的地图上，观察换起点、改墙之后何时失效；另有势函数塑形、单向门/传送门、状态表示 B、SARSA 四组对照。

三个构建目标：

| 目标        | 用途                               |
| :---------- | :--------------------------------- |
| `robot`     | 主程序，菜单与训练/评估/存档       |
| `mapgen`    | 受控随机地图生成器，只产出地图文件 |
| `robot_ext` | 扩展实验入口，与主程序共用核心实现 |

## 关键数据结构：Q 表是二维表

Q 表逻辑上是一张二维表——`rows × cols` 个状态各占一行，每行 4 列对应上/下/左/右四个动作，即 `double q[rows*cols][4]`。物理上用一维 `std::vector<double>` 存（`src/qtable.cpp` 的 `q_.assign(rows*cols*kActionCount, init)`），按 `q_[state * 4 + action]` 寻址。

这与二维数组完全等价（`state * 4 + action` 就是一维化后的行主序下标，`reset()` 整体重置等于二维的逐元素清零），但避免了 `vector<vector<double>>` 的二次指针解引用与每行一次分配，缓存更友好、`assign` 一次分配完成。同样的表示也用在网格本身（`Grid::cells_` 是 `vector<char>`，按 `row * cols + col` 寻址）。

`QTable` 的公开接口只暴露 `at(state, action)` / `set(state, action, value)`，调用方不需要知道底层是一维还是二维；取动作一律走 `trainer.h` 的 `bestLegalAction()`（只枚举合法动作），`QTable` 故意不提供只按 Q 值取最大、会倾向撞墙的 `bestAction()`。

## 编译

开发环境：MinGW-W64 g++ 8.1.0、CMake 4.4.4、Ninja 1.13.2。语言标准统一为 C++11（源码只用到 C++11 特性，不依赖 C++14/17；`CMakeLists.txt` 固定 `CMAKE_CXX_STANDARD 11`）。这套工具链的 libstdc++ 没有 `<filesystem>`，所以文件读写只用 `<fstream>`，目录交给脚本或 Win32 API。

在工程根目录执行：

```bat
build.bat
```

构建只走一条路径：`CMake + Ninja + MinGW-w64 g++`，三者从 `PATH` 取（本机已装好，见上）。脚本不做编译器探测、不做生成器回退、也不再单独维护一份 `.cpp` 清单——源文件列表只在 `CMakeLists.txt` 里出现一次。

等价的手工命令：

```powershell
cmake -S . -B build -G Ninja
cmake --build build
```

也可以用 `mingw32-make`（`Makefile` 内部调用 `build.bat`）。编译默认开启 `-Wall -Wextra -Wpedantic`，但默认不把警告当错误；本机验收仍按零警告执行，需要严格模式时先 `set ROBOT_WERROR=1` 再跑 `build.bat`，或配置时加 `-DROBOT_WERROR=ON`。

三个目标共用 `src/config.cpp`、`src/grid.cpp`、`src/qtable.cpp`、`src/trainer.cpp`、`src/evaluator.cpp`、`src/storage.cpp`（`CMakeLists.txt` 里的 `ROBOT_CORE` 变量），`mapgen` 只用其中的 `grid.cpp`。静态链接（`-static -static-libgcc -static-libstdc++`）保留在 `CMakeLists.txt`，产物不依赖 MinGW 的运行时 DLL。

`build.bat`、`run.bat` 存为纯 ASCII + CRLF；批处理里的中文菜单放在 `menu.txt`，由 `run.bat` 用 `type` 打印，避免 `cmd` 按 GBK 误读。`scripts/*.ps1` 存为 UTF-8 with BOM。

程序按相对路径读 `config.txt` 和 `data/maps/`，命令行运行时要在工程根目录执行。双击 `build\robot.exe` 也可以：不带参数启动时它会按 exe 所在位置切回工程根目录。三个 exe 静态链接运行库，拷到别的 Windows 机器上不缺 MinGW DLL 或 VC++ 运行库。

## 双击运行（Windows）

双击工程根目录的 `run.bat` 打开演示菜单，带参数时则直接转发给 `robot.exe`（例如 `run.bat --bfs`）。菜单项：

| 选项 | 内容                                                      |
| :--- | :-------------------------------------------------------- |
| 1    | 启动 `robot.exe`                                          |
| 2    | 生成 5 张演示地图                                         |
| 3    | 在 baseline 图上训练一次并保存 Q 表                       |
| 4    | 用该 Q 表评估同一张图                                     |
| 5    | 生成 3 张变体图，跨布局评估                               |
| 6    | 扩展实验巡览：G1 换起点 / G2 改墙 / 传送门 / 塑形 / SARSA |
| 7    | 打开演示数据文件夹                                        |
| 8    | 用记事本打开 `results\README.md`                          |
| 0    | 退出                                                      |

菜单 2–6 的产物写在 `demo_data\`（已加入 `.gitignore`）。若该目录不可写，会改用 `%TEMP%\qlearning-demo\` 并打印提示。

也可以直接双击 `build\robot.exe`（不带参数时切回工程根目录后进入菜单，选 0 退出时会等待回车再关闭窗口）。`mapgen.exe` 和 `robot_ext.exe` 是命令行工具，不带参数时打印用法并等待回车，真正跑任务要带参数（如 `mapgen.exe --tag=default`、`robot_ext.exe --task=bfs`）。等待只在真控制台里发生（`launch::pauseBeforeExit` 检测 stdin 是否为控制台），stdin 被重定向时直接返回，不会把脚本或管道卡住。

程序统一用 `launch::useUtf8Console()` 把控制台输入输出切到 UTF-8，中文菜单在 `cmd` 与 PowerShell 里都不会乱码。

本机编译的 exe 未做代码签名，首次运行可能弹出 SmartScreen 提示，点「更多信息」→「仍要运行」即可；或在 PowerShell 里执行 `Unblock-File build\robot.exe, build\mapgen.exe, build\robot_ext.exe`。

程序只读写本地的 `config.txt`、`data/`、Q 表与结果文件，不联网。

## 运行

```bat
build\robot.exe
build\robot.exe --print-config
build\robot.exe --map=data\maps\baseline.txt --bfs
build\robot.exe --map=data\maps\baseline.txt --train --seed=1
build\robot.exe --map=data\maps\baseline.txt --batch --seed=1 --out=results\main\config_s1.txt
build\robot.exe --map=data\maps\baseline.txt --train --save-q=q_table.txt
build\robot.exe --map=data\maps\baseline.txt --demo --load-q=q_table.txt
```

`--out` 和 `--csv` 的上级目录需要事先存在，程序不会自动建目录。

命令行选项：

| 选项                              | 作用                                                 |
| :-------------------------------- | :--------------------------------------------------- |
| `--config=<路径>`                 | 指定配置文件，默认 `config.txt`                      |
| `--map=<路径>`                    | 覆盖地图，路径中不能含 `#`                           |
| `--set <键>=<值>`                 | 覆盖单个参数，可重复                                 |
| `--seed=<非负整数>`               | 覆盖随机种子，最后生效                               |
| `--out=<路径>`                    | 写出本次生效的完整参数快照，可被 `--config` 原样读回 |
| `--print-config`                  | 打印生效参数后退出                                   |
| `--bfs`                           | 打印地图与 BFS 最短路后退出                          |
| `--episode=<N>`                   | 跑 N 个随机回合（ε=1、不学习），逐步打印             |
| `--train` / `--demo`              | 训练 / 用 Q 表贪心走一回合                           |
| `--csv` / `--save-q` / `--load-q` | 评估结果 CSV / 保存 / 加载 Q 表                      |
| `--batch`                         | 训练 + 评估 + 写 CSV 后退出，供批量脚本调用          |
| `-h`, `--help`                    | 帮助                                                 |

退出码：`0` 成功，`1` 运行期失败，`2` 参数错误。批量脚本据此区分，单个错例不会中断整批。

## 文件格式

地图是纯文本，首行 `rows cols`，之后 `rows` 行、每行恰好 `cols` 个字符：

```text
7 7
#######
#S....#
#.###.#
#.#...#
#.#.#.#
#...G.#
#######
```

`#` 墙、`.` 空地、`S` 起点、`G` 终点、`B` 起点与终点同格，只认大写。

配置是 `key = value`，允许 `#` 开头的整行注释和行尾注释：

```text
map = data/maps/baseline.txt
alpha = 0.1
gamma = 0.9
epsilon = 1.0
epsilon_min = 0.05
epsilon_decay = 0.995
train_episodes = 2000
max_steps = 200
max_steps_multiplier = 5
seed = 1
step_reward = -1
goal_reward = 0
wall_reward = -1
```

数值项都有范围校验，跨键约束（如 `epsilon_min <= epsilon`）在全部键读完后统一检查。`map` 是环境输入，不是可扫描的超参数。撞墙位置不变且回合不结束、到达终点不再计算后续价值、取 max 只枚举合法动作，这些语义写在代码里，没有配置开关。重复出现的键会打印行号警告（后值覆盖前值），未知键在配置文件里只警告并忽略、在 `--set` 里则报错退出（`--set` 拼错键名会污染整批实验，不能静默）。

### 结果 CSV（20 列）

每个 seed 一份，由 `--batch` / `--csv` 写出。下面逐列释义：

| 列                     | 类型   | 含义                                                                     | 取值域                |
| :--------------------- | :----- | :----------------------------------------------------------------------- | :-------------------- |
| `seed`                 | 整数   | 本次训练的随机种子（命令行 `--seed` 最后生效）                           | ≥ 0                   |
| `map_id`               | 字符串 | 地图标识，取地图文件名去掉 `.txt`（`mapIdFromPath`）                     | 如 `baseline`         |
| `episodes`             | 整数   | 训练回合数 = `train_episodes`；`train_success_rate` 的分母就是它         | > 0                   |
| `alpha`                | 实数   | 学习率                                                                   | (0, 1]                |
| `gamma`                | 实数   | 折扣因子                                                                 | [0, 1]                |
| `epsilon`              | 实数   | 初始探索率                                                               | [0, 1]                |
| `epsilon_min`          | 实数   | 探索率下限                                                               | [0, 1] 且 ≤ `epsilon` |
| `epsilon_decay`        | 实数   | 每回合衰减乘数                                                           | (0, 1]                |
| `max_steps`            | 整数   | 单回合步数硬上限                                                         | > 0                   |
| `max_steps_multiplier` | 整数   | 步数上限 = `min(max_steps, multiplier × BFS)`                            | ≥ 1                   |
| `step_reward`          | 实数   | 普通移动的即时奖励                                                       | 任意实数              |
| `goal_reward`          | 实数   | 到达终点的即时奖励                                                       | 任意实数              |
| `wall_reward`          | 实数   | 撞墙的即时奖励                                                           | 任意实数              |
| `train_success_rate`   | 实数   | 训练阶段成功回合数 ÷ `episodes`                                          | [0, 1]                |
| `eval_success_rate`    | 实数   | 评估阶段（ε=0、100 回合、Q 冻结）成功回合数 ÷ 100                        | [0, 1]                |
| `avg_steps_on_success` | 实数   | 评估阶段只对成功回合取平均步数；无成功回合时为 0                         | ≥ 0                   |
| `avg_steps_all`        | 实数   | 评估阶段含截断回合的平均步数（截断回合按上限计入）                       | ≥ 0                   |
| `truncated_count`      | 整数   | 评估阶段（100 回合）中步数耗尽仍未到达终点的回合数，不是训练阶段的截断数 | 0–100                 |
| `bfs_steps`            | 整数   | 该地图的 BFS 最短路步数，作为步数标尺                                    | ≥ 0；不可达为 −1      |
| `path`                 | 字符串 | 评估中第一个成功回合的动作序列，`;` 分隔，字母为 `U/D/L/R`               | 空或动作串            |

`avg_steps_on_success` 与 `avg_steps_all` 的差别只在有截断回合时显现：全成功时两列相等（`baseline` 都是 7）。`bfs_steps` 为 −1（不可达）或 0（起终点同格）的边界图不进主表均值——前者没有标尺可比，后者 `step_ratio` 会除零。

### 逐回合训练记录（7 列）

由主程序菜单 9「保存训练记录」或 `robot_ext.exe --episodes=<路径>` 写出，两边格式完全相同、可以互相读取（`storage.cpp` 的 `saveEpisodesCsv` 与 `ext_main.cpp` 的 `writeExtEpisodesCsv` 共用同一份定义）。加载时校验表头逐字匹配、7 列、回合号从 1 连续、`success`/`truncated` 只能是 0/1。

| 列          | 类型 | 含义                                                             | 取值域   |
| :---------- | :--- | :--------------------------------------------------------------- | :------- |
| `episode`   | 整数 | 回合号，从 1 连续递增                                            | ≥ 1      |
| `steps`     | 整数 | 该回合实际走了多少步（撞墙也算一步）                             | ≥ 0      |
| `success`   | 0/1  | 该回合是否到达终点                                               | 0 或 1   |
| `truncated` | 0/1  | 该回合是否因步数耗尽被截断（与 `success` 互斥）                  | 0 或 1   |
| `ep_return` | 实数 | 该回合累计回报（6 位小数）                                       | 任意实数 |
| `epsilon`   | 实数 | 该回合实际使用的探索率（衰减前）                                 | [0, 1]   |
| `td_mean`   | 实数 | 该回合所有 Q 更新项的 \|TD 误差\| 均值；撞墙且状态未变的步不计入 | ≥ 0      |

末行的 `epsilon` 与训练汇总里的「末 eps」是同一个数（`TrainStats::finalEpsilon` 取自最后一回合实际用的 ε，不是衰减后的下一个值）。

### 来源 sidecar（`xxx.meta.txt`）

7 列主体格式不含地图与参数，因此主程序在保存训练记录时另写一个同名旁文件 `<csv>.meta.txt`，记录这批记录的来源：地图路径与布局哈希、seed、ε 及其下限/衰减、α、γ、回合数、步数上限、三项奖励。旁文件里同时写入 CSV 的 SHA-256，加载时用当前 CSV 重算一遍哈希再比对：

- 哈希一致且 `source = known`：恢复归属，直接显示训练条件；
- 哈希不一致（同名 CSV 被别的运行覆盖过）：判为错配，明确报「该旁文件属于别的记录，不可信」，来源记为未知；
- `source = unknown`：来源未知，不显示任何历史数字。

保存未知来源的记录时，旁文件会被原子改写为 `source = unknown`，不会残留上一份看起来有效的出处。换图或清除记录后，菜单 9 会重写旁文件，菜单 11 可清空内存中的记录（已落盘文件不受影响）。

Q 表的来源写在存档首部的 `# meta` 行里，格式为 `source=known|unknown` 加逐项 `key=value`，解析时每项独立校验（数值必须整串可解析且有限，`map_hash` 必须恰为 16 位十六进制），无法解析的字段记为「未记录」，不会被 `Config` 的默认值顶替；缺 `source=unknown` 的旧存档仍按未知处理。

### Q 表转储 qmap（9 列）

`robot_ext.exe --qmap=<路径>` 写出，每格一行，用于画 Q 值热力图与 argmax 箭头图：

| 列                     | 类型 | 含义                                                             |
| :--------------------- | :--- | :--------------------------------------------------------------- |
| `r`, `c`               | 整数 | 行、列坐标（0 起）                                               |
| `wall`                 | 0/1  | 该格是否为墙                                                     |
| `qU`, `qD`, `qL`, `qR` | 实数 | 上/下/左/右四个动作的 Q 值（17 位精度，墙格为占位的 0）          |
| `maxQ`                 | 实数 | 四个合法动作中的最大 Q 值（墙格或四邻全越界时为 0）              |
| `argmax`               | 整数 | 取到 `maxQ` 的动作编号（0=上 1=下 2=左 3=右）；无合法动作时为 −1 |

### 地图清单 manifest（两套 8 列）

两套表头不同，别混用：

- `mapgen.exe` 产出的随机图清单：`map_id,rows,cols,density,bfs_steps,detour_ratio,sg_manhattan,layout_hash`。`density` 是实际墙密度（墙数 ÷ 内部格数，与请求的 ρ 可能略有出入）；`detour_ratio = bfs_steps ÷ sg_manhattan`（起终点曼哈顿距离为 0 时记 1.0）；`sg_manhattan` 是起终点的曼哈顿距离。
- `robot_ext.exe --task=perturb` 产出的受控变体清单：`map_id,level,rows,cols,changed_cells,changed_on_path,bfs_steps,layout_hash`。`changed_cells` 是与基准图相比改动了几格；`changed_on_path` 是其中几格落在基准图的最短路上（G2 的「堵旧路径」就靠这个量化）。

两套都有 `layout_hash`（FNV-1a 64 位、16 位十六进制），Q 表存档靠它判断「这张表是不是为这张图训的」。

Q 表存档首行是 `#robot-qtable v1`，第二行记录尺寸与 FNV-1a 布局哈希，之后每状态每动作一行，数值用 17 位精度写出以保证往返无损。加载时依次校验版本号、尺寸、布局哈希、动作数和数据行数/序号，任一项不符就拒绝（`--allow-layout-mismatch` 可放宽到只比形状，并在输出里标 `layout_match=0`）。

## 目录

```text
README.md            本文件
CMakeLists.txt       构建定义，三个目标
build.bat / Makefile 编译入口
config.txt           默认参数
configs/             参数扫描用例，每份只改一个键
src/                 核心源码；src/ext/ 是扩展实验
data/maps/           主实验地图、_edge/ 边界图、_bad/ 非法用例、ext/ 变体地图
scripts/             批量实验、自测与出图脚本
docs/                设计说明、扩展实验设计、复现记录
results/             训练与评估数据（分类见 results/README.md）
figures/             实验图（分类同 results/）
```

`build/`、`*.exe`、IDE 与 Obsidian 配置、临时文件都不在提交范围内。

## 实验数据

`results/` 下的正式批次按用途命名，`results/archive/` 与 `figures/archive/` 保存早期批次供追溯，早期批次的数字不作为结论依据。具体索引见 `results/README.md`。

## 复现

```powershell
build.bat

powershell -ExecutionPolicy Bypass -File scripts\selftest_p1.ps1
powershell -ExecutionPolicy Bypass -File scripts\selftest_p2.ps1
powershell -ExecutionPolicy Bypass -File scripts\selftest_p3.ps1
powershell -ExecutionPolicy Bypass -File scripts\selftest_p4.ps1
powershell -ExecutionPolicy Bypass -File scripts\selftest_p5.ps1
```

主实验批次与汇总：

```powershell
powershell -ExecutionPolicy Bypass -File scripts\sweep.ps1 -Config .\configs\baseline.txt -MapDir .\data\maps -Seeds 1,2,3,4,5 -Tag main
powershell -ExecutionPolicy Bypass -File scripts\summarize.ps1 -BatchDir <上一步输出的批次目录>
```

扩展实验与出图（出图脚本需要 Python 3 与 matplotlib，每张图输出 pdf 矢量版 + png 600 dpi 版）：

```powershell
powershell -ExecutionPolicy Bypass -File scripts\ext_run.ps1
powershell -ExecutionPolicy Bypass -File scripts\ext_run_optional.ps1
python -X utf8 scripts\ext_plots.py --dir <批次目录>
python -X utf8 scripts\ext_plots_optional.py --dir <批次目录>
```

环境、编译器版本与逐阶段的期望输出记在 `docs/reproduce.md`；P5 验收报告由 `selftest_p5.ps1` 运行时写入 `docs/selftest-p5-report.md`。

## 参考资料与工具说明

### 算法与方法

本项目的算法均为自行实现（未使用任何强化学习库），思路来自以下公开资料：

1. Sutton, R. S., & Barto, A. G. (2018). _Reinforcement Learning: An Introduction_ (2nd ed.). MIT Press. — 第 6 章 "Temporal-Difference Learning" 给出 TD(0) 与 Q-learning 的标准更新式 `Q(s,a) ← Q(s,a) + α[r + γ·max Q(s',·) − Q(s,a)]`，本项目的 `runEpisodeCore`（`src/trainer.cpp`）逐项对应该式；同章 SARSA 的 on-policy 更新用于扩展实验的对照。
2. Watkins, C. J. C. H., & Dayan, P. (1992). Q-learning. _Machine Learning_, 8(3–4), 279–292. — Q-learning 在有限 MDP 上以概率 1 收敛的条件（每个状态-动作对被无限次访问、学习率满足 Robbins-Monro 条件）；本项目用「ε 衰减到下限 + 2000 回合」近似这一条件，并在 `docs/extension.md` §10.5 说明未完全收敛的边界。
3. Sutton, R. S. (1988). Learning to predict by the methods of temporal differences. _Machine Learning_, 3(1), 9–44. — TD 误差的定义，对应逐回合 CSV 的 `td_mean` 列。
4. Ng, A. Y., Harada, D., & Russell, S. (1999). Policy invariance under reward transformations: Theory and application to reward shaping. _ICML 1999_, 278–287. — 势函数塑形（potential-based shaping）不改变最优策略的证明；扩展实验的塑形组据此选用「负曼哈顿距离势」，并验证塑形项在回合结束时归零。
5. Russell, S., & Norvig, P. (2021). _Artificial Intelligence: A Modern Approach_ (4th ed.). Pearson. — 第 3 章广度优先搜索，对应 `bfsShortestPath` 与「最短路标尺」的用法。

### 工具

| 工具                | 版本                | 用途                                                       |
| :------------------ | :------------------ | :--------------------------------------------------------- |
| MinGW-W64 g++       | 8.1.0               | 主编译器，`-std=c++11 -Wall -Wextra -Wpedantic`            |
| CMake               | 4.4.4               | 构建定义（`CMakeLists.txt`，三个目标）                     |
| Ninja               | 1.13.2              | CMake 的生成器                                             |
| PowerShell          | 5.1（Windows 自带） | `scripts/*.ps1`：批量实验、自测、汇总                      |
| Python + matplotlib | 3.11 / 3.x          | `scripts/*.py`：出图（Q 值热力图、成功率曲线、路径叠加图） |
| Git                 | —                   | 版本管理                                                   |

FNV-1a 哈希：Q 表存档与地图清单里的 `layout_hash` 用 Fowler–Noll–Vo 1a（64 位）对地图的字符布局做哈希，实现见 `src/grid.cpp` 的 `fnv1a64`。算法规范见 Noll, L. C. (2012). _FNV Hash_（http://www.isthe.com/chongo/tech/comp/fnv/ ），本项目用 offset basis `14695981039346656037`、prime `1099511628211`、按字节异或后相乘。

AI 辅助说明：代码、文档与实验脚本在编写过程中使用了 AI 编程助手（DeepSeek）做代码审查、文档校对与自测脚本补全；所有算法实现、实验数据与结论均由本人在本机运行验证，`docs/reproduce.md` 记录了完整复现步骤，`scripts/selftest_p1..p6.ps1` 可独立复跑全部 142 条断言。
