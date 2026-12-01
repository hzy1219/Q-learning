# P5 验收报告（scripts/selftest_p5.ps1 生成）

- 时间：2026-12-01 11:13:27
- robot.exe：`D:\Desktop\Q-learning\build\robot.exe`
- robot_ext.exe：`D:\Desktop\Q-learning\build\robot_ext.exe`
- 主实验批次：`results/main`
- 扩展结果：`results/generalization`
- 结论：通过 28 / 失败 0

| # | 结果 | 断言 | 说明 |
|---|---|---|---|
| 1 | ✅ | A1 --print-config 与主实验快照逐字一致 | exit=0 |
| 2 | ✅ | A2 重跑 baseline 的 5 个 seed，CSV 与 results/main 逐字一致 |  |
| 3 | ✅ | A3 robot_ext 的 Q 表与 robot.exe 的 Q 表逐字一致 |  |
| 4 | ✅ | A4 robot_ext 的 20 列 CSV 与主实验逐字一致 |  |
| 5 | ✅ | A5 通用回合循环与 Trainer 逐字一致（--engine=ext，200 回合） |  |
| 6 | ✅ | A6 泛化批次逐单元回归：g1b15c 的 seed1 / seed5 与归档一致 | seed1=0.000000/125.000000 / seed5=1.000000/25.000000 |
| 7 | ✅ | B1 qmap 表头/行数/墙格语义正确（49 行） | r,c,wall,qU,qD,qL,qR,maxQ,argmax |
| 8 | ✅ | B2 episodes 表头/行数正确（2000 回合） | episode,steps,success,truncated,ep_return,epsilon,td_mean |
| 9 | ✅ | B3 eval CSV 表头 21 列且只写一行数据 |  |
| 10 | ✅ | B4 qmap 的 qU/qD 与 Q 表存档逐位一致（跨文件对账） |  |
| 11 | ✅ | B5 汇总口径：step_ratio 仅对成功行取均值、失败占比与漏斗步数单列 | cols=15 |
| 12 | ✅ | C1 严格哈希：跨图加载被拒（exit=1） | exit=1 |
| 13 | ✅ | C2 ShapeOnly：打印 [警告] 且 layout_match=0 |  |
| 14 | ✅ | C3 L0 恒等对照：layout_match=1、成功率 1.000000、BFS=7 |  |
| 15 | ✅ | C4 G1 3 个 7×7 基准 × 三档只改 S（墙逐字符不变） |  |
| 16 | ✅ | C5 G2 三档约束成立（L1 1–2 格 / L2 3–5 格且压旧路径 / L3 ≥8 格） |  |
| 17 | ✅ | C6 G2 三档各 20 张图且 layout_hash 互不相同（有效样本 = 20） |  |
| 18 | ✅ | C7 3 个 15×15 生成基准 × 三档只改 S、墙不动，且可被主 exe 解析 |  |
| 19 | ✅ | C8 传送门：有向 BFS=5、同墙无特殊格 BFS=8，主 exe 拒绝扩展字符（exit=1） | exit=0/0/1 |
| 20 | ✅ | D1 同 seed 重生成：地图与 manifest 逐字一致 |  |
| 21 | ✅ | D2 同参数重复评估：CSV 逐字一致（无隐藏随机源） |  |
| 22 | ✅ | D3 --bfs 输出稳定（BFS 路径可复现） |  |
| 23 | ✅ | D4 选做批次齐全（8 变体 × 5 seed；portal 成功率 1.000、BFS=5；含 3 条轨迹） |  |
| 24 | ✅ | E1 退出码约定：缺 --task=2、未知参数=2、--help=0 | got 2/2/0 |
| 25 | ✅ | E2 全部变体地图可被主 exe 解析（82 张，不含 portal） |  |
| 26 | ✅ | E3 数据隔离：data/maps 下仍只有 4 张原图且全部可用 |  |
| 27 | ✅ | E4 交付物齐全：summary + 6 张图 |  |
| 28 | ✅ | E5 表示 B 的 v2 存档不会被默认 abs 路径误读（exit=1） | exit=1 |
