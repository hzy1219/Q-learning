// extengine.cpp -- 通用回合循环 / 训练 / 评估（扩展实验用）
#include "ext/extengine.h"

#include <algorithm>
#include <cmath>
#include <iomanip>
#include <ostream>
#include <queue>

#include "actionselect.h"
#include "config.h"
#include "ext/gridext.h"
#include "grid.h"
#include "qtable.h"

namespace
{

    int tableKey(const ExtTable &table, int state)
    {
        return table.key ? table.key(state) : state;
    }

    int randomAction(std::mt19937 &rng)
    {
        std::uniform_int_distribution<int> pick(0, kActionCount - 1);
        return pick(rng);
    }

    // 与 trainer.cpp 的 bestLegalAction 共用 actionselect.h 的实现：
    // 只枚举合法动作，两趟扫描求 max，近似并列随机 tie-break。
    int bestLegalAction(const ExtEnv &env, const ExtTable &table, int state, std::mt19937 &rng)
    {
        return bestActionByQ(
            kActionCount, [&env, state](int a) { return env.next(state, a) >= 0; },
            [&table, state](int a) { return table.get(tableKey(table, state), a); }, rng);
    }

    double maxLegalQ(const ExtEnv &env, const ExtTable &table, int state)
    {
        return maxQOfLegalActions(
            kActionCount, [&env, state](int a) { return env.next(state, a) >= 0; },
            [&table, state](int a) { return table.get(tableKey(table, state), a); });
    }

    int pickAction(const ExtEnv &env, const ExtTable &table, int state, std::mt19937 &rng,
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
        return bestLegalAction(env, table, state, rng);
    }

    // 势函数塑形：r' = r + gamma*Phi(s') - Phi(s)。potential 为空则原样返回。
    double shapedReward(const ExtEnv &env, const Config &cfg, int state, const StepResult &step)
    {
        if (!env.potential)
            return step.reward;
        return step.reward + cfg.gamma * env.potential(step.next) - env.potential(state);
    }

} // namespace

ExtEnv makeGridEnv(const Grid &grid, const Config &cfg)
{
    ExtEnv env;
    env.stateCount = grid.stateCount();
    env.start = grid.startState();
    env.goal = grid.goalState();
    env.bfsSteps = bfsShortestPath(grid);
    env.next = [&grid](int s, int a) { return grid.neighbor(s, a); };
    env.step = [&grid, &cfg](int s, int a) { return grid.step(s, a, cfg); };
    return env;
}

ExtEnv makeGridExtEnv(const GridExt &grid, const Config &cfg)
{
    ExtEnv env;
    env.stateCount = grid.stateCount();
    env.start = grid.startState();
    env.goal = grid.goalState();
    env.bfsSteps = bfsExtShortestPath(grid);
    env.next = [&grid](int s, int a) { return grid.neighbor(s, a); };
    env.step = [&grid, &cfg](int s, int a) { return grid.step(s, a, cfg); };
    return env;
}

ExtTable makeQTableAdapter(QTable &table)
{
    ExtTable view;
    view.states = table.stateCount();
    view.get = [&table](int s, int a) { return table.at(s, a); };
    view.set = [&table](int s, int a, double v) { table.set(s, a, v); };
    view.key = [](int s) { return s; };
    return view;
}

ExtTable makeQTableReadOnly(const QTable &table)
{
    ExtTable view;
    view.states = table.stateCount();
    view.get = [&table](int s, int a) { return table.at(s, a); };
    view.set = nullptr;
    view.key = [](int s) { return s; };
    return view;
}

ExtTable makeVectorAdapter(std::vector<double> &data, int states, std::function<int(int)> key)
{
    ExtTable view;
    view.states = states;
    view.get = [&data](int s, int a) {
        const std::size_t i = static_cast<std::size_t>(s) * kActionCount + static_cast<std::size_t>(a);
        return i < data.size() ? data[i] : 0.0;
    };
    view.set = [&data](int s, int a, double v) {
        const std::size_t i = static_cast<std::size_t>(s) * kActionCount + static_cast<std::size_t>(a);
        if (i < data.size())
            data[i] = v;
    };
    view.key = key;
    return view;
}

int stepLimitForBfs(int bfsSteps, const Config &cfg)
{
    if (cfg.max_steps <= 0)
        return 0;
    if (bfsSteps < 0)
        return cfg.max_steps;
    const long long scaled = 1LL * cfg.max_steps_multiplier * bfsSteps;
    if (scaled <= 0)
        return 0;
    return scaled < cfg.max_steps ? static_cast<int>(scaled) : cfg.max_steps;
}
ExtEpisodeResult runExtEpisode(const ExtEnv &env, const ExtTable &readTable, ExtTable *writeTable,
                               std::mt19937 &rng, const Config &cfg, double epsilon, bool learn,
                               ExtAlgo algo)
{
    ExtEpisodeResult result;
    if (env.stateCount <= 0 || !env.next || !env.step)
        return result;

    const int start = env.start;
    result.states.push_back(start);
    if (start == env.goal)
    {
        result.success = true;
        return result;
    }

    const int limit = stepLimitForBfs(env.bfsSteps, cfg);
    if (limit <= 0)
        return result;

    const bool isSarsa = (algo == ExtAlgo::Sarsa);

    int state = start;
    int sarsaAction = isSarsa ? pickAction(env, readTable, state, rng, epsilon) : -1;

    while (result.steps < limit)
    {
        const int action = isSarsa ? sarsaAction : pickAction(env, readTable, state, rng, epsilon);
        const StepResult step = env.step(state, action);
        const double reward = shapedReward(env, cfg, state, step);

        ++result.steps;
        result.actions.push_back(action);
        result.rewards.push_back(reward);
        result.ret += reward;
        result.states.push_back(step.next);

        // 与 trainer.cpp 的 Q-learning 保持同一顺序：先读 Q_old，每步只更新一次。
        //
        // Q-learning（不动，保住已归档数值）：撞墙那一步既不存也不读。
        //
        // SARSA（撞墙保留为真实行为）：每一次实际执行过的动作都要
        // 更新，包括撞墙自环：
        //     Q(s,a) += alpha * (r + gamma * Q(s', a') - Q(s,a))
        // 其中 s' 是实际到达状态（撞墙仍是 s），a' 是行为策略实际选出的下一个动作。
        // a' 允许是撞墙动作——此时它的 Q 就从表里直接读，不做任何合法/非法过滤，
        // 这正是标准 on-policy SARSA 在自环上的语义（旧实现把撞墙动作的 Q 过滤掉，
        // 等于给自环换了一个不存在的 bootstrap 值）。
        int nextAction = -1;
        if (!step.done && isSarsa)
        {
            nextAction = pickAction(env, readTable, step.next, rng, epsilon);
            sarsaAction = nextAction; // 行为策略实际选出的动作，下一步真正执行它
        }

        const bool doUpdate = learn && writeTable != nullptr && (isSarsa || step.next != state);
        if (doUpdate)
        {
            const int keyState = tableKey(*writeTable, state);
            const double qOld = readTable.get(tableKey(readTable, state), action);
            double target = reward;
            if (!step.done)
            {
                if (isSarsa)
                {
                    // 终态不自举：!step.done 才加 gamma*Q(s', a')，这里已由外层判过。
                    target += cfg.gamma * readTable.get(tableKey(readTable, step.next), nextAction);
                }
                else
                {
                    target += cfg.gamma * maxLegalQ(env, readTable, step.next);
                }
            }
            writeTable->set(keyState, action, qOld + cfg.alpha * (target - qOld));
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

    if (!result.success && result.steps >= limit)
        result.truncated = true;
    return result;
}

ExtTrainStats trainExt(const ExtEnv &env, ExtTable &table, std::mt19937 &rng, const Config &cfg,
                       ExtAlgo algo, std::vector<ExtEpisodeLog> &log, std::ostream &os)
{
    ExtTrainStats stats;
    if (env.stateCount <= 0 || cfg.train_episodes <= 0)
        return stats;

    log.clear();
    log.reserve(static_cast<std::size_t>(cfg.train_episodes));

    double epsilon = cfg.epsilon;
    double stepSumOnSuccess = 0.0;
    double retSum = 0.0;

    const std::ios::fmtflags oldFlags = os.flags();
    const std::streamsize oldPrecision = os.precision();
    os << std::fixed << std::setprecision(3);

    for (int ep = 1; ep <= cfg.train_episodes; ++ep)
    {
        const ExtEpisodeResult episode =
            runExtEpisode(env, table, &table, rng, cfg, epsilon, true, algo);

        ExtEpisodeLog row;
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

        os << "[ep " << ep << "] eps=" << epsilon << " steps=" << episode.steps
           << " s=" << (episode.success ? 1 : 0) << " t=" << (episode.truncated ? 1 : 0)
           << " ret=" << episode.ret << '\n';

        // 与主程序一致：finalEpsilon = 最后一回合实际使用的 eps，须在衰减前记录。
        stats.finalEpsilon = epsilon;
        epsilon = std::max(cfg.epsilon_min, epsilon * cfg.epsilon_decay);
    }

    stats.avgStepsOnSuccess = stats.successes > 0 ? stepSumOnSuccess / stats.successes : 0.0;
    stats.avgRet = retSum / stats.episodes;

    os.flags(oldFlags);
    os.precision(oldPrecision);
    return stats;
}

ExtEvalStats evaluateExt(const ExtEnv &env, const ExtTable &table, std::mt19937 &rng,
                         const Config &cfg, int runs)
{
    ExtEvalStats stats;
    if (env.stateCount <= 0 || runs <= 0)
        return stats;

    double stepSumAll = 0.0;
    double stepSumOnSuccess = 0.0;

    for (int i = 0; i < runs; ++i)
    {
        // 评估与算法无关：eps = 0、不更新；SARSA 也不在这里用 on-policy 采样。
        const ExtEpisodeResult episode =
            runExtEpisode(env, table, nullptr, rng, cfg, 0.0, false, ExtAlgo::QLearning);

        ++stats.runs;
        stepSumAll += episode.steps;
        if (episode.success)
        {
            ++stats.successes;
            stepSumOnSuccess += episode.steps;
            if (stats.samplePathActions.empty())
            {
                stats.samplePathActions = episode.actions;
                stats.samplePathSteps = episode.steps;
            }
        }
        else if (episode.truncated)
        {
            ++stats.truncated;
        }
    }

    stats.successRate = static_cast<double>(stats.successes) / stats.runs;
    stats.avgStepsOnSuccess = stats.successes > 0 ? stepSumOnSuccess / stats.successes : 0.0;
    stats.avgStepsAll = stepSumAll / stats.runs;
    return stats;
}

ExtMetrics extMetrics(const ExtEnv &env, const ExtTable &table)
{
    ExtMetrics m;
    if (env.stateCount <= 0 || !env.next || table.states <= 0 || env.start < 0)
        return m;

    std::vector<int> dist(static_cast<std::size_t>(env.stateCount), -1);
    std::queue<int> frontier;
    dist[static_cast<std::size_t>(env.start)] = 0;
    frontier.push(env.start);

    while (!frontier.empty())
    {
        const int s = frontier.front();
        frontier.pop();
        ++m.reachable;

        bool hasQ = false;
        for (int a = 0; a < kActionCount; ++a)
        {
            if (env.next(s, a) < 0)
                continue;
            if (table.get(tableKey(table, s), a) != 0.0)
            {
                hasQ = true;
                break;
            }
        }
        if (hasQ)
        {
            ++m.covered;
            if (m.funnelSteps < 0)
                m.funnelSteps = dist[static_cast<std::size_t>(s)];
        }

        for (int a = 0; a < kActionCount; ++a)
        {
            const int next = env.next(s, a);
            if (next < 0 || dist[static_cast<std::size_t>(next)] >= 0)
                continue;
            dist[static_cast<std::size_t>(next)] = dist[static_cast<std::size_t>(s)] + 1;
            frontier.push(next);
        }
    }
    if (m.reachable > 0)
        m.coverage = static_cast<double>(m.covered) / m.reachable;
    return m;
}


