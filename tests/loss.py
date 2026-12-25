"""Deterministic UDP relay. Drop a specific frame, independent of timing."""
from collections import Counter
from pathlib import Path
import socket
import subprocess as sp
import sys
import time

build = Path(sys.argv[1]).resolve()
mode = sys.argv[2]
target = {'loss_data': (2, 4), 'loss_ack': (1, 1),
          'loss_gps': (0, 3), 'retry_limit': (1, 4)}[mode]


def require(condition, message):
    if not condition:
        raise RuntimeError(message)


with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as relay, \
        socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as unrelated:
    relay.bind(('127.0.0.1', 0))
    relay.settimeout(.03)
    seen = Counter()
    rx = sp.Popen([build / 'receiver', '0', '2' if mode == 'loss_gps' else '3',
                   '4000', '1000'], stdout=sp.PIPE, text=True)
    tx = None
    try:
        dest = ('127.0.0.1', int(rx.stdout.readline().split()[1]))
        tx = sp.Popen([build / 'sender', str(relay.getsockname()[1]), '30', '2', '200'],
                      stdout=sp.PIPE, text=True)
        deadline = time.monotonic() + 5
        while tx.poll() is None and time.monotonic() < deadline:
            try:
                data, source = relay.recvfrom(1500)
            except socket.timeout:
                continue
            if source != dest:
                sender = source
            key = data[5], int.from_bytes(data[6:10], 'big')
            seen[key] += 1
            if key == target and (mode == 'retry_limit' or seen[key] == 1):
                if mode == 'retry_limit':
                    # Correct ID from a different port must not clear the window.
                    unrelated.sendto(data, sender)
                continue
            relay.sendto(data, sender if source == dest else dest)
        sent = tx.communicate(timeout=1)[0]
        received = rx.communicate(timeout=5)[0]
        print(sent, received, seen)
        failed = int(mode == 'retry_limit')
        retries = {'loss_data': 1, 'loss_ack': 1, 'loss_gps': 0, 'retry_limit': 2}[mode]
        require(tx.returncode == 2 * failed and rx.returncode == 0, 'exit status')
        require(f'acked={2-failed} retries={retries} exhausted={failed}' in sent, sent)
        stats = dict(pair.split('=') for pair in sent.splitlines()[-1].split()[1:])
        require(int(stats['samples']) == (1 if retries else 2), stats)
        timeouts = retries + failed
        require(int(stats['timeouts']) == timeouts, stats)
        flow = dict(pair.split('=') for pair in sent.splitlines()[-2].split()[1:])
        require(flow['inflight_bytes'] == '0', flow)
        require(int(flow['cwnd_bytes']) == max(1200, 4800 >> timeouts), flow)
        require(int(flow['reductions']) == timeouts, flow)
        expected = timeouts / (timeouts + 2 - failed)
        require(abs(float(stats['timeout_ratio']) - expected) < .001, stats)
        require(seen[target] == 1 + retries and seen[0, 3] == 1, seen)
        require(f'duplicates={retries if target[0] == 1 else 0}' in received, received)
        require(received.count('RX 4 brake') == received.count('RX 1 diagnostics') == 1,
                'reliable message missing or duplicated')
        require(received.count('RX 3 gps-new') == int(mode != 'loss_gps'), received)
    finally:
        for process in (rx, tx):
            if process and process.poll() is None:
                process.kill()
                process.wait()
