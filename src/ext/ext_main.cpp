// ext_main.cpp -- robot_ext 的命令行入口
#include <cstdlib>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <random>
#include <sstream>
#include <string>
#include <vector>

#include "actionselect.h"
#include "config.h"
#include "evaluator.h"
#include "ext/extarchive.h"
#include "ext/extengine.h"
#include "ext/gridext.h"
#include "ext/metrics.h"
#include "ext/perturb.h"
#include "ext/qmap.h"
#include "ext/repr.h"
#include "grid.h"
#include "launch.h"
#include "qtable.h"
#include "storage.h"
#include "trainer.h"

namespace
{

    const char *kDefaultConfigPath = "config.txt";
    const int kDefaultEvalRuns = 100;

    struct ExtOptions
    {
        std::string task; // perturb | train | eval | bfs | repr-conflict | tie-probe
        std::string configPath = kDefaultConfigPath;
        std::string mapPath;
        bool hasMap = false;
        bool hasSeed = false;
        int seed = 0;
        std::vector<std::string> overrides;

        // train
        std::string saveQPath;
        std::string episodesPath;
        std::string csvPath;
        std::string qmapPath;
        bool quiet = false;

        // eval
        std::string initQPath;
        bool allowLayoutMismatch = false;
        int evalRuns = kDefaultEvalRuns;
        std::string outPath;
        std::string group = "ext";
        std::string tracePath; // 单回合贪心轨迹（诊断用，不参与统计）

        // perturb
        std::string level;
        std::string basePath = "data/maps/baseline.txt";
        int count = 20;
        std::string outDir;
        std::string g1Id; // 多基准 G1：输出文件名/manifest 的 map_id

        // 选做实验的环境 / 表示 / 算法（全部只在 robot_ext 出现）
        std::string env = "grid";   // grid | portal
        std::string repr = "abs";   // abs | relpat
        std::string algo = "q";     // q | sarsa
        double phi = 0.0;           // 势函数塑形系数（0 = 不塑形）
        bool forceExtEngine = false; // --engine=ext：自测用，强制走通用回合循环（语义必须与 Trainer 一致）

        bool help = false;
    };

    void printUsage()
    {
        std::cout
            << "用法: robot_ext.exe --task=<perturb|train|eval|bfs|repr-conflict|tie-probe> [选项]\n"
               "\n"
               "  --task=train    训练 + 可选转储（Q 表 / 逐回合 CSV / qmap / 20 列 CSV）\n"
               "  --task=eval     载入 Q 表（可跨布局）评估一张图，写扩展指标 CSV\n"
               "  --task=perturb  从基准图生成 G1/G2 受控变体地图 + manifest.csv\n"
               "  --task=bfs      只读：打印地图 + 最短路（配合 --env=portal 验证有向标尺）\n"
               "  --task=repr-conflict  只读：统计表示 B 的 key 跨两张同尺寸图的冲突比例\n"
               "  --task=tie-probe      自测：验证近似并列时的候选集合与枚举顺序无关\n"
               "\n"
               "通用:\n"
               "  --config=<路径>   参数文件（默认 config.txt）\n"
               "  --set <键>=<值>   覆盖单个参数（与 robot.exe 同一套解析）\n"
               "  --map=<路径>      本任务处理的地图\n"
               "  --seed=<整数>     随机种子（train 用 seed；eval 用 seed*2+1）\n"
               "\n"
               "train:\n"
               "  --save-q=<路径>   训练后保存 Q 表（§6.2 格式，与主 exe 可互换）\n"
               "  --episodes=<路径> 逐回合 CSV（episode,steps,success,truncated,ep_return,epsilon,td_mean）\n"
               "  --qmap=<路径>     Q/策略转储 qmap_s<n>.csv（含墙格）\n"
               "  --csv=<路径>      额外写一份 20 列主契约 CSV（用于与主实验逐字比对）\n"
               "  --quiet           不逐回合打印（5 seed 批次用）\n"
               "\n"
               "eval:\n"
               "  --init-q=<路径>   已训练的 Q 表\n"
               "  --allow-layout-mismatch  只校验版本/尺寸/actions，跳过布局哈希（打印 [警告]）\n"
               "  --eval-runs=<N>   评估回合数（默认 100）\n"
               "  --out=<路径>      扩展指标 CSV（一行）\n"
               "  --qmap=<路径>     评估所用 Q 表在当前图上的转储\n"
               "  --trace=<路径>    额外写一条 eps=0 贪心轨迹（step,r,c,action,reward）\n"
               "  --group=<标签>    CSV 分组列，如 G1、L2、L0\n"
               "\n"
               "repr-conflict:\n"
               "  --base=<路径>     基准地图（默认 data/maps/baseline.txt）\n"
               "  --map=<路径>      对照地图（必须与基准同尺寸）\n"
               "  --out=<路径>      额外写一行 CSV（不给就只打印）\n"
               "\n"
               "perturb:\n"
               "  --level=g1a|g1b|g1c|l1|l2|l3\n"
               "  --base=<路径>     基准地图（默认 data/maps/baseline.txt）\n"
               "  --count=<N>       每档张数（L1–L3；默认 20）\n"
               "  --out-dir=<目录>  输出目录（默认 data/maps/ext/...）\n"
               "  --g1-id=<名字>    仅 G1：输出文件名与 manifest 的 map_id（默认 = level，多基准时用）\n"

               "\n"
               "选做实验（docs/extension.md，全部只存在于 robot_ext）：\n"
               "  --env=grid|portal     portal = 单向门 / 传送门环境（有向 BFS 作标尺）\n"
               "  --repr=abs|relpat     relpat = 相对目标偏移 + 3x3 墙位图（§3.5 方案 B）\n"
               "  --algo=q|sarsa        更新式（默认 q；sarsa 为 on-policy 对照）\n"
               "  --phi=<w>             势函数塑形系数 w，Phi(s) = -w * 曼哈顿距离（0 = 不塑形）\n"
               "  --engine=ext         自测用：强制通用回合循环（结果必须与默认路径逐字一致）\n"
               "\n"

               "退出码：0 成功 / 1 运行失败 / 2 参数错误\n";
    }

    bool parseArgs(int argc, char **argv, ExtOptions &opt, std::string &err)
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
            else
            {
                err = "无法识别的参数 '" + arg + "'";
                return false;
            }

            const bool needsValue =
                name == "--task" || name == "--config" || name == "--map" || name == "--seed" ||
                name == "--set" || name == "--save-q" || name == "--episodes" || name == "--qmap" ||
                name == "--csv" || name == "--init-q" || name == "--eval-runs" || name == "--out" ||
                name == "--group" || name == "--level" || name == "--base" || name == "--count" ||
                name == "--out-dir" || name == "--trace" || name == "--env" ||
                name == "--repr" || name == "--algo" || name == "--phi" ||
                name == "--engine" || name == "--g1-id";

            if (needsValue && !hasValue)
            {
                if (i + 1 >= argc)
                {
                    err = "选项 " + name + " 缺少取值";
                    return false;
                }
                value = argv[++i];
                hasValue = true;
            }

            if (name == "-h" || name == "--help")
                opt.help = true;
            else if (name == "--quiet")
                opt.quiet = true;
            else if (name == "--allow-layout-mismatch")
                opt.allowLayoutMismatch = true;
            else if (name == "--task")
                opt.task = value;
            else if (name == "--config")
                opt.configPath = value;
            else if (name == "--map")
            {
                opt.mapPath = value;
                opt.hasMap = true;
            }
            else if (name == "--seed")
            {
                char *end = nullptr;
                const long v = std::strtol(value.c_str(), &end, 10);
                if (end == value.c_str() || *end != '\0' || v < 0)
                {
                    err = "--seed 必须是非负整数（收到 '" + value + "'）";
                    return false;
                }
                opt.seed = static_cast<int>(v);
                opt.hasSeed = true;
            }
            else if (name == "--set")
                opt.overrides.push_back(value);
            else if (name == "--save-q")
                opt.saveQPath = value;
            else if (name == "--episodes")
                opt.episodesPath = value;
            else if (name == "--qmap")
                opt.qmapPath = value;
            else if (name == "--trace")
                opt.tracePath = value;
            else if (name == "--csv")
                opt.csvPath = value;
            else if (name == "--init-q")
                opt.initQPath = value;
            else if (name == "--eval-runs")
            {
                char *end = nullptr;
                const long v = std::strtol(value.c_str(), &end, 10);
                if (end == value.c_str() || *end != '\0' || v <= 0)
                {
                    err = "--eval-runs 必须是正整数（收到 '" + value + "'）";
                    return false;
                }
                opt.evalRuns = static_cast<int>(v);
            }
            else if (name == "--out")
                opt.outPath = value;
            else if (name == "--group")
                opt.group = value;
            else if (name == "--level")
                opt.level = value;
            else if (name == "--base")
                opt.basePath = value;
            else if (name == "--count")
            {
                char *end = nullptr;
                const long v = std::strtol(value.c_str(), &end, 10);
                if (end == value.c_str() || *end != '\0' || v <= 0)
                {
                    err = "--count 必须是正整数（收到 '" + value + "'）";
                    return false;
                }
                opt.count = static_cast<int>(v);
            }
            else if (name == "--out-dir")
                opt.outDir = value;
            else if (name == "--g1-id")
                opt.g1Id = value;
            else if (name == "--env")
            {
                if (value != "grid" && value != "portal")
                {
                    err = "--env 只接受 grid|portal（收到 '" + value + "'）";
                    return false;
                }
                opt.env = value;
            }
            else if (name == "--repr")
            {
                if (value != "abs" && value != "relpat")
                {
                    err = "--repr 只接受 abs|relpat（收到 '" + value + "'）";
                    return false;
                }
                opt.repr = value;
            }
            else if (name == "--algo")
            {
                if (value != "q" && value != "sarsa")
                {
                    err = "--algo 只接受 q|sarsa（收到 '" + value + "'）";
                    return false;
                }
                opt.algo = value;
            }
            else if (name == "--phi")
            {
                char *end = nullptr;
                const double v = std::strtod(value.c_str(), &end);
                if (end == value.c_str() || *end != '\0' || v < 0.0)
                {
                    err = "--phi 必须是非负小数（收到 '" + value + "'）";
                    return false;
                }
                opt.phi = v;
            }
            else if (name == "--engine")
            {
                if (value != "ext")
                {
                    err = "--engine 只接受 ext（自测用：强制走通用回合循环）";
                    return false;
                }
                opt.forceExtEngine = true;
            }
            else
            {
                err = "未知选项 " + name + "（--help 查看用法）";
                return false;
            }
        }
        return true;
    }

    // 与 main.cpp 一致的「配置文件 + --set + --seed/--map 最后生效」顺序。
    bool buildConfig(const ExtOptions &opt, Config &cfg, std::string &err)
    {
        if (!loadConfig(opt.configPath, cfg, err))
            return false;
        for (std::size_t i = 0; i < opt.overrides.size(); ++i)
        {
            const std::string &entry = opt.overrides[i];
            const std::size_t eq = entry.find('=');
            if (eq == std::string::npos)
            {
                err = "--set 需要 key=value 形式（收到 '" + entry + "'）";
                return false;
            }
            const std::string key = entry.substr(0, eq);
            const std::string value = entry.substr(eq + 1);
            if (!applyConfigEntry(cfg, key, value, "命令行 --set", err))
                return false;
        }
        if (opt.hasSeed)
            cfg.seed = static_cast<unsigned int>(opt.seed);
        if (opt.hasMap)
            cfg.mapPath = opt.mapPath;
        return validateConfig(cfg, opt.configPath, err);
    }

    // 从 Q 表存档的 map 行取布局哈希（只读前两行，用于 [警告] 文本）。
    std::string readQTableHash(const std::string &path)
    {
        std::ifstream in(path.c_str(), std::ios::binary);
        std::string line;
        for (int i = 0; i < 2 && std::getline(in, line); ++i)
        {
            if (!line.empty() && line[line.size() - 1] == '\r')
                line.erase(line.size() - 1);
            if (i == 1)
            {
                std::istringstream ss(line);
                std::string tag;
                int rows = 0;
                int cols = 0;
                std::string hash;
                if (ss >> tag >> rows >> cols >> hash && tag == "map")
                    return hash;
            }
        }
        return std::string();
    }

    std::string formatFixed(double value, int digits)
    {
        std::ostringstream os;
        os << std::fixed << std::setprecision(digits) << value;
        return os.str();
    }

    // 逐回合 CSV 的唯一写入口。主程序 robot.exe 的「保存训练记录」写的是同一个
    // 7 列格式（见 src/storage.cpp 的 saveEpisodesCsv）。
    // 表头字符串不再各自写死一份，统一取 storage.cpp 的 episodeCsvHeader()。
    // 两份产物必须逐字节可比（脚本里直接对过 sha），共享常量是这件事的保证。
    // 用 binary 模式：Windows 文本模式会把 '\n' 变成 "\r\n"，而主程序那份是 LF。
    template <typename LogRow>
    bool writeExtEpisodesCsv(const std::string &path, const std::vector<LogRow> &log,
                             std::string &err)
    {
        std::ofstream out(path.c_str(), std::ios::binary);
        if (!out)
        {
            err = "无法写入逐回合 CSV " + path;
            return false;
        }
        out << episodeCsvHeader() << '\n';
        out << std::fixed << std::setprecision(6);
        for (std::size_t i = 0; i < log.size(); ++i)
        {
            const LogRow &row = log[i];
            out << row.episode << ',' << row.steps << ',' << (row.success ? 1 : 0) << ','
                << (row.truncated ? 1 : 0) << ',' << row.ret << ',' << row.epsilon << ','
                << row.tdMean << '\n';
        }
        if (!out)
        {
            err = "写入逐回合 CSV 失败 " + path;
            return false;
        }
        return true;
    }

    ExtAlgo algoFromOption(const ExtOptions &opt)
    {
        return opt.algo == "sarsa" ? ExtAlgo::Sarsa : ExtAlgo::QLearning;
    }

    std::string variantNote(const ExtOptions &opt)
    {
        std::ostringstream os;
        os << "algo=" << opt.algo << " phi=" << opt.phi << " env=" << opt.env
           << " repr=" << opt.repr;
        return os.str();
    }

    // 选做 / 变体的训练路径：默认路径（grid+abs+q+phi=0）走不到这里，因此主实验的
    // Q 表逐字一致由 selftest_p5 继续守着（A3）。
    int runTrainVariant(const ExtOptions &opt, const Config &cfg)
    {
        std::string err;
        if (opt.env == "portal")
        {
            if (opt.repr != "abs")
            {
                std::cerr << "[错误] --env=portal 只支持 --repr=abs\n";
                return 2;
            }
            GridExt grid;
            if (!grid.loadFromFile(cfg.mapPath, err))
            {
                std::cerr << "[错误] 地图载入失败：" << err << '\n';
                return 1;
            }
            const int bfs = bfsExtShortestPath(grid);
            std::cout << "[地图] " << cfg.mapPath << "  " << grid.rows() << 'x' << grid.cols()
                      << "  单向门=" << grid.oneWayCount() << " 传送门=" << grid.portalCount() / 2
                      << "  BFS(有向)=" << bfs << "  seed=" << cfg.seed << '\n';

            QTable table(grid.rows(), grid.cols());
            ExtEnv env = makeGridExtEnv(grid, cfg);
            if (opt.phi > 0.0)
            {
                env.potential = [&grid, &opt](int s) {
                    const int d = std::abs(grid.rowOf(s) - grid.rowOf(grid.goalState())) +
                                  std::abs(grid.colOf(s) - grid.colOf(grid.goalState()));
                    return -opt.phi * d;
                };
            }
            ExtTable view = makeQTableAdapter(table);
            std::mt19937 rng(cfg.seed);
            std::vector<ExtEpisodeLog> log;
            std::ostringstream sink;
            std::ostream &progress = opt.quiet ? sink : std::cout;
            const ExtTrainStats stats = trainExt(env, view, rng, cfg, algoFromOption(opt), log, progress);

            std::cout << "[训练] " << stats.episodes << " 回合：成功 " << stats.successes << " ("
                      << formatFixed(stats.episodes > 0 ? static_cast<double>(stats.successes) / stats.episodes : 0.0, 4)
                      << ") / 截断 " << stats.truncated << " / 平均回报 "
                      << formatFixed(stats.avgRet, 3) << " / 末 eps "
                      << formatFixed(stats.finalEpsilon, 3) << '\n';

            if (!opt.episodesPath.empty())
            {
                if (!writeExtEpisodesCsv(opt.episodesPath, log, err))
                {
                    std::cerr << "[错误] " << err << '\n';
                    return 1;
                }
                std::cout << "[逐回合] " << log.size() << " 行 → " << opt.episodesPath << '\n';
            }
            if (!opt.qmapPath.empty())
            {
                std::cerr << "[错误] --qmap 只支持 --env=grid（传送门地图没有 QTable 形状）\n";
                return 2;
            }
            if (!opt.csvPath.empty())
            {
                std::cerr << "[错误] --csv（20 列主契约）只支持 --env=grid --repr=abs\n";
                return 2;
            }
            if (!opt.saveQPath.empty())
            {
                if (!saveExtArchive(opt.saveQPath, "portal", "abs", grid.rows(), grid.cols(),
                                    grid.layoutHashHex(), view, false, cfg, variantNote(opt), err))
                {
                    std::cerr << "[错误] " << err << '\n';
                    return 1;
                }
                std::cout << "[存档] 扩展 Q 表 v2 已写入 " << opt.saveQPath << "（地图哈希 "
                          << grid.layoutHashHex() << "）\n";
            }
            return 0;
        }
        Grid grid;
        if (!grid.loadFromFile(cfg.mapPath, err))
        {
            std::cerr << "[错误] 地图载入失败：" << err << '\n';
            return 1;
        }
        const int bfs = bfsShortestPath(grid);
        std::cout << "[地图] " << cfg.mapPath << "  " << grid.rows() << 'x' << grid.cols()
                  << "  BFS=" << bfs << "  seed=" << cfg.seed << '\n';

        ExtEnv env = makeGridEnv(grid, cfg);
        if (opt.phi > 0.0)
        {
            env.potential = [&grid, &opt](int s) {
                const int d = std::abs(grid.rowOf(s) - grid.rowOf(grid.goalState())) +
                              std::abs(grid.colOf(s) - grid.colOf(grid.goalState()));
                return -opt.phi * d;
            };
        }

        std::vector<ExtEpisodeLog> log;
        std::mt19937 rng(cfg.seed);
        std::ostringstream sink;
        std::ostream &progress = opt.quiet ? sink : std::cout;
        ExtTrainStats stats;

        if (opt.repr == "relpat")
        {
            const int rows = grid.rows();
            const int cols = grid.cols();
            const int states = reprBStateCount(rows, cols);
            std::vector<double> data(static_cast<std::size_t>(states) * kActionCount, 0.0);
            ExtTable view = makeVectorAdapter(data, states, [&grid, rows, cols](int s) {
                return reprBKey(grid, s, rows, cols);
            });
            stats = trainExt(env, view, rng, cfg, algoFromOption(opt), log, progress);

            if (!opt.qmapPath.empty())
            {
                std::cerr << "[错误] --qmap 只支持 --repr=abs（表示 B 的键不是绝对坐标）\n";
                return 2;
            }
            if (!opt.csvPath.empty())
            {
                std::cerr << "[错误] --csv（20 列主契约）只支持 --repr=abs\n";
                return 2;
            }
            if (!opt.saveQPath.empty())
            {
                if (!saveExtArchive(opt.saveQPath, "grid", "relpat", rows, cols,
                                    grid.layoutHashHex(), view, true, cfg, variantNote(opt), err))
                {
                    std::cerr << "[错误] " << err << '\n';
                    return 1;
                }
                const ReprStats alias = reprAliasStats(grid, rows, cols);
                std::cout << "[存档] 表示 B 的 Q 表（稀疏 v2，状态数 " << states << "，混叠率 "
                          << formatFixed(alias.aliasRate, 6) << "）已写入 " << opt.saveQPath
                          << '\n';
            }
        }
        else
        {
            QTable table(grid.rows(), grid.cols());
            ExtTable view = makeQTableAdapter(table);
            stats = trainExt(env, view, rng, cfg, algoFromOption(opt), log, progress);

            if (!opt.csvPath.empty())
            {
                std::cerr << "[错误] --csv（20 列主契约）只支持默认路径（--algo=q --phi=0）\n";
                return 2;
            }
            if (!opt.qmapPath.empty() && !writeQmapCsv(opt.qmapPath, grid, table, err))
            {
                std::cerr << "[错误] " << err << '\n';
                return 1;
            }
            if (!opt.saveQPath.empty())
            {
                if (!saveQTable(opt.saveQPath, grid, table, cfg, err))
                {
                    std::cerr << "[错误] " << err << '\n';
                    return 1;
                }
                std::cout << "[存档] Q 表 v1 已写入 " << opt.saveQPath << "（地图哈希 "
                          << grid.layoutHashHex() << "）\n";
            }
        }

        std::cout << "[训练] " << stats.episodes << " 回合：成功 " << stats.successes << " ("
                  << formatFixed(stats.episodes > 0 ? static_cast<double>(stats.successes) / stats.episodes : 0.0, 4)
                  << ") / 截断 " << stats.truncated << " / 平均回报 "
                  << formatFixed(stats.avgRet, 3) << " / 末 eps "
                  << formatFixed(stats.finalEpsilon, 3) << '\n';

        if (!opt.episodesPath.empty())
        {
            if (!writeExtEpisodesCsv(opt.episodesPath, log, err))
            {
                std::cerr << "[错误] " << err << '\n';
                return 1;
            }
            std::cout << "[逐回合] " << log.size() << " 行 → " << opt.episodesPath << '\n';
        }
        if (!opt.qmapPath.empty())
            std::cout << "[qmap] 已写入 " << opt.qmapPath << '\n';
        return 0;
    }

    int runTrain(const ExtOptions &opt, const Config &cfg)
    {
        // 默认路径（grid+abs+q+phi=0）必须与主实验逐字一致，所以只有非默认参数才分叉。
        if (opt.env != "grid" || opt.repr != "abs" || opt.algo != "q" || opt.phi > 0.0 ||
            opt.forceExtEngine)
            return runTrainVariant(opt, cfg);

        Grid grid;
        std::string err;
        if (!grid.loadFromFile(cfg.mapPath, err))
        {
            std::cerr << "[错误] 地图载入失败：" << err << '\n';
            return 1;
        }

        std::cout << "[地图] " << cfg.mapPath << "  " << grid.rows() << 'x' << grid.cols()
                  << "  BFS=" << bfsShortestPath(grid) << "  seed=" << cfg.seed << '\n';

        QTable table(grid.rows(), grid.cols());
        std::mt19937 trainRng(cfg.seed);
        std::vector<EpisodeLog> log;

        std::ostringstream sink;
        std::ostream &progress = opt.quiet ? sink : std::cout;
        const TrainStats stats = train(grid, table, trainRng, cfg, log, progress);

        const double trainRate =
            stats.episodes > 0 ? static_cast<double>(stats.successes) / stats.episodes : 0.0;
        std::cout << "[训练] " << stats.episodes << " 回合：成功 " << stats.successes << " ("
                  << formatFixed(trainRate, 4) << ") / 截断 " << stats.truncated << " / 平均回报 "
                  << formatFixed(stats.avgRet, 3) << " / 末 eps "
                  << formatFixed(stats.finalEpsilon, 3) << '\n';

        if (!opt.episodesPath.empty())
        {
            // 复用上面的唯一写入口，不再内联复制一份格式代码。
            if (!writeExtEpisodesCsv(opt.episodesPath, log, err))
            {
                std::cerr << "[错误] " << err << '\n';
                return 1;
            }
            std::cout << "[逐回合] " << log.size() << " 行 → " << opt.episodesPath << '\n';
        }

        if (!opt.qmapPath.empty())
        {
            if (!writeQmapCsv(opt.qmapPath, grid, table, err))
            {
                std::cerr << "[错误] " << err << '\n';
                return 1;
            }
            std::cout << "[qmap] 已写入 " << opt.qmapPath << '\n';
        }

        if (!opt.saveQPath.empty())
        {
            if (!saveQTable(opt.saveQPath, grid, table, cfg, err))
            {
                std::cerr << "[错误] " << err << '\n';
                return 1;
            }
            std::cout << "[存档] Q 表已写入 " << opt.saveQPath << "（地图哈希 "
                      << grid.layoutHashHex() << "）\n";
        }

        if (!opt.csvPath.empty())
        {
            ResultRecord record;
            record.seed = cfg.seed;
            record.mapId = mapIdFromPath(cfg.mapPath);
            record.episodes = cfg.train_episodes;
            record.config = cfg;
            record.trainSuccessRate = trainRate;
            record.bfsSteps = bfsShortestPath(grid);
            // 这一份 CSV 只用于与主实验「逐字比对」，因此评估口径必须与主 exe 相同。
            std::mt19937 evalRng(cfg.seed * 2u + 1u);
            const EvalStats evalStats = evaluate(grid, table, evalRng, cfg, kDefaultEvalRuns);
            record.evalSuccessRate = evalStats.successRate;
            record.avgStepsOnSuccess = evalStats.avgStepsOnSuccess;
            record.avgStepsAll = evalStats.avgStepsAll;
            record.truncatedCount = evalStats.truncated;
            // path 列用 ; 分隔动作序列。
            std::ostringstream path;
            for (std::size_t i = 0; i < evalStats.samplePathActions.size(); ++i)
            {
                if (i > 0)
                    path << ';';
                path << actionLetter(evalStats.samplePathActions[i]);
            }
            record.path = path.str();
            if (!writeResultCsv(opt.csvPath, record, err))
            {
                std::cerr << "[错误] " << err << '\n';
                return 1;
            }
            std::cout << "[CSV] 已写入 " << opt.csvPath << '\n';
        }
        return 0;
    }

    int writeVariantEvalCsv(const ExtOptions &opt, const Config &cfg, int rows, int cols, int states,
                            int bfs, const std::string &mapHash, bool hashMatched,
                            const ExtEvalStats &stats, int reachable, int covered, double coverage,
                            int funnel, double aliasRate)
    {
        const double ratio =
            (bfs > 0 && stats.avgStepsOnSuccess > 0.0) ? stats.avgStepsOnSuccess / bfs : -1.0;
        if (opt.outPath.empty())
            return 0;
        std::ofstream out(opt.outPath.c_str(), std::ios::binary);
        if (!out)
        {
            std::cerr << "[错误] 无法写入 " << opt.outPath << "（上级目录必须已存在）\n";
            return 1;
        }
        out << "group,level,seed,map_id,rows,cols,bfs_steps,map_hash,init_q,layout_match,"
               "eval_runs,successes,success_rate,avg_steps_on_success,avg_steps_all,"
               "truncated,step_ratio,q_reachable,q_covered,q_coverage,funnel_steps,"
               "env,repr,table_states,alias_rate\n";
        out << std::fixed << std::setprecision(6);
        out << opt.group << ',' << (opt.level.empty() ? opt.group : opt.level) << ',' << cfg.seed << ','
            << mapIdFromPath(cfg.mapPath) << ',' << rows << ',' << cols << ',' << bfs << ','
            << mapHash << ',' << opt.initQPath << ',' << (hashMatched ? 1 : 0) << ',' << stats.runs
            << ',' << stats.successes << ',' << stats.successRate << ',' << stats.avgStepsOnSuccess
            << ',' << stats.avgStepsAll << ',' << stats.truncated << ',' << ratio << ','
            << reachable << ',' << covered << ',' << coverage << ',' << funnel << ',' << opt.env
            << ',' << opt.repr << ',' << states << ',' << aliasRate << '\n';
        if (!out)
        {
            std::cerr << "[错误] 写入 CSV 失败 " << opt.outPath << '\n';
            return 1;
        }
        std::cout << "[CSV] 已写入 " << opt.outPath << '\n';
        return 0;
    }

    // 选做评估的诊断轨迹：只跑一条 eps=0 贪心回合，逐行写 step,r,c,action,reward。
    // 与主实验的 --trace 同一列语义；传送门地图上 r/c 是落点（传送之后的位置）。
    bool writeVariantTrace(const std::string &path, const ExtEpisodeResult &ep,
                           const std::function<int(int)> &rowOf,
                           const std::function<int(int)> &colOf, std::string &err)
    {
        std::ofstream tr(path.c_str(), std::ios::binary);
        if (!tr)
        {
            err = "无法写入轨迹 " + path + "（上级目录必须已存在）";
            return false;
        }
        tr << "step,r,c,action,reward\n";
        tr << std::fixed << std::setprecision(3);
        for (std::size_t i = 0; i < ep.actions.size(); ++i)
        {
            const int s = ep.states[i];
            tr << i << ',' << rowOf(s) << ',' << colOf(s) << ',' << ep.actions[i] << ','
               << (i < ep.rewards.size() ? ep.rewards[i] : 0.0) << '\n';
        }
        return static_cast<bool>(tr);
    }

    int runEvalVariant(const ExtOptions &opt, const Config &cfg)
    {
        if (opt.initQPath.empty())
        {
            std::cerr << "[错误] eval 需要 --init-q=<Q 表存档>\n";
            return 2;
        }
        if (!opt.qmapPath.empty())
        {
            std::cerr << "[错误] --qmap 只支持 --env=grid --repr=abs\n";
            return 2;
        }

        std::string err;
        bool hashMatched = false;

        if (opt.env == "portal")
        {
            if (opt.repr != "abs")
            {
                std::cerr << "[错误] --env=portal 只支持 --repr=abs\n";
                return 2;
            }
            GridExt grid;
            if (!grid.loadFromFile(cfg.mapPath, err))
            {
                std::cerr << "[错误] 地图载入失败：" << err << '\n';
                return 1;
            }
            const int rows = grid.rows();
            const int cols = grid.cols();
            QTable table(rows, cols);
            ExtTable view = makeQTableAdapter(table);
            if (!loadExtArchive(opt.initQPath, "portal", "abs", rows, cols, grid.layoutHashHex(),
                                !opt.allowLayoutMismatch, view, &hashMatched, err))
            {
                std::cerr << "[错误] " << err << '\n';
                return 1;
            }
            if (!hashMatched)
            {
                std::cout << "[警告] 布局哈希不符：Q 表 " << readExtArchiveHash(opt.initQPath)
                          << "，当前图 " << grid.layoutHashHex() << '\n';
            }

            ExtEnv env = makeGridExtEnv(grid, cfg);
            std::mt19937 rng(cfg.seed * 2u + 1u);
            const ExtEvalStats stats = evaluateExt(env, view, rng, cfg, opt.evalRuns);
            const ExtMetrics metrics = extMetrics(env, view);
            const int bfs = bfsExtShortestPath(grid);
            const double ratio = (bfs > 0 && stats.avgStepsOnSuccess > 0.0)
                                     ? stats.avgStepsOnSuccess / bfs
                                     : -1.0;
            std::cout << "[评估] " << opt.group << " map=" << cfg.mapPath << " env=portal seed="
                      << cfg.seed << "  " << stats.runs << " 回合（eps=0）：成功率 "
                      << formatFixed(stats.successRate, 4) << " / 成功步数 "
                      << formatFixed(stats.avgStepsOnSuccess, 3) << " / step_ratio "
                      << formatFixed(ratio, 4) << " / Q 覆盖 " << formatFixed(metrics.coverage, 4)
                      << " (" << metrics.covered << '/' << metrics.reachable << ") / 漏斗入口步数 "
                      << metrics.funnelSteps << '\n';
            if (!opt.tracePath.empty())
            {
                std::mt19937 traceRng(cfg.seed * 2u + 7u);
                const ExtEpisodeResult ep =
                    runExtEpisode(env, view, nullptr, traceRng, cfg, 0.0, false, ExtAlgo::QLearning);
                if (!writeVariantTrace(opt.tracePath, ep,
                                       [&grid](int s) { return grid.rowOf(s); },
                                       [&grid](int s) { return grid.colOf(s); }, err))
                {
                    std::cerr << "[错误] " << err << '\n';
                    return 1;
                }
                std::cout << "[轨迹] " << opt.tracePath << "  步数 " << ep.steps
                          << (ep.success ? "  成功" : (ep.truncated ? "  截断" : "  未成功")) << '\n';
            }
            return writeVariantEvalCsv(opt, cfg, rows, cols, rows * cols, bfs, grid.layoutHashHex(),
                                       hashMatched, stats, metrics.reachable, metrics.covered,
                                       metrics.coverage, metrics.funnelSteps, 0.0);
        }
        // 表示 B：状态空间不是 rows*cols，而是 (目标偏移, 3x3 墙位图) 的编码空间。
        Grid grid;
        if (!grid.loadFromFile(cfg.mapPath, err))
        {
            std::cerr << "[错误] 地图载入失败：" << err << '\n';
            return 1;
        }
        const int rows = grid.rows();
        const int cols = grid.cols();
        const int states = reprBStateCount(rows, cols);
        std::vector<double> data(static_cast<std::size_t>(states) * kActionCount, 0.0);
        ExtTable view = makeVectorAdapter(data, states, [&grid, rows, cols](int s) {
            return reprBKey(grid, s, rows, cols);
        });
        if (!loadExtArchive(opt.initQPath, "grid", "relpat", rows, cols, grid.layoutHashHex(),
                            !opt.allowLayoutMismatch, view, &hashMatched, err))
        {
            std::cerr << "[错误] " << err << '\n';
            return 1;
        }
        if (!hashMatched)
        {
            std::cout << "[警告] 布局哈希不符：Q 表 " << readExtArchiveHash(opt.initQPath)
                      << "，当前图 " << grid.layoutHashHex() << '\n';
        }

        ExtEnv env = makeGridEnv(grid, cfg);
        std::mt19937 rng(cfg.seed * 2u + 1u);
        const ExtEvalStats stats = evaluateExt(env, view, rng, cfg, opt.evalRuns);
        const ExtMetrics metrics = extMetrics(env, view);
        const ReprStats alias = reprAliasStats(grid, rows, cols);
        const int bfs = bfsShortestPath(grid);
        const double ratio =
            (bfs > 0 && stats.avgStepsOnSuccess > 0.0) ? stats.avgStepsOnSuccess / bfs : -1.0;
        std::cout << "[评估] " << opt.group << " map=" << cfg.mapPath << " repr=relpat seed="
                  << cfg.seed << "  " << stats.runs << " 回合（eps=0）：成功率 "
                  << formatFixed(stats.successRate, 4) << " / 成功步数 "
                  << formatFixed(stats.avgStepsOnSuccess, 3) << " / step_ratio "
                  << formatFixed(ratio, 4) << " / 状态复用 " << formatFixed(metrics.coverage, 4)
                  << " (" << metrics.covered << '/' << metrics.reachable << ") / 混叠率 "
                  << formatFixed(alias.aliasRate, 6) << " / 漏斗入口步数 " << metrics.funnelSteps
                  << '\n';
        if (!opt.tracePath.empty())
        {
            std::mt19937 traceRng(cfg.seed * 2u + 7u);
            const ExtEpisodeResult ep =
                runExtEpisode(env, view, nullptr, traceRng, cfg, 0.0, false, ExtAlgo::QLearning);
            if (!writeVariantTrace(opt.tracePath, ep,
                                   [&grid](int s) { return grid.rowOf(s); },
                                   [&grid](int s) { return grid.colOf(s); }, err))
            {
                std::cerr << "[错误] " << err << '\n';
                return 1;
            }
            std::cout << "[轨迹] " << opt.tracePath << "  步数 " << ep.steps
                      << (ep.success ? "  成功" : (ep.truncated ? "  截断" : "  未成功")) << '\n';
        }
        return writeVariantEvalCsv(opt, cfg, rows, cols, states, bfs, grid.layoutHashHex(),
                                   hashMatched, stats, metrics.reachable, metrics.covered,
                                   metrics.coverage, metrics.funnelSteps, alias.aliasRate);
    }


    int runEval(const ExtOptions &opt, const Config &cfg)
    {
        if (opt.env != "grid" || opt.repr != "abs")
            return runEvalVariant(opt, cfg);

        if (opt.initQPath.empty())
        {
            std::cerr << "[错误] eval 需要 --init-q=<Q 表存档>\n";
            return 2;
        }

        Grid grid;
        std::string err;
        if (!grid.loadFromFile(cfg.mapPath, err))
        {
            std::cerr << "[错误] 地图载入失败：" << err << '\n';
            return 1;
        }

        QTable table(grid.rows(), grid.cols());
        const LoadMode mode = opt.allowLayoutMismatch ? LoadMode::ShapeOnly : LoadMode::StrictHash;
        bool hashMatched = false;
        if (!loadQTable(opt.initQPath, grid, table, err, mode, &hashMatched))
        {
            std::cerr << "[错误] " << err << '\n';
            return 1;
        }

        if (!hashMatched)
        {
            // 必须打印这条警告，并把它写进 --out 快照（CSV 的 layout_match 列）。
            std::cout << "[警告] 布局哈希不符：Q 表 " << readQTableHash(opt.initQPath) << "，当前图 "
                      << grid.layoutHashHex() << '\n';
        }

        std::mt19937 evalRng(cfg.seed * 2u + 1u);
        const EvalStats stats = evaluate(grid, table, evalRng, cfg, opt.evalRuns);
        const CrossMetrics metrics = crossMetrics(grid, table);
        const int bfs = bfsShortestPath(grid);
        const double ratio =
            (bfs > 0 && stats.avgStepsOnSuccess > 0.0) ? stats.avgStepsOnSuccess / bfs : -1.0;

        std::cout << "[评估] " << opt.group << " map=" << cfg.mapPath << " seed=" << cfg.seed
                  << "  " << stats.runs << " 回合（eps=0）：成功率 "
                  << formatFixed(stats.successRate, 4) << " / 成功步数 "
                  << formatFixed(stats.avgStepsOnSuccess, 3) << " / step_ratio "
                  << formatFixed(ratio, 4) << " / Q 覆盖 "
                  << formatFixed(metrics.coverage, 4) << " (" << metrics.covered << '/'
                  << metrics.reachable << ") / 漏斗入口步数 " << metrics.funnelSteps << '\n';

        if (!opt.qmapPath.empty() && !writeQmapCsv(opt.qmapPath, grid, table, err))
        {
            std::cerr << "[错误] " << err << '\n';
            return 1;
        }

        if (!opt.outPath.empty())
        {
            std::ofstream out(opt.outPath.c_str(), std::ios::binary);
            if (!out)
            {
                std::cerr << "[错误] 无法写入 " << opt.outPath << "（上级目录必须已存在）\n";
                return 1;
            }
            out << "group,level,seed,map_id,rows,cols,bfs_steps,map_hash,init_q,layout_match,"
                   "eval_runs,successes,success_rate,avg_steps_on_success,avg_steps_all,"
                   "truncated,step_ratio,q_reachable,q_covered,q_coverage,funnel_steps\n";
            out << std::fixed << std::setprecision(6);
            out << opt.group << ',' << (opt.level.empty() ? opt.group : opt.level) << ',' << cfg.seed
                << ',' << mapIdFromPath(cfg.mapPath) << ',' << grid.rows() << ',' << grid.cols()
                << ',' << bfs << ',' << grid.layoutHashHex() << ',' << opt.initQPath << ','
                << (hashMatched ? 1 : 0) << ',' << stats.runs << ',' << stats.successes << ','
                << stats.successRate << ',' << stats.avgStepsOnSuccess << ',' << stats.avgStepsAll
                << ',' << stats.truncated << ',' << ratio << ',' << metrics.reachable << ','
                << metrics.covered << ',' << metrics.coverage << ',' << metrics.funnelSteps
                << '\n';
            if (!out)
            {
                std::cerr << "[错误] 写入 CSV 失败 " << opt.outPath << '\n';
                return 1;
            }
            std::cout << "[CSV] 已写入 " << opt.outPath << '\n';
        }

        if (!opt.tracePath.empty())
        {
            // 诊断用：只跑一条 eps=0 的贪心回合，逐步写出轨迹，不参与上面的 100 回合统计。
            // 必须走只读重载，保证"评估不改 Q"这条硬规则不被诊断代码破坏。
            std::mt19937 traceRng(cfg.seed * 2u + 7u);
            const EpisodeResult ep = runEpisode(grid, table, traceRng, cfg, 0.0);
            std::ofstream tr(opt.tracePath.c_str(), std::ios::binary);
            if (!tr)
            {
                std::cerr << "[错误] 无法写入 " << opt.tracePath << '\n';
                return 1;
            }
            tr << "step,r,c,action,reward\n";
            tr << std::fixed << std::setprecision(3);
            for (std::size_t i = 0; i < ep.states.size(); ++i)
            {
                const int s = ep.states[i];
                const int act = i < ep.actions.size() ? ep.actions[i] : -1;
                const double rew = i < ep.rewards.size() ? ep.rewards[i] : 0.0;
                tr << i << ',' << grid.rowOf(s) << ',' << grid.colOf(s) << ',' << act << ',' << rew
                   << '\n';
            }
            std::cout << "[轨迹] " << opt.tracePath << "  步数 " << ep.steps
                      << (ep.success ? "  成功" : (ep.truncated ? "  截断" : "  未成功")) << '\n';
        }
        return 0;
    }

    // 扩展地图（单向门 / 传送门）不能进主 exe（字符集不同），所以给 robot_ext 一个只读的 BFS 子任务；
    // 它不训练、不写结果，只用于验证标尺与演示。
    int runBfsTask(const ExtOptions &opt)
    {
        const std::string path = opt.hasMap ? opt.mapPath : std::string("data/maps/baseline.txt");
        std::string err;
        if (opt.env == "portal")
        {
            GridExt grid;
            if (!grid.loadFromFile(path, err))
            {
                std::cerr << "[错误] 地图载入失败：" << err << '\n';
                return 1;
            }
            grid.print(std::cout);
            const BfsResult r = bfsExtShortestPathWithPath(grid);
            std::cout << "[BFS] 最短路 " << r.steps << " 步\n";
            if (r.steps > 0)
            {
                std::string actions;
                for (std::size_t i = 1; i < r.path.size(); ++i)
                {
                    int hit = -1;
                    for (int a = 0; a < kActionCount; ++a)
                    {
                        if (grid.neighbor(r.path[i - 1], a) == r.path[i])
                        {
                            hit = a;
                            break;
                        }
                    }
                    if (hit < 0)
                    {
                        actions.clear();
                        break;
                    }
                    if (!actions.empty())
                        actions += ';';
                    actions += actionLetter(hit);
                }
                std::cout << "[BFS] 动作 " << (actions.empty() ? "(传送/特殊边，无单一动作串)" : actions)
                          << '\n';
            }
            std::cout << "[地图] 单向门=" << grid.oneWayCount() << " 传送门="
                      << grid.portalCount() / 2 << " 哈希=" << grid.layoutHashHex() << '\n';
            return 0;
        }

        Grid grid;
        if (!grid.loadFromFile(path, err))
        {
            std::cerr << "[错误] 地图载入失败：" << err << '\n';
            return 1;
        }
        grid.print(std::cout);
        const BfsResult r = bfsShortestPathWithPath(grid);
        std::cout << "[BFS] 最短路 " << r.steps << " 步\n";
        if (r.steps > 0)
            std::cout << "[BFS] 动作 " << pathToActions(grid, r.path) << '\n';
        return 0;
    }

    // 只读的跨图 key 冲突统计。
    //
    // 单图混叠率（reprAliasStats）几乎是恒 0 的恒等式，见 repr.h 里的注释；
    // 真正要回答「表示 B 能不能把学到的表搬到另一张图」得看跨图：同一个 key
    // 在两图上的合法动作集合 / 后继 key / BFS 最优动作是否一致。
    // 这个任务不训练；给了 --out 就把同一份结果写成 CSV（一行汇总），
    // 没给就只打印。这样归档的冲突明细可以用一条命令重新生成，而不是靠
    // 手工重定向 stdout。
    int runReprConflictTask(const ExtOptions &opt)
    {
        const std::string basePath =
            opt.basePath.empty() ? std::string("data/maps/baseline.txt") : opt.basePath;
        const std::string otherPath = opt.hasMap ? opt.mapPath : std::string("data/maps/baseline.txt");

        std::string err;
        Grid base;
        if (!base.loadFromFile(basePath, err))
        {
            std::cerr << "[错误] 基准地图载入失败：" << err << '\n';
            return 1;
        }
        Grid other;
        if (!other.loadFromFile(otherPath, err))
        {
            std::cerr << "[错误] 对照地图载入失败：" << err << '\n';
            return 1;
        }

        // 跨尺寸比较在这里直接拒绝：key 里的相对偏移按各自尺寸编码，
        // 不同尺寸下同一个整数不保证代表同一种相对位置，比较结果没有意义。
        if (base.rows() != other.rows() || base.cols() != other.cols())
        {
            std::cerr << "[错误] 表示 B 的 key 依赖地图尺寸，跨尺寸比较无意义（base "
                      << base.rows() << 'x' << base.cols() << "，other " << other.rows() << 'x'
                      << other.cols() << "）；请改用同尺寸地图，或先统一画布尺寸。\n";
            return 2;
        }

        const ReprConflictStats stats =
            reprCrossMapConflict(base, other, base.rows(), base.cols(), other.rows(), other.cols());

        std::cout << "[跨图冲突] base=" << basePath << "（" << base.rows() << 'x' << base.cols()
                  << "，" << base.layoutHashHex() << "）\n"
                  << "           other=" << otherPath << "（" << other.rows() << 'x'
                  << other.cols() << "，" << other.layoutHashHex() << "）\n"
                  << "           共同 key=" << stats.keysChecked
                  << " 合法动作冲突=" << stats.legalActionConflicts
                  << " 后继冲突=" << stats.successorConflicts
                  << " 最优动作冲突=" << stats.bestActionConflicts
                  << " 任一冲突=" << stats.anyConflict;
        if (stats.keysChecked > 0)
            std::cout << " 条件冲突率=" << formatFixed(stats.conflictRate, 6) << '\n';
        else
            std::cout << " 条件冲突率=不适用（无共同 key，分母为 0，不能记 0）\n";

        // 单图口径同时打出来作对照，明确两者不是一回事。
        const ReprStats singleBase = reprSingleMapConflictRate(base, base.rows(), base.cols());
        const ReprStats singleOther = reprSingleMapConflictRate(other, other.rows(), other.cols());
        std::cout << "[单图冲突率] base=" << formatFixed(singleBase.aliasRate, 6)
                  << "（distinct " << singleBase.distinctKeys << '/' << singleBase.freeCells
                  << "） other=" << formatFixed(singleOther.aliasRate, 6) << "（distinct "
                  << singleOther.distinctKeys << '/' << singleOther.freeCells << "）\n"
                  << "           注：固定目标时 key 里的相对偏移唯一确定格位，"
                     "单图冲突率恒为 0 附近，本身不支持任何跨图结论。\n";

        if (!opt.outPath.empty())
        {
            std::ofstream out(opt.outPath.c_str(), std::ios::out | std::ios::trunc);
            if (!out)
            {
                std::cerr << "[错误] 无法写入 " << opt.outPath
                          << "（上级目录必须已存在）\n";
                return 1;
            }
            out << "base,other,base_rows,base_cols,other_rows,other_cols,base_hash,other_hash,"
                   "shared_keys,legal_conflicts,successor_conflicts,best_action_conflicts,"
                   "any_conflict,has_shared_key,conditional_conflict_rate\n";
            const bool hasShared = stats.keysChecked > 0;
            out << basePath << ',' << otherPath << ',' << base.rows() << ',' << base.cols() << ','
                << other.rows() << ',' << other.cols() << ',' << base.layoutHashHex() << ','
                << other.layoutHashHex() << ',' << stats.keysChecked << ','
                << stats.legalActionConflicts << ',' << stats.successorConflicts << ','
                << stats.bestActionConflicts << ',' << stats.anyConflict << ','
                << (hasShared ? 1 : 0) << ','
                << (hasShared ? formatFixed(stats.conflictRate, 6) : std::string(""))
                << '\n';
            if (!out)
            {
                std::cerr << "[错误] 写入 " << opt.outPath << " 失败\n";
                return 1;
            }
            out.close();
            std::cout << "[输出] 已写入 " << opt.outPath << '\n';
        }
        return 0;
    }

    // 近似平局的候选集合自检。
    //
    // 只暴露给自测：给定两个「在当前数值精度下不可区分」的 Q 值，重复取样，
    // 检查两个动作都被选中过；再交换它们的枚举位置重跑一次，检查结果不依赖
    // 动作下标顺序。这是 bestActionByQ 的核心性质，不能只靠训练结果间接观察。
    int runTieProbeTask(const ExtOptions &opt)
    {
        const int draws = (opt.evalRuns > 0) ? opt.evalRuns : 1000;
        const double baseQ = 1.0;
        // windows.h 把 near/far 定义成宏，变量名不能用 near。
        const double tieQ = 1.0 + 5e-13;

        struct Case
        {
            const char *name;
            double q0;
            double q1;
        };
        // 动作 0 = U，动作 1 = D；两种顺序各跑一遍。
        const Case cases[2] = {{"U=1.0,D=1.0+5e-13", baseQ, tieQ},
                               {"U=1.0+5e-13,D=1.0", tieQ, baseQ}};

        int rc = 0;
        for (int c = 0; c < 2; ++c)
        {
            std::mt19937 rng(static_cast<unsigned int>(opt.seed) + static_cast<unsigned int>(c));
            int counts[2] = {0, 0};
            for (int i = 0; i < draws; ++i)
            {
                const int action = bestActionByQ(
                    2, [](int) { return true; },
                    [&cases, c](int a) { return a == 0 ? cases[c].q0 : cases[c].q1; }, rng);
                if (action == 0)
                    ++counts[0];
                else if (action == 1)
                    ++counts[1];
            }
            std::cout << "[平局] " << cases[c].name << " draws=" << draws
                      << " U=" << counts[0] << " D=" << counts[1] << '\n';
            if (counts[0] == 0 || counts[1] == 0)
            {
                std::cerr << "[错误] 近似并列被判定成单一最优（枚举顺序 " << c
                          << "）：候选集合不对称\n";
                rc = 1;
            }
        }

        // 明显不等的一对必须只选大的那个，避免"为了平局而一律随机"。
        std::mt19937 rng(static_cast<unsigned int>(opt.seed));
        int big = 0;
        int small = 0;
        for (int i = 0; i < draws; ++i)
        {
            const int action = bestActionByQ(
                2, [](int) { return true; },
                [](int a) { return a == 0 ? 2.0 : 1.0; }, rng);
            if (action == 0)
                ++big;
            else
                ++small;
        }
        std::cout << "[平局] U=2.0,D=1.0 draws=" << draws << " U=" << big << " D=" << small << '\n';
        if (small != 0)
        {
            std::cerr << "[错误] 明显不等的一对被随机挑选了（应为 U 恒胜）\n";
            rc = 1;
        }
        return rc;
    }

    int runPerturbTask(const ExtOptions &opt)
    {
        PerturbOptions popt;
        popt.level = opt.level;
        popt.basePath = opt.basePath;
        popt.count = opt.count;
        popt.seed = static_cast<unsigned int>(opt.seed);
        popt.outDir = opt.outDir;
        popt.g1Id = opt.g1Id;

        std::string err;
        if (!validatePerturbOptions(popt, err))
        {
            std::cerr << "[错误] " << err << '\n';
            return 2;
        }
        return runPerturb(popt, std::cout, std::cerr);
    }

} // namespace

int main(int argc, char **argv)
{
    // 双击启动（没有任何参数）时没有可执行的任务：打印用法后停住，
    // 避免窗口一闪而过。
    // 退出码仍按约定给 2（"参数错误"）：缺 --task 与 --task=xxx 拼错是同一类错误，
    // 脚本靠退出码判断成败，不能因为"没有参数"就返回 0 假装成功
    //（selftest_p5 的 E1 正是断言这一条）。暂停只在真控制台发生，不影响管道。
    if (argc == 1)
    {
        launch::useUtf8Console();
        launch::switchToProjectRoot();
        std::cout << "robot_ext.exe 是扩展实验的命令行入口，必须用 --task 指定任务。\n\n";
        printUsage();
        launch::pauseBeforeExit();
        return 2;
    }

    ExtOptions opt;
    std::string err;
    if (!parseArgs(argc, argv, opt, err))
    {
        std::cerr << "[错误] " << err << '\n';
        return 2;
    }
    if (opt.help)
    {
        printUsage();
        return 0;
    }
    if (opt.task.empty())
    {
        std::cerr << "[错误] 必须给 --task=perturb|train|eval|bfs|repr-conflict|tie-probe（--help 查看用法）\n";
        return 2;
    }
    if (opt.task == "perturb")
        return runPerturbTask(opt);
    if (opt.task == "bfs")
        return runBfsTask(opt);
    if (opt.task == "repr-conflict")
        return runReprConflictTask(opt);
    if (opt.task == "tie-probe")
        return runTieProbeTask(opt);
    if (opt.task != "train" && opt.task != "eval")
    {
        std::cerr << "[错误] 未知 task '" << opt.task << "'\n";
        return 2;
    }

    Config cfg;
    if (!buildConfig(opt, cfg, err))
    {
        std::cerr << "[错误] " << err << '\n';
        return 2;
    }

    return opt.task == "train" ? runTrain(opt, cfg) : runEval(opt, cfg);
}
