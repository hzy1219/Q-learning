// grid.h -- 地图（只读环境）与 BFS 基准
#ifndef GRID_H
#define GRID_H

#include <cstdint>
#include <iosfwd>
#include <string>
#include <vector>

struct Config; // step() 只需要奖励数值，定义见 config.h（不在头文件里引入整份配置）

const int kActionCount = 4;
const int kActionUp = 0;
const int kActionDown = 1;
const int kActionLeft = 2;
const int kActionRight = 3;

extern const int kActionDr[kActionCount];
extern const int kActionDc[kActionCount];

// 动作字母：U / D / L / R（CSV 的 path 列与演示输出共用）。
char actionLetter(int action);

// BFS 结果：steps = -1 表示不可达；可达时 path 含 from 与 to。
struct BfsResult
{
    int steps = -1;
    std::vector<int> path;
};

// 单步转移结果。
// * next == 当前位置 表示撞墙（位置不变 + wall_reward + 回合不结束）；
// * done = true 表示到达终点（不 bootstrap）；
//   * truncated 由回合层（trainer.cpp）在步数耗尽时置位——环境不知道回合预算，
//     所以 Grid::step() 返回的这一位恒为 false。
struct StepResult
{
    int next = -1;
    double reward = 0.0;
    bool done = false;
    bool truncated = false;
};

// 网格地图。所有读接口对非法下标都返回安全的默认值，调用方不必先校验；
// 写接口只有 loadFromText / loadFromFile，失败时保持原地图不变。
class Grid
{
public:
    Grid() = default;

    // 从内存文本载入。source 只用于错误信息（文件名或 "<string>"）。
    // 失败返回 false，err 给出「来源 + 位置 + 原因」，*this 不变。
    bool loadFromText(const std::string &text, const std::string &source, std::string &err);

    // 从文件载入。路径不存在 / 空文件 / 任一格式错误都走同一条错误通道。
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

    // 越界一律按墙处理；s 非法时也返回 true（避免调用方额外判空）。
    bool isWall(int s) const;
    bool isWall(int r, int c) const;

    // 非法下标返回 '#'，便于打印诊断而不越界。
    char cellAt(int s) const;

    // 执行动作后的下一个状态；越界 / 撞墙 / 非法动作一律返回 -1。
    int neighbor(int s, int action) const;

    // 单步转移。
    //   撞墙或动作非法 → next == s、reward == cfg.wall_reward、done == false；
    //   到达终点       → done == true、reward == cfg.goal_reward（不 bootstrap）；
    //   其余           → next == neighbor(s,a)、reward == cfg.step_reward。
    // truncated 恒为 false：它由回合层在步数耗尽时置位（见 StepResult 注释）。
    StepResult step(int s, int action, const Config &cfg) const;

    // 按文件格式打印：列号表头 + 行号 + 每格 3 字符宽，控制台可读。
    void print(std::ostream &os) const;

    // 规范化地图文本：`<rows> <cols>\n` + 每行 + `\n`，统一 LF。
    // 既是存档/哈希的输入，也是生成器落盘的内容。
    std::string toText() const;

    // FNV-1a 64 位布局哈希：跨编译器稳定，不能用 std::hash。
    std::uint64_t layoutHash() const;
    std::string layoutHashHex() const;

private:
    int rows_ = 0;
    int cols_ = 0;
    std::vector<char> cells_;
    int start_ = -1;
    int goal_ = -1;
};

// BFS 最短路：不可达 -1、起终点相同 0。
int bfsShortestPath(const Grid &grid);

// 需要路径时用本函数；path 按 U/D/L/R 顺序选择，结果确定。
BfsResult bfsShortestPathWithPath(const Grid &grid);
BfsResult bfsShortestPathWithPath(const Grid &grid, int from, int to);

// 从 from 出发能走到的非墙格数量（生成器的全连通约束用）。
int bfsReachableCount(const Grid &grid, int from);

// `U;R;R;D` 形式；path 为空或非法时返回空串。
std::string pathToActions(const Grid &grid, const std::vector<int> &path);

// `(1,1) -> (1,2) -> ...` 形式；path 为空时返回空串。
std::string pathToCoordinates(const Grid &grid, const std::vector<int> &path);

// FNV-1a 64 位（offset basis 14695981039346656037，prime 1099511628211）。
std::uint64_t fnv1a64(const std::string &text);

#endif // GRID_H
