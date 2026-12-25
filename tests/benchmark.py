"""Validate the published benchmark interface independently of the C++ metrics."""
import csv
import math
from pathlib import Path
import subprocess
import sys
import tempfile

binary, case = sys.argv[1:]
runner = Path(__file__).resolve().parents[1] / 'benchmarks' / 'run.py'


def check(ok, detail):
    if not ok:
        raise AssertionError(detail)


def run(*opts):
    with tempfile.TemporaryDirectory() as tmp:
        cmd = [sys.executable, runner, '--binary', binary, '--out', tmp,
               '--duration-ms', '200', '--seeds', '73', *opts]
        subprocess.run(cmd, check=True, timeout=20)
        with open(Path(tmp) / 'runs.csv') as f:
            rows = list(csv.DictReader(f))
        for name in ('profile.csv', 'summary.csv'):
            with open(Path(tmp) / name) as f:
                check(len(list(csv.DictReader(f))) == len(rows), name)
    check({r['policy'] for r in rows} == {'fifo', 'priority', 'edf', 'adaptive'}, rows)
    for r in rows:
        n = lambda k: int(r[k])
        check(n('generated') == 94 and n('offered_utility') == 924, r)
        check(n('on_time') <= n('delivered') <= n('first_sends') <= n('generated'), r)
        total = sum(n(k) for k in ['first_sends', 'queue_expired', 'replaced', 'rejected'])
        check(total == n('generated'), r)
        check(0 <= float(r['queue_mean']) <= n('queue_peak') <= 128, r)
        for k, expected in {
            'dsr': n('on_time') / n('generated'),
            'udr': n('earned_utility') / n('offered_utility'),
            'useful_goodput_bps': 8 * n('useful_bytes') / 1.2,
            'retry_ratio': n('retry_bytes') / n('tx_bytes'),
        }.items():
            check(math.isclose(float(r[k]), expected, abs_tol=1e-6), (k, r))
        if n('delivered'):
            check(0 <= float(r['p50_ms']) <= float(r['p95_ms']) <= float(r['p99_ms']), r)
        else:
            check(all(not r[k] for k in ('avg_ms','p50_ms','p95_ms','p99_ms')), r)
    return rows


if case == 'replay':
    rows = run()
    check(len(rows) == 24 and rows == run(), 'non-reproducible trial')
    for row in rows:
        if row['scenario'] == 'satellite':
            check(float(row['camera_chunk_dsr']) == 0, row)
elif case == 'blackout':
    for row in run('--custom', '2000', '100', '50', '1000000'):
        check(int(row['delivered']) == 0 and int(row['sim_drops']) > 0, row)
elif case == 'bandwidth':
    for row in run('--custom', '1', '0', '0', '0'):
        check(int(row['delivered']) <= 1 and int(row['sim_drops']) == 0, row)
elif case == 'loopback':
    for row in run('--mode', 'loopback'):
        check(int(row['delivered']) > 0 and row['sim_drops'] == '', row)
elif case == 'jitter':
    args = ('--custom', '10000', '10000')
    base = run(*args, '0', '0')
    spread = run(*args, '8000', '0')
    check(any(a['p50_ms'] != b['p50_ms'] for a,b in zip(base, spread)), 'no jitter')
else:
    raise ValueError(case)
