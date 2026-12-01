// actionselect.h -- 「在合法动作里取最大 Q / 按最大 Q 选动作」的唯一实现
//
// 为什么单独抽出来：trainer.cpp 与 ext/extengine.cpp 原本各写了一份结构完全
// 相同的循环，连 1e-12 的容差都各写一遍。两份代码一旦分头演化，主程序与扩展
// 实验就会在「遇到并列时选哪个动作」这种细节上悄悄分叉，而这种分叉只体现在
// 部分 seed 的最终 Q 值上，极难被发现。
//
// 用模板 + 两个小回调实现共享，而不是给 QTable / ExtTable 造一个公共接口：
// 后者的抽象成本远大于收益（两者的状态标识方式不同）。
#ifndef ACTIONSELECT_H
#define ACTIONSELECT_H

#include <cmath>
#include <random>
#include <vector>

// 近似平局的判定容差。
//
// 含义：两个动作的 Q 值相差不超过 1e-12 时，认为「在当前数值精度下无法
// 区分优劣」，按并列处理、随机挑一个。取 1e-12 是因为 Q 值量级在 1~200
// （ep_return 最坏约 -max_steps），双精度相对精度 1e-16 下，1e-12 是
// 累积舍入噪声之上、真实策略差异之下的安全区间。
//
// 单趟扫描会出错：先遇到 1.0 记为最优，再遇到 1.0+5e-13 时因为 `v > best`
// 成立而清空候选列表——于是「两个动作实际等值」被误判成「后者更优」。
// 反过来若顺序颠倒，两者都保留，结果依赖动作的枚举顺序，这是不允许的。
inline double qTieTolerance() { return 1e-12; }

// 合法动作里取最大 Q。isLegal(a) / getQ(a) 接收动作下标。
// 无合法动作（四周全是墙）时返回 0.0，与原实现一致。
template <typename IsLegalFn, typename GetQFn>
double maxQOfLegalActions(int actionCount, IsLegalFn isLegal, GetQFn getQ)
{
    bool any = false;
    double best = 0.0;
    for (int a = 0; a < actionCount; ++a)
    {
        if (!isLegal(a))
            continue;
        const double v = getQ(a);
        if (!any || v > best)
        {
            best = v;
            any = true;
        }
    }
    return any ? best : 0.0;
}

// 合法动作里按最大 Q 选动作，近似并列时随机 tie-break；无合法动作返回 -1。
//
// 两趟扫描：
//   第一趟只求真实最大值 max，不收集、不清空；
//   第二趟收集所有满足 max - v <= tol 的动作，再在候选里等概率挑一个。
// 两趟都把「并列」判定成对称关系（|v1-v2| <= tol），与枚举顺序无关。
template <typename IsLegalFn, typename GetQFn>
int bestActionByQ(int actionCount, IsLegalFn isLegal, GetQFn getQ, std::mt19937 &rng)
{
    const double tol = qTieTolerance();

    bool any = false;
    double best = 0.0;
    for (int a = 0; a < actionCount; ++a)
    {
        if (!isLegal(a))
            continue;
        const double v = getQ(a);
        if (!any || v > best)
        {
            best = v;
            any = true;
        }
    }
    if (!any)
        return -1;

    std::vector<int> candidates;
    candidates.reserve(static_cast<std::size_t>(actionCount));
    for (int a = 0; a < actionCount; ++a)
    {
        if (!isLegal(a))
            continue;
        if (best - getQ(a) <= tol)
            candidates.push_back(a);
    }

    // 理论上不会为空（最大值那个动作自己一定满足 best - v = 0 <= tol），
    // 但防御性返回 -1 比越界访问好。
    if (candidates.empty())
        return -1;

    std::uniform_int_distribution<int> pick(0, static_cast<int>(candidates.size()) - 1);
    return candidates[static_cast<std::size_t>(pick(rng))];
}

#endif // ACTIONSELECT_H
