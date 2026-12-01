// mapgen.h -- 受控地图生成器
#ifndef MAPGEN_H
#define MAPGEN_H

#include <iosfwd>
#include <string>

struct MapGenOptions
{
    int rows = 7;             // 含四周墙的完整尺寸，必须 >= 5
    int cols = 7;             // 同上
    int count = 5;            // 本批生成张数
    unsigned int seed = 1;    // 基础种子；第 i 张图的文件名用 seed+i
    double density = 0.20;    // 内部障碍密度 ρ ∈ [0, 1)
    double minDetour = 1.0;   // 最小绕行度 bfs_steps / sg_manhattan（>= 1）
    double maxDetour = 0.0;   // 绕行度上限；<= 0 表示不设上限
    int maxAttempts = 2000;   // 单张图最多重采样次数，防止死循环
    std::string tag = "default"; // 输出目录后缀：data/maps/ext/gen-<tag>/
    std::string outDir;       // 非空则覆盖默认输出目录
    std::string sg = "corners";   // S/G 采样：corners（左下/右上）或 random
    std::string connect = "path"; // 连通性：path（只要 S->G 可达）或 all（所有空地可达）
};

// 参数校验（尺寸、密度、绕行度、tag、sg/connect 枚举）。
bool validateMapGenOptions(const MapGenOptions &opt, std::string &err);

// 默认输出目录：data/maps/ext/gen-<tag>
std::string mapGenDefaultOutDir(const MapGenOptions &opt);

// 生成地图 + manifest.csv。返回 0 = 全部成功；1 = 有图在 maxAttempts 内没有满足约束。
int runMapGen(const MapGenOptions &opt, std::ostream &log, std::ostream &err);

#endif // MAPGEN_H
