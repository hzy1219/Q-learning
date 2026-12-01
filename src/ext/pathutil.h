// pathutil.h -- 目录创建 / 文本落盘的小工具（MinGW 8.1 无 <filesystem>）
#ifndef EXT_PATHUTIL_H
#define EXT_PATHUTIL_H

#include <string>

// 逐级创建目录（'/' 与 '\\' 都接受；已存在不算错误）。空串视为成功。
bool ensureDirectory(const std::string &path, std::string &err);

// 以二进制 + LF 写文本（避免 Windows 文本模式把 \n 变成 \r\n，破坏哈希与 diff）。
bool writeTextFile(const std::string &path, const std::string &text, std::string &err);

#endif // EXT_PATHUTIL_H
