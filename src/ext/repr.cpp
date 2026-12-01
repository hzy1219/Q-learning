// repr.cpp -- 表示 B 的编码与跨图统计
#include "ext/repr.h"

#include <algorithm>
#include <cmath>
#include <queue>
#include <random>
#include <vector>

#include "actionselect.h"
#include "grid.h"
#include "qtable.h"

int reprBStateCount(int rows, int cols)
{
    if (rows <= 0 || cols <= 0)
        return 0;
    return (2 * rows - 1) * (2 * cols - 1) * 512;
}

int reprBKey(const Grid &grid, int state, int rows, int cols)
{
    if (!grid.valid() || state < 0 || state >= grid.stateCount() || grid.isWall(state))
        return -1;

    const int r = grid.rowOf(state);
    const int c = grid.colOf(state);
    const int goalR = grid.rowOf(grid.goalState());
    const int goalC = grid.colOf(grid.goalState());
    const int dr = goalR - r + (rows - 1);
    const int dc = goalC - c + (cols - 1);
    if (dr < 0 || dr >= 2 * rows - 1 || dc < 0 || dc >= 2 * cols - 1)
        return -1;

    int pattern = 0;
    for (int i = -1; i <= 1; ++i)
    {
        for (int j = -1; j <= 1; ++j)
        {
            const bool wall = grid.isWall(r + i, c + j); // 越界按墙
            if (wall)
                pattern |= 1 << ((i + 1) * 3 + (j + 1));
        }
    }
    return ((dr * (2 * cols - 1) + dc) * 512) + pattern;
}

ReprStats reprAliasStats(const Grid &grid, int rows, int cols)
{
    ReprStats stats;
    if (!grid.valid())
        return stats;

    std::vector<char> seen(static_cast<std::size_t>(reprBStateCount(rows, cols)), 0);
    for (int s = 0; s < grid.stateCount(); ++s)
    {
        if (grid.isWall(s))
            continue;
        ++stats.freeCells;
        const int key = reprBKey(grid, s, rows, cols);
        if (key < 0 || static_cast<std::size_t>(key) >= seen.size())
            continue;
        if (!seen[static_cast<std::size_t>(key)])
        {
            seen[static_cast<std::size_t>(key)] = 1;
            ++stats.distinctKeys;
        }
    }
    if (stats.freeCells > 0)
        stats.aliasRate = 1.0 - static_cast<double>(stats.distinctKeys) / stats.freeCells;
    return stats;
}

namespace
{

    bool stateHasAnyQ(const ExtTable &table, int key)
    {
        if (key < 0)
            return false;
        for (int a = 0; a < kActionCount; ++a)
        {
            if (table.get(key, a) != 0.0)
                return true;
        }
        return false;
    }

} // namespace

ReprMetrics reprMetrics(const Grid &grid, const ExtTable &table, int rows, int cols)
{
    ReprMetrics m;
    if (!grid.valid() || table.states <= 0)
        return m;

    const ReprStats alias = reprAliasStats(grid, rows, cols);
    m.freeCells = alias.freeCells;
    m.distinctKeys = alias.distinctKeys;
    m.aliasRate = alias.aliasRate;
    if (grid.isWall(grid.startState()))
        return m;

    std::vector<char> seen(static_cast<std::size_t>(grid.stateCount()), 0);
    std::queue<int> frontier;
    frontier.push(grid.startState());
    seen[static_cast<std::size_t>(grid.startState())] = 1;

    while (!frontier.empty())
    {
        const int s = frontier.front();
        frontier.pop();
        ++m.reachable;
        if (stateHasAnyQ(table, reprBKey(grid, s, rows, cols)))
            ++m.covered;

        for (int a = 0; a < kActionCount; ++a)
        {
            const int next = grid.neighbor(s, a);
            if (next < 0 || seen[static_cast<std::size_t>(next)])
                continue;
            seen[static_cast<std::size_t>(next)] = 1;
            frontier.push(next);
        }
    }
    if (m.reachable > 0)
        m.coverage = static_cast<double>(m.covered) / m.reachable;
    return m;
}

namespace
{

    // 一张图里某个 key 所对应的局面摘要。跨图比对就是逐项比这三样。
    struct KeyFacts
    {
        bool present = false;
        unsigned int legalMask = 0;   // bit a = 动作 a 是否合法
        int successor[kActionCount];  // 各动作后继格自己的 key（非法动作填 -1）
        int bestAction = -1;          // 沿 BFS 距离最速下降的动作
    };

    // 到目标的 BFS 步数（-1 = 不可达）。与 bfsShortestPath 同口径：只走合法动作。
    std::vector<int> distanceToGoal(const Grid &grid)
    {
        std::vector<int> dist(static_cast<std::size_t>(grid.stateCount()), -1);
        if (!grid.valid() || grid.isWall(grid.goalState()))
            return dist;

        std::queue<int> frontier;
        dist[static_cast<std::size_t>(grid.goalState())] = 0;
        frontier.push(grid.goalState());
        while (!frontier.empty())
        {
            const int s = frontier.front();
            frontier.pop();
            for (int a = 0; a < kActionCount; ++a)
            {
                const int next = grid.neighbor(s, a);
                if (next < 0 || dist[static_cast<std::size_t>(next)] >= 0)
                    continue;
                dist[static_cast<std::size_t>(next)] = dist[static_cast<std::size_t>(s)] + 1;
                frontier.push(next);
            }
        }
        return dist;
    }

    // 把一张图的「key -> 局面摘要」表算出来。
    // 若同一张图里两个格子撞到同一个 key（理论上不会，见 reprSingleMapConflictRate
    // 的注释），保留先遇到的那个；跨图统计只关心「这个 key 在某张图上是什么样」。
    std::vector<KeyFacts> collectKeyFacts(const Grid &grid, int rows, int cols)
    {
        std::vector<KeyFacts> facts(static_cast<std::size_t>(reprBStateCount(rows, cols)));
        if (!grid.valid())
            return facts;

        const std::vector<int> dist = distanceToGoal(grid);
        for (std::size_t i = 0; i < facts.size(); ++i)
            for (int a = 0; a < kActionCount; ++a)
                facts[i].successor[a] = -1;

        for (int s = 0; s < grid.stateCount(); ++s)
        {
            if (grid.isWall(s))
                continue;
            const int key = reprBKey(grid, s, rows, cols);
            if (key < 0 || static_cast<std::size_t>(key) >= facts.size())
                continue;
            KeyFacts &slot = facts[static_cast<std::size_t>(key)];
            if (slot.present)
                continue;
            slot.present = true;

            int bestDist = -1;
            for (int a = 0; a < kActionCount; ++a)
            {
                const int next = grid.neighbor(s, a);
                if (next < 0)
                    continue;
                slot.legalMask |= (1u << a);
                slot.successor[a] = reprBKey(grid, next, rows, cols);
                const int d = dist[static_cast<std::size_t>(next)];
                // 严格小于才换：并列时取下标小的动作，保证统计可复现。
                if (d >= 0 && (bestDist < 0 || d < bestDist))
                {
                    bestDist = d;
                    slot.bestAction = a;
                }
            }
        }
        return facts;
    }

} // namespace

ReprConflictStats reprCrossMapConflict(const Grid &base, const Grid &other, int baseRows,
                                       int baseCols, int otherRows, int otherCols)
{
    ReprConflictStats stats;
    if (!base.valid() || !other.valid())
        return stats;

    const std::vector<KeyFacts> a = collectKeyFacts(base, baseRows, baseCols);
    const std::vector<KeyFacts> b = collectKeyFacts(other, otherRows, otherCols);
    if (a.empty() || b.empty())
        return stats;

    std::vector<char> seen(static_cast<std::size_t>(a.size()), 0);
    for (int s = 0; s < base.stateCount(); ++s)
    {
        if (base.isWall(s))
            continue;
        const int key = reprBKey(base, s, baseRows, baseCols);
        if (key < 0 || static_cast<std::size_t>(key) >= a.size())
            continue;
        if (seen[static_cast<std::size_t>(key)])
            continue;
        seen[static_cast<std::size_t>(key)] = 1;

        const KeyFacts &fa = a[static_cast<std::size_t>(key)];
        if (!fa.present)
            continue;

        // 另一张图上这个 key 可能根本不存在（尺寸不同、或那格是墙）。
        const int otherKey = key;
        if (static_cast<std::size_t>(otherKey) >= b.size())
            continue;
        const KeyFacts &fb = b[static_cast<std::size_t>(otherKey)];
        if (!fb.present)
            continue;

        ++stats.keysChecked;
        bool conflict = false;

        if (fa.legalMask != fb.legalMask)
        {
            ++stats.legalActionConflicts;
            conflict = true;
        }

        bool succConflict = false;
        for (int act = 0; act < kActionCount; ++act)
        {
            const bool legalA = (fa.legalMask >> act) & 1u;
            const bool legalB = (fb.legalMask >> act) & 1u;
            if (!legalA || !legalB)
                continue; // 一侧非法就无从比较「去哪」
            if (fa.successor[act] != fb.successor[act])
            {
                succConflict = true;
                break;
            }
        }
        if (succConflict)
        {
            ++stats.successorConflicts;
            conflict = true;
        }

        if (fa.bestAction != fb.bestAction)
        {
            ++stats.bestActionConflicts;
            conflict = true;
        }

        if (conflict)
            ++stats.anyConflict;
    }

    if (stats.keysChecked > 0)
        stats.conflictRate =
            static_cast<double>(stats.anyConflict) / static_cast<double>(stats.keysChecked);
    return stats;
}
