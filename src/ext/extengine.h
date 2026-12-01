// extengine.h -- 扩展实验的通用回合循环
#ifndef EXT_ENGINE_H
#define EXT_ENGINE_H

#include <functional>
#include <iosfwd>
#include <random>
#include <string>
#include <vector>

#include "grid.h" // StepResult

struct Config;
class Grid;
class GridExt;
class QTable;

// 只读环境：next(s,a) < 0 表示非法动作（撞墙 / 越界 / 单向门逆向）。
struct ExtEnv
{
    int stateCount = 0;
    int start = -1;
    int goal = -1;
    // 回合步数上限的基准：grid 用 bfsShortestPath，portal 用 bfsExtShortestPath。
    int bfsSteps = -1;
    std::function<int(int, int)> next;
    std::function<StepResult(int, int)> step;
    // 势函数塑形用：potential(s) 为空表示不塑形。
    std::function<double(int)> potential;
};

// 表格：state 是环境状态，key 把它映射到表下标（表示 B 用；默认恒等）。
// set == nullptr 表示只读表（评估路径，编译期无法保护，靠调用约定 + 自测）。
struct ExtTable
{
    int states = 0;
    std::function<double(int, int)> get;
    std::function<void(int, int, double)> set;
    std::function<int(int)> key;
};

ExtEnv makeGridEnv(const Grid &grid, const Config &cfg);
ExtEnv makeGridExtEnv(const GridExt &grid, const Config &cfg);

ExtTable makeQTableAdapter(QTable &table);
ExtTable makeQTableReadOnly(const QTable &table);
// 表示 B：Q 存在 vector 里，key 由调用方给（通常是 repr.cpp 的编码函数）。
ExtTable makeVectorAdapter(std::vector<double> &data, int states,
                           std::function<int(int)> key);

enum class ExtAlgo
{
    QLearning,
    Sarsa
};

struct ExtEpisodeResult
{
    int steps = 0;
    bool success = false;
    bool truncated = false;
    double ret = 0.0; // 累计回报（塑形时是塑形后的 reward，诊断用）
    std::vector<int> states;
    std::vector<int> actions;
    std::vector<double> rewards;
    double tdAbsSum = 0.0;
    int tdUpdates = 0;
};

struct ExtEpisodeLog
{
    int episode = 0;
    int steps = 0;
    bool success = false;
    bool truncated = false;
    double ret = 0.0;
    double epsilon = 0.0;
    double tdMean = 0.0;
};

struct ExtTrainStats
{
    int episodes = 0;
    int successes = 0;
    int truncated = 0;
    double finalEpsilon = 0.0;
    double avgStepsOnSuccess = 0.0;
    double avgRet = 0.0;
};

struct ExtEvalStats
{
    int runs = 0;
    int successes = 0;
    int truncated = 0;
    double successRate = 0.0;
    double avgStepsOnSuccess = 0.0;
    double avgStepsAll = 0.0;
    int samplePathSteps = 0;
    std::vector<int> samplePathActions;
};

// 跑一个回合。learn=true 时按 algo 更新 writeTable（readTable 可与它是同一张表）。
ExtEpisodeResult runExtEpisode(const ExtEnv &env, const ExtTable &readTable, ExtTable *writeTable,
                               std::mt19937 &rng, const Config &cfg, double epsilon, bool learn,
                               ExtAlgo algo);

// 训练主循环：epsilon 初值/衰减与 trainer.cpp 完全一致。
ExtTrainStats trainExt(const ExtEnv &env, ExtTable &table, std::mt19937 &rng, const Config &cfg,
                       ExtAlgo algo, std::vector<ExtEpisodeLog> &log, std::ostream &os);

// 评估：eps = 0、不写表、独立 rng。
ExtEvalStats evaluateExt(const ExtEnv &env, const ExtTable &table, std::mt19937 &rng,
                         const Config &cfg, int runs);

// 回合步数上限：min(cfg.max_steps, k * bfsSteps)；bfs < 0 用 cfg.max_steps，bfs = 0 返回 0。
int stepLimitForBfs(int bfsSteps, const Config &cfg);

// 与 crossMetrics 同口径的通用指标（不跑回合、不改表）：
//   reachable = 从起点可达的状态数；covered = 其中「任一合法动作 Q ≠ 0」的个数；
//   funnelSteps = 起点到最近 covered 状态的最短步数（起点即 0），-1 = 没有。
struct ExtMetrics
{
    int reachable = 0;
    int covered = 0;
    double coverage = 0.0;
    int funnelSteps = -1;
};

ExtMetrics extMetrics(const ExtEnv &env, const ExtTable &table);

#endif // EXT_ENGINE_H

