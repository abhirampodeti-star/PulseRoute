"""Run paired PulseRoute trials. All selected policies share the workload seed."""
import argparse
import contextlib
import csv
from pathlib import Path
import statistics
import subprocess
import sys

from lab import endpoints, check_capabilities

# kbps, one-way microseconds, uniform jitter half-width (us), loss in ppm
PROFILES = {
    'ideal': [(100000, 2000, 0, 0)],
    'moderate': [(10000, 30000, 0, 10000)],
    'poor': [(2000, 100000, 0, 50000)],
    'severe': [(5000, 50000, 0, 150000)],
    'satellite': [(20000, 300000, 0, 20000)],
    'dynamic': [(100000, 2000, 500, 0), (2000, 100000, 20000, 50000),
                (10000, 30000, 5000, 10000)],
}
POLICIES = ['fifo', 'priority', 'edf', 'adaptive']
ALL_POLICIES = [*POLICIES, "wfq"]
HOST = ['cpu_pct', 'cpu_ms', 'peak_rss_kib', 'dispatch_ns']
SUMMARY = ['dsr', 'udr', 'useful_goodput_bps', 'retry_ratio', 'avg_ms', 'p50_ms',
           'p95_ms', 'p99_ms', 'jain_dsr', 'queue_expiry_ratio']


def write(path, rows):
    with path.open('w', newline='') as out:
        writer = csv.DictWriter(out, fieldnames=list(rows[0]), lineterminator='\n')
        writer.writeheader()
        writer.writerows(rows)


def trial(args, profile, seed, index):
    sim = args.mode == 'sim'
    context = contextlib.nullcontext(()) if sim else endpoints(
        profile[0] if args.mode == 'netem' else None)
    with context as fds:
        params = [n for phase in profile for n in phase] if sim else ['udp', *fds]
        command = [args.binary, index, seed, args.duration_ms, *params]
        result = subprocess.run(list(map(str, command)), pass_fds=fds, text=True,
                                stdout=subprocess.PIPE, check=True,
                                timeout=args.duration_ms / 1000 + 30)
    return dict(line.split('=', 1) for line in result.stdout.splitlines())


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--binary', type=Path, default=Path('build/pulse_bench'))
    parser.add_argument('--out', type=Path, default=Path('build/results'))
    parser.add_argument('--mode', choices=['sim', 'loopback', 'netem'], default='sim')
    parser.add_argument('--policies', choices=ALL_POLICIES, nargs='+', default=POLICIES,
                        help='Select schedulers. The default reproduces the original four policies.')
    parser.add_argument('--seeds', nargs='+', type=int, default=[11, 23, 37, 53, 71])
    parser.add_argument('--duration-ms', type=int, default=5000)
    settings = parser.add_mutually_exclusive_group()
    settings.add_argument('--scenarios', nargs='+', choices=PROFILES)
    settings.add_argument('--custom', nargs=4, type=int, metavar=('KBPS', 'DELAY_US', 'JITTER_US', 'LOSS_PPM'))
    args = parser.parse_args()
    if not 100 <= args.duration_ms <= 60000:
        parser.error('duration must be 100 to 60000 ms')
    if len(set(args.seeds)) != len(args.seeds) or not all(0 <= v < 2**31 for v in args.seeds):
        parser.error('seeds must be unique nonnegative 31-bit integers')
    scenarios = {s: PROFILES[s] for s in (args.scenarios or PROFILES)}
    if args.custom:
        rate, delay, jitter, loss = args.custom
        if not (1 <= rate <= 1000000 and 0 <= jitter <= delay <= 10000000 and 0 <= loss <= 1000000):
            parser.error('invalid rate, delay, jitter or loss')
        scenarios = {'custom': [args.custom]}
    if args.mode == 'loopback':
        if args.custom or args.scenarios:
            parser.error('loopback has no impairment settings')
        scenarios = {'loopback': []}
    if args.mode == 'netem':
        if args.scenarios and 'dynamic' in args.scenarios:
            parser.error('dynamic is simulation only')
        scenarios.pop('dynamic', None)
        check_capabilities()

    if len(set(args.policies)) != len(args.policies):
        parser.error('each policy may be selected only once')
    runs, profiles, summary = [], [], []
    for scenario, phases in scenarios.items():
        groups = {p: [] for p in args.policies}
        for seed in args.seeds:
            for policy in args.policies:
                index = ALL_POLICIES.index(policy)
                row = trial(args, phases, seed, index)
                key = dict(mode=args.mode, scenario=scenario, policy=policy, seed=seed,
                           duration_ms=args.duration_ms, drain_ms=1000,
                           phases='|'.join(':'.join(map(str, p)) for p in phases))
                profiles.append({**key, **{k: row.pop(k) for k in HOST}})
                runs.append({**key, **row})
                groups[policy].append(row)
        for policy, group in groups.items():
            entry = dict(mode=args.mode, scenario=scenario, policy=policy, trials=len(group))
            for name in SUMMARY:
                values = [float(r[name]) for r in group if r[name]]
                entry['mean_' + name] = f'{statistics.mean(values):.6f}' if values else ''
            entry['sd_udr'] = f"{statistics.pstdev(float(r['udr']) for r in group):.6f}"
            summary.append(entry)
        print(f'{scenario} complete', flush=True)
    args.out.mkdir(parents=True, exist_ok=True)
    write(args.out / 'runs.csv', runs)
    write(args.out / 'profile.csv', profiles)
    write(args.out / 'summary.csv', summary)


if __name__ == '__main__':
    try:
        main()
    except (RuntimeError, OSError, subprocess.SubprocessError) as exc:
        sys.exit(str(exc))
