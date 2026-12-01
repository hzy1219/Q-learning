// qtable.cpp -- Q 表容器
#include "qtable.h"

#include <cstddef>

#include "grid.h" // kActionCount：每状态的动作数与动作集合必须只有一份定义

QTable::QTable(int rows, int cols, double init)
{
    reset(rows, cols, init);
}

void QTable::reset(int rows, int cols, double init)
{
    if (rows <= 0 || cols <= 0)
    {
        rows_ = 0;
        cols_ = 0;
        q_.clear();
        return;
    }
    rows_ = rows;
    cols_ = cols;
    q_.assign(static_cast<std::size_t>(rows) * static_cast<std::size_t>(cols) *
                  static_cast<std::size_t>(kActionCount),
              init);
}
