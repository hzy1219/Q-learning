// metrics.cpp -- G1/G2 的跨图指标
#include "ext/metrics.h"

#include <queue>
#include <vector>

#include "grid.h"
#include "qtable.h"

bool stateHasQ(const Grid &grid, const QTable &table, int state)
{
    if (state < 0 || grid.isWall(state))
        return false;
    for (int a = 0; a < kActionCount; ++a)
    {
        if (grid.neighbor(state, a) < 0)
            continue; // 撞墙动作的 Q 不存也不读
        if (table.at(state, a) != 0.0)
            return true;
    }
    return false;
}

CrossMetrics crossMetrics(const Grid &grid, const QTable &table)
{
    CrossMetrics m;
    if (!grid.valid() || table.empty())
        return m;
    if (grid.isWall(grid.startState()))
        return m;

    // BFS 从新起点铺开：dist 是「到起点的步数」，
    // 第一次遇到的 Q 非零格就是「进入已训练漏斗」的位置，它的 dist 即 funnelSteps。
    std::vector<int> dist(static_cast<std::size_t>(grid.stateCount()), -1);
    std::queue<int> frontier;
    dist[static_cast<std::size_t>(grid.startState())] = 0;
    frontier.push(grid.startState());

    while (!frontier.empty())
    {
        const int s = frontier.front();
        frontier.pop();
        ++m.reachable;

        if (stateHasQ(grid, table, s))
        {
            ++m.covered;
            // BFS 按距离递增出队，所以第一次遇到的就是最近的漏斗入口。
            if (m.funnelSteps < 0)
                m.funnelSteps = dist[static_cast<std::size_t>(s)];
        }

        for (int a = 0; a < kActionCount; ++a)
        {
            const int next = grid.neighbor(s, a);
            if (next < 0 || dist[static_cast<std::size_t>(next)] >= 0)
                continue;
            dist[static_cast<std::size_t>(next)] = dist[static_cast<std::size_t>(s)] + 1;
            frontier.push(next);
        }
    }

    m.coverage = m.reachable > 0 ? static_cast<double>(m.covered) / m.reachable : 0.0;
    return m;
}
