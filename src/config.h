// config.h -- 参数配置（key = value，带范围校验）
#ifndef CONFIG_H
#define CONFIG_H

#include <string>

struct Config
{
    double alpha = 0.1;           // 学习率，范围 (0, 1]
    double gamma = 0.9;           // 折扣因子，范围 [0, 1]
    double epsilon = 1.0;         // 训练 eps 初值，每回合衰减
    double epsilon_min = 0.05;    // eps 下限，范围 [0, 1]，且 <= epsilon
    double epsilon_decay = 0.995; // 每回合乘数，范围 (0, 1]
    int train_episodes = 2000;    // 训练回合数，正整数
    int max_steps = 200;          // 每回合步数绝对上限，正整数
    int max_steps_multiplier = 5; // 实际上限 = min(max_steps, k * BFS)，k >= 1
    unsigned int seed = 1;        // 随机种子

    double step_reward = -1.0; // 每走一步的奖励
    double goal_reward = 0.0;  // 到达终点的奖励
    double wall_reward = -1.0; // 撞墙的奖励（位置不变，仍消耗一步）

    // 地图输入路径，不是数值超参数。
    std::string mapPath = "data/maps/baseline.txt";
};

// 应用单条 key = value；解析失败返回 false。范围校验见 validateConfig。
// strict 决定未知键的处理，因为两种入口的前向兼容需求相反：
//   false（配置文件）：未知键只警告后忽略，便于用旧程序读新配置；
//   true （--set）  ：未知键报错返回 false。命令行是显式输入，拼错键名
//                     （如 epsilon_minn）静默忽略会让整批实验用错参数跑完。
bool applyConfigEntry(Config &cfg, const std::string &key, const std::string &value,
                      const std::string &where, std::string &err, bool strict = false);

// 统一校验（含跨键约束）。
bool validateConfig(const Config &cfg, const std::string &where, std::string &err);

// 读取 key = value 配置文件；失败时 cfg 保持调用前的内容。
// fileMissing（可空）：仅当「文件打不开」时置 true。调用方据此区分
// 「隐式默认配置不存在」（可降级用内置默认值）与「文件存在但内容/权限有问题」
// （必须非零退出）——两种情况混为一谈会让坏配置静默跑出默认参数的结果。
bool loadConfig(const std::string &path, Config &cfg, std::string &err,
                bool *fileMissing = nullptr);

// 浮点数转文本，用于「还原实验条件」的持久化（参数快照、结果 CSV 的参数列、Q 表 meta）。
// 取能逐位还原该 double 的最短十进制写法，精度上限为 max_digits10（17 位有效数字）。
//
// 为什么不是固定一种精度：
//   * 默认 6 位会把 alpha = 0.123456789012345 写成 0.123457，读回来已经是另一个数；
//   * 固定 17 位又会让 alpha = 0.1 写成 0.10000000000000001——数值无损，但
//     results/ 下已归档的快照与 CSV 会全部变字节，回归比对（selftest_p5 的 A1/A2）
//     就失去了意义。
// 最短可往返写法两头都满足：干净值仍是 0.1 / 0.9 / 1 / 0.995，难缠值才展开到 17 位。
std::string formatRoundTrip(double value);

// 把配置导出成 key = value 文本（可被 loadConfig 原样读回）。
std::string configSnapshot(const Config &cfg);

#endif // CONFIG_H
