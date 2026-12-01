// qmap.cpp -- Q 值 / 策略转储
#include "ext/qmap.h"

#include <cmath>
#include <fstream>
#include <iomanip>
#include <sstream>

#include "grid.h"
#include "qtable.h"

std::string qmapCsvText(const Grid &grid, const QTable &table)
{
    std::ostringstream os;
    os << std::setprecision(17);
    os << "r,c,wall,qU,qD,qL,qR,maxQ,argmax\n";

    for (int r = 0; r < grid.rows(); ++r)
    {
        for (int c = 0; c < grid.cols(); ++c)
        {
            const int s = grid.index(r, c);
            const bool wall = grid.isWall(s);

            // 墙格与越界都按「无动作」输出：表里那 4 个值本来就是占位的 0。
            bool legal[kActionCount] = {false, false, false, false};
            if (!wall)
            {
                for (int a = 0; a < kActionCount; ++a)
                    legal[a] = grid.neighbor(s, a) >= 0;
            }

            double best = 0.0;
            int bestAction = -1;
            bool hasAction = false;
            for (int a = 0; a < kActionCount; ++a)
            {
                if (!legal[a])
                    continue;
                const double v = table.at(s, a);
                if (!hasAction || v > best + 1e-12)
                {
                    best = v;
                    bestAction = a;
                    hasAction = true;
                }
            }

            os << r << ',' << c << ',' << (wall ? 1 : 0);
            for (int a = 0; a < kActionCount; ++a)
                os << ',' << table.at(s, a);
            os << ',' << best << ',' << (hasAction ? bestAction : -1) << '\n';
        }
    }
    return os.str();
}

bool writeQmapCsv(const std::string &path, const Grid &grid, const QTable &table, std::string &err)
{
    if (!grid.valid() || table.empty())
    {
        err = "没有可用地图或 Q 表，无法写 qmap";
        return false;
    }

    std::ofstream out(path.c_str(), std::ios::binary);
    if (!out)
    {
        err = "无法写入 qmap " + path + "（上级目录必须已存在）";
        return false;
    }

    out << qmapCsvText(grid, table);
    if (!out)
    {
        err = "写入 qmap 失败 " + path;
        return false;
    }
    return true;
}
