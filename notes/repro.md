# 2026-12-01 报告补充实验

工作目录为工程根目录，原始地图只读，变体另存到 `results/report-review-20261201/maps/`。

## 环境与运行

本次以已有 CMake 配置重新编译三个目标，MinGW-W64 GCC 8.1.0、C++11、Release，未出现编译警告。
实验脚本使用 `C:\Users\LENOVO\dsh-venv\Scripts\python.exe`，只使用标准库。

```powershell
& 'D:\CMake\bin\cmake.exe' --build build
& 'C:\Users\LENOVO\dsh-venv\Scripts\python.exe' -X utf8 scripts/report_review_experiments.py
```

输入地图、源码、配置及可执行文件的 SHA256 和全部子命令记录在 `results/report-review-20261201/run_meta.json`。
固定种子为 1–5；每次从零训练 2000 回合，评估种子为训练种子的两倍加一，关闭探索，冻结 Q，评估 100 回合。
其余参数来自 `config.txt`。塑形系数为 1；SARSA 使用 `--algo=sarsa`。
四种特殊格地图使用同一 portal 环境，保持墙体、起终点、奖励及参数一致，只替换门与传送字符。
实验程序 35 次训练和 35 次评估均正常返回，脚本实测约 2 秒（包含进程启动）。

## 结果及限制

预期重现表 9 的 110.2、98.6、118.4；实测一致。
特殊格对照阈值回合数分别为 99.4、95.6、151.4、137.6，各自最终成功率 1.000，步数等于 BFS。
各组统计见 `metrics.csv` 和 `summary.json`。阈值回合数不等于持久收敛；只有 5 个训练种子，不作总体优劣推断。
由于步数上限随 BFS 缩放，传送组同时改变上限，不能把学习速度差完全归因于传送本身。

撞墙验证命令（两份输出分别改为 default、cost）：

```powershell
build/robot_ext.exe --task=train --quiet --map=data/maps/baseline.txt --seed=1 --set train_episodes=10 --episodes=results/report-review-20261201/wall_default.csv --save-q=results/report-review-20261201/wall_default_q.txt
build/robot_ext.exe --task=train --quiet --map=data/maps/baseline.txt --seed=1 --set train_episodes=10 --set wall_reward=-100 --episodes=results/report-review-20261201/wall_cost.csv --save-q=results/report-review-20261201/wall_cost_q.txt
```

实测首回合回报 −35 与 −1916，Q 数值相同；配置元数据中的 wall_reward 有意不同。
