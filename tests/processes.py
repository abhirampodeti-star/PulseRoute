"""Process-level checks and one-command loopback demonstration."""
import socket
import subprocess as sp
import sys
import time
from pathlib import Path

build = Path(sys.argv[1]).resolve()
case = sys.argv[2]
sender, receiver = build / 'sender', build / 'receiver'


def require(condition, detail):
    if not condition:
        raise RuntimeError(detail)


def main():
    if case == 'arguments':
        for cmd in [[sender, '0'], [sender, '9000', '0'], [receiver, '65536'],
                    [receiver, '0', '-1'], [receiver, '9000junk']]:
            require(sp.run(cmd, timeout=2).returncode == 1, cmd)
        return
    start = time.monotonic()
    with sp.Popen([receiver, '0', '3', '100' if case == 'idle' else '5000'],
                  stdout=sp.PIPE, stderr=sp.STDOUT, text=True) as rx:
        try:
            ready = rx.stdout.readline().strip()
            require(ready.startswith('READY '), ready)
            print(ready, flush=True)
            port = ready.split()[1]
            if case == 'idle':
                out = rx.communicate(timeout=2)[0]
                require(rx.returncode == 2 and 'TIMEOUT received=0' in out
                        and time.monotonic() - start >= 0.09, out)
                return
            if case == 'busy_port':
                other = sp.run([receiver, port, '1', '100'], capture_output=True,
                               text=True, timeout=2)
                require(other.returncode == 1 and 'bind' in other.stderr, other)
            if case == 'bad_packet':
                with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as sock:
                    for data in (b'bad', b'x' * 1500):
                        sock.sendto(data, ('127.0.0.1', int(port)))
            start = time.monotonic()
            tx = sp.run([sender, port, '100'], capture_output=True, text=True,
                        timeout=4, check=True)
            require(time.monotonic() - start >= 0.19, 'sender skipped pacing')
            print(tx.stdout, end='')
            out = rx.communicate(timeout=6)[0]
            print(out, end='')
            expected = ['4 brake', '3 gps-new', '1 diagnostics']
            require(tx.stdout.splitlines()[-1].startswith("NET samples=2 "), tx.stdout)
            require(tx.stdout.splitlines()[-2].startswith("FLOW cwnd_bytes=4800 inflight_bytes=0 "), tx.stdout)
            require(tx.stdout.splitlines()[:-2] == ['TX ' + s for s in expected] +
                    ['DONE sent=3 replaced=1 expired=0 acked=2 retries=0 exhausted=0'], tx.stdout)
            dropped = 2 if case == 'bad_packet' else 0
            require(rx.returncode == 0 and out.splitlines() ==
                    ['RX ' + s for s in expected] +
                    [f'DONE received=3 malformed={dropped} duplicates=0'], out)
        finally:
            if rx.poll() is None:
                rx.kill()


if __name__ == '__main__':
    main()
