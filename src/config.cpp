#include "config.h"

#include <cctype>
#include <cerrno>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <limits>
#include <set>
#include <sstream>

namespace
{

    std::string trim(const std::string &s)
    {
        std::size_t b = 0;
        std::size_t e = s.size();
        while (b < e && std::isspace(static_cast<unsigned char>(s[b])))
            ++b;
        while (e > b && std::isspace(static_cast<unsigned char>(s[e - 1])))
            --e;
        return s.substr(b, e - b);
    }

    bool parseDouble(const std::string &s, double &out)
    {
        std::istringstream ss(s);
        char extra = '\0';
        return static_cast<bool>(ss >> out) && !(ss >> extra);
    }

    bool parseInt(const std::string &s, int &out)
    {
        std::istringstream ss(s);
        char extra = '\0';
        return static_cast<bool>(ss >> out) && !(ss >> extra);
    }

    std::string whereAt(const std::string &path, int lineNo)
    {
        std::ostringstream os;
        os << path << " 第 " << lineNo << " 行";
        return os.str();
    }

    bool inRange(double v, double lo, double hi) { return v >= lo && v <= hi; }

} // namespace

bool applyConfigEntry(Config &cfg, const std::string &rawKey, const std::string &rawValue,
                      const std::string &where, std::string &err, bool strict)
{
    const std::string key = trim(rawKey);
    std::string value = trim(rawValue);
    // 允许行尾注释：alpha = 0.1   # 学习率
    const std::size_t hash = value.find('#');
    if (hash != std::string::npos)
        value = trim(value.substr(0, hash));

    if (key.empty())
    {
        err = where + "：配置项名为空";
        return false;
    }

    // map 是字符串键，须先于数值键处理。路径不能含 #：行尾注释按 # 截断。
    if (key == "map")
    {
        if (value.empty())
        {
            err = where + "：'map' 的值为空（应给出地图文件路径，如 data/maps/baseline.txt）";
            return false;
        }
        cfg.mapPath = value;
        return true;
    }

    const bool isDoubleKey = (key == "alpha" || key == "gamma" || key == "epsilon" ||
                              key == "epsilon_min" || key == "epsilon_decay" ||
                              key == "step_reward" || key == "goal_reward" ||
                              key == "wall_reward");
    const bool isIntKey = (key == "train_episodes" || key == "max_steps" ||
                           key == "max_steps_multiplier" || key == "seed");

    if (!isDoubleKey && !isIntKey)
    {
        if (strict)
        {
            err = where + "：未知配置项 '" + key +
                  "'（命令行 --set 的键名必须精确匹配，可用键见 README 的参数表）";
            return false;
        }
        std::cerr << "[警告] " << where << "：未知配置项 '" << key << "'，已忽略。\n";
        return true; // 忽略该项
    }

    double dv = 0.0;
    int iv = 0;
    if (isDoubleKey)
    {
        if (!parseDouble(value, dv))
        {
            err = where + "：'" + key + "' 的值 '" + value + "' 无法解析为小数";
            return false;
        }
    }
    else if (!parseInt(value, iv))
    {
        err = where + "：'" + key + "' 的值 '" + value + "' 无法解析为整数";
        return false;
    }

    if (key == "alpha")
    {
        cfg.alpha = dv;
    }
    else if (key == "gamma")
    {
        cfg.gamma = dv;
    }
    else if (key == "epsilon")
    {
        cfg.epsilon = dv;
    }
    else if (key == "epsilon_min")
    {
        cfg.epsilon_min = dv;
    }
    else if (key == "epsilon_decay")
    {
        cfg.epsilon_decay = dv;
    }
    else if (key == "train_episodes")
    {
        cfg.train_episodes = iv;
    }
    else if (key == "max_steps")
    {
        cfg.max_steps = iv;
    }
    else if (key == "max_steps_multiplier")
    {
        cfg.max_steps_multiplier = iv;
    }
    else if (key == "seed")
    {
        if (iv < 0)
        {
            err = where + "：seed 不能为负数";
            return false;
        }
        cfg.seed = static_cast<unsigned int>(iv);
    }
    else if (key == "step_reward")
    {
        cfg.step_reward = dv;
    }
    else if (key == "goal_reward")
    {
        cfg.goal_reward = dv;
    }
    else if (key == "wall_reward")
    {
        cfg.wall_reward = dv;
    }
    return true;
}

bool validateConfig(const Config &cfg, const std::string &where, std::string &err)
{
    if (!inRange(cfg.alpha, 0.0, 1.0) || cfg.alpha == 0.0)
    {
        err = where + "：alpha 必须在 (0, 1] 范围内";
        return false;
    }
    if (!inRange(cfg.gamma, 0.0, 1.0))
    {
        err = where + "：gamma 必须在 [0, 1] 范围内";
        return false;
    }
    if (!inRange(cfg.epsilon, 0.0, 1.0))
    {
        err = where + "：epsilon 必须在 [0, 1] 范围内";
        return false;
    }
    if (!inRange(cfg.epsilon_min, 0.0, 1.0))
    {
        err = where + "：epsilon_min 必须在 [0, 1] 范围内";
        return false;
    }
    if (cfg.epsilon_min > cfg.epsilon)
    {
        err = where + "：epsilon_min 不能大于 epsilon（否则衰减无意义）";
        return false;
    }
    if (!inRange(cfg.epsilon_decay, 0.0, 1.0) || cfg.epsilon_decay == 0.0)
    {
        err = where + "：epsilon_decay 必须在 (0, 1] 范围内";
        return false;
    }
    if (cfg.train_episodes <= 0)
    {
        err = where + "：train_episodes 必须为正整数";
        return false;
    }
    if (cfg.max_steps <= 0)
    {
        err = where + "：max_steps 必须为正整数";
        return false;
    }
    if (cfg.max_steps_multiplier < 1)
    {
        err = where + "：max_steps_multiplier 必须 >= 1";
        return false;
    }
    if (cfg.mapPath.empty())
    {
        err = where + "：map 不能为空，必须给出地图文件路径";
        return false;
    }
    // 奖励尺度上限：回报是「每回合步数 × 单步奖励」的累加，1e308 这种
    // 值乘上两百步就直接溢出成 inf，之后 Q 表里全是 inf/nan，训练看似成功、
    // 结果毫无意义。这里把三项奖励限制在可安全累加的区间内，超限直接报错，
    // 而不是等到 ret 打印出 inf 才由读者发现。
    // 1e6 远大于课程实验的所有取值（量级为 1~100），又留足累加余量：
    // 1e6 × 200 步 = 2e8，距 double 上限有十几个数量级的空间。
    const double kRewardLimit = 1e6;
    if (!(std::fabs(cfg.step_reward) <= kRewardLimit) ||
        !(std::fabs(cfg.goal_reward) <= kRewardLimit) ||
        !(std::fabs(cfg.wall_reward) <= kRewardLimit))
    {
        err = where + "：奖励绝对值不能超过 1e6（过大时回合回报会溢出为 inf，训练结果无意义）";
        return false;
    }
    return true;
}

bool loadConfig(const std::string &path, Config &cfg, std::string &err,
                bool *fileMissing)
{
    if (fileMissing != nullptr)
        *fileMissing = false;

    // 记录 open 失败的原因：只有「文件不存在」才能降级用内置默认值，
    // 而「文件存在但读不了」必须算硬错误。把两者混成一句 "打不开"，调用方就
    // 没有依据区分，只能一律降级——这正是原来坏配置被静默吞掉的根因。
    //
    // 用 fopen + errno 探明存在性，而不是靠 ifstream 的失败位：后者不保证
    // 设置 errno（MinGW 的 libstdc++ 实现里被吞掉），据此判断会退化成
    // 「永远当作文件不存在」，又退回成"一律降级"。
    bool definitelyAbsent = false;
    {
        errno = 0;
        std::FILE *probe = std::fopen(path.c_str(), "rb");
        if (probe != nullptr)
        {
            std::fclose(probe);
        }
        else if (errno == ENOENT || errno == ENOTDIR)
        {
            definitelyAbsent = true;
        }
    }

    std::ifstream in(path.c_str());
    if (!in)
    {
        if (fileMissing != nullptr && definitelyAbsent)
            *fileMissing = true;
        err = "无法打开 " + path + "（文件不存在或无法读取）";
        return false;
    }

    // 先写 tmp，全部成功才覆盖 cfg。
    Config tmp;
    // 重复键 = 需求第 11 行点名的"重复记录"。后写的覆盖先写的本身是常见约定，
    // 但必须让人知道发生过：静默覆盖会让"我明明写了 alpha=0.3"无法追查，
    // 而 results/ 下的 config_s*.txt 快照只记最终值，看不出被覆盖过。
    std::set<std::string> seen;
    std::string line;
    int lineNo = 0;
    while (std::getline(in, line))
    {
        ++lineNo;
        line = trim(line);
        if (line.empty() || line[0] == '#')
            continue;

        const std::size_t eq = line.find('=');
        if (eq == std::string::npos)
        {
            err = whereAt(path, lineNo) + "：缺少 '='（格式应为 key = value）";
            return false;
        }
        const std::string key = trim(line.substr(0, eq));
        if (!seen.insert(key).second)
        {
            std::cerr << "[警告] " << whereAt(path, lineNo) << "：配置项 '" << key
                      << "' 重复出现，后出现的值覆盖前面的值。\n";
        }
        if (!applyConfigEntry(tmp, line.substr(0, eq), line.substr(eq + 1),
                              whereAt(path, lineNo), err))
        {
            return false;
        }
    }

    if (!validateConfig(tmp, path, err))
        return false;
    cfg = tmp;
    return true;
}

std::string formatRoundTrip(double value)
{
    // 参数必须能原样读回，否则「用快照复现实验」是假的。
    // max_digits10 = 17（double）是「保证能往返」的上界，但直接固定用它写会让
    // 0.1 变成 0.10000000000000001——归档快照与结果 CSV 会全部变字节，
    // selftest_p5 的 A1/A2 逐字节回归立刻报废。
    // 正确做法是从最短写法开始往上试，取第一个「写出再读回、二进制值完全一致」的：
    // 干净值仍是 0.1 / 0.9 / 1 / 0.995（1 位就够），只有真正难缠的值才一路涨到 17 位。
    if (!std::isfinite(value))
    {
        // 非有限值不该出现在参数里（validateConfig 已拦），这里只求不炸。
        if (value != value)
            return "nan";
        return value < 0.0 ? "-inf" : "inf";
    }

    const int maxDigits = std::numeric_limits<double>::max_digits10;
    for (int digits = 1; digits <= maxDigits; ++digits)
    {
        std::ostringstream os;
        os << std::setprecision(digits) << value;
        const std::string text = os.str();

        // 逐位还原判据：用 strtod 重新解析，比较二进制值而不是比较文本。
        const char *begin = text.c_str();
        char *end = nullptr;
        const double back = std::strtod(begin, &end);
        if (end != begin && *end == '\0' && back == value)
            return text;
    }

    std::ostringstream os;
    os << std::setprecision(maxDigits) << value;
    return os.str();
}

std::string configSnapshot(const Config &cfg)
{
    std::ostringstream os;
    os << "# 本次实验生效的完整参数（--out 快照，可被 --config 原样读回）\n"
       << "map = " << cfg.mapPath << '\n'
       << "alpha = " << formatRoundTrip(cfg.alpha) << '\n'
       << "gamma = " << formatRoundTrip(cfg.gamma) << '\n'
       << "epsilon = " << formatRoundTrip(cfg.epsilon) << '\n'
       << "epsilon_min = " << formatRoundTrip(cfg.epsilon_min) << '\n'
       << "epsilon_decay = " << formatRoundTrip(cfg.epsilon_decay) << '\n'
       << "train_episodes = " << cfg.train_episodes << '\n'
       << "max_steps = " << cfg.max_steps << '\n'
       << "max_steps_multiplier = " << cfg.max_steps_multiplier << '\n'
       << "seed = " << cfg.seed << '\n'
       << "step_reward = " << formatRoundTrip(cfg.step_reward) << '\n'
       << "goal_reward = " << formatRoundTrip(cfg.goal_reward) << '\n'
       << "wall_reward = " << formatRoundTrip(cfg.wall_reward) << '\n';
    return os.str();
}
