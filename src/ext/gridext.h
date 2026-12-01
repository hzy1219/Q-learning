// gridext.h -- 带「单向门 / 传送门」的只读环境
#ifndef EXT_GRIDEXT_H
#define EXT_GRIDEXT_H

#include <iosfwd>
#include <string>
#include <vector>

#include "grid.h" // StepResult、动作编号、BfsResult

class Config;

class GridExt
{
public:
    GridExt() = default;

    bool loadFromText(const std::string &text, const std::string &source, std::string &err);
    bool loadFromFile(const std::string &path, std::string &err);

    bool valid() const { return rows_ > 0 && cols_ > 0 && start_ >= 0 && goal_ >= 0; }
    int rows() const { return rows_; }
    int cols() const { return cols_; }
    int stateCount() const { return rows_ * cols_; }
    int startState() const { return start_; }
    int goalState() const { return goal_; }

    bool inBounds(int r, int c) const { return r >= 0 && r < rows_ && c >= 0 && c < cols_; }
    int index(int r, int c) const { return r * cols_ + c; }
    int rowOf(int s) const { return cols_ > 0 ? s / cols_ : 0; }
    int colOf(int s) const { return cols_ > 0 ? s % cols_ : 0; }

    bool isWall(int s) const;
    char cellAt(int s) const;
    // 特殊格计数（诊断 / 自测用；0 表示这张图其实是个普通网格）。
    int portalCount() const { return portalCount_; }
    int oneWayCount() const { return oneWayCount_; }

    // 有向转移：返回 -1 表示该动作被墙 / 单向门挡住（撞墙语义与 Grid::step 相同）。
    int neighbor(int s, int action) const;

    // 与 Grid::step 同签名、同语义：撞墙奖励 wall_reward 且回合继续；到终点 done；否则 step_reward。
    StepResult step(int s, int action, const Config &cfg) const;

    std::string toText() const;
    std::string layoutHashHex() const;

    // 供 BFS / 打印用（不改内部状态）。
    void print(std::ostream &os) const;

private:
    int rows_ = 0;
    int cols_ = 0;
    std::vector<char> cells_;
    int start_ = -1;
    int goal_ = -1;
    int portalA_ = -1;
    int portalB_ = -1;
    int portalCount_ = 0;
    int oneWayCount_ = 0;
};

// 有向 BFS（每一步成本 1，含传送）。不可达 -1，起终同点 0。
int bfsExtShortestPath(const GridExt &grid);
BfsResult bfsExtShortestPathWithPath(const GridExt &grid);

// 从 from 出发（按有向边）能到达的非墙格数量。
int bfsExtReachableCount(const GridExt &grid, int from);

#endif // EXT_GRIDEXT_H
