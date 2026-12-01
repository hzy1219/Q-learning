// pathutil.cpp -- 目录创建 / 文本落盘的小工具（MinGW 8.1 无 <filesystem>）
#include "ext/pathutil.h"

#include <algorithm>
#include <cerrno>
#include <fstream>
#include <sstream>

#ifdef _WIN32
#include <direct.h>
#else
#include <sys/stat.h>
#endif

namespace
{

    int makeDirectory(const char *path)
    {
#ifdef _WIN32
        return _mkdir(path);
#else
        return mkdir(path, 0777);
#endif
    }

} // namespace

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
        // 相对路径时 current 为空，不补前导 '/'（否则 "data/..." 会变成 "/data/..."）。
        if (!current.empty() && current[current.size() - 1] != '/')
            current += '/';
        current += path.substr(i, j - i);

        if (makeDirectory(current.c_str()) != 0 && errno != EEXIST)
        {
            std::ostringstream os;
            os << "无法创建目录 " << current << "（errno=" << errno << "）";
            err = os.str();
            return false;
        }
        i = j;
    }
    return true;
}

bool writeTextFile(const std::string &path, const std::string &text, std::string &err)
{
    std::ofstream out(path.c_str(), std::ios::binary);
    if (!out)
    {
        err = "无法写入文件 " + path + "（上级目录必须已存在）";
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
