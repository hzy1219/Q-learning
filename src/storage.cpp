// storage.cpp -- Q 表存档读写 + 结果 CSV
#include "storage.h"

#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iomanip>
#include <sstream>
#include <utility>
#include <vector>

#include "grid.h"
#include "qtable.h"

namespace
{

    void stripCarriageReturn(std::string &line)
    {
        if (!line.empty() && line[line.size() - 1] == '\r')
            line.erase(line.size() - 1);
    }

    bool isSkippable(const std::string &line)
    {
        return line.empty() || line[0] == '#';
    }

    std::string numberToString(int value)
    {
        std::ostringstream os;
        os << value;
        return os.str();
    }

    // CSV 字段转义（RFC 4180）：含逗号、双引号、换行或首尾空格时整体加双引号，
    // 内部的双引号写成两个。mapId 来自文件名，当前数据集都安全，
    // 但格式本身必须有防护——文件名里出现一个逗号就会把 20 列错位成 21 列。
    std::string csvEscape(const std::string &field)
    {
        // 空字段原样输出（写成 "" 也合法，但会让"没有动作序列"和"空字符串"在
        // 文本层面多一层噪声，且与历史产物不逐字一致）。
        if (field.empty())
            return field;

        bool needsQuote = false;
        for (std::size_t i = 0; i < field.size(); ++i)
        {
            const char c = field[i];
            if (c == ',' || c == '"' || c == '\n' || c == '\r')
            {
                needsQuote = true;
                break;
            }
        }
        if (!needsQuote && (field[0] == ' ' || field[field.size() - 1] == ' '))
            needsQuote = true;
        if (!needsQuote)
            return field;

        std::string out;
        out.reserve(field.size() + 2);
        out += '"';
        for (std::size_t i = 0; i < field.size(); ++i)
        {
            if (field[i] == '"')
                out += '"';
            out += field[i];
        }
        out += '"';
        return out;
    }

    // 按逗号切一行（RFC 4180）。返回 false 表示这一行不是合法 CSV，why 说明原因。
    //
    // 原实现是一个宽松状态机：任何位置的引号都会被当成「开始引号」，且行尾
    // 若仍处于引号内也照样返回——于是 `1,1,1,0,0,0.05,0"` 这种未闭合引号被
    // 静默接受，坏数据混进训练记录。宽松解析的危害不止于此：`a"b,c` 会把
    // 逗号吞进字段，7 列静默变成 6 列，错误位置离原因很远。
    //
    // 严格规则（与 csvEscape 的写出侧对称）：
    //   * 引号只能出现在字段的第一个字符；
    //   * 引号字段内，"" 表示一个字面双引号；单个 " 必须紧跟逗号或行尾；
    //   * 不以引号开头的字段里不允许出现引号；
    //   * 扫描结束仍在引号内 = 未闭合。
    // 空字段保留为空串（与写出侧一致：空字段不加引号）。
    bool splitCsvLine(const std::string &line, std::vector<std::string> &fields,
                      std::string &why)
    {
        fields.clear();
        why.clear();

        std::string cur;
        bool inQuotes = false;
        bool fieldStarted = false; // 当前字段是否已出现过字符（含开引号）
        bool quotedField = false;  // 当前字段是否是引号字段

        for (std::size_t i = 0; i < line.size(); ++i)
        {
            const char c = line[i];

            if (inQuotes)
            {
                if (c == '"')
                {
                    if (i + 1 < line.size() && line[i + 1] == '"')
                    {
                        cur += '"';
                        ++i;
                    }
                    else
                    {
                        inQuotes = false;
                    }
                }
                else
                {
                    cur += c;
                }
                continue;
            }

            if (c == '"')
            {
                if (fieldStarted)
                {
                    why = "引号只能出现在字段开头（第 " + numberToString(static_cast<int>(i) + 1) +
                          " 个字符处）";
                    fields.clear();
                    return false;
                }
                inQuotes = true;
                fieldStarted = true;
                quotedField = true;
                continue;
            }

            if (c == ',')
            {
                fields.push_back(cur);
                cur.clear();
                fieldStarted = false;
                quotedField = false;
                continue;
            }

            // 引号字段闭合后，字段里不允许再出现普通字符（如 "ab"c）。
            if (quotedField)
            {
                why = "引号字段闭合后出现了多余字符（第 " +
                      numberToString(static_cast<int>(i) + 1) + " 个字符处）";
                fields.clear();
                return false;
            }

            cur += c;
            fieldStarted = true;
        }

        if (inQuotes)
        {
            why = "引号未闭合";
            fields.clear();
            return false;
        }

        fields.push_back(cur);
        return true;
    }

    bool parseDoubleField(const std::string &field, double &out)
    {
        std::istringstream ss(field);
        double value = 0.0;
        char extra = '\0';
        if (!(ss >> value) || (ss >> extra))
            return false;
        // inf / nan 能通过 operator>>，但它们在训练记录里没有任何含义，
        // 且会顺着平均值把整份摘要污染成 nan——必须在这里拦住。
        if (!std::isfinite(value))
            return false;
        out = value;
        return true;
    }

    bool parseIntField(const std::string &field, int &out)
    {
        std::istringstream ss(field);
        int value = 0;
        char extra = '\0';
        if (!(ss >> value) || (ss >> extra))
            return false;
        out = value;
        return true;
    }

    // 表头逐字固定：saveEpisodesCsv 与 ext_main.cpp 的 writeExtEpisodesCsv
    // 都通过 episodeCsvHeader() 取这一份定义，不再各写一个字面量。
    const char *kEpisodesCsvHeader = "episode,steps,success,truncated,ep_return,epsilon,td_mean";

    // ---- meta 值的转义 ----------------------------------------------------
    // meta 行是「空白分隔的 key=value」，所以值里不能出现空白，也不能出现
    // 会破坏行结构的字符。地图路径是最容易踩到的（"maps/a b.txt" 会被切成
    // 两个 token，读回来变成 "maps/a"）。这里用百分号转义：空白、%、控制字符
    // 一律写成 %XX，其余字节原样保留（UTF-8 多字节因此也能安全往返）。
    std::string encodeMetaValue(const std::string &raw)
    {
        static const char *kHex = "0123456789ABCDEF";
        std::string out;
        out.reserve(raw.size());
        for (std::size_t i = 0; i < raw.size(); ++i)
        {
            const unsigned char c = static_cast<unsigned char>(raw[i]);
            if (c <= 0x20 || c == 0x7F || c == '%')
            {
                out += '%';
                out += kHex[(c >> 4) & 0xF];
                out += kHex[c & 0xF];
            }
            else
            {
                out += static_cast<char>(c);
            }
        }
        return out;
    }

    int hexDigit(char c)
    {
        if (c >= '0' && c <= '9')
            return c - '0';
        if (c >= 'A' && c <= 'F')
            return c - 'A' + 10;
        if (c >= 'a' && c <= 'f')
            return c - 'a' + 10;
        return -1;
    }

    // 返回 false 表示转义串本身坏了（如 "%zz" 或结尾孤立的 '%'）。
    bool decodeMetaValue(const std::string &encoded, std::string &out)
    {
        out.clear();
        out.reserve(encoded.size());
        for (std::size_t i = 0; i < encoded.size(); ++i)
        {
            if (encoded[i] != '%')
            {
                out += encoded[i];
                continue;
            }
            if (i + 2 >= encoded.size())
                return false;
            const int hi = hexDigit(encoded[i + 1]);
            const int lo = hexDigit(encoded[i + 2]);
            if (hi < 0 || lo < 0)
                return false;
            out += static_cast<char>((hi << 4) | lo);
            i += 2;
        }
        return true;
    }

    // meta 里的数值必须整串解析且有限。坏字段（"abc"、"0.1x"、"nan"）不能被
    // atof 当成 0 混进"已知来源"——那正是把坏存档伪装成可信记录。
    bool parseStrictDouble(const std::string &field, double &out)
    {
        std::istringstream ss(field);
        double value = 0.0;
        char extra = '\0';
        if (!(ss >> value) || (ss >> extra))
            return false;
        if (!std::isfinite(value))
            return false;
        out = value;
        return true;
    }

    bool parseStrictInt(const std::string &field, long &out)
    {
        std::istringstream ss(field);
        long value = 0;
        char extra = '\0';
        if (!(ss >> value) || (ss >> extra))
            return false;
        out = value;
        return true;
    }

    // 布局哈希必须恰好 16 个小写/大写十六进制字符；别的写法一律不认，
    // 免得把"哈希后面粘了中文注释"这种坏行当成有效来源。
    bool isLayoutHash(const std::string &s)
    {
        if (s.size() != 16)
            return false;
        for (std::size_t i = 0; i < s.size(); ++i)
            if (hexDigit(s[i]) < 0)
                return false;
        return true;
    }

    // SHA-256 摘要固定 64 个十六进制字符。
    bool isSha256Hex(const std::string &s)
    {
        if (s.size() != 64)
            return false;
        for (std::size_t i = 0; i < s.size(); ++i)
            if (hexDigit(s[i]) < 0)
                return false;
        return true;
    }

    // ---- SHA-256（CSV 与 sidecar 的内容绑定）-----------------------------
    // 只用标准库实现，不引第三方依赖；用途是"这两份文件是不是同一组"，
    // 不是安全场景，因此无需常数时间等额外处理。
    struct Sha256
    {
        std::uint32_t h[8];
        unsigned char buf[64];
        std::uint64_t total = 0;
        std::size_t buflen = 0;

        Sha256()
        {
            static const std::uint32_t init[8] = {0x6a09e667u, 0xbb67ae85u, 0x3c6ef372u,
                                                  0xa54ff53au, 0x510e527fu, 0x9b05688cu,
                                                  0x1f83d9abu, 0x5be0cd19u};
            for (int i = 0; i < 8; ++i)
                h[i] = init[i];
        }

        static std::uint32_t rotr(std::uint32_t x, int n) { return (x >> n) | (x << (32 - n)); }

        void block(const unsigned char *p)
        {
            static const std::uint32_t k[64] = {
                0x428a2f98u, 0x71374491u, 0xb5c0fbcfu, 0xe9b5dba5u, 0x3956c25bu, 0x59f111f1u,
                0x923f82a4u, 0xab1c5ed5u, 0xd807aa98u, 0x12835b01u, 0x243185beu, 0x550c7dc3u,
                0x72be5d74u, 0x80deb1feu, 0x9bdc06a7u, 0xc19bf174u, 0xe49b69c1u, 0xefbe4786u,
                0x0fc19dc6u, 0x240ca1ccu, 0x2de92c6fu, 0x4a7484aau, 0x5cb0a9dcu, 0x76f988dau,
                0x983e5152u, 0xa831c66du, 0xb00327c8u, 0xbf597fc7u, 0xc6e00bf3u, 0xd5a79147u,
                0x06ca6351u, 0x14292967u, 0x27b70a85u, 0x2e1b2138u, 0x4d2c6dfcu, 0x53380d13u,
                0x650a7354u, 0x766a0abbu, 0x81c2c92eu, 0x92722c85u, 0xa2bfe8a1u, 0xa81a664bu,
                0xc24b8b70u, 0xc76c51a3u, 0xd192e819u, 0xd6990624u, 0xf40e3585u, 0x106aa070u,
                0x19a4c116u, 0x1e376c08u, 0x2748774cu, 0x34b0bcb5u, 0x391c0cb3u, 0x4ed8aa4au,
                0x5b9cca4fu, 0x682e6ff3u, 0x748f82eeu, 0x78a5636fu, 0x84c87814u, 0x8cc70208u,
                0x90befffau, 0xa4506cebu, 0xbef9a3f7u, 0xc67178f2u};
            std::uint32_t w[64];
            for (int i = 0; i < 16; ++i)
                w[i] = (static_cast<std::uint32_t>(p[i * 4]) << 24) |
                       (static_cast<std::uint32_t>(p[i * 4 + 1]) << 16) |
                       (static_cast<std::uint32_t>(p[i * 4 + 2]) << 8) |
                       static_cast<std::uint32_t>(p[i * 4 + 3]);
            for (int i = 16; i < 64; ++i)
            {
                const std::uint32_t s0 =
                    rotr(w[i - 15], 7) ^ rotr(w[i - 15], 18) ^ (w[i - 15] >> 3);
                const std::uint32_t s1 =
                    rotr(w[i - 2], 17) ^ rotr(w[i - 2], 19) ^ (w[i - 2] >> 10);
                w[i] = w[i - 16] + s0 + w[i - 7] + s1;
            }
            std::uint32_t a = h[0], b = h[1], c = h[2], d = h[3];
            std::uint32_t e = h[4], f = h[5], g = h[6], hh = h[7];
            for (int i = 0; i < 64; ++i)
            {
                const std::uint32_t S1 = rotr(e, 6) ^ rotr(e, 11) ^ rotr(e, 25);
                const std::uint32_t ch = (e & f) ^ ((~e) & g);
                const std::uint32_t t1 = hh + S1 + ch + k[i] + w[i];
                const std::uint32_t S0 = rotr(a, 2) ^ rotr(a, 13) ^ rotr(a, 22);
                const std::uint32_t mj = (a & b) ^ (a & c) ^ (b & c);
                const std::uint32_t t2 = S0 + mj;
                hh = g;
                g = f;
                f = e;
                e = d + t1;
                d = c;
                c = b;
                b = a;
                a = t1 + t2;
            }
            h[0] += a;
            h[1] += b;
            h[2] += c;
            h[3] += d;
            h[4] += e;
            h[5] += f;
            h[6] += g;
            h[7] += hh;
        }

        void update(const unsigned char *data, std::size_t len)
        {
            total += len;
            for (std::size_t i = 0; i < len; ++i)
            {
                buf[buflen++] = data[i];
                if (buflen == 64)
                {
                    block(buf);
                    buflen = 0;
                }
            }
        }

        std::string hexDigest()
        {
            const std::uint64_t bits = total * 8u;
            unsigned char pad = 0x80;
            update(&pad, 1);
            unsigned char zero = 0;
            while (buflen != 56)
                update(&zero, 1);
            unsigned char len[8];
            for (int i = 0; i < 8; ++i)
                len[i] = static_cast<unsigned char>((bits >> (56 - 8 * i)) & 0xFF);
            // update() 会累加 total，但长度字段已经算好，多累加不影响摘要。
            update(len, 8);
            static const char *kHex = "0123456789abcdef";
            std::string out;
            out.reserve(64);
            for (int i = 0; i < 8; ++i)
                for (int b = 3; b >= 0; --b)
                {
                    const unsigned char byte =
                        static_cast<unsigned char>((h[i] >> (8 * b)) & 0xFF);
                    out += kHex[(byte >> 4) & 0xF];
                    out += kHex[byte & 0xF];
                }
            return out;
        }
    };

} // namespace

const char *episodeCsvHeader() { return kEpisodesCsvHeader; }

std::string qTableToText(const Grid &grid, const QTable &table, const Config &cfg)
{
    // 无显式来源信息时的等价写法：地图路径直接取 cfg.mapPath（训练时它就是实际用的图），
    // 哈希取自当前 grid。让 `--save-q` 这条命令行路径与菜单路径写出同一份 meta，
    // 否则 robot.exe 与 robot_ext.exe 的 Q 表会因 meta 差异而不再逐字节一致
    // （selftest_p5 A3/A5 正是拿这个作回归锚点）。
    TrainedMeta meta;
    meta.known = true;
    meta.fields = TrainedMeta::kAllFields;
    meta.cfg = cfg;
    meta.mapPath = cfg.mapPath;
    return qTableToText(grid, table, meta);
}

std::string qTableToText(const Grid &grid, const QTable &table, const TrainedMeta &meta)
{
    const Config &cfg = meta.cfg;

    std::ostringstream os;
    os << "#robot-qtable v1\n";
    os << "map " << grid.rows() << ' ' << grid.cols() << ' ' << grid.layoutHashHex() << '\n';
    os << "actions " << kActionCount << '\n';

    // meta 行描述「这张表是在什么条件下训出来的」，不是「当前参数是什么」。
    // 数值一律取自调用方传入的来源快照（TrainedMeta），绝不现场读 cfg。
    //
    // 三态写法：
    //   unknown            —— 存档没有来源信息；
    //   known + 部分字段   —— 只写确实记录了的 key，其余不写（读回时仍是
    //                         "未记录"，不会被默认值补成历史）；
    //   known + 全量       —— 完整快照。
    // map_hash 与网格绑定，任何 known 存档都可以写；map_path 只在真有值时写。
    if (meta.known)
    {
        os << "# meta source=known";
        if (meta.has(TrainedMeta::FieldAlpha))
            os << " alpha=" << formatRoundTrip(cfg.alpha);
        if (meta.has(TrainedMeta::FieldGamma))
            os << " gamma=" << formatRoundTrip(cfg.gamma);
        if (meta.has(TrainedMeta::FieldEpsilon))
            os << " epsilon=" << formatRoundTrip(cfg.epsilon);
        if (meta.has(TrainedMeta::FieldEpsilonMin))
            os << " epsilon_min=" << formatRoundTrip(cfg.epsilon_min);
        if (meta.has(TrainedMeta::FieldEpsilonDecay))
            os << " epsilon_decay=" << formatRoundTrip(cfg.epsilon_decay);
        if (meta.has(TrainedMeta::FieldEpisodes))
            os << " episodes=" << cfg.train_episodes;
        if (meta.has(TrainedMeta::FieldMaxSteps))
            os << " max_steps=" << cfg.max_steps;
        if (meta.has(TrainedMeta::FieldMaxStepsMultiplier))
            os << " max_steps_multiplier=" << cfg.max_steps_multiplier;
        if (meta.has(TrainedMeta::FieldSeed))
            os << " seed=" << cfg.seed;
        if (meta.has(TrainedMeta::FieldStepReward))
            os << " step_reward=" << formatRoundTrip(cfg.step_reward);
        if (meta.has(TrainedMeta::FieldGoalReward))
            os << " goal_reward=" << formatRoundTrip(cfg.goal_reward);
        if (meta.has(TrainedMeta::FieldWallReward))
            os << " wall_reward=" << formatRoundTrip(cfg.wall_reward);

        // 7 列训练记录里没有地图列；Q 表若也不记，换图之后就没有任何线索说明
        // 这份表属于哪张图。map_hash 恒有（与 grid 绑定）。
        const std::string hash =
            meta.has(TrainedMeta::FieldMapHash) && !meta.mapHash.empty() ? meta.mapHash
                                                                        : grid.layoutHashHex();
        os << " map_hash=" << hash;
        if (meta.has(TrainedMeta::FieldMapPath) && !meta.mapPath.empty())
            os << " map_path=" << encodeMetaValue(meta.mapPath);
        os << '\n';
    }
    else
    {
        // unknown 是**纯机器可读**的字段行：中文说明单独成行，不能塞进同一行，
        // 否则解析时说明文字会被当成 map_hash 的值一起吞掉。
        os << "# meta source=unknown map_hash=" << grid.layoutHashHex() << '\n';
        os << "# 该表不是本次训练产出的，训练条件未知\n";
    }

    os << "# state action q\n";
    os << std::setprecision(17); // 默认 6 位会把 Q 值截断，读写不无损

    for (int s = 0; s < grid.stateCount(); ++s)
    {
        for (int a = 0; a < kActionCount; ++a)
            os << s << ' ' << a << ' ' << table.at(s, a) << '\n';
    }
    return os.str();
}

bool saveQTable(const std::string &path, const Grid &grid, const QTable &table, const Config &cfg,
                std::string &err)
{
    // 与 qTableToText(grid, table, cfg) 完全等价：命令行 --save-q 与菜单「保存 Q 表」
    // 走的是同一份 meta（含 map_path），两条路径的产物才能逐字节对比。
    TrainedMeta meta;
    meta.known = true;
    meta.fields = TrainedMeta::kAllFields;
    meta.cfg = cfg;
    meta.mapPath = cfg.mapPath;
    return saveQTable(path, grid, table, meta, err);
}

bool saveQTable(const std::string &path, const Grid &grid, const QTable &table,
                const TrainedMeta &meta, std::string &err)
{
    if (!grid.valid())
    {
        err = "当前没有可用地图，无法保存 Q 表";
        return false;
    }

    std::ofstream out(path.c_str(), std::ios::binary);
    if (!out)
    {
        err = "无法写入 Q 表文件 " + path +
              "（上级目录必须已存在；MinGW 8.1 无 <filesystem>，程序不自动建目录）";
        return false;
    }

    out << qTableToText(grid, table, meta);
    if (!out)
    {
        err = "写入 Q 表文件失败 " + path;
        return false;
    }
    return true;
}

bool loadQTable(const std::string &path, const Grid &grid, QTable &table, std::string &err,
                LoadMode mode, bool *hashMatched, TrainedMeta *meta)
{
    if (hashMatched != nullptr)
        *hashMatched = false;

    if (!grid.valid())
    {
        err = "当前没有可用地图，无法加载 Q 表";
        return false;
    }

    std::ifstream in(path.c_str(), std::ios::binary);
    if (!in)
    {
        err = "无法打开 Q 表文件 " + path + "（文件不存在或无法读取）";
        return false;
    }

    std::string line;

    // 1) 版本号
    if (!std::getline(in, line))
    {
        err = "Q 表文件为空：" + path;
        return false;
    }
    stripCarriageReturn(line);
    if (line != "#robot-qtable v1")
    {
        err = path + "：版本号不匹配（期望 '#robot-qtable v1'，读到 '" + line + "'）";
        return false;
    }

    // 2) 尺寸 + 地图哈希
    if (!std::getline(in, line))
    {
        err = path + "：缺少 map 行";
        return false;
    }
    stripCarriageReturn(line);
    {
        std::istringstream ss(line);
        std::string tag;
        int rows = 0;
        int cols = 0;
        std::string hash;
        if (!(ss >> tag >> rows >> cols >> hash) || tag != "map")
        {
            err = path + "：map 行格式错误（应为 'map <rows> <cols> <hash>'）";
            return false;
        }
        if (rows != grid.rows() || cols != grid.cols())
        {
            err = path + "：地图尺寸不匹配（存档 " + numberToString(rows) + "x" +
                  numberToString(cols) + "，当前 " + numberToString(grid.rows()) + "x" +
                  numberToString(grid.cols()) + "）";
            return false;
        }
        const bool matched = (hash == grid.layoutHashHex());
        if (hashMatched != nullptr)
            *hashMatched = matched;
        if (!matched && mode == LoadMode::StrictHash)
        {
            err = path + "：地图哈希不匹配（存档来自另一张地图，或地图文件被改过）";
            return false;
        }
    }

    // 3) 动作数
    if (!std::getline(in, line))
    {
        err = path + "：缺少 actions 行";
        return false;
    }
    stripCarriageReturn(line);
    {
        std::istringstream ss(line);
        std::string tag;
        int actions = 0;
        if (!(ss >> tag >> actions) || tag != "actions")
        {
            err = path + "：actions 行格式错误（应为 'actions 4'）";
            return false;
        }
        if (actions != kActionCount)
        {
            err = path + "：动作数不匹配（存档 " + numberToString(actions) + "，当前 " +
                  numberToString(kActionCount) + "）";
            return false;
        }
    }

    // 4) 可选 # meta 行：解析成「来源元数据」。
    //    这里只做展示用，不参与任何数值校验——meta 是历史记录，不是权威参数。
    //    旧存档（meta 只有 alpha/gamma/seed/episodes）照样能读，只是 map_path 为空。
    if (meta != nullptr)
        *meta = TrainedMeta();

    // 数据行可能夹注释；meta 行必须在数据之前，且一旦读进数据就不该再出现。
    // 用一个「预读」把 actions 行之后的注释行消费掉，遇到第一行非注释即停。
    std::streampos probe = in.tellg();
    bool sawMeta = false;
    while (std::getline(in, line))
    {
        stripCarriageReturn(line);
        if (line.empty())
        {
            probe = in.tellg();
            continue;
        }
        if (line[0] != '#')
        {
            // 回退到这一行开头，交给数据循环处理。
            in.clear();
            in.seekg(probe);
            break;
        }
        if (line.compare(0, 7, "# meta ") == 0 && meta != nullptr)
        {
            sawMeta = true;
            TrainedMeta parsed;
            std::istringstream ss(line.substr(7));
            std::string token;
            std::string sourceWord;
            while (ss >> token)
            {
                const std::size_t eq = token.find('=');
                if (eq == std::string::npos || eq == 0)
                    continue;
                const std::string key = token.substr(0, eq);
                const std::string value = token.substr(eq + 1);

                // 每个字段都整串解析；解析失败即丢弃该字段（不标记存在），
                // 于是它读回后是"未记录"，而不是 atof 得到的 0。
                double d = 0.0;
                long n = 0;
                if (key == "source")
                    sourceWord = value;
                else if (key == "alpha" && parseStrictDouble(value, d))
                {
                    parsed.cfg.alpha = d;
                    parsed.mark(TrainedMeta::FieldAlpha);
                }
                else if (key == "gamma" && parseStrictDouble(value, d))
                {
                    parsed.cfg.gamma = d;
                    parsed.mark(TrainedMeta::FieldGamma);
                }
                else if (key == "epsilon" && parseStrictDouble(value, d))
                {
                    parsed.cfg.epsilon = d;
                    parsed.mark(TrainedMeta::FieldEpsilon);
                }
                else if (key == "epsilon_min" && parseStrictDouble(value, d))
                {
                    parsed.cfg.epsilon_min = d;
                    parsed.mark(TrainedMeta::FieldEpsilonMin);
                }
                else if (key == "epsilon_decay" && parseStrictDouble(value, d))
                {
                    parsed.cfg.epsilon_decay = d;
                    parsed.mark(TrainedMeta::FieldEpsilonDecay);
                }
                else if (key == "episodes" && parseStrictInt(value, n) && n > 0)
                {
                    parsed.cfg.train_episodes = static_cast<int>(n);
                    parsed.mark(TrainedMeta::FieldEpisodes);
                }
                else if (key == "max_steps" && parseStrictInt(value, n) && n > 0)
                {
                    parsed.cfg.max_steps = static_cast<int>(n);
                    parsed.mark(TrainedMeta::FieldMaxSteps);
                }
                else if (key == "max_steps_multiplier" && parseStrictInt(value, n) && n > 0)
                {
                    parsed.cfg.max_steps_multiplier = static_cast<int>(n);
                    parsed.mark(TrainedMeta::FieldMaxStepsMultiplier);
                }
                else if (key == "seed" && parseStrictInt(value, n) && n >= 0)
                {
                    parsed.cfg.seed = static_cast<unsigned int>(n);
                    parsed.mark(TrainedMeta::FieldSeed);
                }
                else if (key == "step_reward" && parseStrictDouble(value, d))
                {
                    parsed.cfg.step_reward = d;
                    parsed.mark(TrainedMeta::FieldStepReward);
                }
                else if (key == "goal_reward" && parseStrictDouble(value, d))
                {
                    parsed.cfg.goal_reward = d;
                    parsed.mark(TrainedMeta::FieldGoalReward);
                }
                else if (key == "wall_reward" && parseStrictDouble(value, d))
                {
                    parsed.cfg.wall_reward = d;
                    parsed.mark(TrainedMeta::FieldWallReward);
                }
                else if (key == "map_hash" && isLayoutHash(value))
                {
                    parsed.mapHash = value;
                    parsed.mark(TrainedMeta::FieldMapHash);
                }
                else if (key == "map_path")
                {
                    std::string decoded;
                    if (decodeMetaValue(value, decoded))
                    {
                        parsed.mapPath = decoded;
                        parsed.mark(TrainedMeta::FieldMapPath);
                    }
                }
            }

            // source=unknown 必须在往返后仍是 unknown。旧式 meta 行没有 source 键，
            // 但有关键参数时视为 known（本程序上一版就写那种格式）。
            if (sourceWord == "unknown")
                parsed.known = false;
            else
                parsed.known = (parsed.fields & ~TrainedMeta::FieldMapHash) != 0;
            if (sourceWord == "unknown")
                parsed.fields = 0;
            *meta = parsed;
        }
        probe = in.tellg();
    }
    if (!sawMeta && meta != nullptr)
    {
        // 存档里没有 meta 行：如实标「未知来源」。绝不拿当前 cfg 填充——
        // 那等于伪造实验条件，比「不知道」更糟。
        meta->known = false;
    }
    if (!in)
        in.clear();

    // 5) 数据：先写到 tmp，全部通过才覆盖 table
    QTable tmp(grid.rows(), grid.cols());
    const int expected = grid.stateCount() * kActionCount;
    for (int i = 0; i < expected; ++i)
    {
        do
        {
            if (!std::getline(in, line))
            {
                err = path + "：数据行不足（需要 " + numberToString(expected) + " 行，读到 " +
                      numberToString(i) + " 行）";
                return false;
            }
            stripCarriageReturn(line);
        } while (isSkippable(line));

        std::istringstream ss(line);
        int s = 0;
        int a = 0;
        double q = 0.0;
        char extra = '\0';
        if (!(ss >> s >> a >> q) || (ss >> extra))
        {
            err = path + "：第 " + numberToString(i + 1) + " 条数据格式错误（应为 'state action q'）";
            return false;
        }
        if (s != i / kActionCount || a != i % kActionCount)
        {
            err = path + "：数据顺序与地图不匹配（第 " + numberToString(i + 1) + " 条读到 s=" +
                  numberToString(s) + " a=" + numberToString(a) + "）";
            return false;
        }
        tmp.set(s, a, q);
    }

    while (std::getline(in, line))
    {
        stripCarriageReturn(line);
        if (!isSkippable(line))
        {
            err = path + "：数据行多于 rows*cols*4（存档与地图尺寸不一致）";
            return false;
        }
    }

    table = std::move(tmp);
    return true;
}

bool writeResultCsv(const std::string &path, const ResultRecord &record, std::string &err)
{
    std::ofstream out(path.c_str());
    if (!out)
    {
        err = "无法写入 CSV " + path + "（上级目录必须已存在）";
        return false;
    }

    out << "seed,map_id,episodes,alpha,gamma,epsilon,epsilon_min,epsilon_decay,max_steps,"
           "max_steps_multiplier,step_reward,goal_reward,wall_reward,train_success_rate,"
           "eval_success_rate,avg_steps_on_success,avg_steps_all,truncated_count,bfs_steps,path\n";

    // 参数列（第 4–13 列）是「复现实验条件」用的，必须能原样读回参数快照，
    // 因此走 formatRoundTrip（最短可往返写法，干净值仍是 0.1 / 1 / -1 这种短形态）。
    // 速率与步数列（第 14 列起）是测量结果、不是实验条件，保持默认输出精度不动。
    out << record.seed << ',' << csvEscape(record.mapId) << ',' << record.episodes << ','
        << formatRoundTrip(record.config.alpha) << ',' << formatRoundTrip(record.config.gamma)
        << ',' << formatRoundTrip(record.config.epsilon) << ','
        << formatRoundTrip(record.config.epsilon_min) << ','
        << formatRoundTrip(record.config.epsilon_decay) << ',' << record.config.max_steps << ','
        << record.config.max_steps_multiplier << ','
        << formatRoundTrip(record.config.step_reward) << ','
        << formatRoundTrip(record.config.goal_reward) << ','
        << formatRoundTrip(record.config.wall_reward) << ',' << record.trainSuccessRate << ','
        << record.evalSuccessRate << ',' << record.avgStepsOnSuccess << ','
        << record.avgStepsAll << ',' << record.truncatedCount << ',' << record.bfsSteps << ','
        << csvEscape(record.path) << '\n';

    if (!out)
    {
        err = "写入 CSV 失败 " + path;
        return false;
    }
    return true;
}

std::string mapIdFromPath(const std::string &mapPath)
{
    const std::size_t slash = mapPath.find_last_of("/\\");
    std::string name = (slash == std::string::npos) ? mapPath : mapPath.substr(slash + 1);
    const std::size_t dot = name.find_last_of('.');
    if (dot != std::string::npos && dot > 0)
        name = name.substr(0, dot);
    return name;
}

// 逐回合训练记录

bool saveEpisodesCsv(const std::string &path, const std::vector<EpisodeLog> &log,
                     std::string &err)
{
    TrainedMeta none;
    none.known = false;
    return saveEpisodesCsv(path, log, none, err);
}

bool saveEpisodesCsv(const std::string &path, const std::vector<EpisodeLog> &log,
                     const TrainedMeta &meta, std::string &err)
{
    if (log.empty())
    {
        err = "训练记录为空，没有可保存的内容";
        return false;
    }

    // 用 binary 模式：Windows 文本模式会把 '\n' 悄悄变成 "\r\n"，而扩展实验
    // （ext_main.cpp 的 writeExtEpisodesCsv）那份是 LF。两边必须是同一字节序列，
    // 否则"主程序保存的记录能被 robot_ext 读、反之亦然"就只是文件层面的巧合。
    std::ofstream out(path.c_str(), std::ios::out | std::ios::trunc | std::ios::binary);
    if (!out)
    {
        err = "无法写入文件 " + path;
        return false;
    }

    out << kEpisodesCsvHeader << '\n';
    out << std::fixed << std::setprecision(6);
    for (std::size_t i = 0; i < log.size(); ++i)
    {
        const EpisodeLog &row = log[i];
        out << row.episode << ',' << row.steps << ',' << (row.success ? 1 : 0) << ','
            << (row.truncated ? 1 : 0) << ',' << row.ret << ',' << row.epsilon << ','
            << row.tdMean << '\n';
    }

    if (!out)
    {
        err = "写入 CSV 失败 " + path;
        return false;
    }
    // 必须先落盘再算哈希：ostream 有缓冲，此时文件在磁盘上可能还是空的，
    // 直接算会得到空文件的摘要，sidecar 与 CSV 就永远对不上。
    out.flush();
    out.close();
    if (!out)
    {
        err = "写入 CSV 后关闭文件失败 " + path;
        return false;
    }

    // sidecar：7 列主体格式不变，另写 <path>.meta.txt 说明归属。
    // CSV 没有地图列，一旦换图，旧日志与当前上下文就对不上号；
    // sidecar 让「这份记录是哪张图、哪个 seed、什么奖励下跑出来的」可查，
    // 又不动已经与归档逐字节绑定的 7 列格式。
    //
    // 关键点：sidecar 里写 CSV 的 SHA-256。这样"同名 CSV 被覆盖但 sidecar
    // 没更新"（旧旁文件残留）可以被 loadEpisodesMeta 识别为错配，而不是
    // 只凭文件存在就声称有出处。
    //
    // unknown 来源也要写 sidecar（内容明写 source=unknown），覆盖掉可能残留的
    // 上一份"看起来有效"的旧出处。
    {
        const std::string metaPath = path + ".meta.txt";
        const std::string csvSha = sha256FileHex(path);

        std::ofstream side(metaPath.c_str(), std::ios::out | std::ios::trunc | std::ios::binary);
        if (!side)
        {
            // 主体数据已写好；sidecar 失败按错误上报，避免「以为有出处其实没有」。
            err = "训练记录已写入 " + path + "，但来源元数据写入失败 " + metaPath;
            return false;
        }
        side << "# 训练记录来源（sidecar，7 列 CSV 主体的附加说明）\n"
             << "csv = " << encodeMetaValue(path) << '\n'
             << "csv_sha256 = " << csvSha << '\n';
        if (!meta.known)
        {
            side << "source = unknown\n"
                 << "# 这批记录没有可确认的训练来源；若同名 CSV 曾被别的运行覆盖，"
                    "本文件已经随之重写，不代表旧出处\n";
        }
        else
        {
            side << "source = known\n";
            if (meta.has(TrainedMeta::FieldMapPath))
                side << "map_path = " << encodeMetaValue(meta.mapPath) << '\n';
            if (meta.has(TrainedMeta::FieldMapHash))
                side << "map_hash = " << meta.mapHash << '\n';
            if (meta.has(TrainedMeta::FieldSeed))
                side << "seed = " << meta.cfg.seed << '\n';
            if (meta.has(TrainedMeta::FieldEpsilon))
                side << "epsilon = " << formatRoundTrip(meta.cfg.epsilon) << '\n';
            if (meta.has(TrainedMeta::FieldEpsilonMin))
                side << "epsilon_min = " << formatRoundTrip(meta.cfg.epsilon_min) << '\n';
            if (meta.has(TrainedMeta::FieldEpsilonDecay))
                side << "epsilon_decay = " << formatRoundTrip(meta.cfg.epsilon_decay) << '\n';
            if (meta.has(TrainedMeta::FieldAlpha))
                side << "alpha = " << formatRoundTrip(meta.cfg.alpha) << '\n';
            if (meta.has(TrainedMeta::FieldGamma))
                side << "gamma = " << formatRoundTrip(meta.cfg.gamma) << '\n';
            if (meta.has(TrainedMeta::FieldEpisodes))
                side << "train_episodes = " << meta.cfg.train_episodes << '\n';
            if (meta.has(TrainedMeta::FieldMaxSteps))
                side << "max_steps = " << meta.cfg.max_steps << '\n';
            if (meta.has(TrainedMeta::FieldMaxStepsMultiplier))
                side << "max_steps_multiplier = " << meta.cfg.max_steps_multiplier << '\n';
            if (meta.has(TrainedMeta::FieldStepReward))
                side << "step_reward = " << formatRoundTrip(meta.cfg.step_reward) << '\n';
            if (meta.has(TrainedMeta::FieldGoalReward))
                side << "goal_reward = " << formatRoundTrip(meta.cfg.goal_reward) << '\n';
            if (meta.has(TrainedMeta::FieldWallReward))
                side << "wall_reward = " << formatRoundTrip(meta.cfg.wall_reward) << '\n';
        }
        if (!side)
        {
            err = "来源元数据写入失败 " + metaPath;
            return false;
        }
    }
    return true;
}

std::string sha256FileHex(const std::string &path)
{
    std::ifstream in(path.c_str(), std::ios::binary);
    if (!in)
        return std::string();

    Sha256 ctx;
    std::vector<char> buf(64 * 1024);
    while (in)
    {
        in.read(&buf[0], static_cast<std::streamsize>(buf.size()));
        const std::streamsize got = in.gcount();
        if (got > 0)
            ctx.update(reinterpret_cast<const unsigned char *>(&buf[0]),
                       static_cast<std::size_t>(got));
    }
    return ctx.hexDigest();
}

bool loadEpisodesMeta(const std::string &path, TrainedMeta &meta, std::string &why)
{
    meta = TrainedMeta();
    why.clear();

    const std::string metaPath = path + ".meta.txt";
    std::ifstream side(metaPath.c_str(), std::ios::binary);
    if (!side)
    {
        why = "没有来源 sidecar（" + metaPath + " 不存在）";
        return false;
    }

    std::string boundSha;
    std::string sourceWord;
    TrainedMeta parsed;
    std::vector<std::string> stray;

    std::string line;
    while (std::getline(side, line))
    {
        stripCarriageReturn(line);
        if (line.empty() || line[0] == '#')
            continue;

        // sidecar 是逐行「key = value」，值可以含空格（路径），所以按第一个
        // 等号切，而不是按空白切 token。
        const std::size_t eq = line.find('=');
        if (eq == std::string::npos)
        {
            stray.push_back(line);
            continue;
        }
        std::string key = line.substr(0, eq);
        std::string value = line.substr(eq + 1);
        // 去掉 key 尾部与 value 首部的一个连续空白区。
        while (!key.empty() && (key[key.size() - 1] == ' ' || key[key.size() - 1] == '\t'))
            key.erase(key.size() - 1);
        std::size_t b = 0;
        while (b < value.size() && (value[b] == ' ' || value[b] == '\t'))
            ++b;
        value = value.substr(b);
        while (!value.empty() && (value[value.size() - 1] == ' ' || value[value.size() - 1] == '\t'))
            value.erase(value.size() - 1);

        std::string decoded;
        double d = 0.0;
        long n = 0;
        if (key == "csv_sha256")
            boundSha = value;
        else if (key == "source")
            sourceWord = value;
        else if (key == "csv")
        {
            if (!decodeMetaValue(value, decoded))
                why = "sidecar 的 csv 字段转义损坏";
        }
        else if (key == "map_path" && decodeMetaValue(value, decoded))
        {
            parsed.mapPath = decoded;
            parsed.mark(TrainedMeta::FieldMapPath);
        }
        else if (key == "map_hash" && isLayoutHash(value))
        {
            parsed.mapHash = value;
            parsed.mark(TrainedMeta::FieldMapHash);
        }
        else if (key == "seed" && parseStrictInt(value, n) && n >= 0)
        {
            parsed.cfg.seed = static_cast<unsigned int>(n);
            parsed.mark(TrainedMeta::FieldSeed);
        }
        else if (key == "epsilon" && parseStrictDouble(value, d))
        {
            parsed.cfg.epsilon = d;
            parsed.mark(TrainedMeta::FieldEpsilon);
        }
        else if (key == "epsilon_min" && parseStrictDouble(value, d))
        {
            parsed.cfg.epsilon_min = d;
            parsed.mark(TrainedMeta::FieldEpsilonMin);
        }
        else if (key == "epsilon_decay" && parseStrictDouble(value, d))
        {
            parsed.cfg.epsilon_decay = d;
            parsed.mark(TrainedMeta::FieldEpsilonDecay);
        }
        else if (key == "alpha" && parseStrictDouble(value, d))
        {
            parsed.cfg.alpha = d;
            parsed.mark(TrainedMeta::FieldAlpha);
        }
        else if (key == "gamma" && parseStrictDouble(value, d))
        {
            parsed.cfg.gamma = d;
            parsed.mark(TrainedMeta::FieldGamma);
        }
        else if (key == "train_episodes" && parseStrictInt(value, n) && n > 0)
        {
            parsed.cfg.train_episodes = static_cast<int>(n);
            parsed.mark(TrainedMeta::FieldEpisodes);
        }
        else if (key == "max_steps" && parseStrictInt(value, n) && n > 0)
        {
            parsed.cfg.max_steps = static_cast<int>(n);
            parsed.mark(TrainedMeta::FieldMaxSteps);
        }
        else if (key == "max_steps_multiplier" && parseStrictInt(value, n) && n > 0)
        {
            parsed.cfg.max_steps_multiplier = static_cast<int>(n);
            parsed.mark(TrainedMeta::FieldMaxStepsMultiplier);
        }
        else if (key == "step_reward" && parseStrictDouble(value, d))
        {
            parsed.cfg.step_reward = d;
            parsed.mark(TrainedMeta::FieldStepReward);
        }
        else if (key == "goal_reward" && parseStrictDouble(value, d))
        {
            parsed.cfg.goal_reward = d;
            parsed.mark(TrainedMeta::FieldGoalReward);
        }
        else if (key == "wall_reward" && parseStrictDouble(value, d))
        {
            parsed.cfg.wall_reward = d;
            parsed.mark(TrainedMeta::FieldWallReward);
        }
    }

    if (boundSha.empty())
    {
        why = "sidecar 缺少 csv_sha256，无法确认它与当前 CSV 是同一组（视为不可信）";
        return false;
    }
    if (!isSha256Hex(boundSha))
    {
        why = "sidecar 的 csv_sha256 不是合法的 64 位十六进制串";
        return false;
    }
    const std::string actualSha = sha256FileHex(path);
    if (actualSha.empty())
    {
        why = "无法读取 CSV " + path + " 来计算内容哈希";
        return false;
    }
    if (actualSha != boundSha)
    {
        why = "sidecar 与 CSV 内容不匹配（sidecar 记录 " + boundSha.substr(0, 12) +
              "…，当前 CSV 是 " + actualSha.substr(0, 12) +
              "…）：该旁文件属于别的记录，不可信";
        return false;
    }

    if (sourceWord == "unknown")
    {
        why = "sidecar 明确标注来源未知";
        return false;
    }
    if (sourceWord != "known")
    {
        why = "sidecar 没有可识别的 source 字段，来源不可信";
        return false;
    }
    if ((parsed.fields & ~TrainedMeta::FieldMapHash) == 0)
    {
        why = "sidecar 标为 known，但没有任何训练参数或地图路径字段";
        return false;
    }

    parsed.known = true;
    meta = parsed;
    return true;
}

bool loadEpisodesCsv(const std::string &path, std::vector<EpisodeLog> &log, std::string &err)
{
    std::ifstream in(path.c_str());
    if (!in)
    {
        err = "无法打开文件 " + path;
        return false;
    }

    // 先读进临时容器：中途发现格式错误时调用方的 log 保持原样，
    // 避免"加载了一半"的半坏状态（需求第 10 行要求对错误输入作适当处理）。
    std::vector<EpisodeLog> parsed;

    std::string line;
    if (!std::getline(in, line))
    {
        err = "文件为空 " + path;
        return false;
    }
    if (!line.empty() && line[line.size() - 1] == '\r')
        line.erase(line.size() - 1);
    if (line != kEpisodesCsvHeader)
    {
        err = "表头不匹配：期望 \"" + std::string(kEpisodesCsvHeader) + "\"，实际 \"" + line + "\"";
        return false;
    }

    int lineNo = 1;
    int expectedEpisode = 1;
    while (std::getline(in, line))
    {
        ++lineNo;
        if (!line.empty() && line[line.size() - 1] == '\r')
            line.erase(line.size() - 1);
        if (line.empty())
            continue;

        std::ostringstream where;
        where << path << ':' << lineNo;

        // 表头与数据里都可能有 # 注释行；只跳过以 # 开头的整行，
        // 不能把行内 # 当注释（数值字段里出现 # 说明数据本身坏了）。
        if (!line.empty() && line[0] == '#')
            continue;

        std::vector<std::string> fields;
        std::string why;
        if (!splitCsvLine(line, fields, why))
        {
            err = where.str() + "：" + why;
            return false;
        }
        if (fields.size() != 7)
        {
            std::ostringstream msg;
            msg << where.str() << "：期望 7 列，实际 " << fields.size() << " 列";
            err = msg.str();
            return false;
        }

        EpisodeLog row;
        // success / truncated 在 EpisodeLog 里是 bool，CSV 里是 0/1：
        // 先读进 int 再转换，顺便校验取值只能是 0 或 1。
        int successInt = 0;
        int truncatedInt = 0;
        if (!parseIntField(fields[0], row.episode) || !parseIntField(fields[1], row.steps) ||
            !parseIntField(fields[2], successInt) || !parseIntField(fields[3], truncatedInt) ||
            !parseDoubleField(fields[4], row.ret) || !parseDoubleField(fields[5], row.epsilon) ||
            !parseDoubleField(fields[6], row.tdMean))
        {
            err = where.str() + "：存在无法解析的数值字段";
            return false;
        }
        if (row.episode != expectedEpisode)
        {
            std::ostringstream msg;
            msg << where.str() << "：回合号应为 " << expectedEpisode << "，实际 " << row.episode;
            err = msg.str();
            return false;
        }
        if (successInt != 0 && successInt != 1)
        {
            err = where.str() + "：success 只能是 0 或 1";
            return false;
        }
        if (truncatedInt != 0 && truncatedInt != 1)
        {
            err = where.str() + "：truncated 只能是 0 或 1";
            return false;
        }
        if (row.steps < 0)
        {
            err = where.str() + "：步数不能为负";
            return false;
        }

        row.success = (successInt != 0);
        row.truncated = (truncatedInt != 0);

        // --- 语义一致性校验 ---
        // 下面几条不是「格式」问题而是「逻辑上不可能」：单个字段都合法，
        // 组合起来却描述了一次不可能发生的回合。原实现只查了 0/1 值域，
        // 于是 `1,0,1,1,0,2,-1` 这种记录被原样收下，摘要里立刻出现
        // successes=1 且 truncated=1、epsilon=2、td_mean 为负的荒谬统计。
        if (row.success && row.truncated)
        {
            err = where.str() + "：success 与 truncated 不能同时为 1（成功即未截断）";
            return false;
        }
        if (!(row.epsilon >= 0.0 && row.epsilon <= 1.0))
        {
            err = where.str() + "：epsilon 必须在 [0, 1] 内";
            return false;
        }
        if (!(row.tdMean >= 0.0))
        {
            // td_mean 是 |TD 误差| 的回合平均，按定义非负。
            err = where.str() + "：td_mean 不能为负";
            return false;
        }

        parsed.push_back(row);
        ++expectedEpisode;
    }

    if (parsed.empty())
    {
        err = "文件只有表头、没有任何回合数据 " + path;
        return false;
    }

    log.swap(parsed);
    return true;
}

EpisodeSummary summarizeEpisodes(const std::vector<EpisodeLog> &log)
{
    EpisodeSummary summary;
    summary.episodes = static_cast<int>(log.size());
    if (log.empty())
        return summary;

    double stepSumOnSuccess = 0.0;
    double retSum = 0.0;
    summary.bestRet = log[0].ret;
    for (std::size_t i = 0; i < log.size(); ++i)
    {
        const EpisodeLog &row = log[i];
        if (row.success)
        {
            ++summary.successes;
            stepSumOnSuccess += row.steps;
        }
        if (row.truncated)
            ++summary.truncated;
        retSum += row.ret;
        if (row.ret > summary.bestRet)
            summary.bestRet = row.ret;
    }

    summary.successRate =
        static_cast<double>(summary.successes) / static_cast<double>(summary.episodes);
    summary.avgStepsOnSuccess =
        (summary.successes > 0) ? stepSumOnSuccess / summary.successes : 0.0;
    summary.avgRet = retSum / static_cast<double>(summary.episodes);
    summary.finalEpsilon = log[log.size() - 1].epsilon;
    return summary;
}
