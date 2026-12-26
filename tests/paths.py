"""Reproducibility, failure recovery and actual two-socket-pair tests."""
from pathlib import Path
import csv
import socket
import subprocess
import sys
import tempfile
import selectors
import time

binary, case = sys.argv[1:]
runner = Path(__file__).resolve().parents[1] / 'benchmarks' / 'paths.py'


def check(ok, details):
    if not ok:
        raise AssertionError(details)


def matrix():
    with tempfile.TemporaryDirectory() as tmp:
        subprocess.run([sys.executable, runner, '--binary', binary, '--out', tmp,
                        '--seeds', '11'], timeout=25, check=True)
        with open(Path(tmp) / 'path_runs.csv') as f:
            return list(csv.DictReader(f))


def live():
    # Independent UDP forwarders can interrupt path A without touching path B.
    from contextlib import ExitStack
    with ExitStack() as stack:
        poll = stack.enter_context(selectors.DefaultSelector())
        command = [binary, '3', '11', '3000', '1']
        fds = []
        for path in range(2):
            pair = []
            for side in range(2):
                app = stack.enter_context(socket.socket(socket.AF_INET, socket.SOCK_DGRAM))
                relay = stack.enter_context(socket.socket(socket.AF_INET, socket.SOCK_DGRAM))
                for sock in (app, relay):
                    sock.bind(('127.0.0.1', 0))
                app.connect(relay.getsockname())
                relay.connect(app.getsockname())
                pair.append(relay)
                fds.append(app.fileno())
            command.extend(['0', *map(str, fds[-2:])])
            for side, sock in enumerate(pair):
                poll.register(sock, selectors.EVENT_READ, (path, pair[1-side]))
        with subprocess.Popen(command, pass_fds=fds, stdout=subprocess.PIPE,
                              text=True) as child:
            try:
                start = time.monotonic()
                forwarded = []
                injected = False
                while child.poll() is None:
                    elapsed = time.monotonic() - start
                    check(elapsed < 10, 'stalled')
                    for key, _ in poll.select(.01):
                        path, peer = key.data
                        data = key.fileobj.recv(1500)
                        if path == 0 and .6 < time.monotonic() - start < 1.9:
                            continue
                        peer.send(data)
                        # Replication is conditional on the 20 ms deadline. A
                        # busy host may correctly skip every optional copy.
                        packet_id = int.from_bytes(data[6:10], "big")
                        if data[5] == 2 and packet_id < (1 << 31):
                            forwarded.append(packet_id)
                            if not injected:
                                peer.send(data)
                                forwarded.append(packet_id)
                                injected = True
                out = child.communicate()[0]
                print(out)
                check(child.returncode == 0, out)
                row = dict(s.split('=', 1) for s in out.splitlines())
                check(int(row['a_failures']) >= 1 and int(row['a_recoveries']) >= 1, row)
                check(int(row['b_transmissions']) > 0 and int(row['a_transmissions']) > 0, row)
                check(injected, 'no application packet available for duplicate test')
                check(int(row['delivered']) == len(set(forwarded)), row)
                check(int(row['duplicates']) == len(forwarded) - len(set(forwarded)), row)
                check(0 < int(row['confirmed']) <= int(row['delivered']) <= 30, row)
            finally:
                if child.poll() is None:
                    child.kill()
                    child.wait()


if case == 'live':
    live()
elif case == 'matrix':
    rows = matrix()
    check(len(rows) == 16 and rows == matrix(), 'replay mismatch')
    for row in rows:
        a = int(row['a_transmissions'])
        b = int(row['b_transmissions'])
        check(int(row['on_time']) <= int(row['delivered']) <= int(row['generated']), row)
        check(int(row['replica_bytes']) == 140 * int(row['replicas']), row)
        if row['routing'] == 'a_only':
            check(a and not b and not int(row['b_probes']), row)
        elif row['routing'] == 'b_only':
            check(b and not a and not int(row['a_probes']), row)
        else:
            check(a and b, row)
            if row['scenario'] == 'outage':
                check(row['a_failures'] == row['a_recoveries'] == '1', row)
            if row['scenario'] == 'long_rtt':
                check(float(row['a_srtt_ms']) >= 600, row)
        if row['routing'] != 'redundant':
            check(not int(row['replicas']), row)
        elif row['scenario'] == 'alerts':
            check(int(row['replicas']) > 0 and int(row['duplicates']) > 0, row)
else:
    raise ValueError(case)
