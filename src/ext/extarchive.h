// extarchive.h -- 扩展 Q 表的 v2 存档读写
#ifndef EXT_ARCHIVE_H
#define EXT_ARCHIVE_H

#include <string>

#include "ext/extengine.h"

struct Config;

// env = "grid"|"portal"，repr = "abs"|"relpat"；sparse=true 只写 q != 0 的项。
bool saveExtArchive(const std::string &path, const std::string &env, const std::string &repr,
                    int rows, int cols, const std::string &mapHash, const ExtTable &table,
                    bool sparse, const Config &cfg, const std::string &note, std::string &err);

// strictHash=true 时哈希必须一致；false 只校验 env/repr/尺寸（对应 ShapeOnly）。
bool loadExtArchive(const std::string &path, const std::string &expectEnv,
                    const std::string &expectRepr, int rows, int cols, const std::string &mapHash,
                    bool strictHash, ExtTable &table, bool *hashMatched, std::string &err);

// 只读第二行 map 的哈希（[警告] 文本用）。
std::string readExtArchiveHash(const std::string &path);

#endif // EXT_ARCHIVE_H
