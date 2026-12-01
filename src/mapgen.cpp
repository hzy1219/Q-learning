// mapgen.cpp -- 受控地图生成器实现
#include "mapgen.h"

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iomanip>
#include <ostream>
#include <random>
#include <sstream>
#include <vector>

#ifdef _WIN32
#include <direct.h>
#else
#include <sys/stat.h>
#endif

#include "grid.h"

namespace
{

#ifdef _WIN32
    int makeDirectory(const char *path) { return _mkdir(path); }
#else
    int makeDirectory(const char *path) { return mkdir(path, 0755); }
#endif

    std::string formatFixed(double value, int precision)
    {
        std::ostringstream os;
        os << std::fixed << std::setprecision(precision) << value;
        return os.str();
    }

    // 逐级创建目录（MinGW 8.1 没有 <filesystem>，不能用 create_directories）。
    bool ensureDirectory(const std::string &raw, std::string &err)
    {
        if (raw.empty())
            return true;

        std::string path = raw;
        std::replace(path.begin(), path.end(), '\\', '/');

        std::string current;
        std::size_t i = 0;
        if (!path.empty() && path[0] == '/')
        {
            current = "/";
            i = 1;
        }
        else if (path.size() >= 2 && path[1] == ':')
        {
            current = path.substr(0, 2);
            i = 2;
        }

        while (i < path.size())
        {
            if (path[i] == '/')
            {
                ++i;
                continue;
            }
            std::size_t j = path.find('/', i);
            if (j == std::string::npos)
                j = path.size();
            if (!current.empty() && current[current.size() - 1] != '/')
                current += '/';
            current += path.substr(i, j - i);

            if (makeDirectory(current.c_str()) != 0 && errno != EEXIST)
            {
                std::ostringstream os;
                os << "无法创建目录 " << current << "（errno=" << errno << "）";
                if (errno == EACCES || errno == EPERM)
                    os << "\n       提示：该目录不可写（受限会话 / 只读模式 / 权限不足）。"
                          "可用 --out-dir 指定可写目录，例如 --out-dir=build\\maps\\gen-default。";
                err = os.str();
                return false;
            }
            i = j;
        }
        return true;
    }

    bool writeTextFile(const std::string &path, const std::string &text, std::string &err)
    {
        // 二进制模式：地图与 manifest 统一写 LF，避免 Windows 文本模式变成 CRLF。
        std::ofstream out(path.c_str(), std::ios::binary);
        if (!out)
        {
            err = "无法写入文件 " + path;
            return false;
        }
        out << text;
        if (!out)
        {
            err = "写入文件失败 " + path;
            return false;
        }
        return true;
    }

    std::string buildText(int rows, int cols, const std::vector<char> &cells)
    {
        std::ostringstream os;
        os << rows << ' ' << cols << '\n';
        for (int r = 0; r < rows; ++r)
        {
            for (int c = 0; c < cols; ++c)
                os << cells[static_cast<std::size_t>(r * cols + c)];
            os << '\n';
        }
        return os.str();
    }

    int countFreeCells(const Grid &grid)
    {
        int freeCells = 0;
        for (int s = 0; s < grid.stateCount(); ++s)
        {
            if (!grid.isWall(s))
                ++freeCells;
        }
        return freeCells;
    }

} // namespace

bool validateMapGenOptions(const MapGenOptions &opt, std::string &err)
{
    if (opt.rows < 5 || opt.cols < 5)
    {
        err = "rows/cols 必须 >= 5（要留出四周墙 + 内部 S/G 空间）";
        return false;
    }
    if (1LL * opt.rows * opt.cols > 10000)
    {
        err = "rows*cols 超过地图上限 10000";
        return false;
    }
    if (opt.count < 1)
    {
        err = "count 必须 >= 1";
        return false;
    }
    if (opt.density < 0.0 || opt.density >= 1.0)
    {
        err = "density 必须在 [0, 1) 范围内";
        return false;
    }
    if (opt.minDetour < 1.0)
    {
        err = "min-detour 必须 >= 1（曼哈顿距离是最短路的理论下限）";
        return false;
    }
    if (opt.maxDetour < 0.0)
    {
        err = "max-detour 不能为负（0 表示不设上限）";
        return false;
    }
    if (opt.maxDetour > 0.0 && opt.maxDetour < opt.minDetour)
    {
        err = "max-detour 必须为 0（不设上限）或不小于 min-detour";
        return false;
    }
    if (opt.maxAttempts < 1)
    {
        err = "max-attempts 必须 >= 1";
        return false;
    }
    if (opt.tag.empty())
    {
        err = "tag 不能为空";
        return false;
    }
    if (opt.tag.find('/') != std::string::npos || opt.tag.find('\\') != std::string::npos ||
        opt.tag.find(':') != std::string::npos)
    {
        err = "tag 不能包含路径分隔符或 ':'";
        return false;
    }
    if (opt.sg != "corners" && opt.sg != "random")
    {
        err = "sg 只能是 corners 或 random";
        return false;
    }
    if (opt.connect != "path" && opt.connect != "all")
    {
        err = "connect 只能是 path 或 all";
        return false;
    }
    return true;
}

std::string mapGenDefaultOutDir(const MapGenOptions &opt)
{
    return "data/maps/ext/gen-" + opt.tag;
}

int runMapGen(const MapGenOptions &opt, std::ostream &log, std::ostream &err)
{
    std::string genErr;
    if (!validateMapGenOptions(opt, genErr))
    {
        err << "[错误] " << genErr << '\n';
        return 1;
    }

    std::string outDir = opt.outDir.empty() ? mapGenDefaultOutDir(opt) : opt.outDir;
    while (outDir.size() > 1 &&
           (outDir[outDir.size() - 1] == '/' || outDir[outDir.size() - 1] == '\\'))
        outDir.erase(outDir.size() - 1);
    if (!ensureDirectory(outDir, genErr))
    {
        err << "[错误] " << genErr << '\n';
        return 1;
    }

    log << "[生成] 目录=" << outDir << "  尺寸=" << opt.rows << "x" << opt.cols
        << "  rho=" << formatFixed(opt.density, 2) << "  count=" << opt.count
        << "  seed=" << opt.seed << "  sg=" << opt.sg << "  connect=" << opt.connect
        << "  detour=[" << formatFixed(opt.minDetour, 2) << ", "
        << (opt.maxDetour > 0.0 ? formatFixed(opt.maxDetour, 2) : std::string("inf")) << "]\n";

    std::ostringstream manifest;
    manifest << "map_id,rows,cols,density,bfs_steps,detour_ratio,sg_manhattan,layout_hash\n";

    // 一个 rng 顺序驱动整批：同 seed + 同参数 + 同 count 必然复现同一批文件。
    std::mt19937 rng(opt.seed);
    std::uniform_real_distribution<double> unit(0.0, 1.0);
    std::uniform_int_distribution<int> pickRow(1, opt.rows - 2);
    std::uniform_int_distribution<int> pickCol(1, opt.cols - 2);

    const int interiorCount = (opt.rows - 2) * (opt.cols - 2);
    int accepted = 0;
    int failed = 0;
    int rejectedAttempts = 0;

    for (int i = 0; i < opt.count; ++i)
    {
        const unsigned int mapSeed = opt.seed + static_cast<unsigned int>(i);
        bool generated = false;

        for (int attempt = 1; attempt <= opt.maxAttempts && !generated; ++attempt)
        {
            // 1) 四周墙 + 内部空地
            std::vector<char> cells(static_cast<std::size_t>(opt.rows * opt.cols), '#');
            for (int r = 1; r < opt.rows - 1; ++r)
            {
                for (int c = 1; c < opt.cols - 1; ++c)
                    cells[static_cast<std::size_t>(r * opt.cols + c)] = '.';
            }

            // 2) S/G 采样
            int sr = 1;
            int sc = 1;
            int gr = opt.rows - 2;
            int gc = opt.cols - 2;
            if (opt.sg == "random")
            {
                do
                {
                    sr = pickRow(rng);
                    sc = pickCol(rng);
                    gr = pickRow(rng);
                    gc = pickCol(rng);
                } while (sr == gr && sc == gc);
            }

            // 3) 障碍：内部格独立采样，S/G 所在格永远保留为通路
            int obstacles = 0;
            for (int r = 1; r < opt.rows - 1; ++r)
            {
                for (int c = 1; c < opt.cols - 1; ++c)
                {
                    if ((r == sr && c == sc) || (r == gr && c == gc))
                        continue;
                    if (unit(rng) < opt.density)
                    {
                        cells[static_cast<std::size_t>(r * opt.cols + c)] = '#';
                        ++obstacles;
                    }
                }
            }
            cells[static_cast<std::size_t>(sr * opt.cols + sc)] = 'S';
            cells[static_cast<std::size_t>(gr * opt.cols + gc)] = 'G';

            // 4) 用主载入器自检 + BFS 标尺（生成器不写第二条解析路径）
            const std::string text = buildText(opt.rows, opt.cols, cells);
            Grid grid;
            std::string loadErr;
            if (!grid.loadFromText(text, "<generated>", loadErr))
            {
                err << "[内部错误] 生成器产出了非法地图：" << loadErr << '\n';
                return 1;
            }
            const int bfsSteps = bfsShortestPath(grid);
            const int manhattan =
                std::abs(grid.rowOf(grid.goalState()) - grid.rowOf(grid.startState())) +
                std::abs(grid.colOf(grid.goalState()) - grid.colOf(grid.startState()));
            const double detour =
                manhattan > 0 ? static_cast<double>(bfsSteps) / static_cast<double>(manhattan) : 1.0;

            // 5) 四条硬性约束：可达、连通、绕行度下限/上限
            bool ok = bfsSteps >= 0;
            std::string reason;
            if (!ok)
            {
                reason = "不可达";
            }
            else if (opt.connect == "all" &&
                     bfsReachableCount(grid, grid.startState()) != countFreeCells(grid))
            {
                ok = false;
                reason = "存在不可达空地";
            }
            else if (detour + 1e-9 < opt.minDetour)
            {
                ok = false;
                reason = "绕行度过低";
            }
            else if (opt.maxDetour > 0.0 && detour > opt.maxDetour + 1e-9)
            {
                ok = false;
                reason = "绕行度过高";
            }

            if (!ok)
            {
                ++rejectedAttempts;
                if (attempt == opt.maxAttempts)
                    err << "[重采样] 最后一次仍不满足：" << reason << '\n';
                continue;
            }

            // 6) 落盘 + manifest 行
            const std::string mapId =
                "g" + std::to_string(mapSeed) + "_rho" + formatFixed(opt.density, 2);
            const std::string mapPath = outDir + "/" + mapId + ".txt";
            if (!writeTextFile(mapPath, text, genErr))
            {
                err << "[错误] " << genErr << '\n';
                return 1;
            }

            const double realizedDensity = static_cast<double>(obstacles) / interiorCount;
            manifest << mapId << ',' << opt.rows << ',' << opt.cols << ','
                     << formatFixed(realizedDensity, 4) << ',' << bfsSteps << ','
                     << formatFixed(detour, 3) << ',' << manhattan << ','
                     << grid.layoutHashHex() << '\n';

            log << "[ok ] " << mapId << ".txt  bfs=" << bfsSteps
                << "  detour=" << formatFixed(detour, 3) << "  manhattan=" << manhattan
                << "  attempts=" << attempt << '\n';
            ++accepted;
            generated = true;
        }

        if (!generated)
        {
            ++failed;
            err << "[失败] g" << (opt.seed + static_cast<unsigned int>(i)) << "_rho"
                << formatFixed(opt.density, 2) << ".txt：在 " << opt.maxAttempts
                << " 次尝试内没有满足约束的布局\n";
        }
    }

    const std::string manifestPath = outDir + "/manifest.csv";
    if (!writeTextFile(manifestPath, manifest.str(), genErr))
    {
        err << "[错误] " << genErr << '\n';
        return 1;
    }

    log << "[完成] 成功 " << accepted << "/" << opt.count << "；丢弃尝试 " << rejectedAttempts
        << " 次；清单=" << manifestPath << '\n';
    return failed == 0 ? 0 : 1;
}

