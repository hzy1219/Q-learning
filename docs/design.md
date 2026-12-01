# 设计决定：表格型 Q-learning 网格机器人

## 1. 环境约定

### 1.1 动作集合与编号（契约 A2）

- `kActionCount = 4`，编号 `0=U, 1=D, 2=L, 3=R`；`dr[4] = {-1,+1,0,0}`、`dc[4] = {0,0,-1,+1}`，全工程只此一份，`neighbor(s,a)` 由它驱动。
- 顺序由存档、CSV 和演示路径共用，改动会使旧数据失效。
- 坐标约定行 `r` 向下增、列 `c` 向右增，原点 `(0,0)` 在左上角；`neighbor()` 返回 `-1` 表示越界或撞墙（两者语义合并，见 §2.1）。

### 1.2 状态编码（契约，Q10）

- 底层一维、呈现二维。`idx = r*cols + c`；反解 `r = idx/cols`、`c = idx%cols`（C++ 正整数 `/` 即整除）。
- Q 表是一段连续内存，`idx` 直接当 `vector` 下标，读写与序列化都是一次线性遍历；本项目不用 Numpy/字典。
- 状态总数 `rows*cols`，墙格占位（§5）。

## 2. 转移语义

### 2.1 撞墙（Q1 / A5）

- 位置不变 + `wall_reward`（负） + 回合不结束；撞墙消耗 1 步并计入 `max_steps`。
- 若撞墙即结束，智能体会通过反复撞墙规避后续扣分（刷分漏洞）；原地继续扣分才能学出避障。
- `wall_reward` 与 `step_reward` 分开配置（baseline 都是 −1，等价于"撞墙只浪费一步"）；数值属可扫描项，见 §3、§4.4。

### 2.2 越界动作与 max（Q3）

- 绝对不参与取 max。只枚举合法动作（`maxOverLegalActions(state)`），非法动作既不存也不读。
- 若非法动作 Q 被初始化成 0 并参与，而正常动作因扣分为负，`max` 会选到 0，智能体会倾向撞墙。
- 绝不往表里写 −∞——`Q ← Q + α[r + γ(−∞) − Q]` 会得到 NaN。屏蔽靠"不枚举"，不靠数值。具体是 `trainer.h` 的 `bestLegalAction()` / `maxLegalQ()` 只遍历 `neighbor(s, a) >= 0` 的动作。`QTable` 本身不提供任何"只按 Q 值取最大"的方法——这类方法看不到合法性，正是上面说的撞墙诱因；取动作的合法性判断只存在于 `trainer.h` 一处。

### 2.3 到达终点（Q2）

- `done = true`，不 bootstrap，`target = r`。
- 终态没有后继可执行动作，`max Q(s',·)` 数学上取 0，公式退化为 `r + γ·0 = r`——这就是"终止态不乘伽马"的代码体现。
- `goal_reward` 数值见 §3。

### 2.4 max_steps 规则（Q4 / A6）

- `stepLimit = min(cfg.max_steps, cfg.max_steps_multiplier * bfsSteps)`；`bfsSteps == -1`（不可达）→ 用 `cfg.max_steps`；`bfsSteps == 0`（起点即终点）→ 立即 `done`。
- 固定 200 在 2×2 图里会让智能体多走 190 多步、多承受负奖励；按 BFS 步数缩放能随地图自适应。"取 min"是规则（写死），倍数 `k` 是参数（baseline 5，可扫）。
- `bfsShortestPath()` 在 `grid.cpp`；`stepLimit` 每回合开始时算一次。

### 2.5 截断 vs 终止（Q5 / B1）

- 步数耗尽 = 「未完成（Truncated）」，与「终止（Terminated）」互斥；截断那一步照常 bootstrap，随后强制结束回合，且既不算成功也不算失败。
- Truncated 只是人为打断，环境本身并未终止，bootstrap 才符合贝尔曼目标；把它当失败会让 Q 被错误压低。两个布尔量 `done` / `truncated` 才能表达这个"第三态"（记录方式见 §8.4）。
- `struct StepResult { int next; double reward; bool done; bool truncated; }`（§7）；`done → target = r`，`truncated → target = r + γ·maxOverLegalActions(next)`。

### 2.6 更新顺序（Q8）

- 用执行动作前查到的 `Q_old`，每步只更新一次：$Q_{new} = Q_{old} + \alpha\,[\text{target} - Q_{old}]$。
- 先改表再算 target 相当于用错误的基准做增量，不会报错，只会使学习变慢或偏离。
- `double qOld = q.at(s, a);` → 算 target → `q.set(s, a, qOld + alpha * (target - qOld));`

## 3. 奖励定稿（A3：语义写死 + 数值可扫）

| 事件             | 键名          | 语义（契约）         | baseline | 选这个数的理由                                                                                 |
| :--------------- | :------------ | :------------------- | :------: | :--------------------------------------------------------------------------------------------- |
| 每走一步         | `step_reward` | 每步必扣             |   `-1`   | 每步负奖励 + 终点 0 时，最优策略 = 步数最少，与 BFS 标尺天然对齐，Q 值随「离终点距离」单调 |
| 到达终点         | `goal_reward` | `done`、不 bootstrap |   `0`    | 已用每步扣分表达"越快越好"；终点再给正奖会让 Q 的量级与"步数"脱钩，报告里不好解释              |
| 撞墙（位置不变） | `wall_reward` | 不结束、消耗 1 步    |   `-1`   | 与 `step_reward` 同值 = "撞墙只浪费一步"；更负的惩罚（如 −5）留给扫描实验，用来治"贴墙自环"    |

- 本表数值需与 config.txt / configs/baseline.txt 逐键一致。
- 若要改 `goal_reward = +10`：必须说明它如何改变"多绕一步"的相对代价（TUTORIAL 练习 3 就是算这个），并同步改配置文件——这属于可扫描项，不是契约。

## 4. 参数定稿

### 4.1 ε 衰减（Q6 / A7）

- 结论（写死的方式）：每回合结束时执行一次 `eps = max(cfg.epsilon_min, eps * cfg.epsilon_decay)`；评估阶段强制 `eps = 0` 且不更新 Q。
- 数值（可扫）：`epsilon = 1.0`（初期完全随机）、`epsilon_min = 0.05`、`epsilon_decay = 0.995`（约 600 回合降到下限）。
- 固定 ε 无法兼顾"前期探索"与"后期稳定"；指数衰减只需一行代码，且衰减率可解释、可扫。

### 4.2 α、γ（Q9）

- `alpha = 0.1`、`gamma = 0.9`。
- 环境完全确定、无噪声，α 不必为了平滑压到极低，但 0.1 比 0.5 更抗"单次坏运气"（一次撞墙不会推翻整段估值）；γ = 0.9 的有效视野约 10 步，与本题几十步量级的地图匹配（大图才需要 0.99，2×2 那种 0.5 就够）。
- 可扫：α ∈ {0.1, 0.3, 0.6, 0.9}、γ ∈ {0.5, 0.9, 0.99}，一次只改一个。

### 4.3 参数落盘（Q12）

- 全部参数放 `config.txt`（`key = value`，由 `src/config.cpp` 自己解析：逐行报错 + 范围校验 + 行尾注释）。不用 JSON/YAML：MinGW 8.1 没有包管理器，引第三方库的成本远大于收益。
- 改参数不用重编译；扫描实验靠"多份配置文件 + `--config`"而不是改代码。
- 新增键必须同步六处（缺一处 = 改了不生效，或报告数字追不回）：`Config` 结构体 → `applyConfigEntry()` 解析分支 → `validateConfig()` 校验 → `showConfig()` 打印 → `config.txt` / `configs/baseline.txt` → 本节 §4.4 表格。
- 唯一的字符串键 `map` 也走同一条链：它在 `applyConfigEntry()` 里单独分支（不进 `isDoubleKey` / `isIntKey`，否则会被当成"未知配置项"），因此路径里不能出现 `#`（行尾注释会先把它截断），也不支持引号包裹。
- 命令行覆盖：`--config` / `--set k=v` / `--seed` / `--out` 复用同一套 `applyConfigEntry()` + `validateConfig()`，因此不存在"文件校验了、命令行没校验"的分叉。

### 4.4 可扫描参数全表

| 键                     |         baseline         | 范围 / 约束                              | 备注                                                         |
| :--------------------- | :----------------------: | :--------------------------------------- | :----------------------------------------------------------- |
| `alpha`                |          `0.1`           | `(0, 1]`，不得为 0                   | 学习率                                                       |
| `gamma`                |          `0.9`           | `[0, 1]`                                 | 折扣因子                                                     |
| `epsilon`              |          `1.0`           | `[0, 1]`                                 | 衰减初值，非固定探索率                                   |
| `epsilon_min`          |          `0.05`          | `[0, 1]` 且 `≤ epsilon`                  | 下限                                                         |
| `epsilon_decay`        |         `0.995`          | `(0, 1]`                                 | 每回合乘数                                                   |
| `train_episodes`       |          `2000`          | 正整数                                   | 训练回合数                                                   |
| `max_steps`            |          `200`           | 正整数                                   | 步数绝对上限                                             |
| `max_steps_multiplier` |           `5`            | 正整数                                   | `min(max_steps, k×BFS)` 的 `k`                               |
| `seed`                 |           `1`            | ≥ 0                                      | 报告用 1..5                                                  |
| `step_reward`          |           `-1`           | 任意实数                                 | 每步惩罚                                                     |
| `goal_reward`          |           `0`            | 任意实数                                 | 终点奖励                                                     |
| `wall_reward`          |           `-1`           | 任意实数                                 | 撞墙惩罚，独立于 `step_reward`                               |
| `map`                  | `data/maps/baseline.txt` | 非空字符串；文件须存在（载入地图时校验） | 环境输入，不是数值超参数；格式见 §6.1，可被 `--map` 覆盖 |

`map` 不参与数值扫描（换图不是"调参"），但进配置是为了让 `--out` 快照能自证"这次跑的是哪张图"；可被 `--map=<路径>` 覆盖（与 `--seed` 同构）。
新的语义需求应该改代码，而不是加开关。

## 5. Q 表数据结构（A1 / A4，契约）

- `std::vector<double> q_(rows * cols * kActionCount, 0.0)`，访问 `q_[s * kActionCount + a]`；墙格占行，不做 `stateId[r][c]` 映射。
- 连续内存 → 存档/加载一次线性遍历；墙格只浪费 `#数量 × 4 × 8 B`，100×100 的极端情况全表也只有约 320 KB。

| 方案                                  | 优点                                  | 缺点                               | 取舍                             |
| :------------------------------------ | :------------------------------------ | :--------------------------------- | :------------------------------- |
| 一维 `vector<double>(rows*cols*4)`    | 连续内存、`q[s*4+a]` 一行、序列化简单 | 墙格浪费空间                       | 采用                         |
| `vector<vector<array<double,4>>>`     | 下标直观                              | 三段内存跳转、序列化双循环         | 不采用：可读性收益抵不上代码翻倍 |
| `unordered_map<int, array<double,4>>` | 稀疏省内存                            | 存取慢、存档要遍历、加载要处理缺键 | 不采用：本题不需要稀疏           |

- 初值 0 即"乐观初始化"（A4）：`step_reward < 0` 使真实 Q 值为负，初值 0 天然偏高，这恰好提供探索动力；随访问被负奖励拉回真实值。不做"未访问强行探索"——ε 衰减 + 随机 tie-break 已足够。
  - 出现贴墙自环（原地反复撞墙才离开）时：先查 `max_steps` 是否过大，再把 `wall_reward` 调得更负。这是可扫描参数的事，不是契约。
- 接口（与 `src/qtable.h` 一致）：`void reset(int rows, int cols, double init = 0.0);`、`double at(int s, int a) const;`、`void set(int s, int a, double v);`。取动作不由本类负责——只看 Q 值取最大的 `bestAction` 会让智能体倾向撞墙（它不知道哪些动作越界），因此本类故意不提供该方法，一律走 `trainer.h` 的 `bestLegalAction`（只枚举合法动作，见 §2.2）。
- 逻辑上这张表是 `rows*cols` 行 × 4 列的二维表，`q_[s*4+a]` 就是行主序一维化的结果，与 `double q[rows*cols][4]` 等价；用一维存只是为了连续内存与一次 `assign`。

## 6. 文件格式

### 6.1 地图文件（A9，契约）

```text
<rows> <cols>
<rows 行，每行恰好 cols 个字符>
```

- 字符集：`#` 墙、`.` 空地、`S` 起点、`G` 终点、`B` 起点与终点同格；只认大写，其余字符报错并指出「第几行第几列」。
- 起终点约束：`S/B` 合计恰好 1 个，`G/B` 合计恰好 1 个；`B` 同时满足两者（§8.5「起点 = 终点」用例的解法，2026-11-15 定稿）。
- 写进配置时的限制：`map = <路径>` 在 `config.txt` 里不能含 `#`（解析器先按 `#` 截断行尾注释），也不要加引号；路径含空格可以（`trim` 只去两端）。
- 约束：`1 ≤ rows, cols`、`rows*cols ≤ 10000`；跳过完全空白行（容忍文件末尾换行），但有效行数必须恰好 `rows`。
- 校验清单（`data/maps/_bad/` 中 10 个文件 + 文件不存在用例）：文件不存在 / 空文件 / 首行不是两个整数 / `rows*cols` 超限 / 行数不符 / 行长度不符 / 非法字符 / 无起点（`S`/`B`）/ 无终点（`G`/`B`）/ 多个起点 / 多个终点。
- 失败行为：报错 + 不覆盖内存中已有的地图 + 菜单继续可用（不崩、不静默当成空地图）。
- 先声明尺寸再读行，能把"行长度不一致"这种最常见的手画错误定位到行列；也让加载前就能拒绝超大文件。

### 6.2 Q 表存档（A8，契约）

```text
#robot-qtable v1
map <rows> <cols> <fnv1a64-hex>
actions 4
# meta alpha=0.1 gamma=0.9 seed=1 episodes=2000    ← 仅追溯，加载不校验
# state action q
0 1 -1.00000000000000000
```

- 加载校验顺序：版本号 → `rows/cols` → `actions == 4` → 地图哈希；任一不符即报错返回，不修改内存中已有的 Q 表。
- 精度：写用 `std::setprecision(17)`（默认 6 位会把 Q 值截断，读写不无损）。
- 哈希：自定义 FNV-1a 64 位，对规范化地图文本求值（`"<rows> <cols>\n"` + 每行 + `"\n"`，统一 LF、去行尾空白）。不用 `std::hash`（跨编译器/跨版本不保证一致）。
- `# meta` 是注释：参数变化不该阻止加载，否则扫描实验无法"热启动"。
- 行数与顺序：数据段固定 `rows*cols*4` 行，按 `s` 从 0 到 `rows*cols-1`、`a` 从 0 到 3 全量写出（含墙格）；加载按同一顺序校验 `s/a` 是否对位，多一行或少一行都报错。`src/storage.cpp` 的 `loadQTable()` 先读到临时表、全部通过才覆盖内存表。

## 7. 模块与接口（B2 / B1，契约）

- 结论（依赖方向，单向）：

```text
config.h  ← 全员只读
grid.h    ← trainer, evaluator, storage
qtable.h  ← trainer, evaluator, storage
trainer.h ← main      evaluator.h ← main      storage.h ← main
main.cpp  → 以上全部（UI 在最上层，底层绝不 include main）
```

- 文件：`src/grid.*`、`src/qtable.*`、`src/trainer.*`、`src/evaluator.*`、`src/storage.*`；菜单与命令行解析留在 `main.cpp`。新增 `.cpp` 时只需更新 `CMakeLists.txt` 的 `add_executable`（共用源文件已收进 `ROBOT_CORE` 变量，不必重复书写）。
- 双击启动：`src/launch.h`（header-only，不单独编译）只在 `argc == 1` 时生效——按 exe 所在位置向上最多三层找到含 `config.txt` 的工程根目录并 `SetCurrentDirectoryA` 切过去（当前目录已是根目录则不动，命令行相对路径语义不变）；`mapgen` / `robot_ext` 无参数时打印用法并 `pauseBeforeExit` 等待回车（仅当 stdin 是控制台，脚本重定向不会卡住）。三个 exe 都静态链接，只依赖 `KERNEL32.dll` / `msvcrt.dll`。
- `Grid` 是只读环境、`QTable` 是纯容器，两者不知道"谁在训练"；`Trainer`/`Evaluator` 单向依赖它们，因此换算法（如 SARSA）只动 `trainer.*`。
- 关键接口：

```cpp
struct StepResult { int next; double reward; bool done; bool truncated; };
int  bfsShortestPath(const Grid& g);   // 不可达返回 -1，起终点相同返回 0
// cfg 只提供三个奖励数值；撞墙 / 终点 / 截断的语义写死在本节 §2。
StepResult Grid::step(int s, int a, const Config& cfg) const;   // a 越界/撞墙 → next == s + wall_reward
int  bestLegalAction(const Grid& g, const QTable& qt, int s, std::mt19937& rng); // §2.2：只枚举合法动作
```

- `done` / `truncated` 互斥；`done || truncated` 才结束回合，bootstrap 规则见 §2.5。

### 7.1 扩展点（主路径不变，只为 `robot_ext` 留钩子）

- 环境接口：`Trainer` 的回合循环以 `step(s,a) -> StepResult` 与 `stateCount()` 为参数（模板或 `std::function`），而不是把 `Grid` 写死。默认实例仍是 `Grid`，主路径行为不变；新玩法（单向门 / 传送 / 滑移）只需换环境。
- 每回合记录独立成文件：`episodes_s<n>.csv`，不往 §8.4 的 20 列契约里加列。格式是 7 列 `episode,steps,success,truncated,ep_return,epsilon,td_mean`，主程序菜单 9/10 与 `robot_ext.exe --episodes` 共用同一份定义（`storage.h` 的 `saveEpisodesCsv` / `loadEpisodesCsv`），两边产物可互相读取；加载时校验表头逐字匹配、7 列、回合号从 1 连续、`success`/`truncated` 只接受 0/1。
- 加载模式枚举：`LoadMode { StrictHash, ShapeOnly }`；主路径固定 `StrictHash`，`ShapeOnly` 只允许 `robot_ext` 使用，且必须打警告、把 `init_q` 来源写进 `--out` 快照。
- 不加开关：以上钩子都不产生新的配置键（§4.4 的禁令不破），扩展参数只属于 ext 目标自己的配置。

## 8. 可复现与评估

### 8.1 随机数（B3）

- `std::mt19937` 两个实例——`trainRng(cfg.seed)`、`evalRng(cfg.seed * 2u + 1u)`。训练用 trainRng（ε 掷骰、ε-greedy、tie-break），评估全用 evalRng。
- 同 seed 重训可复现，且"评估不扰动训练序列"——共用一个实例就会让"评估次数"变成影响训练结果的隐性变量。
- 禁用 `rand()` / `srand()`：全局状态、质量差、无法多实例分离。

### 8.2 贪心平局（Q7）

- 随机 tie-break——先收集所有 `|q − qmax| < 1e-12` 的动作，再 `uniform_int_distribution` 均匀选一个。
- 固定选第一个会让智能体长期偏袒某方向（如永远先向上），错过某些路径；随机化让探索更均匀，固定 seed 后仍可复现。
- 浮点相等用容差 `1e-12`，不用 `==`；评估同样固定 seed，否则成功率每次都在抖。

### 8.3 评估协议（B4）

- `eps = 0`、不更新 Q、每 seed 评估 100 回合（用 `evalRng`，故评估序列可复现）。
- 两个口径都进 CSV：`avg_steps_on_success`（只算成功回合）与 `avg_steps_all`（含截断回合，按实际步数）。报告主表用前者，并注明口径——两个数差很多。
- 标尺：`bfs_steps` 来自 `bfsShortestPath()`（不可达记 `-1`），与"学到的贪心步数"对比。

### 8.4 CSV 列（B5）

```text
seed,map_id,episodes,alpha,gamma,epsilon,epsilon_min,epsilon_decay,max_steps,max_steps_multiplier,
step_reward,goal_reward,wall_reward,train_success_rate,eval_success_rate,
avg_steps_on_success,avg_steps_all,truncated_count,bfs_steps,path
```

- 参数列内嵌：任何一张表都能自证是哪组参数跑的。
- `map_id` = 地图文件名去扩展名（不含路径、不含 `.txt`）；完整路径只进 `--out` 快照与批次目录的 `maps.txt` 清单。不要把地图路径也叫 `path`——`path` 已是动作序列，两名相撞必然写错。
- 截断回合单独 `truncated_count`：不混进成功率，也不丢弃。
- `path` 用 `;` 分隔（`U;R;R;D`），不用逗号，避免 CSV 列错位；坐标形式同理。
- 20 列、顺序即契约：主实验 / 参数扫描 / 地图扫描共用这一份表头。压测若要记时间与内存（ms、KB），另写独立 CSV，不往主契约里塞列。
- 文件名与位置：每个 run 一份 `result_s<seed>.csv`，与 `config_s<seed>.txt` 同目录（`--batch` 时由 `--out` 派生；也可 `--csv=<路径>` 显式指定）。`scripts/sweep.ps1` 的批次目录因此是「快照 + 结果 + stdout」三件套，路径即身份。

### 8.5 边界地图（B6）

- 起点 = 终点：地图用 `B` 表示（§6.1）；载入后立即 `done`，0 步、计为成功；`bfsSteps = 0`；训练/评估都不许死循环。
- 终点被围死：`bfsSteps = -1`；训练照常跑满 `stepLimit`（全是截断回合），成功率恒为 0；程序不崩、不刷屏、不无限循环。
- 两条都要进 `data/maps/` 用例与报告的功能测试表（CSV 中 `bfs_steps = -1`）。

### 8.6 主实验：跨地图稳定性（多地图 × 5 seed）

- 主实验 = 多地图 × 5 个 seed × baseline 参数。每张地图各自从零训练 + 评估，超参数完全冻结，回答的问题是：同一套参数换一个环境，还能不能稳定跑出接近 BFS 的结果。
- 不是泛化 / 过拟合检验：训练与评估使用同一张地图，不做"在 A 图训练、B 图零样本评估"。后者受两重限制：`idx = r*cols + c`（§1.2）使尺寸一变索引全错，存档加载又先校验地图哈希（§6.2）——归扩展实验（`docs/extension.md` §3），不进主实验。
- 与扩展的分界：跨图零样本评估 / 热启动（同一张 Q 表换地图）属于扩展实验；主实验只有"每图各自从零训练"这一种口径。两者结果不得放同一张表。
- 一次运行只处理一张图：`map` 进配置、`--map` 可覆盖，多图由 `scripts/sweep.ps1` 的外层循环产生（配置 × 地图 × seed）。程序内不做地图列表遍历，实验编排留在脚本层以维持「一次只改一个变量」。
  - `--map` 传相对路径：Windows 的 `main(argv)` 是 ANSI 编码，中文绝对路径（含中文目录名的绝对路径）写进快照会成乱码；脚本因此传 `-MapDir` 下的相对路径，并以工程根目录为 cwd。
- 地图集按结构分，不按尺寸分（`data/maps/`，不递归取 `*.txt`）：

| 文件                    | 规模 | 想暴露什么                                                         |
| :---------------------- | :--- | :----------------------------------------------------------------- |
| `baseline.txt`          | 7×7  | 主实验主图：拐弯 + 窄道，BFS 7 步                                  |
| `corridor.txt`          | 3×11 | 唯一解长走廊：γ 视野不足会明显掉分                                 |
| `dead_ends.txt`         | 7×7  | 死胡同支路：局部最优 / 贴墙自环                                    |
| `open_field.txt`        | 5×5  | 多条最优路：检验随机 tie-break 是否均匀（§8.2）                    |
| `_edge/unreachable.txt` | 7×7  | `bfs_steps = -1`：只验"不崩、不循环、成功率恒 0"，单列不进均值 |

- 指标（禁止跨图比较原始步数）：

| 指标     | 定义                                            | 读法                                 |
| :------- | :---------------------------------------------- | :----------------------------------- |
| 一致性   | 每图 5 seed 的 `eval_success_rate` 均值         | 是否都在 0.95 以上                   |
| 最优性   | `step_ratio = avg_steps_on_success / bfs_steps` | `≥ 1`，越接近 1 越接近最优；跨图可比。只对 `bfs_steps > 0` 且该 seed 成功率 > 0 的计算：成功率 0 时 `avg_steps_on_success` 也是 0，直接相除会把「没学会」伪装成「比最优还短」 |
| 退化诊断 | `truncated_count`、收敛所需回合数               | 哪类结构上开始掉                     |

- 地图与参数冻结后先跑完再分析；发现某图退化不回改 baseline 重跑主表，退化本身作为 E3 要求的案例分析素材。
- 产物：`results/<批次>/<用例>/<map_id>/config_s<n>.txt` + `maps.txt` 清单；CSV 每行带 `map_id`（§8.4），主表与附加表都能唯一定位到"哪张图、哪个 seed、哪组参数"。
- 已定稿：§8.5 要求"起点 = 终点"用例，但 §6.1 原字符集里 `S` 与 `G` 是两个字符、一格只能放一个——现新增 `B`（起点与终点同格）解决；用例 `data/maps/_edge/start_is_goal.txt`，`bfs_steps = 0`。字符集与校验清单已同步见 §6.1。

## 9. 定稿决策索引

| 编号    | 决定（一句话）                                                  | 所在小节   |
| :------ | :-------------------------------------------------------------- | :--------- |
| A2      | `0=U, 1=D, 2=L, 3=R`，唯一一份 `dr/dc`                          | §1.1       |
| —       | `idx = r*cols + c`，反解用整除/取模                             | §1.2       |
| A5      | 撞墙：位置不变 + 负奖励 + 不结束，消耗 1 步                     | §2.1       |
| Q3      | 取 max 只枚举合法动作（`trainer.h::bestLegalAction`），绝不写 −∞ | §2.2       |
| Q2      | 到终点 `done`、不 bootstrap、`target = r`                       | §2.3       |
| A6      | `min(max_steps, k×BFS)`；规则写死，`k` 可扫                     | §2.4       |
| B1 / Q5 | `StepResult{next, reward, done, truncated}`；`Grid::step(s, a, cfg)`；截断照常 bootstrap | §2.5、§7   |
| Q8      | 用执行前的 `Q_old`，每步只更新一次                              | §2.6       |
| A3      | 奖励语义写死，数值 −1 / 0 / −1                                  | §3         |
| A7      | ε 每回合 `max(min, ε·decay)`；评估 ε=0；α=0.1、γ=0.9            | §4.1、§4.2 |
| Q12     | 参数全进 `config.txt`；新增键同步六处                           | §4.3       |
| A1      | `vector<double>(rows*cols*4)`，墙格占行                         | §5         |
| A4      | 初值 0 即乐观探索，不做"未访问强行探索"                         | §5         |
| A9      | `rows cols` + rows 行，只认大写（含 `B`），11 条校验            | §6.1       |
| A8      | 版本号 + 地图哈希 + `setprecision(17)`                          | §6.2       |
| B2      | `Grid`/`QTable` ← `Trainer`/`Evaluator`/`Storage` ← `main`      | §7         |
| B3      | 双 `mt19937`，评估用 `seed*2+1`                                 | §8.1       |
| Q7      | 随机 tie-break，容差 `1e-12`                                    | §8.2       |
| B4      | ε=0、100 回合、两个统计口径                                     | §8.3       |
| B5      | 20 列（含 `map_id` 与参数列），`path` 用 `;`；每 run 一份 `result_s<n>.csv` | §8.4       |
| B6      | 起终同点立即 `done`；不可达成功率恒 0                           | §8.5       |
| C1      | `map` 是环境输入键（非超参数）；一次运行只处理一张图            | §4.3、§4.4 |
| C2      | 主实验＝多地图 × 5 seed，每图独立训练；跨图只比 `step_ratio`    | §8.6       |
| C3      | 地图按"结构"而非尺寸选取；`_edge/` 边界用例单列不进均值         | §8.6       |
| C4      | 扩展只走钩子：环境接口 / 独立日志 / `ShapeOnly` 仅 ext 可用     | §7.1       |

状态是一维连续内存下标；Q 表一维、墙格占行、只对合法动作取 max；撞墙不结束、终点不 bootstrap、步数耗尽算截断（第三态）。

12 个可扫描数值键 + 1 个环境输入 `map` → §4.4；主实验的跨地图维度 → §8.6；扩展点钩子 → §7.1；扩展实验设计 → `docs/extension.md`。
