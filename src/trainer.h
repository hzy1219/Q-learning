// trainer.h -- 单回合执行与训练主循环
#ifndef TRAINER_H
#define TRAINER_H

#include <iosfwd>
#include <random>
#include <vector>

#include "config.h"
#include "grid.h"

class QTable;

// 回合步数上限：min(cfg.max_steps, k * BFS 步数)。
// BFS = -1（不可达）用 cfg.max_steps；BFS = 0（起终同格）返回 0。
int stepLimitFor(const Grid &grid, const Config &cfg);

// 只枚举合法动作取 max。撞墙动作的 Q 既不存也不读，所以这里跳过 neighbor < 0。
double maxLegalQ(const Grid &grid, const QTable &table, int state);

// 合法动作里取最大 Q，并列时随机 tie-break；无合法动作时返回 -1。
int bestLegalAction(const Grid &grid, const QTable &table, int state, std::mt19937 &rng);

struct EpisodeResult
{
    int steps = 0;
    bool success = false;   // 到终点才算；截断不算成功
    bool truncated = false; // 步数耗尽
    double ret = 0.0;       // 累计回报
    std::vector<int> states;  // 长度 steps+1，states[0] = 起点；撞墙时相邻两个相同
    std::vector<int> actions; // 长度 steps
    std::vector<double> rewards; // 长度 steps
    // 收敛诊断用的附加量。
    // 只增字段、不参与任何决策：计算方式与每步 Q 更新相同，
    // 因此主路径的 Q 值一个字节都不变。
    double tdAbsSum = 0.0; // Σ|target − Q_old|，仅 learn 且未撞墙的步
    int tdUpdates = 0;     // 上述步数
};

// 跑一个回合。
// epsilon = 1.0 → 纯随机（P2 单回合演示）；0.0 → 贪心（演示 / 评估）；
// learn = false 不写 Q 表；learn = true 按顺序写表（训练用）。
EpisodeResult runEpisode(const Grid &grid, QTable &table, std::mt19937 &rng, const Config &cfg,
                         double epsilon, bool learn);

// 只读重载（评估不得修改 Q 表）。参数是 const reference，写表在编译期就被挡住。
//
// stepLimit：调用方若已知回合步数上限，直接传进来，函数内部就不再重算。
// 这个上限只依赖地图（BFS），与回合无关——评估 100 回合时逐回合重算 BFS
// 是把同一份结果算 100 遍，纯属浪费。
// 传 <= 0 表示「不知道，你自己算」，因此旧调用点的行为完全不变（数值也完全相同）。
EpisodeResult runEpisode(const Grid &grid, const QTable &table, std::mt19937 &rng,
                         const Config &cfg, double epsilon, int stepLimit = 0);

// 每回合记录（ 的原始数据）。CSV 只存汇总，逐回合明细进内存/独立文件。
struct EpisodeLog
{
    int episode = 0;
    int steps = 0;
    bool success = false;
    bool truncated = false;
    double ret = 0.0;
    double epsilon = 0.0;
    double tdMean = 0.0; // 本回合平均 |target − Q_old|
};

struct TrainStats
{
    int episodes = 0;
    int successes = 0;
    int truncated = 0;
    double finalEpsilon = 0.0;      // 最后一回合实际使用的 eps（与 log 末行一致）
    double avgStepsOnSuccess = 0.0; // 只算成功回合
    double avgRet = 0.0;            // 全部回合的累计回报均值
};

// 训练主循环。
// 每回合结束执行 eps = max(epsilon_min, eps * epsilon_decay)；
// os 逐回合打印（显示各回合步数与成功情况），评估不在这里跑。
// 步数上限所需的 BFS 在进入循环前只算一次（只依赖地图，与回合无关）。
TrainStats train(const Grid &grid, QTable &table, std::mt19937 &rng, const Config &cfg,
                 std::vector<EpisodeLog> &log, std::ostream &os);

#endif // TRAINER_H
