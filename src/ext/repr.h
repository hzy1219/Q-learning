// repr.h -- 表示 B：相对目标偏移 + 3×3 墙位图
#ifndef EXT_REPR_H
#define EXT_REPR_H

#include <string>
#include <vector>

#include "ext/extengine.h"

class Grid;
struct Config;

int reprBStateCount(int rows, int cols);

// 返回表下标；state 是墙 / 越界时返回 -1。
//
// 注意 key 的构成：key = ((dr*(2*cols-1) + dc) * 512) + pattern，其中
// dr/dc 是「相对目标的偏移」，pattern 是当前格 3×3 邻域的墙位图。
// 在一张固定地图里，dr/dc 由 (r,c) 与目标位置唯一确定，所以它同时编码了
// 「离目标多远」和「在哪个方向」——这一点对下面 reprSingleMapConflictRate()
// 的解释很关键。
int reprBKey(const Grid &grid, int state, int rows, int cols);

struct ReprStats
{
    int freeCells = 0;
    int distinctKeys = 0;
    // 单图编码冲突率：1 - distinctKeys/freeCells。
    //
    // 这个数不能当作「表示 B 的混叠率」支持跨图结论。
    // 数学性质：固定同一张图、同一个目标时，key 里的 dr/dc 部分由格子坐标
    // 唯一反解出来（dr = goalR - r + rows-1），因此两个不同的物理格只有在
    // dr/dc 完全相同（即同一格）时才可能撞 key。也就是说，在单图内部，
    // 「不同物理格映射到相同 key」这件事**几乎必然不发生**，这个率恒等于 0
    // 或近似 0，是编码的定义使然，不是实验结论。
    // 真正有意义的指标是**跨图**冲突（同一 key 在两张图上代表的两格，其
    // 局部环境/合法动作/最优动作是否相容），见 reprCrossMapConflict()。
    double aliasRate = 0.0;
};

// 单张地图上的编码统计（只读，不跑回合）。
// 保留原名以兼容既有调用点与归档产物；含义见上面 ReprStats::aliasRate 的说明。
ReprStats reprAliasStats(const Grid &grid, int rows, int cols);

// 显式命名版本：语义与 reprAliasStats 完全相同，只是名字点明「单图」。
inline ReprStats reprSingleMapConflictRate(const Grid &grid, int rows, int cols)
{
    return reprAliasStats(grid, rows, cols);
}

// 跨图 key 冲突统计。
//
// 为什么需要它：表示 B 的承诺是「同一个 key 在不同地图上代表同一种局面，
// 因此在一张图上学到的东西可以迁移到另一张」。这个承诺只有在同一 key 对应的
// 合法动作集合、后继 key、最优动作都一致时才成立。单图混叠率为 0 完全不能
// 说明这一点，必须拿两张图的 key 表逐项比对。
//
// 这里的「最优动作」是**一个**动作：按到目标的 BFS 距离严格下降、并列时取
// 下标最小的那个（枚举顺序固定，统计因此可复现）。它不是最优动作集合，所以
// 「最优动作冲突」只说明两边各自首选的下降动作不同，不代表两个最优动作集合
// 互不相容；判读时不要把它当成功率差的成因。
struct ReprConflictStats
{
    int keysChecked = 0;      // 两图都出现过的 key 数
    int legalActionConflicts = 0; // 合法动作集合不同的 key 数
    int successorConflicts = 0;   // 某个动作下的后继 key 不同的 key 数
    int bestActionConflicts = 0;  // BFS 最优动作不同的 key 数
    int anyConflict = 0;          // 至少一项冲突的 key 数
    // anyConflict / keysChecked；keysChecked 为 0 时这里留 0，但调用方必须
    // 先看 keysChecked 是否为 0——这份 0 表示「没有分母」，不表示「没有冲突」。
    double conflictRate = 0.0;
};

// base / other 为两张地图（rows/cols 必须与各自地图尺寸一致）。
// 只统计两图都出现、且都合法的 key；无重叠 key 时各计数为 0、rate 为 0。
ReprConflictStats reprCrossMapConflict(const Grid &base, const Grid &other, int baseRows,
                                       int baseCols, int otherRows, int otherCols);

struct ReprMetrics
{
    int reachable = 0;
    int covered = 0;
    double coverage = 0.0; // 可达格里「该状态的 Q 非零」的比例（跨图复用率）
    int freeCells = 0;
    int distinctKeys = 0;
    double aliasRate = 0.0;
};

// 与 crossMetrics 同口径，但用表示 B 的 key 查表。
ReprMetrics reprMetrics(const Grid &grid, const ExtTable &table, int rows, int cols);

#endif // EXT_REPR_H
