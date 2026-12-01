#include "grid.h"

#include <cctype>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <ostream>
#include <queue>
#include <sstream>
#include <utility>

#include "config.h" // StepResult Grid::step() 的奖励数值来自 Config

const int kActionDr[kActionCount] = {-1, +1, 0, 0};
const int kActionDc[kActionCount] = {0, 0, -1, +1};

namespace
{

    void stripCarriageReturn(std::string &line)
    {
        if (!line.empty() && line[line.size() - 1] == '\r')
            line.erase(line.size() - 1);
    }

    // 「完全空白行」才跳过：含空格的残缺行仍然要参与行长度校验，
    // 否则手画地图里多打的空格会被静默吞掉。
    bool isBlank(const std::string &line)
    {
        for (std::size_t i = 0; i < line.size(); ++i)
        {
            if (!std::isspace(static_cast<unsigned char>(line[i])))
                return false;
        }
        return true;
    }

    bool isMapChar(char ch)
    {
        return ch == '#' || ch == '.' || ch == 'S' || ch == 'G' || ch == 'B';
    }

    std::string whereAt(const std::string &source, int lineNo)
    {
        std::ostringstream os;
        os << source << " 第 " << lineNo << " 行";
        return os.str();
    }

    std::string intToString(int value)
    {
        std::ostringstream os;
        os << value;
        return os.str();
    }

} // namespace

char actionLetter(int action)
{
    switch (action)
    {
    case kActionUp:
        return 'U';
    case kActionDown:
        return 'D';
    case kActionLeft:
        return 'L';
    case kActionRight:
        return 'R';
    default:
        // 越界动作只可能来自程序缺陷。返回 '?' 而不抛异常，但先落一条诊断，
        // 免得输出里出现莫名其妙的 '?' 却查不到来源。
        std::cerr << "[警告] actionLetter() 收到非法动作编号 " << action << "（应为 0-"
                  << (kActionCount - 1) << "），已按 '?' 显示。\n";
        return '?';
    }
}

bool Grid::loadFromText(const std::string &text, const std::string &source, std::string &err)
{
    if (text.empty())
    {
        err = "地图文件为空：" + source;
        return false;
    }

    // 先解析到 tmp，全部通过后才覆盖 *this：失败时内存中的旧地图保持可用。
    Grid tmp;
    std::istringstream in(text);
    std::string line;
    int lineNo = 0;
    bool haveHeader = false;
    int rows = 0;
    int cols = 0;

    // 跳过文件开头的空白行，找 rows cols 首行。
    while (std::getline(in, line))
    {
        ++lineNo;
        stripCarriageReturn(line);
        if (isBlank(line))
            continue;

        std::istringstream header(line);
        int r = 0;
        int c = 0;
        char extra = '\0';
        if (!(header >> r >> c) || (header >> extra))
        {
            err = whereAt(source, lineNo) + "：首行必须是两个整数 rows cols";
            return false;
        }
        rows = r;
        cols = c;
        haveHeader = true;
        break;
    }
    if (!haveHeader)
    {
        err = source + "：空文件（没有有效的 rows cols 首行）";
        return false;
    }
    if (rows < 1 || cols < 1)
    {
        err = source + "：rows 与 cols 必须 >= 1（收到 " + intToString(rows) + " " +
              intToString(cols) + "）";
        return false;
    }
    const long long area = 1LL * rows * cols;
    if (area > 10000)
    {
        err = source + "：rows*cols = " + intToString(rows) + "*" + intToString(cols) +
              " 超过上限 10000";
        return false;
    }

    std::vector<std::string> rowText;
    std::vector<int> rowLineNo;
    while (static_cast<int>(rowText.size()) < rows && std::getline(in, line))
    {
        ++lineNo;
        stripCarriageReturn(line);
        if (isBlank(line))
            continue;
        rowText.push_back(line);
        rowLineNo.push_back(lineNo);
    }
    if (static_cast<int>(rowText.size()) != rows)
    {
        err = source + "：有效行数只有 " + intToString(static_cast<int>(rowText.size())) +
              "，少于声明的 rows = " + intToString(rows);
        return false;
    }

    // 多出来的非空白行同样是格式错误：不能让「声明 3 行却写 4 行」静默通过。
    while (std::getline(in, line))
    {
        ++lineNo;
        stripCarriageReturn(line);
        if (!isBlank(line))
        {
            err = whereAt(source, lineNo) + "：有效行数多于声明的 rows = " + intToString(rows) +
                  "（多出的第一行在这里）";
            return false;
        }
    }

    std::vector<char> cells(static_cast<std::size_t>(area), '#');
    int startCount = 0;
    int goalCount = 0;
    for (int r = 0; r < rows; ++r)
    {
        const std::string &row = rowText[static_cast<std::size_t>(r)];
        if (static_cast<int>(row.size()) != cols)
        {
            err = whereAt(source, rowLineNo[static_cast<std::size_t>(r)]) + "：地图第 " +
                  intToString(r) + " 行长度为 " + intToString(static_cast<int>(row.size())) +
                  "，应为 cols = " + intToString(cols);
            return false;
        }
        for (int c = 0; c < cols; ++c)
        {
            const char ch = row[static_cast<std::size_t>(c)];
            if (!isMapChar(ch))
            {
                err = whereAt(source, rowLineNo[static_cast<std::size_t>(r)]) + "：地图第 " +
                      intToString(r) + " 行第 " + intToString(c) + " 列是非法字符 '" + ch +
                      "'（只允许 # . S G B）";
                return false;
            }
            const int s = r * cols + c;
            cells[static_cast<std::size_t>(s)] = ch;
            if (ch == 'S' || ch == 'B')
            {
                ++startCount;
                tmp.start_ = s;
            }
            if (ch == 'G' || ch == 'B')
            {
                ++goalCount;
                tmp.goal_ = s;
            }
        }
    }

    if (startCount == 0)
    {
        err = source + "：没有起点标记（S 或 B）";
        return false;
    }
    if (startCount > 1)
    {
        err = source + "：起点标记多于一个（S/B 共 " + intToString(startCount) + " 个）";
        return false;
    }
    if (goalCount == 0)
    {
        err = source + "：没有终点标记（G 或 B）";
        return false;
    }
    if (goalCount > 1)
    {
        err = source + "：终点标记多于一个（G/B 共 " + intToString(goalCount) + " 个）";
        return false;
    }

    tmp.rows_ = rows;
    tmp.cols_ = cols;
    tmp.cells_.swap(cells);
    *this = std::move(tmp);
    return true;
}

bool Grid::loadFromFile(const std::string &path, std::string &err)
{
    std::ifstream in(path.c_str(), std::ios::binary);
    if (!in)
    {
        err = "无法打开地图文件 " + path + "（文件不存在或无法读取）";
        return false;
    }

    std::ostringstream buffer;
    buffer << in.rdbuf();
    if (in.bad())
    {
        err = "读取地图文件失败：" + path;
        return false;
    }
    return loadFromText(buffer.str(), path, err);
}

bool Grid::isWall(int s) const
{
    if (s < 0 || s >= stateCount())
        return true;
    return cells_[static_cast<std::size_t>(s)] == '#';
}

bool Grid::isWall(int r, int c) const
{
    if (!inBounds(r, c))
        return true;
    return cells_[static_cast<std::size_t>(index(r, c))] == '#';
}

char Grid::cellAt(int s) const
{
    if (s < 0 || s >= stateCount())
        return '#';
    return cells_[static_cast<std::size_t>(s)];
}

int Grid::neighbor(int s, int action) const
{
    if (s < 0 || s >= stateCount() || action < 0 || action >= kActionCount)
        return -1;
    if (isWall(s))
        return -1;

    const int r = rowOf(s) + kActionDr[action];
    const int c = colOf(s) + kActionDc[action];
    if (!inBounds(r, c) || isWall(r, c))
        return -1;
    return index(r, c);
}

StepResult Grid::step(int s, int action, const Config &cfg) const
{
    StepResult result;
    result.next = s; // 撞墙/非法输入的默认结果：位置不变

    const int next = neighbor(s, action);
    if (next < 0)
    {
        result.reward = cfg.wall_reward; // 撞墙不结束回合
        return result;
    }

    result.next = next;
    if (next == goal_)
    {
        result.done = true; // 终态，回合层不再乘 γ
        result.reward = cfg.goal_reward;
        return result;
    }

    result.reward = cfg.step_reward;
    return result;
}

void Grid::print(std::ostream &os) const
{
    if (rows_ <= 0 || cols_ <= 0)
    {
        os << "（空地图）\n";
        return;
    }

    os << "     ";
    for (int c = 0; c < cols_; ++c)
        os << std::setw(3) << c;
    os << '\n';
    for (int r = 0; r < rows_; ++r)
    {
        os << std::setw(3) << r << "  ";
        for (int c = 0; c < cols_; ++c)
            os << std::setw(3) << cells_[static_cast<std::size_t>(index(r, c))];
        os << '\n';
    }
}

std::string Grid::toText() const
{
    std::ostringstream os;
    os << rows_ << ' ' << cols_ << '\n';
    for (int r = 0; r < rows_; ++r)
    {
        for (int c = 0; c < cols_; ++c)
            os << cells_[static_cast<std::size_t>(index(r, c))];
        os << '\n';
    }
    return os.str();
}

std::uint64_t Grid::layoutHash() const
{
    return fnv1a64(toText());
}

std::string Grid::layoutHashHex() const
{
    std::ostringstream os;
    os << std::hex << std::setw(16) << std::setfill('0') << layoutHash();
    return os.str();
}

BfsResult bfsShortestPathWithPath(const Grid &grid, int from, int to)
{
    BfsResult result;
    if (!grid.valid() || from < 0 || from >= grid.stateCount() || to < 0 ||
        to >= grid.stateCount())
        return result;
    if (grid.isWall(from) || grid.isWall(to))
        return result;
    if (from == to)
    {
        result.steps = 0;
        result.path.push_back(from);
        return result;
    }

    const std::size_t count = static_cast<std::size_t>(grid.stateCount());
    std::vector<int> parent(count, -1);
    std::vector<char> seen(count, 0);
    std::queue<int> frontier;

    frontier.push(from);
    seen[static_cast<std::size_t>(from)] = 1;
    parent[static_cast<std::size_t>(from)] = from;

    bool found = false;
    while (!frontier.empty() && !found)
    {
        const int s = frontier.front();
        frontier.pop();
        // 固定按 U/D/L/R 枚举：同一张图的 BFS 路径与动作序列可复现。
        for (int a = 0; a < kActionCount; ++a)
        {
            const int next = grid.neighbor(s, a);
            if (next < 0 || seen[static_cast<std::size_t>(next)])
                continue;
            seen[static_cast<std::size_t>(next)] = 1;
            parent[static_cast<std::size_t>(next)] = s;
            if (next == to)
            {
                found = true;
                break;
            }
            frontier.push(next);
        }
    }
    if (!found)
        return result;

    std::vector<int> reversed;
    for (int s = to;; s = parent[static_cast<std::size_t>(s)])
    {
        reversed.push_back(s);
        if (s == from)
            break;
    }
    result.path.assign(reversed.rbegin(), reversed.rend());
    result.steps = static_cast<int>(result.path.size()) - 1;
    return result;
}

BfsResult bfsShortestPathWithPath(const Grid &grid)
{
    if (!grid.valid())
        return BfsResult();
    return bfsShortestPathWithPath(grid, grid.startState(), grid.goalState());
}

int bfsShortestPath(const Grid &grid)
{
    return bfsShortestPathWithPath(grid).steps;
}

int bfsReachableCount(const Grid &grid, int from)
{
    if (!grid.valid() || from < 0 || from >= grid.stateCount() || grid.isWall(from))
        return 0;

    const std::size_t count = static_cast<std::size_t>(grid.stateCount());
    std::vector<char> seen(count, 0);
    std::queue<int> frontier;
    frontier.push(from);
    seen[static_cast<std::size_t>(from)] = 1;

    int reachable = 0;
    while (!frontier.empty())
    {
        const int s = frontier.front();
        frontier.pop();
        ++reachable;
        for (int a = 0; a < kActionCount; ++a)
        {
            const int next = grid.neighbor(s, a);
            if (next < 0 || seen[static_cast<std::size_t>(next)])
                continue;
            seen[static_cast<std::size_t>(next)] = 1;
            frontier.push(next);
        }
    }
    return reachable;
}

std::string pathToActions(const Grid &grid, const std::vector<int> &path)
{
    if (path.size() < 2)
        return std::string();

    std::string out;
    for (std::size_t i = 1; i < path.size(); ++i)
    {
        int action = -1;
        for (int a = 0; a < kActionCount; ++a)
        {
            if (grid.neighbor(path[i - 1], a) == path[i])
            {
                action = a;
                break;
            }
        }
        if (action < 0)
            return std::string(); // 非法路径整体作废，避免输出半截动作序列
        if (!out.empty())
            out += ';';
        out += actionLetter(action);
    }
    return out;
}

std::string pathToCoordinates(const Grid &grid, const std::vector<int> &path)
{
    if (path.empty())
        return std::string();

    std::ostringstream os;
    for (std::size_t i = 0; i < path.size(); ++i)
    {
        if (i != 0)
            os << " -> ";
        os << '(' << grid.rowOf(path[i]) << ',' << grid.colOf(path[i]) << ')';
    }
    return os.str();
}

std::uint64_t fnv1a64(const std::string &text)
{
    std::uint64_t hash = 14695981039346656037ULL;
    for (std::size_t i = 0; i < text.size(); ++i)
    {
        hash ^= static_cast<unsigned char>(text[i]);
        hash *= 1099511628211ULL;
    }
    return hash;
}
