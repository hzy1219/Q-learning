// evaluator.h -- 评估协议
#ifndef EVALUATOR_H
#define EVALUATOR_H

#include <random>
#include <vector>

#include "config.h"
#include "grid.h"

class QTable;

struct EvalStats
{
    int runs = 0;
    int successes = 0;
    int truncated = 0;
    double successRate = 0.0;
    double avgStepsOnSuccess = 0.0; // 只算成功回合（报告主表用这个口径）
    double avgStepsAll = 0.0;       // 含截断回合，按实际步数
    int samplePathSteps = 0;        // 第一个成功回合的步数
    std::vector<int> samplePathActions; // 第一个成功回合的动作序列（CSV 的 path 列）
};

// runs 通常为 100；评估不得修改 Q 表——table 是 const 引用，由 const 引用保证。
EvalStats evaluate(const Grid &grid, const QTable &table, std::mt19937 &rng, const Config &cfg,
                   int runs);

#endif // EVALUATOR_H
