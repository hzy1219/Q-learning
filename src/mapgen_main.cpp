// mapgen_main.cpp -- 地图生成器命令行入口（独立目标 mapgen.exe）
#include <cstdlib>
#include <iostream>
#include <sstream>
#include <string>

#ifdef _WIN32
#include <windows.h>
#endif

#include "launch.h"
#include "mapgen.h"

namespace
{

    void printUsage()
    {
        std::cout
            << "用法: mapgen.exe [选项]\n"
               "  --rows=<n>           完整地图行数（含四周墙），默认 7，>= 5\n"
               "  --cols=<n>           完整地图列数（含四周墙），默认 7，>= 5\n"
               "  --count=<n>          本批生成张数，默认 5\n"
               "  --seed=<n>           基础种子，默认 1；第 i 张图文件名用 seed+i\n"
               "  --density=<rho>      内部障碍密度，默认 0.20，范围 [0, 1)\n"
               "  --min-detour=<r>     最小绕行度 bfs/曼哈顿，默认 1.0，>= 1\n"
               "  --max-detour=<r>     最大绕行度，默认 0（不设上限）\n"
               "  --max-attempts=<n>   单张图最多重采样次数，默认 2000\n"
               "  --tag=<name>         输出目录后缀：data/maps/ext/gen-<tag>/，默认 default\n"
               "  --out-dir=<path>     直接指定输出目录（覆盖 --tag 的默认目录）\n"
               "  --sg=corners|random  起终点策略，默认 corners（(1,1) 与右下角）\n"
               "  --connect=path|all   连通性约束，默认 path（只要 S->G 可达）\n"
               "  -h, --help           显示本帮助\n"
               "\n"
               "产物：g<seed>_rho<rho>.txt + manifest.csv（map_id,rows,cols,density,"
               "bfs_steps,detour_ratio,sg_manhattan,layout_hash）\n"
               "示例：mapgen.exe --rows=7 --cols=7 --density=0.20 --count=20 --seed=1 "
               "--connect=all --tag=rho20\n";
    }

    bool parseIntValue(const std::string &text, int &out)
    {
        std::istringstream ss(text);
        char extra = '\0';
        return static_cast<bool>(ss >> out) && !(ss >> extra);
    }

    bool parseDoubleValue(const std::string &text, double &out)
    {
        std::istringstream ss(text);
        char extra = '\0';
        return static_cast<bool>(ss >> out) && !(ss >> extra);
    }

    bool parseSeedValue(const std::string &text, unsigned int &out)
    {
        long long value = 0;
        std::istringstream ss(text);
        char extra = '\0';
        if (!(ss >> value) || (ss >> extra) || value < 0 || value > 4294967295LL)
            return false;
        out = static_cast<unsigned int>(value);
        return true;
    }

    bool parseArgs(int argc, char **argv, MapGenOptions &opt, bool &help, std::string &err)
    {
        for (int i = 1; i < argc; ++i)
        {
            const std::string arg = argv[i];
            std::string name = arg;
            std::string value;
            bool hasValue = false;
            if (arg.size() > 2 && arg[0] == '-' && arg[1] == '-')
            {
                const std::size_t eq = arg.find('=');
                if (eq != std::string::npos)
                {
                    name = arg.substr(0, eq);
                    value = arg.substr(eq + 1);
                    hasValue = true;
                }
            }

            if (name == "-h" || name == "--help")
            {
                help = true;
                continue;
            }

            const auto takeValue = [&](std::string &out) -> bool
            {
                if (hasValue)
                    out = value;
                else if (i + 1 < argc)
                    out = argv[++i];
                else
                {
                    err = name + " 缺少参数";
                    return false;
                }
                if (out.empty())
                {
                    err = name + " 的参数为空";
                    return false;
                }
                return true;
            };

            std::string text;
            if (name == "--rows" || name == "--cols" || name == "--count" ||
                name == "--max-attempts")
            {
                if (!takeValue(text))
                    return false;
                int parsed = 0;
                if (!parseIntValue(text, parsed))
                {
                    err = name + " 需要一个整数，收到 '" + text + "'";
                    return false;
                }
                if (name == "--rows")
                    opt.rows = parsed;
                else if (name == "--cols")
                    opt.cols = parsed;
                else if (name == "--count")
                    opt.count = parsed;
                else
                    opt.maxAttempts = parsed;
                continue;
            }

            if (name == "--seed")
            {
                if (!takeValue(text))
                    return false;
                if (!parseSeedValue(text, opt.seed))
                {
                    err = "--seed 需要一个 0..4294967295 的整数，收到 '" + text + "'";
                    return false;
                }
                continue;
            }

            if (name == "--density" || name == "--min-detour" || name == "--max-detour")
            {
                if (!takeValue(text))
                    return false;
                double parsed = 0.0;
                if (!parseDoubleValue(text, parsed))
                {
                    err = name + " 需要一个小数，收到 '" + text + "'";
                    return false;
                }
                if (name == "--density")
                    opt.density = parsed;
                else if (name == "--min-detour")
                    opt.minDetour = parsed;
                else
                    opt.maxDetour = parsed;
                continue;
            }

            if (name == "--tag" || name == "--out-dir" || name == "--sg" || name == "--connect")
            {
                if (!takeValue(text))
                    return false;
                if (name == "--tag")
                    opt.tag = text;
                else if (name == "--out-dir")
                    opt.outDir = text;
                else if (name == "--sg")
                    opt.sg = text;
                else
                    opt.connect = text;
                continue;
            }

            err = "未知选项 '" + arg + "'";
            return false;
        }
        return true;
    }

} // namespace

int main(int argc, char **argv)
{
#ifdef _WIN32
    SetConsoleOutputCP(CP_UTF8);
    SetConsoleCP(CP_UTF8);
#endif

    // 双击启动（没有任何参数）不是「生成地图」的合理请求：打印用法后停住，
    // 避免窗口一闪而过。带参数运行的行为完全不变。
    if (argc == 1)
    {
        launch::switchToProjectRoot();
        printUsage();
        launch::pauseBeforeExit();
        return 0;
    }

    MapGenOptions opt;
    bool help = false;
    std::string err;
    if (!parseArgs(argc, argv, opt, help, err))
    {
        std::cerr << "[错误] " << err << "\n\n";
        printUsage();
        return 2;
    }
    if (help)
    {
        printUsage();
        return 0;
    }
    if (!validateMapGenOptions(opt, err))
    {
        std::cerr << "[错误] " << err << '\n';
        return 2;
    }
    return runMapGen(opt, std::cout, std::cerr);
}

