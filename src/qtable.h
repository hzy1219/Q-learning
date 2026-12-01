// qtable.h -- Q 表容器
#ifndef QTABLE_H
#define QTABLE_H

#include <cassert>
#include <vector>

class QTable
{
public:
    QTable() = default;

    // 构造即分配 rows*cols*4 个 init。
    QTable(int rows, int cols, double init = 0.0);

    // 重建为 rows*cols*4 个 init；尺寸非法（<=0）视为清空。
    void reset(int rows, int cols, double init = 0.0);

    int rows() const { return rows_; }
    int cols() const { return cols_; }
    int stateCount() const { return rows_ * cols_; }
    bool empty() const { return q_.empty(); }

    // 非法下标返回 0.0（读）或静默忽略（写）。
    //
    // 这是刻意的容错：撞墙动作与不可达状态在调用方只做「查一下」，
    // 让它们崩掉没有意义。但下标越界通常意味着状态编码算错了，
    // 而那种错误在容错下只会表现为"某些 Q 值永远是 0"，极难发现。
    // 因此调试构建（未定义 NDEBUG）额外加断言，把编码错误当场打断；
    // Release 构建保持容错行为，不影响正式实验。
    double at(int s, int a) const
    {
        assert(validIndex(s, a));
        return (validIndex(s, a)) ? q_[index(s, a)] : 0.0;
    }

    void set(int s, int a, double value)
    {
        assert(validIndex(s, a));
        if (validIndex(s, a))
            q_[index(s, a)] = value;
    }

    // 本类故意不提供「只按 Q 值取最大」的 bestAction()。
    // 撞墙动作的 Q 既不存也不读，把 4 个动作全算进 max 时，未学的撞墙动作 Q=0
    // 会压过负值的合法动作，使智能体倾向撞墙。取动作一律走 trainer.h 的
    // bestLegalAction()：它先筛合法动作再比 Q 值。

private:
    bool validIndex(int s, int a) const
    {
        return s >= 0 && a >= 0 && a < 4 && s < rows_ * cols_;
    }
    std::size_t index(int s, int a) const
    {
        return static_cast<std::size_t>(s) * 4u + static_cast<std::size_t>(a);
    }

    int rows_ = 0;
    int cols_ = 0;
    std::vector<double> q_;
};

#endif // QTABLE_H
