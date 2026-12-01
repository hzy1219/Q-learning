// qmap.h -- Q 值 / 策略转储
#ifndef QMAP_H
#define QMAP_H

#include <string>

class Grid;
class QTable;

// 表头 + rows*cols 行。并列时 argmax 取最小动作号（确定性，便于 diff），
// 与训练期 bestLegalAction() 的随机 tie-break 无关——这是一份「转储」，不是一次决策。
std::string qmapCsvText(const Grid &grid, const QTable &table);

bool writeQmapCsv(const std::string &path, const Grid &grid, const QTable &table, std::string &err);

#endif // QMAP_H
