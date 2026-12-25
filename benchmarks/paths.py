"""Single-path controls and dual-path trials using the same offered workload."""
import argparse
from contextlib import ExitStack
from pathlib import Path
import statistics
import subprocess
import sys

from lab import endpoints, check_capabilities
from run import write

# Rate (kbps), one-way delay (us), jitter half-width (us), loss (ppm).
FAST = (5000, 10000, 0, 50000)
WIDE = (50000, 40000, 0, 5000)
LOCAL = (5000, 5000, 500, 0)
BACKUP = (10000, 8000, 1000, 0)
OFFLINE = (5000, 5000, 0, 1000000)
SCENARIOS = {
    'asymmetric': ([FAST], [WIDE]),
    'outage': ([LOCAL, OFFLINE, LOCAL], [BACKUP]),
    'alerts': ([(5000, 5000, 500, 150000)], [(10000, 8000, 1000, 100000)]),
    'long_rtt': ([(20000, 300000, 0, 20000)], [WIDE]),
}
MODES = ['a_only', 'b_only', 'adaptive', 'redundant']


def trial(args, pair, mode, seed, alerts):
    with ExitStack() as stack:
        command = [args.binary, mode, seed, args.duration_ms, int(alerts)]
        sockets = []
        for phases in pair:
            if args.mode == 'sim':
                command.extend([len(phases), *(n for p in phases for n in p)])
            else:
                profile = phases[0] if args.mode == 'netem' else None
                fds = stack.enter_context(endpoints(profile))
                command.extend([0, *fds])
                sockets.extend(fds)
        result = subprocess.run([str(v) for v in command], pass_fds=sockets,
                                stdout=subprocess.PIPE, text=True, check=True,
                                timeout=args.duration_ms / 1000 + 15)
        return dict(line.split('=', 1) for line in result.stdout.splitlines())


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--binary', type=Path, default=Path('build/pulse_paths'))
    parser.add_argument('--out', type=Path, default=Path('build/paths'))
    parser.add_argument('--mode', choices=['sim', 'loopback', 'netem'], default='sim')
    parser.add_argument('--scenarios', nargs='+', choices=SCENARIOS)
    parser.add_argument('--seeds', nargs='+', type=int, default=[11, 23, 37, 53, 71])
    parser.add_argument('--duration-ms', type=int, default=5000)
    args = parser.parse_args()
    if not 100 <= args.duration_ms <= 60000:
        parser.error('duration must be 100 to 60000 ms')
    if len(set(args.seeds)) != len(args.seeds) or not all(0 <= v < 2**31 for v in args.seeds):
        parser.error('seeds must be unique nonnegative 31-bit integers')
    cases = {s: SCENARIOS[s] for s in (args.scenarios or SCENARIOS)}
    if args.mode == 'loopback':
        if args.scenarios:
            parser.error('loopback uses unshaped UDP sockets')
        cases = {'loopback': ([], [])}
    if args.mode == 'netem':
        if args.scenarios and 'outage' in args.scenarios:
            parser.error('scheduled outage requires simulation')
        cases.pop('outage', None)
        check_capabilities()
    runs, summary = [], []
    for case, pair in cases.items():
        for mode, policy in enumerate(MODES):
            key = dict(mode=args.mode, scenario=case, routing=policy,
                       duration_ms=args.duration_ms, drain_ms=1000)
            group = []
            for seed in args.seeds:
                row = trial(args, pair, mode, seed, case == 'alerts')
                runs.append({**key, 'seed': seed, **row})
                group.append(row)
            entry = {**key, 'trials': len(group)}
            for column in ['dsr', 'udr', 'brake_dsr', 'useful_goodput_bps',
                           'forward_bytes', 'replicas', 'duplicates', 'rerouted',
                           'a_failures', 'a_recoveries']:
                avg = statistics.mean(float(r[column]) for r in group)
                entry['mean_' + column] = f'{avg:.6f}'
            print(case, policy, 'UDR', entry['mean_udr'], 'brake DSR', entry['mean_brake_dsr'])
            summary.append(entry)
    args.out.mkdir(parents=True, exist_ok=True)
    write(args.out / 'path_runs.csv', runs)
    write(args.out / 'path_summary.csv', summary)


if __name__ == '__main__':
    try:
        main()
    except (RuntimeError, OSError, subprocess.SubprocessError) as exc:
        sys.exit(str(exc))
