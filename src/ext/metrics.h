// metrics.h -- G1/G2 的跨图指标
#ifndef EXT_METRICS_H
#define EXT_METRICS_H

class Grid;
class QTable;

struct CrossMetrics
{
    int reachable = 0;    // 从起点可达的非墙格数（含起点；起点是墙则为 0）
    int covered = 0;      // 其中 max_a Q ≠ 0 的格数
    double coverage = 0.0;
    int funnelSteps = -1; // 起点到第一个 Q 非零格的最短步数；-1 = 没找到
};

CrossMetrics crossMetrics(const Grid &grid, const QTable &table);

// 单格「是否学到东西」：任一合法动作的 Q ≠ 0。墙格恒 false。
bool stateHasQ(const Grid &grid, const QTable &table, int state);

#endif // EXT_METRICS_H
