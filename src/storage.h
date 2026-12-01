// storage.h -- 持久化：Q 表存档、逐回合训练记录与结果 CSV
#ifndef STORAGE_H
#define STORAGE_H

#include <string>
#include <vector>

#include "config.h"
#include "trainer.h" // EpisodeLog：训练记录的行类型

class Grid;
class QTable;

// 加载模式。
//   StrictHash：默认，也是 robot.exe 唯一可见的模式——版本→尺寸→actions→哈希全查；
//   ShapeOnly ：只查版本→尺寸→actions，跳过哈希，仅供 robot_ext 的跨图热启动使用。
// 主 exe 从不传这个参数。
enum class LoadMode
{
    StrictHash,
    ShapeOnly
};

// Q 表的「训练来源」元信息。
//
// 为什么单独存在：Q 表一旦落盘，它描述的是当时那次训练的**条件**。用户在菜单里
// 把 alpha 从 0.1 改成 0.3 再保存，如果拿当前 cfg 去写 meta，存档就会声称自己
// 是 alpha=0.3 训出来的——数字对不上任何一次真实运行，复现也无从谈起。
// 所以训练结束那一刻快照一份，之后改参数不影响历史来源。
//
// 三态而不是两态：
//   known=false            —— 存档没有来源信息（未知来源）；
//   known=true, fields 部分 —— 只记录了其中一部分字段（旧格式存档），
//                              没记录的字段必须显示「未记录」，不能用当前
//                              Config 的默认值补成"历史"；
//   known=true, fields 全量 —— 本次训练写出的完整快照。
// 字段存在性用位掩码表示，这样往返时不会把"不知道"退化成"默认值"。
struct TrainedMeta
{
    enum Field : unsigned int
    {
        FieldAlpha = 1u << 0,
        FieldGamma = 1u << 1,
        FieldEpsilon = 1u << 2,
        FieldEpsilonMin = 1u << 3,
        FieldEpsilonDecay = 1u << 4,
        FieldEpisodes = 1u << 5,
        FieldMaxSteps = 1u << 6,
        FieldMaxStepsMultiplier = 1u << 7,
        FieldSeed = 1u << 8,
        FieldStepReward = 1u << 9,
        FieldGoalReward = 1u << 10,
        FieldWallReward = 1u << 11,
        FieldMapPath = 1u << 12,
        FieldMapHash = 1u << 13
    };
    static const unsigned int kAllFields =
        FieldAlpha | FieldGamma | FieldEpsilon | FieldEpsilonMin | FieldEpsilonDecay |
        FieldEpisodes | FieldMaxSteps | FieldMaxStepsMultiplier | FieldSeed | FieldStepReward |
        FieldGoalReward | FieldWallReward | FieldMapPath | FieldMapHash;

    bool known = false;
    unsigned int fields = 0; // Field 位掩码：哪些字段真的来自存档
    Config cfg;              // 训练时生效的参数（仅 fields 标出的字段可信）
    std::string mapPath;     // 训练时使用的地图路径（可能为空：旧存档没记）
    std::string mapHash;     // 训练时地图的布局哈希（FNV-1a 十六进制）

    bool has(unsigned int field) const { return (fields & field) != 0; }
    void mark(unsigned int field) { fields |= field; }
};

// 逐回合 CSV 表头。主程序（storage.cpp）与扩展实验（ext_main.cpp）必须共用
// 这一份定义：两处各写一个字符串字面量时，改列只改一处就会让「互相读取」
// 变成格式不兼容，而这种错位在编译期完全没有提示。
const char *episodeCsvHeader();

// Q 表存档文本：`#robot-qtable v1` + map 行（尺寸 + FNV-1a 哈希）+ actions 行
// + meta 注释 + rows*cols*4 行 `state action q`（setprecision(17)，读写无损）。
std::string qTableToText(const Grid &grid, const QTable &table, const Config &cfg);

// 带来源元信息的版本：meta.known 为真时把 map_hash / map_path 追加到 meta 行。
// 元信息缺失（known=false 且两者皆空）时输出与旧格式逐字节相同，
// 以免已归档 Q 表的回归比对（selftest_p5 A3/A5）产生假差异。
std::string qTableToText(const Grid &grid, const QTable &table, const TrainedMeta &meta);

bool saveQTable(const std::string &path, const Grid &grid, const QTable &table, const Config &cfg,
                std::string &err);

bool saveQTable(const std::string &path, const Grid &grid, const QTable &table,
                const TrainedMeta &meta, std::string &err);

// 加载校验顺序：版本号 → rows/cols → actions == 4 → 地图哈希。
// 任一不符立即返回 false，*table 保持调用前内容。
// mode = ShapeOnly 时跳过最后一步；无论哪种模式，都通过 hashMatched（可空）回报
// 「存档哈希是否等于当前地图哈希」，让 ext 决定要不要打 [警告]。
// meta（可空）：成功加载时回填存档自带的来源元信息；存档里没有 meta 行时
// meta->known 保持 false，调用方据此显示「未知来源」。
bool loadQTable(const std::string &path, const Grid &grid, QTable &table, std::string &err,
                LoadMode mode = LoadMode::StrictHash, bool *hashMatched = nullptr,
                TrainedMeta *meta = nullptr);

// 一次运行的结果。
struct ResultRecord
{
    unsigned int seed = 0;
    std::string mapId;
    int episodes = 0;
    Config config; // 内嵌参数，标明该表对应的配置
    double trainSuccessRate = 0.0;
    double evalSuccessRate = 0.0;
    double avgStepsOnSuccess = 0.0;
    double avgStepsAll = 0.0;
    int truncatedCount = 0; // 截断回合单列，不混进成功率
    int bfsSteps = -1;
    std::string path; // ';' 分隔的动作序列（如 U;R;R;D），不用逗号
};

// 写「表头 + 一行」。路径的上级目录必须已存在（MinGW 8.1 无 <filesystem>）。
bool writeResultCsv(const std::string &path, const ResultRecord &record, std::string &err);

// map_id = 地图文件名去扩展名（不含路径、不含 .txt）。
std::string mapIdFromPath(const std::string &mapPath);

// 逐回合训练记录（需求第 40 行：训练记录的保存与加载）
//
// 文件格式固定 7 列，与扩展实验 robot_ext.exe --episodes 的产物逐字一致，
// 因此两者可以互相读取：
//   episode,steps,success,truncated,ep_return,epsilon,td_mean
// 数值用 setprecision(6) 定点输出；success / truncated 写 0/1。

// 写逐回合 CSV（表头 + 每回合一行）。上级目录必须已存在。
bool saveEpisodesCsv(const std::string &path, const std::vector<EpisodeLog> &log,
                     std::string &err);

// 带 sidecar 元数据版本：7 列主体格式完全不变，另在同目录写
// `<path>.meta.txt`，记录这批记录属于哪张地图（路径 + 哈希）、哪个 seed、
// 哪套奖励与训练参数。CSV 本身没有地图列，换图后仍能靠 sidecar 判断归属。
//
// sidecar 内写 `csv_sha256=<CSV 全部字节的 SHA-256>`：CSV 与 sidecar 是一组，
// 内容对不上就是错配（旧旁文件残留、同名覆盖后未更新），此时必须判为不可信，
// 不能只看"文件存在"就声称有出处。
//
// meta.known = false 时写一份**显式 unknown** 的 sidecar（覆盖旧文件），
// 而不是留着上一份看起来有效的旧出处——静默保留比没有更糟。
bool saveEpisodesCsv(const std::string &path, const std::vector<EpisodeLog> &log,
                     const TrainedMeta &meta, std::string &err);

// 读 sidecar 并校验它与当前 CSV 的绑定关系。
// 返回 false 表示 sidecar 不存在、不可解析或与 CSV 内容不匹配（*meta 保持未知，
// why 说明具体原因，可直接展示给用户）。*meta->known 只有在绑定校验通过、
// 且 sidecar 明确写了来源时才为 true。
bool loadEpisodesMeta(const std::string &path, TrainedMeta &meta, std::string &why);

// 读逐回合 CSV。会校验表头、列数、数值可解析、episode 从 1 连续递增；
// 任一行不合法即返回 false，log 保持调用前的内容（先读进临时容器）。
bool loadEpisodesCsv(const std::string &path, std::vector<EpisodeLog> &log, std::string &err);

// 文件的 SHA-256（小写十六进制）。用于 CSV 与 sidecar 的内容绑定校验。
std::string sha256FileHex(const std::string &path);

// 训练记录摘要：成功率、成功回合平均步数、末 eps。供「加载训练记录」后回显，
// 让"重新运行后可以读取"（需求第 10 行）闭环——读到的不只是数字，而是可解释的结论。
struct EpisodeSummary
{
    int episodes = 0;
    int successes = 0;
    int truncated = 0;
    double successRate = 0.0;
    double avgStepsOnSuccess = 0.0;
    double avgRet = 0.0;
    double finalEpsilon = 0.0; // 最后一回合实际使用的 eps
    double bestRet = 0.0;      // 单回合最高回报，用于判断记录是否来自同一次训练
};

EpisodeSummary summarizeEpisodes(const std::vector<EpisodeLog> &log);

#endif // STORAGE_H
