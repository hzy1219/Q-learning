"""Reproduce report comparisons and add paired special-cell controls."""
import csv
import hashlib
import json
import statistics
import subprocess
from datetime import datetime
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / 'results' / 'report-review-20261201'


def read_csv(path):
    with path.open(encoding='utf-8-sig', newline='') as stream:
        return list(csv.DictReader(stream))


def sha(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def main():
    OUT.mkdir(exist_ok=True)
    maps = OUT / 'maps'
    maps.mkdir(exist_ok=True)
    original = (ROOT / 'data/maps/ext/portal/portal.txt').read_text(encoding='utf-8-sig')
    variants = {
        'base': ('data/maps/baseline.txt', []),
        'shaping': ('data/maps/baseline.txt', ['--phi=1']),
        'sarsa': ('data/maps/baseline.txt', ['--algo=sarsa']),
    }
    for name, text in {
        'plain': original.replace('T', '.').replace('>', '.'),
        'door_only': original.replace('T', '.'),
        'portal_only': original.replace('>', '.'),
        'door_portal': original,
    }.items():
        path = maps / (name + '.txt')
        path.write_text(text, encoding='utf-8', newline='\n')
        # All four maps use the same engine and rewards; only special cells differ.
        variants[name] = (path.relative_to(ROOT).as_posix(), ['--env=portal'])
    exe = ROOT / 'build/robot_ext.exe'
    commands, rows = [], []

    def run(args, log):
        commands.append([str(exe.relative_to(ROOT)), *args])
        proc = subprocess.run([str(exe), *args], cwd=ROOT, capture_output=True)
        log.write_bytes(proc.stdout + proc.stderr)
        if proc.returncode:
            raise RuntimeError(f'{log}: exit={proc.returncode}')

    for name, (map_path, flags) in variants.items():
        for seed in range(1, 6):
            folder = OUT / name / f'seed{seed}'
            folder.mkdir(parents=True, exist_ok=True)
            rel = folder.relative_to(ROOT).as_posix()
            run(['--task=train', '--quiet', f'--map={map_path}', f'--seed={seed}',
                 '--set', 'train_episodes=2000', f'--save-q={rel}/q_table.txt',
                 f'--episodes={rel}/episodes.csv', *flags], folder / 'train.log')
            # phi/algo affect training; evaluation freezes Q and uses original rewards.
            env_flags = ['--env=portal'] if '--env=portal' in flags else []
            run(['--task=eval', f'--map={map_path}', f'--seed={seed}',
                 f'--init-q={rel}/q_table.txt', '--eval-runs=100',
                 f'--out={rel}/eval.csv', *env_flags], folder / 'eval.log')
            logs = read_csv(folder / 'episodes.csv')
            success = [int(x['success']) for x in logs]
            first = next((i+1 for i, value in enumerate(success) if value), None)
            t90 = next((i for i in range(50, len(logs)+1)
                        if sum(success[i-50:i]) >= 45), None)
            evaluation = read_csv(folder / 'eval.csv')[0]
            rows.append(dict(variant=name, seed=seed, train_success=sum(success)/len(success),
                             first_success=first, t90=t90,
                             last50_success=sum(success[-50:])/50,
                             **{key: evaluation[key] for key in
                                ['success_rate', 'bfs_steps', 'avg_steps_on_success', 'step_ratio']}))
    with (OUT / 'metrics.csv').open('w', encoding='utf-8', newline='') as stream:
        writer = csv.DictWriter(stream, fieldnames=list(rows[0]))
        writer.writeheader()
        writer.writerows(rows)
    summary = {}
    for name in variants:
        group = [row for row in rows if row['variant'] == name]
        summary[name] = {}
        for key in rows[0]:
            if key in ('variant', 'seed'):
                continue
            values = [float(row[key]) for row in group if row[key] is not None]
            summary[name][key] = dict(mean=statistics.mean(values),
                                      sd=statistics.stdev(values), values=values)
    (OUT / 'summary.json').write_text(json.dumps(summary, ensure_ascii=False, indent=2), encoding='utf-8')
    metadata = dict(date=datetime.now().astimezone().isoformat(), exe_sha256=sha(exe),
                    config_sha256=sha(ROOT / 'config.txt'),
                    git_commit=subprocess.check_output(['git', 'rev-parse', 'HEAD'], cwd=ROOT, text=True).strip(),
                    sources={str(p.relative_to(ROOT)): sha(p) for p in (ROOT/'src').rglob('*') if p.is_file()},
                    maps={path: sha(ROOT/path) for path, _ in variants.values()}, commands=commands)
    (OUT / 'run_meta.json').write_text(json.dumps(metadata, ensure_ascii=False, indent=2), encoding='utf-8')
    for name, result in summary.items():
        print(name, 'train', round(result['train_success']['mean'], 4),
              'first', result['first_success']['mean'], 't90', result['t90']['mean'],
              'sd', round(result['t90']['sd'], 2), 'bfs', result['bfs_steps']['mean'],
              'eval', result['success_rate']['mean'])


if __name__ == '__main__':
    main()
