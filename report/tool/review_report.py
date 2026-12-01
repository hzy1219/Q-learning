"""Apply the evidence-based report review to the existing report builder."""
import ast
import json
import shutil
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
SOURCE = ROOT / 'report/tool/gen_report.py'
OUT = ROOT / 'results/report-review-20261201'


def main():
    original = SOURCE.read_text(encoding='utf-8')
    if '# Report review 2026-12-01' in original:
        print('Review already applied; run gen_report.py to rebuild.')
        return
    backup = OUT / 'original_report'
    backup.mkdir(parents=True, exist_ok=True)
    for path in [SOURCE, ROOT/'report/实验报告.docx', ROOT/'report/实验报告.pdf']:
        shutil.copy2(path, backup/path.name)
    replacements = {
        '需求文档第 39': '系统需要支持地图、奖励和训练参数设置，显示逐回合训练结果，并保存和加载 Q 表及训练记录。核心算法自行实现；撞墙、到达终点及步数耗尽分别处理。表 1 列出各项功能及实现位置，评估方法见 1.4 节。',
        '需求第 44': '扩展实验围绕学习速度和地图变化展开。探索率与学习率扫描包含 4 份配置、4 张地图和 5 个种子，共 80 次运行。奖励参数在这些实验中保持不变，便于比较参数变化的影响。奖励设置也可以另做对照，但应比较成功率和路径长度，不能直接把不同奖励尺度下的累计回报作为优劣依据。',
        '改变地图一项只': '地图变化实验包括只移动起点的 G1 和改变墙体的 G2。G2 每档有 20 张图，按改动格数及旧路径是否受阻分组。训练后的 Q 表直接用于变体图，评估期间不再更新，用来检验旧策略的适用范围。本实验没有测量换图后重新训练的恢复速度，相关结论仅限于不重训时的表现。',
        '另有三组额外': '算法对照包括势函数奖励塑形和 SARSA，二者均在 baseline 图上训练、评估。环境对照在同一墙体布局上分别使用普通空地、单向门、传送门及两者组合；状态表示对照则比较绝对坐标和相对目标偏移加局部墙位图的编码。各组分别讨论学习速度、路径长度和跨图复用效果。',
        '验收要求关闭': '正式评估关闭随机探索，冻结 Q 表，每个训练种子评估 100 回合，记录成功率、成功回合平均步数及其与 BFS 最短路的比值。训练和评估使用独立的随机数发生器，评估种子取训练种子的两倍加一。报告同时说明功能、程序结构和关键算法，并保留异常测试、失败案例及已知限制。',
        '开发与验收环境': '开发环境见表 2。工程保持 C++11，以满足现有实现的需要；文件读写使用 fstream，不依赖 filesystem。本机 GCC 8.1.0 的 filesystem 存在兼容性问题，这与 C++17 本身是否可用是两件事。',
        '势函数奖励塑形。': '势函数奖励塑形取 Phi(s)=−w·d(s,G)，其中 d 为曼哈顿距离，实验取 w=1，实际训练奖励为 r′=r+γPhi(s′)−Phi(s)。Ng 等人的方法表明，在满足势函数形式和终止处理条件时，这种变换保留原任务的最优策略（表 14，文献 4）；本实现终点势为 0，步数截断时仍自举。它提供了与目标距离有关的反馈，但曼哈顿距离不反映绕墙代价，不能保证每张地图上都加快学习。塑形组的回报和 Q 值尺度发生变化，因而比较成功率、路径长度及达到成功率阈值所需回合，不直接比较平均回报。Q 是否为零也不能可靠地用作访问标记。',
        'SARSA。更新式': 'SARSA 使用 Q(s,a)←Q(s,a)+α[r+γQ(s′,a′)−Q(s,a)]，其中 a′ 由实际执行的 ε-greedy 策略选出；终态不自举。Q-learning 则使用下一状态的最大合法动作值。本项目还有一项实现差别：Q-learning 跳过撞墙自环的更新，SARSA 更新所有实际执行的动作，包括撞墙。因此，两组差异同时涉及自举目标和撞墙更新处理，不能全部归因于 on-policy 与 off-policy 的区别。固定 α=0.1、ε 下限 0.05、2000 回合的结果只能说明有限预算下的表现，不能据此声称满足理论收敛条件。',
        '图 3 左栏是': '图 3 比较了同一地图上的学习过程。2026-12-01 用当前源码重跑 Q-learning、塑形与 SARSA，各 5 个种子，得到与表 9 相同的均值。达到 90% 成功率所需回合分别为 110.2、98.6、118.4，种子间样本标准差分别为 7.26、3.44、6.80。塑形组比基线平均提前 11.6 回合，SARSA 平均晚 8.2 回合；三组最终评估成功率均为 1.000、步数比值均为 1.000。塑形增加了距离反馈，SARSA 的更新会计入探索动作及撞墙自环，这些机制与观察到的差异相符，但 5 个种子的均值不足以确立普遍优劣。重跑的命令、逐回合记录和汇总保存在 results/report-review-20261201。',
        '这个结论必须限定': '在本次 baseline 小图上，较低初始探索率更早达到滑动成功率阈值。这个结果不能直接外推到大图：已有 15×15 数据只使用同一套 baseline 探索计划，没有进行不同探索率的配对扫描。ε0=0.05 组的 5 个种子均在第 50 回合达标，恰好等于窗口宽度，只能说明第一个完整窗口已经达到阈值，不能把 50 回合当作精确的收敛时间。',
        '传送门构成一个': '',
        '表中「配对平均差」': '配对平均差先在同一图与种子内计算，再取均值。L2 上 B 与全零表相差 0.147，旧表覆盖率为 0.701；L3 上只相差 0.033，覆盖率降至 0.030。较低覆盖率意味着大多数新图状态无法命中旧表中的非零值，与 L3 上差距较小的观察相符。由于未做考虑图和训练种子相关性的推断分析，这些差值只描述本批样本，不据此判断迁移收益是否稳定。',
        'A 在 L3 的': 'A 在 L3 的平均成功率为 0.201，低于同协议全零表的 0.330。这说明本批重排地图上，旧坐标表的贪心偏好可能比等值动作间随机选择更不利。为检查状态键在换图后是否仍表示相近局面，表 11 分别统计共同键的冲突比例和逐图平均冲突比例。',
        '三种口径回答': '合并键比例以共同键数加权；条件图均值则先算每张图的冲突比例，再对有共同键的图取平均。L3 有 13 张图没有共同键，这些图的比例无定义，不作为零值参与平均。后继键、最优动作及合法动作的冲突可以同时出现，因此分项之和可能超过发生任一冲突的键数。',
        '同局部 key 冲突': '跨图键冲突用于描述局面变化，尚不能解释成功率差异的因果关系：后继键不同不一定使当前动作失效，单个 BFS 首选动作不同也不等于最优动作集合互不相容。本批数据中，B 相对全零表在 L2 的成功率差较大，在 L3 的差较小；是否稳定仍需在更多地图和种子上检验。',
        '改进方向有三条。': '主程序保留严格的布局哈希校验，拒绝把错配 Q 表作为当前地图的策略。扩展程序为诊断保留放宽校验的选项，打印警告，并在结果中记录 layout_match。后续可以检测重复状态环并单独统计，也可以比较换图后从零训练与旧表初始化的恢复速度。仅替换为 SARSA 并冻结旧表仍不能修复这个环，必须通过新的交互更新价值。',
        '原因。这一档不只是': '原因分析。整图重排改变了许多位置的后继关系，而绝对坐标表仍按原坐标读取价值，无法自动识别这些价值是否过期。成功的 55 个单元平均也需要最短路的 3.227 倍步数，说明旧表在部分图上仍能到达终点，但路线效率较低。未访问或近似等值动作之间的随机选择也可能帮助脱离局部环；因此，现有结果不能把成功全部解释为旧知识迁移。L2 成功单元的步数比值为 1.000，表示那些成功回合走了最短路，并不说明所有 L2 地图都容易学习。',
        '三个失败都不是': '三条诊断轨迹都没有撞墙，而是在两个状态之间反复往返，直至步数耗尽。失败来自旧表与当前布局或起点区域不匹配；冻结 Q 表后，评估本身不会纠正价值。主实验中同图评估的 100% 成功率因此不能说明跨图可用。跨图结果应同时报告成功率、截断情况和仅在成功回合上计算的路径长度。',
        '本节按现象': '下面记录已知的文件一致性问题及实验范围。',
        '改变地图后重新训练这一项': '本实验没有测量地图改变后的重新学习速度。G1、G2 都是冻结旧表直接评估，不能回答重新训练多少回合才能恢复。若继续研究，可在同一批变体图上比较从零初始化与旧表初始化，并在训练过程中定期关闭探索评估。',
        '奖励设置没有做参数扫描': '奖励数值没有单独扫描；现有参数实验比较了探索率与学习率。表示 B 的跨图实验只覆盖 7×7 上的 L2、L3，不能外推到更大地图。代码本身没有 7×7 的尺寸上限，15×15 时约需 13.1 MiB 的 Q 值存储，但容量可容纳不等于训练效果有保证。算法对照已包含 SARSA，本次未增加双 Q 学习，以免扩大研究范围而缺少相应分析。',
        '批次元信息与数据来源': '主实验与泛化实验的来源见各目录的 run_meta 和 BATCH_SOURCE.md。results/optional 包含历史数据及后续重跑数据，不能只凭目录名判断构建版本。本次新增的 results/report-review-20261201 单独保存 35 次训练和 35 次评估，包含基线、塑形、SARSA 复核及四种特殊格对照；run_meta.json 记录源码与地图哈希、可执行文件哈希和完整命令，metrics.csv 与 summary.json 保存可重算指标。历史文件保持原样，新增结果不覆盖旧批次。',
        '全部结果来自单机': '报告中的结果来自同一套 Windows/MinGW-W64 g++ 8.1.0 环境。更换编译器或随机数分布实现后，不保证逐字节复现。跨图评估使用扩展程序主动放宽布局校验，仅用于测试旧策略失效，主程序仍拒绝错配存档。',
        '本项目在开发过程中': '本项目使用了 AI 编程助手辅助代码审查、文档编辑、实验脚本编写及结果核对。本次补充实验由脚本调用项目内 C++ 程序运行，原始输出、逐回合 CSV、Q 表和命令记录一并保留。报告中的结果以这些记录为依据；对失败原因的推测与直接观察分别说明。',
    }
    lines = original.splitlines(keepends=True)
    edits, matched = [], set()
    for node in ast.walk(ast.parse(original)):
        if not isinstance(node, ast.Expr) or not isinstance(node.value, ast.Call):
            continue
        call = node.value
        if not isinstance(call.func, ast.Name) or call.func.id != 'para' or not call.args:
            continue
        try:
            value = ast.literal_eval(call.args[0])
        except (ValueError, TypeError):
            continue
        for prefix, replacement in replacements.items():
            if value.startswith(prefix):
                edits.append((node.lineno-1, node.end_lineno, 'para('+json.dumps(replacement, ensure_ascii=False)+')\n' if replacement else ''))
                matched.add(prefix)
                break
    assert matched == set(replacements), set(replacements)-matched
    for start, end, replacement in sorted(edits, reverse=True):
        lines[start:end] = [replacement]
    content = ''.join(lines)
    content = content.replace('ROOT = r"D:\\Desktop\\Q-learning"', 'ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))')
    content = content.replace('h2("1.3　拓展要求")', 'h2("1.3　扩展实验安排")')
    content = content.replace('h2("1.4　验收与报告要求")', 'h2("1.4　评估方法")')
    content = content.replace('三种口径，详见 7.9 节表 11', '两种汇总方式，详见 7.9 节表 11')
    content = content.replace('表 11　跨图键冲突的三种口径', '表 11　跨图键冲突的两种汇总方式')
    content = content.replace('说明塑形改善的是探索效率而不是', '表明本批实验中塑形改善了达到阈值的速度，未改变')
    content = content.replace('本版起，', '')
    content = content.replace('不是由统计脚本自动推导的', '结合运行结果分析')
    # Correct the unconditional training-exploration and convergence language.
    content = content.replace('训练阶段含 5% 随机动作', '训练探索率从 1.0 衰减到 0.05')
    content = content.replace('训练阶段包含 5% 的随机动作', '训练阶段的随机动作比例由 100% 逐步衰减至 5%')
    content = content.replace('收敛后的策略', '训练结束时的策略')
    content = content.replace('Q 表是为另一张图或另一个起点算的', 'Q 表来自原训练条件')
    content = content.replace('这是一个合理推测', '这是一种可能的解释')
    content = content.replace('短路的三倍多', '最短路的三倍多')
    # Keep the existing reference table numbering by inserting the new table as 13.
    content = content.replace('表 13　算法与方法参考资料', '表 14　算法与方法参考资料')
    content = content.replace('Policy Invariance under Reward Transformations. In:', 'Policy Invariance under Reward Transformations: Theory and Application to Reward Shaping. In:')
    content = content.replace('Noll L C. FNV Hash 规范，2012', 'Fowler G, Noll L C, Vo P. FNV Hash，算法作者维护页面，https://www.isthe.com/chongo/tech/comp/fnv/（访问日期：2026-12-01）')
    content = content.replace('Machine Learning, 1988, 3(1): 9-44', 'Machine Learning, 1988, 3: 9-44. DOI: 10.1007/BF00115009')
    content = content.replace('Machine Learning, 1992, 8(3-4): 279-292', 'Machine Learning, 1992, 8(3-4): 279-292. https://cml.rhul.ac.uk/qlearning.html')
    content = content.replace('2018，第 6 章', '2018，第 6 章，https://mitpress.mit.edu/9780262039246/reinforcement-learning/')
    content = content.replace('Pearson, 2021，第 3 章', 'Pearson，第 3 章，https://aima.cs.berkeley.edu/')
    content = content.replace('1999: 278-287", "势函数', '1999: 278-287", "势函数')
    perturb = ('para("扰动档位同时改变了改动格数和旧路径受阻情况，不能把 1.000、0.400、0.201 当作只由格数决定的剂量关系。'
               '表 12 中被堵 2 至 5 格的成功率并不单调，说明改动的位置和新图的连通结构同样关键。'
               '现有实验适合说明不同扰动条件下的失效程度；若要单独估计每增加一格的影响，还需在匹配路径受影响程度的地图上做配对设计。")\n')
    content = content.replace('h2("7.9　换地图后的表现")\n', 'h2("7.9　换地图后的表现")\n'+perturb)
    summary = json.loads((OUT/'summary.json').read_text(encoding='utf-8'))
    labels = {'plain': '普通空地', 'door_only': '仅单向门', 'portal_only': '仅传送门', 'door_portal': '单向门与传送门'}
    rows = []
    for key, label in labels.items():
        s = summary[key]
        rows.append([label, f"{s['train_success']['mean']:.4f}", f"{s['t90']['mean']:.1f}",
                     f"{s['bfs_steps']['mean']:.0f}", f"{s['avg_steps_on_success']['mean']:.1f}",
                     f"{s['success_rate']['mean']:.3f}"])
    extra = '\n# Report review 2026-12-01\n'
    extra += 'h2("7.10　单向门、传送门与普通地图的学习对照")\n'
    extra += 'para("为区分门与传送机制的影响，在同一张 7×7 墙体布局和相同起终点上设置四组：普通空地、仅单向门、仅传送门、两者同时存在。四组均使用 robot_ext 的 portal 环境与相同 Q-learning 更新方式；普通组只是没有特殊字符，奖励仍为普通步 −1、撞墙 −1、终点 0。每组用种子 1 至 5 从零训练 2000 回合，再冻结 Q 表、关闭探索评估 100 回合。除特殊格外参数一致；但转移结构及最短路不同，不能把原始步数直接解释为算法学习能力。")\n'
    extra += 'table("表 13　同墙体地图的特殊格对照（各 5 个训练种子）", ["地图版本", "训练成功率", "达90%回合", "BFS步数", "评估成功步数", "评估成功率"], '+repr(rows)+', widths=[3.0, 2.4, 2.8, 2.0, 2.8, 2.4])\n'
    extra += 'para("四组最终均学到各自地图的最短路，步数比值均为 1.000。仅单向门组与普通组的最短路都是 8 步，达到 90% 阈值平均为 95.6 和 99.4 回合，相差 3.8 回合；在这张图上，门没有增加最短路线长度，但会改变可行动作和探索轨迹。差距较小，不能据此得出单向门普遍有利的结论。")\n'
    extra += 'para("仅传送门组和组合组将最短路从 8 步缩至 5 步，最终路线缩短了 37.5%，但达到 90% 成功率分别需要 151.4 和 137.6 回合，均晚于普通组的 99.4 回合。各种子阈值回合数的样本标准差依次为普通组 5.41、仅门组 5.77、仅传送组 16.65、组合组 5.59。传送缩短了最优路线，却没有在本实验中加快早期学习。一个相关因素是步数上限也随 BFS 从 40 步降为 25 步，随机探索更容易被截断；传送还改变了局部动作的后继状态。这里没有固定上限的独立对照，因而不能分离这两种因素的贡献。")\n'
    extra += 'para("本组数据来自 2026-12-01 的独立补充批次，地图和结果保存在 results/report-review-20261201。它补充了普通地图实际训练的结果，而不只是比较两种地图的 BFS 长度；结论范围限于这张布局及所用训练预算。")\n'
    content = content.replace('# ---------------- 8 ----------------', extra+'\n# ---------------- 8 ----------------')
    assert '需求文档' not in content and '需求第' not in content and '需求原文' not in content
    assert '\ufffd' not in content
    ast.parse(content)
    SOURCE.write_text(content, encoding='utf-8', newline='\n')
    print('Revised', SOURCE)


if __name__ == '__main__':
    main()
