// gridext.cpp -- 单向门 / 传送门的载入、转移与有向 BFS
#include "ext/gridext.h"

#include <cctype>
#include <fstream>
#include <iomanip>
#include <queue>
#include <sstream>

#include "config.h"

namespace
{

    void stripCr(std::string &line)
    {
        if (!line.empty() && line[line.size() - 1] == '\r')
            line.erase(line.size() - 1);
    }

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
        return ch == '#' || ch == '.' || ch == 'S' || ch == 'G' || ch == 'B' || ch == '>' ||
               ch == '<' || ch == 'T';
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

bool GridExt::loadFromText(const std::string &text, const std::string &source, std::string &err)
{
    if (text.empty())
    {
        err = "地图文件为空：" + source;
        return false;
    }

    // 先解析到 tmp，全部通过再覆盖。
    GridExt tmp;
    std::istringstream in(text);
    std::string line;
    int lineNo = 0;
    bool haveHeader = false;
    int rows = 0;
    int cols = 0;

    while (std::getline(in, line))
    {
        ++lineNo;
        stripCr(line);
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
        err = source + "：rows 与 cols 必须 >= 1";
        return false;
    }
    if (1LL * rows * cols > 10000)
    {
        err = source + "：rows*cols 超过上限 10000";
        return false;
    }

    std::vector<std::string> rowText;
    std::vector<int> rowLineNo;
    while (static_cast<int>(rowText.size()) < rows && std::getline(in, line))
    {
        ++lineNo;
        stripCr(line);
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
    while (std::getline(in, line))
    {
        ++lineNo;
        stripCr(line);
        if (!isBlank(line))
        {
            err = whereAt(source, lineNo) + "：有效行数多于声明的 rows = " + intToString(rows);
            return false;
        }
    }
    const int area = rows * cols;
    std::vector<char> cells(static_cast<std::size_t>(area), '#');
    int startCount = 0;
    int goalCount = 0;
    int portalCount = 0;
    int oneWayCount = 0;
    for (int r = 0; r < rows; ++r)
    {
        const std::string &row = rowText[static_cast<std::size_t>(r)];
        if (static_cast<int>(row.size()) != cols)
        {
            err = whereAt(source, rowLineNo[static_cast<std::size_t>(r)]) + "：第 " +
                  intToString(r) + " 行长度为 " + intToString(static_cast<int>(row.size())) +
                  "，应为 cols = " + intToString(cols);
            return false;
        }
        for (int c = 0; c < cols; ++c)
        {
            const char ch = row[static_cast<std::size_t>(c)];
            if (!isMapChar(ch))
            {
                err = whereAt(source, rowLineNo[static_cast<std::size_t>(r)]) + "：第 " +
                      intToString(r) + " 行第 " + intToString(c) + " 列是非法字符 '" + ch +
                      "'（扩展地图只允许 # . S G B > < T）";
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
            if (ch == 'T')
            {
                ++portalCount;
                if (tmp.portalA_ < 0)
                    tmp.portalA_ = s;
                else if (tmp.portalB_ < 0)
                    tmp.portalB_ = s;
            }
            if (ch == '>' || ch == '<')
                ++oneWayCount;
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
    // 传送门必须成对：1 个或 3 个都说明地图写错了，不能静默当成普通空地。
    if (portalCount != 0 && portalCount != 2)
    {
        err = source + "：传送门 T 必须成对出现（当前 " + intToString(portalCount) + " 个）";
        return false;
    }

    tmp.rows_ = rows;
    tmp.cols_ = cols;
    tmp.cells_.swap(cells);
    tmp.portalCount_ = portalCount;
    tmp.oneWayCount_ = oneWayCount;
    if (portalCount == 0)
    {
        tmp.portalA_ = -1;
        tmp.portalB_ = -1;
    }
    *this = tmp;
    return true;
}

bool GridExt::loadFromFile(const std::string &path, std::string &err)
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

bool GridExt::isWall(int s) const
{
    if (s < 0 || s >= stateCount())
        return true;
    return cells_[static_cast<std::size_t>(s)] == '#';
}

char GridExt::cellAt(int s) const
{
    if (s < 0 || s >= stateCount())
        return '#';
    return cells_[static_cast<std::size_t>(s)];
}

int GridExt::neighbor(int s, int action) const
{
    if (s < 0 || s >= stateCount() || action < 0 || action >= kActionCount)
        return -1;
    const char src = cells_[static_cast<std::size_t>(s)];
    if (src == '#')
        return -1;

    // 单向门：只能沿箭头方向离开。
    if (src == '>' && action != kActionRight)
        return -1;
    if (src == '<' && action != kActionLeft)
        return -1;

    const int r = rowOf(s) + kActionDr[action];
    const int c = colOf(s) + kActionDc[action];
    if (!inBounds(r, c))
        return -1;
    const int target = index(r, c);
    const char dst = cells_[static_cast<std::size_t>(target)];
    if (dst == '#')
        return -1;

    // 单向门：只能沿箭头方向进入。
    if (dst == '>' && action != kActionRight)
        return -1;
    if (dst == '<' && action != kActionLeft)
        return -1;

    // 传送门：踏上任意一端立即到另一端，仍然只算 1 步。
    if (dst == 'T')
        return target == portalA_ ? portalB_ : portalA_;
    return target;
}

StepResult GridExt::step(int s, int action, const Config &cfg) const
{
    StepResult result;
    result.next = s;

    const int next = neighbor(s, action);
    if (next < 0)
    {
        result.reward = cfg.wall_reward; // 与主环境一致：撞墙不结束回合
        return result;
    }

    result.next = next;
    if (next == goal_)
    {
        result.done = true;
        result.reward = cfg.goal_reward;
        return result;
    }
    result.reward = cfg.step_reward;
    return result;
}
std::string GridExt::toText() const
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

std::string GridExt::layoutHashHex() const
{
    std::ostringstream os;
    os << std::hex << std::setw(16) << std::setfill('0') << fnv1a64(toText());
    return os.str();
}

void GridExt::print(std::ostream &os) const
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

BfsResult bfsExtShortestPathWithPath(const GridExt &grid)
{
    BfsResult result;
    if (!grid.valid())
        return result;
    const int from = grid.startState();
    const int to = grid.goalState();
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

int bfsExtShortestPath(const GridExt &grid)
{
    return bfsExtShortestPathWithPath(grid).steps;
}

int bfsExtReachableCount(const GridExt &grid, int from)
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


