// main.cpp -- 控制台菜单 + 命令行参数（方案 B：同一份 exe 读不同配置）+ 输入健壮性
#include <cstdlib>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <random>
#include <sstream>
#include <string>
#include <vector>

#ifdef _WIN32
#include <windows.h>
#endif

#include "config.h"
#include "evaluator.h"
#include "grid.h"
#include "launch.h"
#include "qtable.h"
#include "storage.h"
#include "trainer.h"

namespace
{

    const char *kDefaultConfigPath = "config.txt";

    // 命令行选项。
    //   参数全部走「配置文件 + 少量命令行覆盖」，程序本身不维护参数矩阵。
    struct CliOptions
    {
        std::string configPath = kDefaultConfigPath; // --config
        // --config 是否由命令行显式给出。
        // 只有它才能区分「用户点名了某个配置文件」与「没给、按默认路径找」。
        // 两者的失败处理必须不同：显式指定就是明确的意图，读不了/格式坏了要
        // 直接失败；隐式默认只是兜底，文件不存在时才允许退回内置默认值。
        bool configExplicit = false;
        std::string outPath;                         // --out：本次生效配置的快照
        bool batch = false;                          // --batch：训练 + 评估 + 写 CSV 后退出（供扫描脚本）
        bool printConfig = false;                    // --print-config
        bool bfs = false;                            // --bfs：载入地图 + 打印 + BFS 基准
        bool episode = false;                        // --episode=<N>：P2 单回合演示（随机 + 不学习）
        int episodeCount = 0;                        // --episode 的回合数
        bool train = false;                          // --train：训练 + 评估
        bool demo = false;                            // --demo：用 Q 表贪心跑一个回合
        std::string csvPath;                         // --csv：评估结果 CSV
        std::string saveQPath;                       // --save-q：训练后保存 Q 表
        std::string loadQPath;                       // --load-q：启动时加载 Q 表
        bool help = false;                           // -h / --help
        bool hasSeed = false;                        // --seed 是否显式给出
        int seed = 0;                                // --seed 的值（最后生效，覆盖配置文件）
        std::string mapPath;                         // --map：覆盖配置文件里的 map
        bool hasMap = false;                         // --map 是否显式给出
        std::vector<std::string> overrides;          // --set key=value，按出现顺序应用
    };

    // 用法里不打印 argv[0]：Windows 的命令行是 GBK，而控制台已切 UTF-8，
    // 中文路径会变成乱码。固定名字。
    void printUsage()
    {
        std::cout << "用法: robot.exe [选项]\n"
                     "  --config=<路径>     配置文件路径（默认 "
                  << kDefaultConfigPath << "）\n"
                                           "  --map=<路径>        覆盖地图文件（最后生效；主实验按地图循环时由脚本传入）\n"
                                           "  --set <键>=<值>     覆盖单个参数，可重复；复用配置文件的同一套解析与校验\n"
                                           "  --seed=<非负整数>   覆盖随机种子（最后生效，用于 5 个 seed 的批量实验）\n"
                                           "  --out=<路径>        把本次生效的完整参数写成快照文件（实验档案）\n"
                                           "  --print-config      打印生效参数后退出\n"
                                           "  --bfs               载入 map 指定的地图，打印 ASCII 与 BFS 基准后退出\n"
                                           "  --episode=<N>       跑 N 个随机回合（epsilon=1、不学习），逐步打印后退出\n"
                                           "  --train             训练 + 评估（不写 CSV，除非给 --csv / --out）后退出\n"
                                           "  --batch             训练 + 评估 + 写 CSV 后退出（供 sweep.ps1 调用，不进菜单）\n"
                                           "  --demo              用 Q 表贪心跑一个回合（配合 --load-q）后退出\n"
                                           "  --csv=<路径>        评估结果 CSV（20 列）\n"
                                           "  --save-q=<路径>     训练后保存 Q 表（§6.2）\n"
                                           "  --load-q=<路径>     启动时加载 Q 表（校验版本 / 尺寸 / 哈希）\n"
                                           "  -h, --help          显示本帮助\n"
                                           "注意：相对路径以「当前工作目录」为准，请在工程根目录运行。\n";
    }

    // 解析命令行。约定：--opt=value 与 --opt value 两种写法都支持。
    // 参数错误返回 false（调用方退出码 2），与「运行失败」（1）区分开，方便脚本判定。
    bool parseArgs(int argc, char **argv, CliOptions &opt, std::string &err)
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
                opt.help = true;
                continue;
            }
            if (name == "--batch" || name == "--print-config" || name == "--bfs" ||
                name == "--train" || name == "--demo")
            {
                if (hasValue)
                {
                    err = name + " 不接受参数";
                    return false;
                }
                if (name == "--batch")
                {
                    opt.batch = true;
                }
                else if (name == "--print-config")
                {
                    opt.printConfig = true;
                }
                else if (name == "--bfs")
                {
                    opt.bfs = true;
                }
                else if (name == "--train")
                {
                    opt.train = true;
                }
                else
                {
                    opt.demo = true;
                }
                continue;
            }
            if (name == "--config" || name == "--out" || name == "--set" || name == "--seed" ||
                name == "--map" || name == "--episode" || name == "--csv" ||
                name == "--save-q" || name == "--load-q")
            {
                if (!hasValue)
                {
                    if (i + 1 >= argc)
                    {
                        err = name + " 缺少参数";
                        return false;
                    }
                    value = argv[++i];
                }
                if (value.empty())
                {
                    err = name + " 的参数为空";
                    return false;
                }
                if (name == "--config")
                {
                    opt.configPath = value;
                    opt.configExplicit = true; // 显式与隐式必须分开处理
                }
                else if (name == "--out")
                {
                    opt.outPath = value;
                }
                else if (name == "--set")
                {
                    opt.overrides.push_back(value);
                }
                else if (name == "--map")
                {
                    opt.mapPath = value;
                    opt.hasMap = true;
                }
                else if (name == "--episode")
                {
                    std::istringstream ss(value);
                    int n = 0;
                    char extra = '\0';
                    if (!(ss >> n) || (ss >> extra) || n < 1)
                    {
                        err = "--episode 需要一个正整数，收到 '" + value + "'";
                        return false;
                    }
                    opt.episodeCount = n;
                    opt.episode = true;
                }
                else if (name == "--csv")
                {
                    opt.csvPath = value;
                }
                else if (name == "--save-q")
                {
                    opt.saveQPath = value;
                }
                else if (name == "--load-q")
                {
                    opt.loadQPath = value;
                }
                else
                {
                    std::istringstream ss(value);
                    int s = 0;
                    char extra = '\0';
                    if (!(ss >> s) || (ss >> extra) || s < 0)
                    {
                        err = "--seed 需要一个非负整数，收到 '" + value + "'";
                        return false;
                    }
                    opt.seed = s;
                    opt.hasSeed = true;
                }
                continue;
            }
            err = "未知选项 '" + arg + "'";
            return false;
        }
        return true;
    }

    // 菜单编号的唯一来源：readInt 的上界与 default 分支都引用它，
    // 避免"加了菜单项却忘了改 [0-6]"这类两处失配（原实现就是硬编码 6）。
    const int kMenuLast = 11;

    void printMenu()
    {
        std::cout << "\n===== 网格机器人 Q-learning 系统 =====\n"
                     "  1. 载入地图 + BFS\n"
                     "  2. 训练 + 评估\n"
                     "  3. 演示（贪心）\n"
                     "  4. 保存 Q 表\n"
                     "  5. 加载 Q 表\n"
                     "  6. 统计（当前 Q 表评估）\n"
                     "  7. 选择地图路径\n"
                     "  8. 修改参数\n"
                     "  9. 保存训练记录\n"
                     " 10. 加载训练记录\n"
                     " 11. 清除训练记录\n"
                     "  0. 退出\n";
    }

    // 等待回车，避免结果一闪而过；stdin 已到 EOF 时直接退出程序。
    void pauseConsole()
    {
        std::cout << "按回车键继续...";
        std::cout.flush();
        std::string dummy;
        if (!std::getline(std::cin, dummy))
        {
            std::cout << "\n[提示] 输入已结束（EOF），程序退出。\n";
            std::exit(EXIT_SUCCESS);
        }
        std::cout << '\n';
    }

    // 循环读取一个 [lo, hi] 范围内的整数；非数字、带杂字符、超范围都会提示并重读。
    int readInt(const std::string &prompt, int lo, int hi)
    {
        std::string line;
        for (;;)
        {
            std::cout << prompt;
            std::cout.flush();
            if (!std::getline(std::cin, line))
            {
                std::cout << "\n[提示] 输入已结束（EOF），程序退出。\n";
                std::exit(EXIT_SUCCESS);
            }
            std::istringstream ss(line);
            int value = 0;
            char extra = '\0';
            if (!(ss >> value) || (ss >> extra))
            {
                std::cout << "[错误] 请输入一个整数（" << lo << "~" << hi << "）。\n";
                continue;
            }
            if (value < lo || value > hi)
            {
                std::cout << "[错误] " << value << " 超出范围，请输入 "
                          << lo << "~" << hi << " 之间的整数。\n";
                continue;
            }
            return value;
        }
    }

    // 地图 + BFS 的最小可读输出：控制台菜单与 --bfs 共用，避免两套格式漂移。
    void printMapAndBfs(const Grid &grid, const std::string &mapPath)
    {
        std::cout << "[地图] " << mapPath << "  " << grid.rows() << "x" << grid.cols()
                  << "  起点(" << grid.rowOf(grid.startState()) << ','
                  << grid.colOf(grid.startState()) << ')'
                  << "  终点(" << grid.rowOf(grid.goalState()) << ','
                  << grid.colOf(grid.goalState()) << ")\n";
        grid.print(std::cout);

        const BfsResult bfs = bfsShortestPathWithPath(grid);
        if (bfs.steps < 0)
        {
            std::cout << "[BFS] 终点不可达（bfs_steps = -1）\n";
            return;
        }
        if (bfs.steps == 0)
        {
            std::cout << "[BFS] 起点与终点同格：0 步\n";
            return;
        }
        std::cout << "[BFS] 最短路 " << bfs.steps << " 步\n"
                  << "[BFS] 动作 " << pathToActions(grid, bfs.path) << '\n'
                  << "[BFS] 路径 " << pathToCoordinates(grid, bfs.path) << '\n';
    }

    // 奖励保留 3 位小数：Q 表要 17 位精度，演示输出不需要。
    std::string formatReward(double value)
    {
        std::ostringstream os;
        os << std::fixed << std::setprecision(3) << value;
        return os.str();
    }

    // 单回合轨迹：菜单 3 与 --episode 共用，避免两套格式漂移（同 printMapAndBfs 的思路）。
    void printEpisode(const Grid &grid, const EpisodeResult &result, int index, int stepLimit)
    {
        std::cout << "[回合 " << index << "] 步数=" << result.steps << " 结果=";
        if (result.success)
            std::cout << "成功";
        else if (result.truncated)
            std::cout << "截断（步数上限 " << stepLimit << "）";
        else
            std::cout << "未完成";
        std::cout << " 回报=" << formatReward(result.ret) << '\n';

        // 步号列宽：至少 3 位（保持原有输出形状），步数更多时自动加宽。
        int stepWidth = 3;
        for (int digits = 10; stepLimit >= digits; digits *= 10)
            ++stepWidth;

        for (int i = 0; i < result.steps; ++i)
        {
            const std::size_t k = static_cast<std::size_t>(i);
            const int from = result.states[k];
            const int to = result.states[k + 1];
            // 步号列宽按步数上限的实际位数算，别写死 3：
            // max_steps 可配到 200 以上，写死会让两位以上的步号把后面的列推歪。
            std::cout << "  [" << std::setw(stepWidth) << (i + 1) << "] "
                      << actionLetter(result.actions[k])
                      << " (" << grid.rowOf(from) << ',' << grid.colOf(from) << ") -> ("
                      << grid.rowOf(to) << ',' << grid.colOf(to) << ')'
                      << (from == to ? " 撞墙" : "") << "  r=" << formatReward(result.rewards[k])
                      << '\n';
        }
    }

    // 每 seed 评估 100 回合，回合数固定，不新增配置键。
    const int kEvalRuns = 100;

    std::string formatFixed(double value, int digits)
    {
        std::ostringstream os;
        os << std::fixed << std::setprecision(digits) << value;
        return os.str();
    }

    std::string formatPercent(double ratio)
    {
        std::ostringstream os;
        os << std::fixed << std::setprecision(1) << (ratio * 100.0) << '%';
        return os.str();
    }

    // CSV 的 path 列：`;` 分隔，撞墙步由 actions 直接给，不靠状态反推。
    std::string joinActions(const std::vector<int> &actions)
    {
        std::string out;
        for (std::size_t i = 0; i < actions.size(); ++i)
        {
            if (!out.empty())
                out += ';';
            out += actionLetter(actions[i]);
        }
        return out;
    }

    // 由 --out 快照路径派生 CSV：config_s1.txt → result_s1.csv（同目录，）。
    std::string deriveCsvPath(const std::string &outPath)
    {
        const std::size_t slash = outPath.find_last_of("/\\");
        const std::string dir = (slash == std::string::npos) ? std::string() : outPath.substr(0, slash + 1);
        const std::string name = (slash == std::string::npos) ? outPath : outPath.substr(slash + 1);
        const std::string prefix = "config_";
        const std::string suffix = ".txt";
        if (name.size() > prefix.size() + suffix.size() &&
            name.compare(0, prefix.size(), prefix) == 0 &&
            name.compare(name.size() - suffix.size(), suffix.size(), suffix) == 0)
        {
            const std::string mid =
                name.substr(prefix.size(), name.size() - prefix.size() - suffix.size());
            return dir + "result_" + mid + ".csv";
        }
        return dir + "result.csv";
    }

    void printTrainSummary(const TrainStats &stats)
    {
        const double rate =
            stats.episodes > 0 ? static_cast<double>(stats.successes) / stats.episodes : 0.0;
        std::cout << "[训练] " << stats.episodes << " 回合：成功 " << stats.successes << " ("
                  << formatPercent(rate) << ") / 截断 " << stats.truncated << " / 平均回报 "
                  << formatFixed(stats.avgRet, 3) << " / 成功回合平均步数 "
                  << formatFixed(stats.avgStepsOnSuccess, 3) << " / 末 eps "
                  << formatFixed(stats.finalEpsilon, 3) << '\n';
    }

    void printEvalSummary(const Grid &grid, const EvalStats &stats)
    {
        std::cout << "[评估] " << stats.runs << " 回合（eps=0，不更新 Q）：成功率 "
                  << formatPercent(stats.successRate) << " (" << stats.successes << '/'
                  << stats.runs << ") / 成功回合平均步数 "
                  << formatFixed(stats.avgStepsOnSuccess, 3) << " / 含截断平均 "
                  << formatFixed(stats.avgStepsAll, 3) << " / 截断 " << stats.truncated << '\n';

        const int bfs = bfsShortestPath(grid);
        if (bfs < 0)
        {
            std::cout << "[BFS] 终点不可达（bfs_steps = -1）：成功率恒 0 属预期\n";
            return;
        }
        if (bfs == 0)
        {
            std::cout << "[BFS] 起点与终点同格：0 步\n";
            return;
        }
        const double ratio = stats.avgStepsOnSuccess > 0.0 ? stats.avgStepsOnSuccess / bfs : 0.0;
        std::cout << "[BFS] 最短路 " << bfs << " 步 → step_ratio = " << formatFixed(ratio, 3)
                  << "（只算成功回合）\n";
    }

    // 训练 + 评估 +（可选）CSV / 存档。--train 与 --batch 共用，sweep.ps1 走 --batch。
    int runTrainAndEval(const Config &cfg, const std::string &csvPath,
                        const std::string &saveQPath)
    {
        Grid grid;
        std::string mapErr;
        if (!grid.loadFromFile(cfg.mapPath, mapErr))
        {
            std::cerr << "[错误] 地图载入失败：" << mapErr << '\n';
            return 1;
        }

        printMapAndBfs(grid, cfg.mapPath);

        QTable table(grid.rows(), grid.cols());
        std::mt19937 trainRng(cfg.seed); // 训练与评估不共用 rng
        std::vector<EpisodeLog> log;
        const TrainStats trainStats = train(grid, table, trainRng, cfg, log, std::cout);
        printTrainSummary(trainStats);

        std::mt19937 evalRng(cfg.seed * 2u + 1u);
        const EvalStats evalStats = evaluate(grid, table, evalRng, cfg, kEvalRuns);
        printEvalSummary(grid, evalStats);

        if (!saveQPath.empty())
        {
            std::string saveErr;
            if (!saveQTable(saveQPath, grid, table, cfg, saveErr))
            {
                std::cerr << "[错误] " << saveErr << '\n';
                return 1;
            }
            std::cout << "[存档] Q 表已写入 " << saveQPath << "（地图哈希 "
                      << grid.layoutHashHex() << "）\n";
        }

        if (!csvPath.empty())
        {
            ResultRecord record;
            record.seed = cfg.seed;
            record.mapId = mapIdFromPath(cfg.mapPath);
            record.episodes = cfg.train_episodes;
            record.config = cfg;
            record.trainSuccessRate =
                trainStats.episodes > 0
                    ? static_cast<double>(trainStats.successes) / trainStats.episodes
                    : 0.0;
            record.evalSuccessRate = evalStats.successRate;
            record.avgStepsOnSuccess = evalStats.avgStepsOnSuccess;
            record.avgStepsAll = evalStats.avgStepsAll;
            record.truncatedCount = evalStats.truncated;
            record.bfsSteps = bfsShortestPath(grid);
            record.path = joinActions(evalStats.samplePathActions);

            std::string csvErr;
            if (!writeResultCsv(csvPath, record, csvErr))
            {
                std::cerr << "[错误] " << csvErr << '\n';
                return 1;
            }
            std::cout << "[CSV] 已写入 " << csvPath << '\n';
        }
        return 0;
    }

    void showConfig(const std::string &path, const Config &cfg)
    {
        std::cout << "[配置] 来源=" << path << '\n'
                  << "       map=" << cfg.mapPath << '\n'
                  << "       alpha=" << cfg.alpha
                  << "  gamma=" << cfg.gamma
                  << "  epsilon=" << cfg.epsilon
                  << "  epsilon_min=" << cfg.epsilon_min
                  << "  epsilon_decay=" << cfg.epsilon_decay << '\n'
                  << "       train_episodes=" << cfg.train_episodes
                  << "  max_steps=" << cfg.max_steps
                  << "  max_steps_multiplier=" << cfg.max_steps_multiplier
                  << "  seed=" << cfg.seed << '\n'
                  << "       step_reward=" << cfg.step_reward
                  << "  goal_reward=" << cfg.goal_reward
                  << "  wall_reward=" << cfg.wall_reward << '\n';
    }

    // 把 Q 表/日志的来源元数据打出来（只展示，不改任何参数）。
    // 没有 meta 的旧存储就如实说未知——这里的 cfg 是"当前参数"，不是训练条件。
    // 只显示存档真的记录过的字段；没记录的写「未记录」，不用默认值冒充。
    void showTrainedMeta(const std::string &indent, const TrainedMeta &meta)
    {
        if (!meta.known)
        {
            std::cout << indent << "来源：未知（该存档未记录训练条件，或明确标注为 unknown；"
                                     "当前参数不代表它的训练条件）\n";
            return;
        }

        std::ostringstream os;
        os << indent << "来源：";
        bool first = true;
        auto put = [&](const char *label, double value, unsigned int field) {
            if (!meta.has(field))
                return;
            if (!first)
                os << "  ";
            os << label << '=' << formatRoundTrip(value);
            first = false;
        };
        auto putInt = [&](const char *label, long value, unsigned int field) {
            if (!meta.has(field))
                return;
            if (!first)
                os << "  ";
            os << label << '=' << value;
            first = false;
        };
        put("alpha", meta.cfg.alpha, TrainedMeta::FieldAlpha);
        put("gamma", meta.cfg.gamma, TrainedMeta::FieldGamma);
        put("epsilon", meta.cfg.epsilon, TrainedMeta::FieldEpsilon);
        put("epsilon_min", meta.cfg.epsilon_min, TrainedMeta::FieldEpsilonMin);
        put("epsilon_decay", meta.cfg.epsilon_decay, TrainedMeta::FieldEpsilonDecay);
        putInt("seed", static_cast<long>(meta.cfg.seed), TrainedMeta::FieldSeed);
        putInt("episodes", meta.cfg.train_episodes, TrainedMeta::FieldEpisodes);
        putInt("max_steps", meta.cfg.max_steps, TrainedMeta::FieldMaxSteps);
        putInt("max_steps_multiplier", meta.cfg.max_steps_multiplier,
               TrainedMeta::FieldMaxStepsMultiplier);
        put("step_reward", meta.cfg.step_reward, TrainedMeta::FieldStepReward);
        put("goal_reward", meta.cfg.goal_reward, TrainedMeta::FieldGoalReward);
        put("wall_reward", meta.cfg.wall_reward, TrainedMeta::FieldWallReward);
        if (first)
            os << "（只有地图哈希，训练参数全部未记录）";
        os << '\n';
        std::cout << os.str();

        if (meta.has(TrainedMeta::FieldMapPath) && !meta.mapPath.empty())
            std::cout << indent << "      map=" << meta.mapPath
                      << (meta.has(TrainedMeta::FieldMapHash) ? "  hash=" + meta.mapHash : "")
                      << '\n';
        else if (meta.has(TrainedMeta::FieldMapHash))
            std::cout << indent << "      map hash=" << meta.mapHash
                      << "（地图路径未记录）\n";
    }

    // 读一整行（可含空格）；EOF 时与 readInt 一致地退出。
    std::string readLine(const std::string &prompt)
    {
        std::cout << prompt;
        std::cout.flush();
        std::string line;
        if (!std::getline(std::cin, line))
        {
            std::cout << "\n[提示] 输入已结束（EOF），程序退出。\n";
            std::exit(EXIT_SUCCESS);
        }
        return line;
    }

    // 菜单 7：交互式选择地图。先试载入再落定 cfg.mapPath，
    // 载入失败不改变任何状态（与菜单 1 的「失败不覆盖内存」保持一致）。
    bool selectMapInteractively(Config &cfg, Grid &grid, std::string &mapPathOut)
    {
        std::cout << "[当前地图] " << cfg.mapPath << '\n';
        const std::string line = readLine("请输入新的地图路径（回车取消）：");
        if (line.empty())
        {
            std::cout << "（已取消，地图未改动。）\n";
            return false;
        }

        Grid loaded;
        std::string mapErr;
        if (!loaded.loadFromFile(line, mapErr))
        {
            std::cout << "[错误] 地图载入失败：" << mapErr << "\n"
                      << "       地图未改动。\n";
            return false;
        }

        cfg.mapPath = line;
        grid = loaded;
        mapPathOut = line;
        std::cout << "[地图] 已切换到 " << line << '\n';
        printMapAndBfs(grid, mapPathOut);
        return true;
    }

    // 菜单 8：交互式改一个参数。输入格式与 config.txt / --set 完全一致（key=value），
    // 并且走同一个 applyConfigEntry + validateConfig——不另造第三套参数解析规则。
    // 任一环节失败都整体回滚，绝不留"改了一半"的配置。
    void editOneParamInteractively(const std::string &configPath, Config &cfg)
    {
        showConfig(configPath, cfg);
        const std::string line = readLine("\n请输入要修改的项（key=value，回车取消）：");
        if (line.empty())
        {
            std::cout << "（已取消，参数未改动。）\n";
            return;
        }

        const std::size_t eq = line.find('=');
        if (eq == std::string::npos || eq == 0)
        {
            std::cout << "[错误] 需要 key=value 形式，收到 '" << line << "'\n"
                      << "       参数未改动。\n";
            return;
        }

        const Config backup = cfg;
        std::string err;
        // strict = true：交互输入等同命令行，拼错键名必须当场报错。
        if (!applyConfigEntry(cfg, line.substr(0, eq), line.substr(eq + 1), "菜单修改参数", err,
                              true))
        {
            cfg = backup;
            std::cout << "[错误] " << err << "\n       参数未改动。\n";
            return;
        }
        // 单条合法不等于组合合法（如 epsilon_min > epsilon）：整体重校验，失败回滚。
        if (!validateConfig(cfg, "菜单修改后的配置", err))
        {
            cfg = backup;
            std::cout << "[错误] " << err << "\n       参数未改动（整体校验失败，已回滚）。\n";
            return;
        }

        std::cout << "[参数] 已更新（本次运行生效，不写回 " << configPath << "）：\n";
        showConfig(configPath, cfg);
    }

    void printEpisodeSummary(const EpisodeSummary &s, const std::string &source)
    {
        std::cout << "[训练记录] " << source << '\n'
                  << "           回合数=" << s.episodes << "  成功=" << s.successes << " ("
                  << formatPercent(s.successRate) << ")  截断=" << s.truncated << '\n'
                  << "           成功回合平均步数=" << formatFixed(s.avgStepsOnSuccess, 3)
                  << "  平均回报=" << formatFixed(s.avgRet, 3)
                  << "  最高单回合回报=" << formatFixed(s.bestRet, 3)
                  << "  末 eps=" << formatFixed(s.finalEpsilon, 3) << '\n';
    }

} // namespace

int main(int argc, char **argv)
{
#ifdef _WIN32
    // 源码是 UTF-8：把控制台输入输出切到 UTF-8，避免中文菜单乱码。
    // 统一走 launch 里的实现，别在这里再抄一遍 SetConsoleCP 调用。
    launch::useUtf8Console();
#endif

    // 双击 build\robot.exe 时工作目录是 build\：先切回工程根目录，
    // 否则 config.txt 与 data/maps/ 都找不到。带参数运行时保持命令行语义不变。
    if (argc == 1)
        launch::switchToProjectRoot();

    CliOptions opt;
    std::string err;
    if (!parseArgs(argc, argv, opt, err))
    {
        std::cerr << "[错误] " << err << "\n\n";
        printUsage();
        return 2; // 2 = 参数错误；1 = 运行期失败。脚本据此区分，不中断整批扫描。
    }
    if (opt.help)
    {
        printUsage();
        return 0;
    }

    Config cfg;
    // 三种情况必须区分开，不能一律降级。
    //   (a) 命令行显式给了 --config —— 用户点名了这份配置，读不到/格式坏都是
    //       意图落空，必须非零退出。哪怕给的正是默认路径名 config.txt 也一样：
    //       "我说了用这个" 与 "你没说" 是两种意图。
    //   (b) 没给 --config，默认 config.txt 真的不存在 —— 首次运行的正常情形，
    //       提示一句然后用手册里的默认值，退出码仍为 0。
    //   (c) 没给 --config，默认 config.txt 存在但读不了/解析失败 —— 这不是
    //       "找不到文件"，而是"文件坏了"。悄悄用默认参数继续，会让一批结果
    //       标着实验参数却其实没读到，比直接失败危险得多，所以同样非零退出。
    bool configMissing = false;
    if (!loadConfig(opt.configPath, cfg, err, &configMissing))
    {
        if (opt.configExplicit)
        {
            std::cerr << "[错误] 显式指定的配置文件 " << opt.configPath
                      << " 加载失败：" << err << '\n';
            return 1;
        }
        if (!configMissing)
        {
            std::cerr << "[错误] 默认配置文件 " << opt.configPath
                      << " 存在但无法读取或解析失败：" << err << '\n'
                      << "       请修正该文件，或用 --config 指定另一份配置。\n";
            return 1;
        }
        std::cout << "[提示] 未找到默认配置文件 " << opt.configPath << "，本次使用内置默认参数继续。\n"
                  << "       如需自定义参数，可创建该文件或用 --config 指定。\n";
    }

    for (std::size_t i = 0; i < opt.overrides.size(); ++i)
    {
        const std::string &item = opt.overrides[i];
        const std::size_t eq = item.find('=');
        if (eq == std::string::npos || eq == 0)
        {
            std::cerr << "[错误] --set 需要 key=value 形式，收到 '" << item << "'\n";
            return 2;
        }
        // strict = true：命令行是显式输入，未知键必须报错而不是静默忽略。
        if (!applyConfigEntry(cfg, item.substr(0, eq), item.substr(eq + 1), "--set", err, true))
        {
            std::cerr << "[错误] " << err << '\n';
            return 2;
        }
    }
    if (opt.hasSeed)
        cfg.seed = static_cast<unsigned int>(opt.seed);
    if (opt.hasMap)
        cfg.mapPath = opt.mapPath;

    // 覆盖之后必须整体重校验：单条合法不等于组合合法（如 epsilon_min > epsilon）。
    if (!validateConfig(cfg, "命令行覆盖后的配置", err))
    {
        std::cerr << "[错误] " << err << '\n';
        return 2;
    }

    showConfig(opt.configPath, cfg);

    // 快照记录本次实验的完整参数，与 CSV 一起用于复现。
    if (!opt.outPath.empty())
    {
        std::ofstream out(opt.outPath.c_str());
        if (!out)
        {
            std::cerr << "[错误] 无法写入快照文件 " << opt.outPath << '\n'
                      << "       上级目录必须已存在（MinGW 8.1 无 <filesystem>，程序不自动建目录）；\n"
                      << "       scripts\\sweep.ps1 会自动创建批次目录。\n";
            return 1;
        }
        out << configSnapshot(cfg);
        if (!out)
        {
            std::cerr << "[错误] 写入快照文件失败 " << opt.outPath << '\n';
            return 1;
        }
        std::cout << "[快照] 已写入 " << opt.outPath << '\n';
    }
    if (opt.printConfig)
    {
        std::cout << configSnapshot(cfg);
        return 0;
    }
    if (opt.bfs)
    {
        Grid grid;
        std::string mapErr;
        if (!grid.loadFromFile(cfg.mapPath, mapErr))
        {
            std::cerr << "[错误] 地图载入失败：" << mapErr << '\n';
            return 1;
        }
        printMapAndBfs(grid, cfg.mapPath);
        return 0;
    }
    if (opt.episode)
    {
        Grid grid;
        std::string mapErr;
        if (!grid.loadFromFile(cfg.mapPath, mapErr))
        {
            std::cerr << "[错误] 地图载入失败：" << mapErr << '\n';
            return 1;
        }

        QTable table(grid.rows(), grid.cols()); // 全 0：P2 不训练
        std::mt19937 rng(cfg.seed);
        const int stepLimit = stepLimitFor(grid, cfg);

        std::cout << "[单回合演示] map=" << cfg.mapPath << " seed=" << cfg.seed
                  << " epsilon=1 learn=0 stepLimit=" << stepLimit
                  << " 回合数=" << opt.episodeCount << '\n';

        int successCount = 0;
        int truncatedCount = 0;
        for (int i = 1; i <= opt.episodeCount; ++i)
        {
            const EpisodeResult result = runEpisode(grid, table, rng, cfg, 1.0, false);
            printEpisode(grid, result, i, stepLimit);
            if (result.success)
                ++successCount;
            else if (result.truncated)
                ++truncatedCount;
        }
        std::cout << "[汇总] 成功 " << successCount << " / 截断 " << truncatedCount << " / 共 "
                  << opt.episodeCount << " 回合\n";
        return 0;
    }
    if (opt.demo)
    {
        Grid grid;
        std::string mapErr;
        if (!grid.loadFromFile(cfg.mapPath, mapErr))
        {
            std::cerr << "[错误] 地图载入失败：" << mapErr << '\n';
            return 1;
        }

        QTable table(grid.rows(), grid.cols()); // 全 0 时贪心等价随机
        if (!opt.loadQPath.empty())
        {
            std::string loadErr;
            TrainedMeta loadedMeta;
            if (!loadQTable(opt.loadQPath, grid, table, loadErr, LoadMode::StrictHash, nullptr,
                            &loadedMeta))
            {
                std::cerr << "[错误] " << loadErr << '\n';
                return 1;
            }
            std::cout << "[存档] 已加载 " << opt.loadQPath << "（地图哈希 "
                      << grid.layoutHashHex() << "）\n";
            showTrainedMeta("       ", loadedMeta);
        }

        std::mt19937 rng(cfg.seed * 2u + 1u); // 演示 / 评估共用 evalRng
        const int stepLimit = stepLimitFor(grid, cfg);
        const EpisodeResult result = runEpisode(grid, table, rng, cfg, 0.0, false);
        printEpisode(grid, result, 1, stepLimit);
        return 0;
    }
    if (opt.batch || opt.train)
    {
        std::string csvPath = opt.csvPath;
        if (csvPath.empty() && !opt.outPath.empty())
            csvPath = deriveCsvPath(opt.outPath);
        return runTrainAndEval(cfg, csvPath, opt.saveQPath);
    }

    // 菜单里跨选项保持状态：地图 + Q 表 + 是否已训练/加载（否则菜单 3 没法演示）。
    Grid currentGrid;
    QTable currentTable;
    bool gridReady = false;
    bool tableReady = false;
    std::string currentMapPath;
    const std::string kMenuQTablePath = "q_table.txt";
    const std::string kMenuEpisodesPath = "episodes.csv";
    // 最近一次训练的逐回合记录：菜单 9 把它落盘（需求第 40 行的"训练记录的保存"）。
    // 加载训练记录后也放这里，于是"训练 → 保存 → 下次运行 → 加载 → 查看"闭环。
    std::vector<EpisodeLog> currentLog;

    // 与 Q 表绑定的「训练来源快照」。
    //
    // 为什么不能用当前 cfg 保存：训练完 alpha=0.1，之后按 8 把 alpha 改成 0.3，
    // 再按 4 保存——写出的 meta 会声称 alpha=0.3，而 Q 值其实是在 0.1 下学的。
    // 这类错标不会让程序崩，只会让复现实验的人拿到一份"参数对不上"的存档，
    // 属于最难查的错误。所以在训练成功的那一刻把 cfg + 地图快照下来，保存时
    // 一律用快照；之后无论怎么改参数，历史来源都不会被改写。
    //
    // currentTableMeta.known=false 表示「当前 Q 表不是本次运行训练出来的，来源未知」
    // （例如从没有 meta 的旧存档加载进来）。这时如实写 source=unknown。
    TrainedMeta currentTableMeta;
    // 训练记录的来源（菜单 9 写 sidecar 用）。默认未知：没训练过就没有来源。
    TrainedMeta currentLogMeta;

    // 训练记录是否已经和当前地图对不上（换图后 currentLog 仍属于旧图）。
    // 换图时不清空记录（那是用户的实验数据，不能替他删），但必须说清楚。
    bool logFromOtherMap = false;

    // 菜单 2/3/4/5 都要求「有地图」：未载入时自动按 cfg.mapPath 载入一次，
    // 演示路径不需要先按一次 1 载入地图。
    auto ensureGrid = [&]() -> bool
    {
        if (gridReady)
            return true;
        std::string mapErr;
        if (!currentGrid.loadFromFile(cfg.mapPath, mapErr))
        {
            std::cout << "[错误] 地图载入失败：" << mapErr << '\n';
            return false;
        }
        currentMapPath = cfg.mapPath;
        currentTable.reset(currentGrid.rows(), currentGrid.cols());
        gridReady = true;
        return true;
    };

    for (;;)
    {
        printMenu();
        const int choice = readInt("请选择 [0-" + std::to_string(kMenuLast) + "]: ", 0, kMenuLast);
        if (choice == 0)
        {
            std::cout << "再见。\n";
            // 双击运行时窗口会立刻关闭，结果来不及看；stdin 被重定向时该函数直接返回，
            // 不影响脚本与管道（见 launch::pauseBeforeExit）。
            launch::pauseBeforeExit();
            return 0;
        }
        switch (choice)
        {
        case 1:
        {
            Grid loaded;
            std::string mapErr;
            if (!loaded.loadFromFile(cfg.mapPath, mapErr))
            {
                std::cout << "[错误] 地图载入失败：" << mapErr << '\n'
                          << "       本次不覆盖任何内存中的地图，菜单继续可用。\n";
                break;
            }
            currentGrid = loaded;
            currentMapPath = cfg.mapPath;
            currentTable.reset(currentGrid.rows(), currentGrid.cols()); // 换图 = Q 表清零
            gridReady = true;
            tableReady = false;
            currentTableMeta = TrainedMeta(); // 旧表的来源快照作废
            if (!currentLog.empty())
                logFromOtherMap = true; // 记录仍是旧图的，别假装它属于新图
            printMapAndBfs(currentGrid, currentMapPath);
            std::cout << "（Q 表已按新地图清零；训练或加载后才能做贪心演示。）\n";
            if (logFromOtherMap)
                std::cout << "[提示] 当前的逐回合训练记录仍属于旧地图；"
                             "按 9 保存时会写入来源 sidecar，按 11 可清除。\n";
            break;
        }
        case 2:
        {
            if (!ensureGrid())
                break;
            // 每次训练都从零开始：同一 seed 重训必须可复现。
            currentTable.reset(currentGrid.rows(), currentGrid.cols());

            std::mt19937 trainRng(cfg.seed);
            std::vector<EpisodeLog> log;
            std::cout << "[训练] map=" << currentMapPath << " seed=" << cfg.seed
                      << " episodes=" << cfg.train_episodes
                      << " stepLimit=" << stepLimitFor(currentGrid, cfg) << '\n';
            const TrainStats stats = train(currentGrid, currentTable, trainRng, cfg, log, std::cout);
            printTrainSummary(stats);

            std::mt19937 evalRng(cfg.seed * 2u + 1u);
            const EvalStats evalStats =
                evaluate(currentGrid, currentTable, evalRng, cfg, kEvalRuns);
            printEvalSummary(currentGrid, evalStats);
            tableReady = true;
            // 训练成功的那一刻把「训练条件」快照下来，与 Q 表绑定。
            // 之后按 8 改参数只影响后续训练，不会污染这张表的来源标注。
            currentTableMeta = TrainedMeta();
            currentTableMeta.known = true;
            currentTableMeta.fields = TrainedMeta::kAllFields;
            currentTableMeta.cfg = cfg;
            currentTableMeta.mapPath = currentMapPath;
            currentTableMeta.mapHash = currentGrid.layoutHashHex();
            // 逐回合记录留给菜单 9 落盘：训练完不保存就等于没留实验轨迹。
            currentLog = log;
            currentLogMeta = currentTableMeta; // 记录与表同源，同一份快照
            logFromOtherMap = false;
            std::cout << "（逐回合记录已保留，按 9 可保存到 " << kMenuEpisodesPath << "。）\n";
            break;
        }
        case 3:
        {
            if (!ensureGrid())
                break;
            if (!tableReady)
                std::cout << "（Q 表尚未训练/加载；全 0 时贪心等价随机。）\n";
            std::mt19937 rng(cfg.seed * 2u + 1u);
            const EpisodeResult result =
                runEpisode(currentGrid, currentTable, rng, cfg, 0.0, false);
            printEpisode(currentGrid, result, 1, stepLimitFor(currentGrid, cfg));
            break;
        }
        case 4:
        {
            if (!ensureGrid())
                break;
            // 未训练就保存，写出的是全 0 Q 表；之后菜单 5 又能把它读回来，
            // 于是"有存档"看起来像训练过，评估/演示都会给出误导性的结论。
            // 与菜单 6 用同一套前置检查，保持"未训练/未加载"的判定只有一处口径。
            if (!tableReady)
            {
                std::cout << "（Q 表尚未训练/加载；先按 2 训练或 5 加载，再保存。）\n";
                break;
            }
            std::string saveErr;
            // 用「训练来源快照」而不是当前 cfg 写 meta。
            if (!saveQTable(kMenuQTablePath, currentGrid, currentTable, currentTableMeta, saveErr))
                std::cout << "[错误] " << saveErr << '\n';
            else
            {
                std::cout << "[存档] 已保存到 " << kMenuQTablePath << "（地图哈希 "
                          << currentGrid.layoutHashHex() << "）\n";
                if (currentTableMeta.known)
                    showTrainedMeta("       ", currentTableMeta);
                else
                    std::cout << "       来源：未知（这张表不是本次运行训练得出的）\n";
            }
            break;
        }
        case 5:
        {
            if (!ensureGrid())
                break;
            std::string loadErr;
            TrainedMeta loadedMeta;
            if (!loadQTable(kMenuQTablePath, currentGrid, currentTable, loadErr,
                            LoadMode::StrictHash, nullptr, &loadedMeta))
            {
                std::cout << "[错误] " << loadErr << '\n'
                          << "       内存中的 Q 表保持不变。\n";
            }
            else
            {
                tableReady = true;
                // 文件带 meta 就把它作为「来源元数据」展示（只展示，从不覆盖
                // 当前 cfg——加载一份旧存档不该悄悄改掉用户现在的参数）；
                // 没有 meta 就标「未知来源」，绝不拿当前 cfg 冒名顶替。
                currentTableMeta = loadedMeta;
                std::cout << "[存档] 已加载 " << kMenuQTablePath << "（地图哈希 "
                          << currentGrid.layoutHashHex() << "）\n";
                showTrainedMeta("       ", loadedMeta);
            }
            break;
        }
        case 6:
        {
            if (!ensureGrid())
                break;
            if (!tableReady)
            {
                std::cout << "（Q 表尚未训练/加载；先按 2 训练或 5 加载。）\n";
                break;
            }
            // 统计只对「当前地图 + 当前 Q 表」评估一次：不训练、不遍历地图。
            // evalRng 与菜单 2 末尾同一构造式，因此同一 Q 表两次评估逐字一致。
            std::cout << "[统计] map=" << currentMapPath << " seed=" << cfg.seed
                      << " 评估回合=" << kEvalRuns << "（eps=0，不更新 Q）\n";
            std::mt19937 evalRng(cfg.seed * 2u + 1u);
            const EvalStats stats = evaluate(currentGrid, currentTable, evalRng, cfg, kEvalRuns);
            printEvalSummary(currentGrid, stats);
            break;
        }
        case 7:
        {
            // 换地图必须同时清 Q 表：旧表的行列数与新图对不上，留着就是错的。
            if (selectMapInteractively(cfg, currentGrid, currentMapPath))
            {
                currentTable.reset(currentGrid.rows(), currentGrid.cols());
                gridReady = true;
                tableReady = false;
                currentTableMeta = TrainedMeta(); // 旧表的来源快照作废
                std::cout << "（Q 表已按新地图清零；训练或加载后才能做贪心演示。）\n";
                // 换图不动训练记录（那是用户的实验数据），但要
                // 明确告诉用户"手上这份记录已经不属于当前地图"，并给出处置入口。
                if (!currentLog.empty())
                {
                    logFromOtherMap = true;
                    std::cout << "[提示] 当前的逐回合训练记录仍属于旧地图"
                              << (currentLogMeta.known && !currentLogMeta.mapPath.empty()
                                      ? "（" + currentLogMeta.mapPath + "）"
                                      : "")
                              << "。按 9 保存会同时写出 xxx.meta.txt 说明归属；"
                                 "按 11 可清除它。\n";
                }
            }
            break;
        }
        case 8:
        {
            // 参数改动可能换掉 map：若地图路径变了，内存里的地图与 Q 表都必须作废，
            // 否则后面按 2 训练用的还是旧地图，而输出里印的却是新 cfg.mapPath。
            const std::string oldMapPath = cfg.mapPath;
            editOneParamInteractively(opt.configPath, cfg);
            if (cfg.mapPath != oldMapPath)
            {
                gridReady = false;
                tableReady = false;
                currentMapPath.clear();
                currentTableMeta = TrainedMeta();
                std::cout << "（地图路径已改变，内存中的地图与 Q 表已作废；"
                          << "下次按 2/3 会自动载入新地图。）\n";
                if (!currentLog.empty())
                {
                    logFromOtherMap = true;
                    std::cout << "[提示] 当前的逐回合训练记录仍属于旧地图；"
                                 "按 9 保存会写出 sidecar，按 11 可清除。\n";
                }
            }
            break;
        }
        case 9:
        {
            if (currentLog.empty())
            {
                std::cout << "（当前没有训练记录；先按 2 训练，或按 10 加载已有记录。）\n";
                break;
            }
            // 记录的来源用「训练时的快照」，不是当前的 cfg——同菜单 4 的理由。
            std::string saveErr;
            if (!saveEpisodesCsv(kMenuEpisodesPath, currentLog, currentLogMeta, saveErr))
            {
                std::cout << "[错误] " << saveErr << '\n';
                break;
            }
            std::cout << "[记录] 已保存到 " << kMenuEpisodesPath << "（" << currentLog.size()
                      << " 回合）\n";
            if (currentLogMeta.known)
            {
                std::cout << "       来源 sidecar：" << kMenuEpisodesPath
                          << ".meta.txt（含 CSV 的 SHA-256，可校验是否同一组）";
                if (currentLogMeta.has(TrainedMeta::FieldMapPath) &&
                    !currentLogMeta.mapPath.empty())
                    std::cout << " map=" << currentLogMeta.mapPath;
                else
                    std::cout << " map=（未记录）";
                if (currentLogMeta.has(TrainedMeta::FieldSeed))
                    std::cout << " seed=" << currentLogMeta.cfg.seed;
                std::cout << "）\n";
            }
            else
                std::cout << "       来源未知（这份记录不是本次运行训练得出的；"
                             "sidecar 会以 source=unknown 覆盖旧旁文件，避免旧出处残留）\n";            if (logFromOtherMap)
                std::cout << "[警告] 这份记录属于旧地图，与当前地图 "
                          << (currentMapPath.empty() ? cfg.mapPath : currentMapPath)
                          << " 不一致；sidecar 里记的是训练时的地图。\n";
            printEpisodeSummary(summarizeEpisodes(currentLog), kMenuEpisodesPath);
            break;
        }
        case 10:
        {
            std::vector<EpisodeLog> loaded;
            std::string loadErr;
            if (!loadEpisodesCsv(kMenuEpisodesPath, loaded, loadErr))
            {
                std::cout << "[错误] " << loadErr << '\n'
                          << "       内存中的训练记录保持不变。\n";
                break;
            }
            currentLog.swap(loaded);
            // 7 列 CSV 里没有地图/seed/奖励列，读回来的记录来源要靠 sidecar。
            // 只有当 sidecar 存在**且内容哈希与这份 CSV 对得上**时才恢复归属；
            // 否则如实记未知，绝不拿当前 cfg 填充。
            std::string metaWhy;
            TrainedMeta loadedLogMeta;
            const bool metaOk = loadEpisodesMeta(kMenuEpisodesPath, loadedLogMeta, metaWhy);
            currentLogMeta = metaOk ? loadedLogMeta : TrainedMeta();
            logFromOtherMap = false;
            std::cout << "[记录] 已加载 " << kMenuEpisodesPath << '\n';
            if (metaOk)
            {
                std::cout << "       sidecar 校验通过（内容哈希一致），来源：\n";
                showTrainedMeta("       ", loadedLogMeta);
            }
            else
            {
                std::cout << "       来源不可用：" << metaWhy << "\n"
                          << "       本次加载按「来源未知」处理，不把当前参数当作它的训练条件。\n";
            }
            printEpisodeSummary(summarizeEpisodes(currentLog), kMenuEpisodesPath);
            break;
        }
        case 11:
        {
            // 换图后旧记录与当前上下文不符时，需要一个明确的清除入口：
            // 用户需要一个明确动作把它丢掉，而不是只能悄悄带进下一次保存。
            if (currentLog.empty())
            {
                std::cout << "（当前没有训练记录，无需清除。）\n";
                break;
            }
            if (currentLogMeta.known && !currentLogMeta.mapPath.empty())
                std::cout << "将清除 " << currentLog.size() << " 条逐回合记录（来源 map="
                          << currentLogMeta.mapPath << " seed=" << currentLogMeta.cfg.seed
                          << "）。\n";
            else
                std::cout << "将清除 " << currentLog.size()
                          << " 条逐回合记录（来源未知）。\n";
            const std::string answer = readLine("确认清除？输入 y 确认，其它任意键取消：");
            if (answer != "y" && answer != "Y")
            {
                std::cout << "（已取消，记录保持不变。）\n";
                break;
            }
            currentLog.clear();
            currentLogMeta = TrainedMeta();
            logFromOtherMap = false;
            std::cout << "（训练记录已清除。已落盘的 " << kMenuEpisodesPath
                      << " 不在内存里，未受影响。）\n";
            break;
        }
        default:
            // readInt 已把输入限在 [0, kMenuLast]，走到这里说明菜单编号与分支不同步
            // （新增菜单项忘了加 case）。把编号打出来，比"越界"三个字更好定位。
            std::cout << "[内部错误] 菜单编号 " << choice << " 没有对应的处理分支"
                      << "（应在 0~" << kMenuLast << " 之间且已实现）。\n";
            break;
        }
        pauseConsole();
    }
}
