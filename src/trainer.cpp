// trainer.cpp -- 单回合执行+ 训练主循环
#include "trainer.h"

#include <algorithm>
#include <cmath>
#include <iomanip>
#include <ostream>

#include "actionselect.h"
#include "qtable.h"

namespace
{

    // 随机抽一个动作。允许抽到撞墙方向：撞墙本身是合法环境事件，
    // 而且 P2 的验收正是要看到「撞墙那一格位置不变、奖励为负、回合不结束」。
    int randomAction(std::mt19937 &rng)
    {
        std::uniform_int_distribution<int> pick(0, kActionCount - 1);
        return pick(rng);
    }

    // ε-greedy：ε=1 直接纯随机（不依赖 [0,1) 的端点行为，保证可复现），
    // 其余情况以 ε 概率随机、否则在合法动作里贪心。
    int pickAction(const Grid &grid, const QTable &table, int state, std::mt19937 &rng,
                   double epsilon)
    {
        if (epsilon >= 1.0)
            return randomAction(rng);

        if (epsilon > 0.0)
        {
            std::uniform_real_distribution<double> u01(0.0, 1.0);
            if (u01(rng) < epsilon)
                return randomAction(rng);
        }
        return bestLegalAction(grid, table, state, rng);
    }

} // namespace

int stepLimitFor(const Grid &grid, const Config &cfg)
{
    if (!grid.valid() || cfg.max_steps <= 0)
        return 0;

    const int bfs = bfsShortestPath(grid);
    if (bfs < 0)
        return cfg.max_steps; // 不可达：没有可缩放的基准

    const long long scaled = 1LL * cfg.max_steps_multiplier * bfs;
    if (scaled <= 0)
        return 0;
    return scaled < cfg.max_steps ? static_cast<int>(scaled) : cfg.max_steps;
}

double maxLegalQ(const Grid &grid, const QTable &table, int state)
{
    // 撞墙动作的 Q 既不存也不读，所以只枚举 neighbor >= 0 的动作。
    // 实现在 actionselect.h，与 extengine.cpp 共用同一份。
    return maxQOfLegalActions(
        kActionCount, [&grid, state](int a) { return grid.neighbor(state, a) >= 0; },
        [&table, state](int a) { return table.at(state, a); });
}

int bestLegalAction(const Grid &grid, const QTable &table, int state, std::mt19937 &rng)
{
    // 两趟扫描 + 近似并列随机 tie-break，见 actionselect.h 的注释。
    return bestActionByQ(
        kActionCount, [&grid, state](int a) { return grid.neighbor(state, a) >= 0; },
        [&table, state](int a) { return table.at(state, a); }, rng);
}

namespace
{

    // 单回合的唯一实现：readTable 只读（选动作 / 取 max），writeTable 可空（评估时为空）。
    // 训练时两者是同一个对象：先读 Q_old，再写回，顺序不能颠倒。
    // stepLimit 由调用方算好传进来：BFS 只跟地图有关、与回合无关，
    // 训练循环里每回合重算一次纯属浪费（train_episodes=2000 时要多算 2000 次）。
    // 传 <=0 表示"本函数自己算"，供无法预知上限的调用方（评估、演示）使用。
    EpisodeResult runEpisodeCore(const Grid &grid, const QTable &readTable, QTable *writeTable,
                                 std::mt19937 &rng, const Config &cfg, double epsilon, bool learn,
                                 int stepLimit)
    {
        EpisodeResult result;
        if (!grid.valid())
            return result;

        const int start = grid.startState();
        result.states.push_back(start);

        // 起点 = 终点时立即结束：0 步、计为成功，不进入循环。
        if (start == grid.goalState())
        {
            result.success = true;
            return result;
        }

        const int limit = (stepLimit > 0) ? stepLimit : stepLimitFor(grid, cfg);
        int state = start;
        while (result.steps < limit)
        {
            const int action = pickAction(grid, readTable, state, rng, epsilon);
            const StepResult step = grid.step(state, action, cfg);

            ++result.steps;
            result.actions.push_back(action);
            result.rewards.push_back(step.reward);
            result.ret += step.reward;
            result.states.push_back(step.next);

            // 用执行动作前查到的 Q_old，每步只更新一次。
            // 撞墙（next == state）那一步的 Q 既不存也不读。
            if (learn && writeTable != nullptr && step.next != state)
            {
                const double qOld = readTable.at(state, action);
                double target = step.reward;
                // 到终点不 bootstrap；普通移动（含将被截断的那一步）照常 bootstrap。
                if (!step.done)
                    target += cfg.gamma * maxLegalQ(grid, readTable, step.next);
                writeTable->set(state, action, qOld + cfg.alpha * (target - qOld));
                // 诊断量：与刚写回的更新用的是同一个 target 与 qOld，不影响 Q 值。
                result.tdAbsSum += std::fabs(target - qOld);
                ++result.tdUpdates;
            }

            state = step.next;
            if (step.done)
            {
                result.success = true;
                break;
            }
        }

        // 步数耗尽 = 截断（第三态），既不算成功也不算失败。
        if (!result.success && result.steps >= limit)
            result.truncated = true;
        return result;
    }

} // namespace

EpisodeResult runEpisode(const Grid &grid, QTable &table, std::mt19937 &rng, const Config &cfg,
                         double epsilon, bool learn)
{
    return runEpisodeCore(grid, table, &table, rng, cfg, epsilon, learn, 0);
}

EpisodeResult runEpisode(const Grid &grid, const QTable &table, std::mt19937 &rng,
                         const Config &cfg, double epsilon, int stepLimit)
{
    return runEpisodeCore(grid, table, nullptr, rng, cfg, epsilon, false, stepLimit);
}

TrainStats train(const Grid &grid, QTable &table, std::mt19937 &rng, const Config &cfg,
                 std::vector<EpisodeLog> &log, std::ostream &os)
{
    TrainStats stats;
    if (!grid.valid() || cfg.train_episodes <= 0)
        return stats;

    log.clear();
    log.reserve(static_cast<std::size_t>(cfg.train_episodes));

    // BFS 只依赖地图，与回合无关：整轮训练只算一次，随后每回合复用。
    const int stepLimit = stepLimitFor(grid, cfg);

    double epsilon = cfg.epsilon; // 初值来自配置，每回合结束后衰减
    double stepSumOnSuccess = 0.0;
    double retSum = 0.0;

    const std::ios::fmtflags oldFlags = os.flags();
    const std::streamsize oldPrecision = os.precision();
    os << std::fixed << std::setprecision(3);

    for (int ep = 1; ep <= cfg.train_episodes; ++ep)
    {
        const EpisodeResult episode =
            runEpisodeCore(grid, table, &table, rng, cfg, epsilon, true, stepLimit);

        EpisodeLog row;
        row.episode = ep;
        row.steps = episode.steps;
        row.success = episode.success;
        row.truncated = episode.truncated;
        row.ret = episode.ret;
        row.epsilon = epsilon;
        row.tdMean = episode.tdUpdates > 0 ? episode.tdAbsSum / episode.tdUpdates : 0.0;
        log.push_back(row);

        ++stats.episodes;
        retSum += episode.ret;
        if (episode.success)
        {
            ++stats.successes;
            stepSumOnSuccess += episode.steps;
        }
        else if (episode.truncated)
        {
            ++stats.truncated;
        }

        // 逐回合显示步数与成功情况（s=成功，t=截断）。
        os << "[ep " << ep << "] eps=" << epsilon << " steps=" << episode.steps
           << " s=" << (episode.success ? 1 : 0) << " t=" << (episode.truncated ? 1 : 0)
           << " ret=" << episode.ret << '\n';

        // finalEpsilon 语义 = 最后一回合实际使用的 eps（与 log 末行 row.epsilon 一致），
        // 因此必须在衰减之前记录；否则汇总里的"末 eps"会提前一回合，与逐回合输出对不上。
        stats.finalEpsilon = epsilon;
        epsilon = std::max(cfg.epsilon_min, epsilon * cfg.epsilon_decay);
    }

    stats.avgStepsOnSuccess = stats.successes > 0 ? stepSumOnSuccess / stats.successes : 0.0;
    stats.avgRet = retSum / stats.episodes;

    // 恢复调用方的流格式：不让「训练」悄悄改掉后续所有浮点输出的精度。
    os.flags(oldFlags);
    os.precision(oldPrecision);
    return stats;
}
