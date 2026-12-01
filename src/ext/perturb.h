// perturb.h -- G1/G2 的受控地图变体生成
#ifndef EXT_PERTURB_H
#define EXT_PERTURB_H

#include <iosfwd>
#include <string>

struct PerturbOptions
{
    std::string level;                       // g1a|g1b|g1c|l1|l2|l3
    std::string basePath = "data/maps/baseline.txt";
    int count = 20;                          // l1/l2/l3 每档张数；G1 固定 3 张（忽略）
    unsigned int seed = 1;                   // 第 i 张图用 seed+i，和 mapgen 同一约定
    std::string outDir;                      // 空 = data/maps/ext/<g1 或 g2/Lx>
    std::string g1Id;                        // 仅 G1：输出文件名/manifest 的 map_id（默认 = level）
    int maxAttempts = 800;                   // 单张图最多重采样次数
};

bool validatePerturbOptions(const PerturbOptions &opt, std::string &err);

// 默认输出目录：g1* → data/maps/ext/g1/<level>（每档一个 manifest，重复执行幂等）；
// l* → data/maps/ext/g2/L1|L2|L3
std::string perturbDefaultOutDir(const PerturbOptions &opt);

// 生成变体 + manifest.csv。0 = 成功；1 = 有图在 maxAttempts 内没满足约束。
int runPerturb(const PerturbOptions &opt, std::ostream &log, std::ostream &err);

#endif // EXT_PERTURB_H
