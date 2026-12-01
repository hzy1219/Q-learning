// evaluator.cpp -- 评估协议
#include "evaluator.h"

#include "qtable.h"
#include "trainer.h"

EvalStats evaluate(const Grid &grid, const QTable &table, std::mt19937 &rng, const Config &cfg,
                   int runs)
{
    EvalStats stats;
    if (!grid.valid() || runs <= 0)
        return stats;

    double stepSumAll = 0.0;
    double stepSumOnSuccess = 0.0;

    // 回合步数上限只依赖地图（BFS），与回合号无关。原实现每回合调一次
    // runEpisode 且不传上限，函数内部每次都会重跑 bfsShortestPath——100 回合
    // 评估就要做 100 次完全相同的 BFS。这里在循环外算一次并复用。
    // 数值完全不变：stepLimitFor 是纯函数，只读 grid 与 cfg。
    const int stepLimit = stepLimitFor(grid, cfg);

    for (int i = 0; i < runs; ++i)
    {
        // eps = 0、不更新 Q；只读重载在编译期保证「评估不动 Q 表」。
        const EpisodeResult episode = runEpisode(grid, table, rng, cfg, 0.0, stepLimit);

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
