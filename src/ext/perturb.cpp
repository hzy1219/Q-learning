// perturb.cpp -- G1/G2 的受控地图变体生成
#include "ext/perturb.h"

#include <algorithm>
#include <cmath>
#include <iomanip>
#include <iostream>
#include <random>
#include <set>
#include <sstream>
#include <vector>

#include "ext/pathutil.h"
#include "grid.h"

namespace
{

    bool isG1Level(const std::string &level)
    {
        return level == "g1a" || level == "g1b" || level == "g1c";
    }

    std::string textFromCells(int rows, int cols, const std::vector<char> &cells)
    {
        std::ostringstream os;
        os << rows << ' ' << cols << '\n';
        for (int r = 0; r < rows; ++r)
        {
            for (int c = 0; c < cols; ++c)
                os << cells[static_cast<std::size_t>(r) * static_cast<std::size_t>(cols) + static_cast<std::size_t>(c)];
            os << '\n';
        }
        return os.str();
    }

    // 载入变体并跑 BFS；只有「格式合法 + 终点可达」才算通过。
    bool variantReachable(const std::vector<char> &cells, int rows, int cols, int &bfsSteps,
                          std::string &why)
    {
        Grid probe;
        if (!probe.loadFromText(textFromCells(rows, cols, cells), "<variant>", why))
            return false;
        bfsSteps = bfsShortestPath(probe);
        if (bfsSteps < 0)
        {
            why = "终点不可达";
            return false;
        }
        return true;
    }

    template <typename T>
    void shuffleVector(std::vector<T> &items, std::mt19937 &rng)
    {
        for (std::size_t i = items.size(); i > 1; --i)
        {
            std::uniform_int_distribution<std::size_t> pick(0, i - 1);
            std::swap(items[i - 1], items[pick(rng)]);
        }
    }

    int manhattan(const Grid &grid, int a, int b)
    {
        return std::abs(grid.rowOf(a) - grid.rowOf(b)) + std::abs(grid.colOf(a) - grid.colOf(b));
    }

    // 从一组源点出发的多源 BFS，返回每个可达格的最短步数（不可达 -1）。
    std::vector<int> bfsDistances(const Grid &grid, const std::vector<int> &sources)
    {
        std::vector<int> dist(static_cast<std::size_t>(grid.stateCount()), -1);
        std::vector<int> frontier;
        for (std::size_t i = 0; i < sources.size(); ++i)
        {
            dist[static_cast<std::size_t>(sources[i])] = 0;
            frontier.push_back(sources[i]);
        }
        for (std::size_t head = 0; head < frontier.size(); ++head)
        {
            const int s = frontier[head];
            for (int a = 0; a < kActionCount; ++a)
            {
                const int next = grid.neighbor(s, a);
                if (next < 0 || dist[static_cast<std::size_t>(next)] >= 0)
                    continue;
                dist[static_cast<std::size_t>(next)] = dist[static_cast<std::size_t>(s)] + 1;
                frontier.push_back(next);
            }
        }
        return dist;
    }

    struct VariantStats
    {
        int changedCells = 0;   // 字符不同的格数（G1 移动 S 记 2）
        int changedOnPath = 0;  // 落在旧最优路径上的改动格数（G1：新起点是否在旧路径上）
    };

    int countCharDiff(const std::vector<char> &a, const std::vector<char> &b)
    {
        int n = 0;
        for (std::size_t i = 0; i < a.size(); ++i)
        {
            if (a[i] != b[i])
                ++n;
        }
        return n;
    }

    // 写一张图 + 收集 manifest 行。失败返回 false。
    bool emitMap(const std::string &outDir, const std::string &mapId, const std::string &level,
                 int rows, int cols, const std::vector<char> &cells, const VariantStats &stats,
                 int bfsSteps, const std::vector<char> &baseCells, std::ostringstream &manifest,
                 std::ostream &log, std::string &err)
    {
        const std::string path = outDir + "/" + mapId + ".txt";
        if (!writeTextFile(path, textFromCells(rows, cols, cells), err))
            return false;

        Grid written;
        if (!written.loadFromFile(path, err))
            return false;

        const int changed = countCharDiff(baseCells, cells);
        manifest << mapId << ',' << level << ',' << rows << ',' << cols << ',' << changed << ','
                 << stats.changedOnPath << ',' << bfsSteps << ',' << written.layoutHashHex()
                 << '\n';
        log << "[变体] " << path << "  " << level << "  改动格数=" << changed
            << "  旧路径上=" << stats.changedOnPath << "  BFS=" << bfsSteps << '\n';
        return true;
    }

} // namespace

bool validatePerturbOptions(const PerturbOptions &opt, std::string &err)
{
    if (opt.level != "g1a" && opt.level != "g1b" && opt.level != "g1c" && opt.level != "l1" &&
        opt.level != "l2" && opt.level != "l3")
    {
        err = "level 必须是 g1a|g1b|g1c|l1|l2|l3（收到 '" + opt.level + "'）";
        return false;
    }
    if (opt.basePath.empty())
    {
        err = "必须给 --base=<基准地图>";
        return false;
    }
    if (!opt.g1Id.empty())
    {
        if (!isG1Level(opt.level))
        {
            err = "--g1-id 只对 g1a|g1b|g1c 有效（多基准 G1 用）";
            return false;
        }
        if (opt.g1Id.find('/') != std::string::npos || opt.g1Id.find('\\') != std::string::npos ||
            opt.g1Id.find('.') != std::string::npos)
        {
            err = "--g1-id 不能包含路径分隔符或点（收到 '" + opt.g1Id + "'）";
            return false;
        }
    }
    if (!isG1Level(opt.level) && opt.count <= 0)
    {
        err = "count 必须是正整数";
        return false;
    }
    if (opt.maxAttempts <= 0)
    {
        err = "max-attempts 必须是正整数";
        return false;
    }
    return true;
}

std::string perturbDefaultOutDir(const PerturbOptions &opt)
{
    if (isG1Level(opt.level))
        return "data/maps/ext/g1/" + opt.level;
    return "data/maps/ext/g2/" + std::string(1, static_cast<char>(opt.level[0] - 'a' + 'A')) +
           opt.level.substr(1);
}

int runPerturb(const PerturbOptions &opt, std::ostream &log, std::ostream &err)
{
    Grid base;
    std::string loadErr;
    if (!base.loadFromFile(opt.basePath, loadErr))
    {
        err << "[错误] 基准地图载入失败：" << loadErr << '\n';
        return 1;
    }

    const BfsResult basePath = bfsShortestPathWithPath(base);
    if (basePath.steps < 0 || basePath.path.size() < 2)
    {
        err << "[错误] 基准图必须 S→G 可达且至少一步（当前 BFS=" << basePath.steps << "）\n";
        return 1;
    }

    std::vector<char> baseCells(static_cast<std::size_t>(base.stateCount()));
    for (int s = 0; s < base.stateCount(); ++s)
        baseCells[static_cast<std::size_t>(s)] = base.cellAt(s);

    std::vector<char> onPath(static_cast<std::size_t>(base.stateCount()), 0);
    for (std::size_t i = 0; i < basePath.path.size(); ++i)
        onPath[static_cast<std::size_t>(basePath.path[i])] = 1;

    const std::string outDir = opt.outDir.empty() ? perturbDefaultOutDir(opt) : opt.outDir;
    std::string dirErr;
    if (!ensureDirectory(outDir, dirErr))
    {
        err << "[错误] " << dirErr << '\n';
        return 1;
    }

    log << "[扰动] 基准=" << opt.basePath << "  level=" << opt.level << "  输出=" << outDir
        << "  seed=" << opt.seed << "  BFS=" << basePath.steps << '\n';

    std::ostringstream manifest;
    manifest << "map_id,level,rows,cols,changed_cells,changed_on_path,bfs_steps,layout_hash\n";

    if (isG1Level(opt.level))
    {
        const int oldStart = base.startState();
        const int oldGoal = base.goalState();

        // 三档选点的确定性规则（同 seed 同基准图必然得到同一张变体图）。
        int newStart = -1;
        if (opt.level == "g1a")
        {
            // 旧最优路径的中段：沿路径的 Q 是否可直接用。
            std::size_t mid = basePath.path.size() / 2;
            if (mid == 0 || static_cast<int>(basePath.path[mid]) == oldStart ||
                static_cast<int>(basePath.path[mid]) == oldGoal)
                mid = 1;
            newStart = basePath.path[mid];
        }
        else if (opt.level == "g1b")
        {
            // 旧路径两端 1–2 格内的空地：邻近外推是否有效。
            for (int s = 0; s < base.stateCount() && newStart < 0; ++s)
            {
                if (s == oldStart || s == oldGoal || base.isWall(s) || onPath[static_cast<std::size_t>(s)])
                    continue;
                const int d0 = manhattan(base, s, basePath.path.front());
                const int d1 = manhattan(base, s, basePath.path.back());
                if ((d0 >= 1 && d0 <= 2) || (d1 >= 1 && d1 <= 2))
                    newStart = s;
            }
        }
        else
        {
            // 离旧最优路径最远的空地：零信息 / 最少信息的状态。
            const std::vector<int> dist = bfsDistances(base, basePath.path);
            int best = -1;
            for (int s = 0; s < base.stateCount(); ++s)
            {
                if (s == oldStart || s == oldGoal || base.isWall(s))
                    continue;
                const int d = dist[static_cast<std::size_t>(s)];
                if (d > best)
                {
                    best = d;
                    newStart = s;
                }
            }
            if (best <= 0)
                newStart = -1;
        }

        if (newStart < 0)
        {
            err << "[错误] 在基准图上找不到合适的 G1 起点（level=" << opt.level << "）\n";
            return 1;
        }

        std::vector<char> cells = baseCells;
        cells[static_cast<std::size_t>(oldStart)] = '.';
        cells[static_cast<std::size_t>(newStart)] = 'S';

        int bfsSteps = 0;
        std::string why;
        if (!variantReachable(cells, base.rows(), base.cols(), bfsSteps, why))
        {
            err << "[错误] G1 变体不可用：" << why << '\n';
            return 1;
        }

        VariantStats stats;
        stats.changedOnPath = onPath[static_cast<std::size_t>(newStart)] ? 1 : 0;
        const std::string mapId = opt.g1Id.empty() ? opt.level : opt.g1Id;
        if (!emitMap(outDir, mapId, opt.level, base.rows(), base.cols(), cells, stats, bfsSteps,
                     baseCells, manifest, log, dirErr))
        {
            err << "[错误] " << dirErr << '\n';
            return 1;
        }

        const std::string manifestPath = outDir + "/manifest.csv";
        if (!writeTextFile(manifestPath, manifest.str(), dirErr))
        {
            err << "[错误] " << dirErr << '\n';
            return 1;
        }
        log << "[清单] " << manifestPath << "（1 行数据）\n";
        return 0;
    }

    std::vector<int> pathFree;    // 旧最优路径上的非端点格
    std::vector<int> nonPathFree; // 路径之外的空地
    std::vector<int> interior;    // 内部格（不含 S/G），L3 重排用
    int interiorWalls = 0;
    for (int s = 0; s < base.stateCount(); ++s)
    {
        if (base.isWall(s))
            continue;
        if (s != base.startState() && s != base.goalState())
        {
            if (onPath[static_cast<std::size_t>(s)])
                pathFree.push_back(s);
            else
                nonPathFree.push_back(s);
        }
    }
    for (int r = 1; r < base.rows() - 1; ++r)
    {
        for (int c = 1; c < base.cols() - 1; ++c)
        {
            const int s = base.index(r, c);
            if (s == base.startState() || s == base.goalState())
                continue;
            // 候选必须包含基准墙格本身，否则 L3 只会「加墙」而不是「重排」：
            // 旧写法跳过墙格，导致 17 个空地再抽 6 面墙（总 12 面），连通率仅约 4.5%。
            if (base.isWall(s))
                ++interiorWalls;
            interior.push_back(s);
        }
    }

    if (nonPathFree.empty() || (opt.level == "l2" && pathFree.empty()) ||
        (opt.level == "l3" && (interior.empty() || interiorWalls <= 0)))
    {
        err << "[错误] 基准图结构不满足 level=" << opt.level << " 的扰动条件\n";
        return 1;
    }

    int failures = 0;
    // 同批去重：两张 layout_hash 相同的图会重复计权（selftest_p5 断言 20 张必须互不相同）。
    std::set<std::uint64_t> emittedHashes;
    for (int i = 0; i < opt.count; ++i)
    {
        const unsigned int mapSeed = opt.seed + static_cast<unsigned int>(i);
        std::mt19937 rng(mapSeed);

        std::vector<char> cells;
        VariantStats stats;
        int bfsSteps = 0;
        bool done = false;
        std::string lastWhy = "未尝试";

        for (int attempt = 0; attempt < opt.maxAttempts && !done; ++attempt)
        {
            cells = baseCells;
            stats = VariantStats();

            if (opt.level == "l1")
            {
                // 改 1–2 格，且都不在旧最优路径上。
                std::vector<int> pool = nonPathFree;
                shuffleVector(pool, rng);
                const int k = 1 + static_cast<int>(rng() % 2u);
                for (int j = 0; j < k && j < static_cast<int>(pool.size()); ++j)
                {
                    cells[static_cast<std::size_t>(pool[static_cast<std::size_t>(j)])] = '#';
                    ++stats.changedCells;
                }
            }
            else if (opt.level == "l2")
            {
                // 改 3–5 格，其中至少 1 格在旧最优路径上。
                const int k = 3 + static_cast<int>(rng() % 3u);
                const int maxPathPicks = std::min<int>(k, static_cast<int>(pathFree.size()));
                const int pathPicks = 1 + static_cast<int>(rng() % static_cast<unsigned int>(maxPathPicks));

                std::vector<int> pool = pathFree;
                shuffleVector(pool, rng);
                for (int j = 0; j < pathPicks; ++j)
                {
                    cells[static_cast<std::size_t>(pool[static_cast<std::size_t>(j)])] = '#';
                    ++stats.changedCells;
                    ++stats.changedOnPath;
                }

                std::vector<int> rest = nonPathFree;
                shuffleVector(rest, rng);
                for (int j = 0; j < k - pathPicks && j < static_cast<int>(rest.size()); ++j)
                {
                    cells[static_cast<std::size_t>(rest[static_cast<std::size_t>(j)])] = '#';
                    ++stats.changedCells;
                }
            }
            else
            {
                // L3：内部墙数不变、位置重抽（同密度重排）。
                // 先把内部格全部清成空地（含基准墙格），再从候选里抽同样多的墙。
                for (std::size_t j = 0; j < interior.size(); ++j)
                    cells[static_cast<std::size_t>(interior[j])] = '.';
                std::vector<int> pool = interior;
                shuffleVector(pool, rng);
                for (int j = 0; j < interiorWalls && j < static_cast<int>(pool.size()); ++j)
                    cells[static_cast<std::size_t>(pool[static_cast<std::size_t>(j)])] = '#';
                cells[static_cast<std::size_t>(base.startState())] = 'S';
                cells[static_cast<std::size_t>(base.goalState())] = 'G';
                stats.changedCells = countCharDiff(baseCells, cells);
            }

            std::string why;
            if (!variantReachable(cells, base.rows(), base.cols(), bfsSteps, why))
            {
                lastWhy = why;
                continue;
            }
            if (opt.level == "l3" && stats.changedCells < 8)
            {
                lastWhy = "差异格数 < 8（不够「全图变化」）";
                continue;
            }
            // 去重必须在最后一步：前面的可达性 / 差异格数约束都过了，才谈「这张图和已生成的是否重复」。
            const std::uint64_t layoutHash =
                fnv1a64(textFromCells(base.rows(), base.cols(), cells));
            if (emittedHashes.find(layoutHash) != emittedHashes.end())
            {
                lastWhy = "与同批已生成的图重复（layout_hash 相同）";
                continue;
            }
            emittedHashes.insert(layoutHash);
            done = true;
        }

        if (!done)
        {
            err << "[错误] 第 " << i << " 张图在 " << opt.maxAttempts << " 次内没有满足约束（"
                << lastWhy << "）\n";
            ++failures;
            continue;
        }

        std::ostringstream id;
        id << 'g' << mapSeed;
        if (!emitMap(outDir, id.str(), opt.level, base.rows(), base.cols(), cells, stats, bfsSteps,
                     baseCells, manifest, log, dirErr))
        {
            err << "[错误] " << dirErr << '\n';
            ++failures;
            continue;
        }
    }

    const std::string manifestPath = outDir + "/manifest.csv";
    if (!writeTextFile(manifestPath, manifest.str(), dirErr))
    {
        err << "[错误] " << dirErr << '\n';
        return 1;
    }
    log << "[清单] " << manifestPath << '\n';
    return failures == 0 ? 0 : 1;
}
