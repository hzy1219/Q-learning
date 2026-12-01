// launch.h -- 双击启动支持：定位工程根目录、按需等待回车。
#ifndef ROBOT_LAUNCH_H
#define ROBOT_LAUNCH_H

#include <cstddef>
#include <iostream>
#include <string>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

namespace launch
{

#ifdef _WIN32
    inline bool pathExists(const std::string &path)
    {
        return GetFileAttributesA(path.c_str()) != INVALID_FILE_ATTRIBUTES;
    }

    inline std::string currentDirectory()
    {
        char buf[4096] = {0};
        const DWORD n = GetCurrentDirectoryA(static_cast<DWORD>(sizeof(buf)), buf);
        return (n == 0 || n >= static_cast<DWORD>(sizeof(buf))) ? std::string()
                                                                : std::string(buf, n);
    }

    inline std::string exeDirectory()
    {
        char buf[4096] = {0};
        const DWORD n = GetModuleFileNameA(NULL, buf, static_cast<DWORD>(sizeof(buf)));
        if (n == 0 || n >= static_cast<DWORD>(sizeof(buf)))
            return std::string();
        const std::string path(buf, n);
        const std::string::size_type slash = path.find_last_of("\\/");
        return (slash == std::string::npos) ? std::string(".") : path.substr(0, slash);
    }

    // 工程根目录的判据：有 config.txt，或有 data/maps 目录。
    inline bool isProjectRoot(const std::string &dir)
    {
        return !dir.empty() && (pathExists(dir + "\\config.txt") || pathExists(dir + "\\data\\maps"));
    }

    // 当前目录已经是工程根目录就不动（命令行相对路径语义保持不变）；
    // 否则从 exe 所在目录向上最多找三层。返回 true 表示切换过工作目录。
    // 判据只用 config.txt：build/ 里可能残留 data/ 目录，不能让它冒充根目录。
    inline bool switchToProjectRoot()
    {
        const std::string cwd = currentDirectory();
        if (!cwd.empty() && pathExists(cwd + "\\config.txt"))
            return false;

        std::string dir = exeDirectory();
        for (int level = 0; level < 3 && !dir.empty(); ++level)
        {
            if (dir != cwd && isProjectRoot(dir) && SetCurrentDirectoryA(dir.c_str()))
            {
                std::cout << "[提示] 已切换到工程根目录：" << dir
                          << "（双击启动时按 exe 位置自动定位）\n";
                return true;
            }
            const std::string::size_type slash = dir.find_last_of("\\/");
            if (slash == std::string::npos)
                break;
            std::string parent = dir.substr(0, slash);
            if (parent.size() == 2 && parent[1] == ':')
                parent += '\\'; // 盘符根（D: 这种形式）末尾补一个反斜杠
            if (parent == dir)
                break;
            dir = parent;
        }
        return false;
    }

    inline bool stdinIsConsole()
    {
        const HANDLE in = GetStdHandle(STD_INPUT_HANDLE);
        DWORD mode = 0;
        return in != INVALID_HANDLE_VALUE && in != NULL && GetConsoleMode(in, &mode) != 0;
    }

    inline void useUtf8Console()
    {
        SetConsoleOutputCP(CP_UTF8);
        SetConsoleCP(CP_UTF8);
    }

    // 只在真正的控制台里等待：脚本重定向 stdin 时直接返回，不会把批处理卡住。
    inline void pauseBeforeExit(const char *prompt = "按回车键退出...")
    {
        if (!stdinIsConsole())
            return;
        std::cout << prompt;
        std::cout.flush();
        std::string dummy;
        std::getline(std::cin, dummy);
    }
#else
    inline bool switchToProjectRoot() { return false; }
    inline bool stdinIsConsole() { return false; }
    inline void useUtf8Console() {}
    inline void pauseBeforeExit(const char *) {}
#endif

} // namespace launch

#endif // ROBOT_LAUNCH_H
