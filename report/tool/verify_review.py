"""Verify report content against the new experiment's raw records."""
import csv
import json
import re
from pathlib import Path
from docx import Document

ROOT = Path(__file__).resolve().parents[2]
OUT = ROOT / 'results/report-review-20261201'


def csv_rows(path):
    with path.open(encoding='utf-8-sig', newline='') as stream:
        return list(csv.DictReader(stream))


def main():
    doc = Document(ROOT / 'report/实验报告.docx')
    paragraphs = [p.text for p in doc.paragraphs]
    text = '\n'.join(paragraphs + [c.text for t in doc.tables for r in t.rows for c in r.cells])
    for forbidden in ['需求文档', '按需求', '需求第', '需求原文', '\ufffd', '由作者完成并逐项复核']:
        assert forbidden not in text, forbidden
    captions = [int(m.group(1)) for line in paragraphs if (m := re.match(r'^表\s*(\d+)\s', line))]
    assert captions == list(range(1, 15)), captions
    rows = csv_rows(OUT / 'metrics.csv')
    assert len(rows) == 35
    summary = json.loads((OUT / 'summary.json').read_text(encoding='utf-8'))
    for row in rows:
        folder = OUT / row['variant'] / ('seed' + row['seed'])
        logs = csv_rows(folder / 'episodes.csv')
        assert len(logs) == 2000
        successes = [int(x['success']) for x in logs]
        t90 = next(i for i in range(50, 2001) if sum(successes[i-50:i]) >= 45)
        assert t90 == int(row['t90'])
        assert abs(sum(successes) / 2000 - float(row['train_success'])) < 1e-10
        evaluation = csv_rows(folder / 'eval.csv')[0]
        assert int(evaluation['eval_runs']) == 100
        assert float(evaluation['success_rate']) == 1
        assert float(evaluation['avg_steps_on_success']) == float(evaluation['bfs_steps'])
    for name in ['base', 'shaping', 'sarsa']:
        assert f"{summary[name]['t90']['mean']:.1f}" in text
    assert len(doc.tables) == 14
    # Q metadata differs intentionally; compare all numeric state-action rows.
    def q_data(name):
        return [line for line in (OUT/name).read_text(encoding='utf-8').splitlines()
                if re.match(r'^\d+ \d+ ', line)]
    assert q_data('wall_default_q.txt') == q_data('wall_cost_q.txt')
    assert csv_rows(OUT/'wall_default.csv')[0]['ep_return'] == '-35.000000'
    assert csv_rows(OUT/'wall_cost.csv')[0]['ep_return'] == '-1916.000000'
    for path in [ROOT/'notes/repro.md', OUT/'README.md', ROOT/'report/tool/gen_report.py']:
        assert '\ufffd' not in path.read_text(encoding='utf-8')
    print('PASS: 35 training/evaluation pairs, 14 tables, raw metrics, wall-Q equality, UTF-8 and report wording')


if __name__ == '__main__':
    main()
