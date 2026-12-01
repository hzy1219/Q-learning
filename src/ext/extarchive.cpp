// extarchive.cpp -- v2 存档读写
#include "ext/extarchive.h"

#include <fstream>
#include <iomanip>
#include <sstream>

#include "config.h"
#include "grid.h"

namespace
{

    void stripCr(std::string &line)
    {
        if (!line.empty() && line[line.size() - 1] == '\r')
            line.erase(line.size() - 1);
    }

    bool isCommentOrBlank(const std::string &line)
    {
        if (line.empty())
            return true;
        return line[0] == '#';
    }

} // namespace

bool saveExtArchive(const std::string &path, const std::string &env, const std::string &repr,
                    int rows, int cols, const std::string &mapHash, const ExtTable &table,
                    bool sparse, const Config &cfg, const std::string &note, std::string &err)
{
    std::ofstream out(path.c_str(), std::ios::binary);
    if (!out)
    {
        err = "无法写入扩展 Q 表 " + path + "（上级目录必须已存在）";
        return false;
    }

    out << "#robot-qtable v2\n";
    out << "env " << env << '\n';
    out << "repr " << repr << '\n';
    out << "map " << rows << ' ' << cols << ' ' << mapHash << '\n';
    out << "actions " << kActionCount << '\n';
    out << "# meta alpha=" << cfg.alpha << " gamma=" << cfg.gamma << " seed=" << cfg.seed
        << " episodes=" << cfg.train_episodes << " note=" << note << '\n';
    out << "# state action q\n";
    out << std::setprecision(17);

    const int states = table.states;
    for (int s = 0; s < states; ++s)
    {
        for (int a = 0; a < kActionCount; ++a)
        {
            const double q = table.get(s, a);
            if (sparse && q == 0.0)
                continue;
            out << s << ' ' << a << ' ' << q << '\n';
        }
    }
    if (!out)
    {
        err = "写入扩展 Q 表失败 " + path;
        return false;
    }
    return true;
}

std::string readExtArchiveHash(const std::string &path)
{
    std::ifstream in(path.c_str(), std::ios::binary);
    std::string line;
    while (std::getline(in, line))
    {
        stripCr(line);
        std::istringstream ss(line);
        std::string tag;
        int rows = 0;
        int cols = 0;
        std::string hash;
        if (ss >> tag >> rows >> cols >> hash && tag == "map")
            return hash;
    }
    return std::string();
}
bool loadExtArchive(const std::string &path, const std::string &expectEnv,
                    const std::string &expectRepr, int rows, int cols, const std::string &mapHash,
                    bool strictHash, ExtTable &table, bool *hashMatched, std::string &err)
{
    if (hashMatched != nullptr)
        *hashMatched = false;
    if (!table.set)
    {
        err = "内部错误：加载目标表不可写";
        return false;
    }

    std::ifstream in(path.c_str(), std::ios::binary);
    if (!in)
    {
        err = "无法打开 Q 表文件 " + path + "（文件不存在或无法读取）";
        return false;
    }

    std::string line;
    if (!std::getline(in, line))
    {
        err = "Q 表文件为空：" + path;
        return false;
    }
    stripCr(line);
    if (line != "#robot-qtable v2")
    {
        err = path + "：版本号不匹配（扩展存档应为 '#robot-qtable v2'，读到 '" + line + "'）";
        return false;
    }

    bool haveEnv = false;
    bool haveRepr = false;
    bool haveMap = false;
    bool haveActions = false;
    bool inData = false;
    int count = 0;

    while (std::getline(in, line))
    {
        stripCr(line);
        if (isCommentOrBlank(line))
            continue;
        std::istringstream ss(line);
        std::string tag;
        ss >> tag;

        if (!inData)
        {
            if (tag == "env")
            {
                std::string env;
                if (!(ss >> env) || env != expectEnv)
                {
                    err = path + "：环境不匹配（存档 env=" + env + "，期望 " + expectEnv + "）";
                    return false;
                }
                haveEnv = true;
                continue;
            }
            if (tag == "repr")
            {
                std::string repr;
                if (!(ss >> repr) || repr != expectRepr)
                {
                    err = path + "：表示不匹配（存档 repr=" + repr + "，期望 " + expectRepr + "）";
                    return false;
                }
                haveRepr = true;
                continue;
            }
            if (tag == "map")
            {
                int fileRows = 0;
                int fileCols = 0;
                std::string hash;
                if (!(ss >> fileRows >> fileCols >> hash))
                {
                    err = path + "：map 行格式错误（应为 'map <rows> <cols> <hash>'）";
                    return false;
                }
                if (fileRows != rows || fileCols != cols)
                {
                    err = path + "：地图尺寸不匹配（存档 " + std::to_string(fileRows) + "x" +
                          std::to_string(fileCols) + "，当前 " + std::to_string(rows) + "x" +
                          std::to_string(cols) + "）";
                    return false;
                }
                const bool matched = (hash == mapHash);
                if (hashMatched != nullptr)
                    *hashMatched = matched;
                if (!matched && strictHash)
                {
                    err = path + "：地图哈希不匹配（存档来自另一张地图，或地图文件被改过）";
                    return false;
                }
                haveMap = true;
                continue;
            }
            if (tag == "actions")
            {
                int actions = 0;
                if (!(ss >> actions) || actions != kActionCount)
                {
                    err = path + "：动作数不匹配（存档 " + std::to_string(actions) + "，当前 4）";
                    return false;
                }
                haveActions = true;
                continue;
            }
            if (!(haveEnv && haveRepr && haveMap && haveActions))
            {
                err = path + "：数据区之前缺少 env/repr/map/actions 中至少一项";
                return false;
            }
            inData = true; // 这一行就是第一条数据
        }

        // 数据区：`state action q`，state 是表下标（表示 B 时是编码后的状态号）。
        std::istringstream ds(line);
        int s = 0;
        int a = 0;
        double q = 0.0;
        char extra = '\0';
        if (!(ds >> s >> a >> q) || (ds >> extra))
        {
            err = path + "：数据行格式错误（应为 'state action q'）：" + line;
            return false;
        }
        if (s < 0 || s >= table.states || a < 0 || a >= kActionCount)
        {
            err = path + "：数据行越界（state=" + std::to_string(s) + " action=" +
                  std::to_string(a) + "，表大小 " + std::to_string(table.states) + "x4）";
            return false;
        }
        table.set(s, a, q);
        ++count;
    }

    if (!(haveEnv && haveRepr && haveMap && haveActions))
    {
        err = path + "：头部缺少 env/repr/map/actions 中至少一项";
        return false;
    }
    if (count == 0 && table.states > 0)
    {
        err = path + "：没有任何数据行（空 Q 表）";
        return false;
    }
    return true;
}

