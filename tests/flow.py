"""Hold the first flight of ACKs, then drain more than one producer queue."""
import socket
import struct
import subprocess
import sys
from pathlib import Path


def check(ok, detail):
    if not ok:
        raise RuntimeError(detail)


header = struct.Struct('!4sBBIH')
with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as peer:
    peer.bind(('127.0.0.1', 0))
    peer.settimeout(3)
    sender = Path(sys.argv[1]).resolve() / 'sender'
    cmd = [sender, str(peer.getsockname()[1]), '1', '2', '2000', '24']
    with subprocess.Popen(cmd, text=True, stdout=subprocess.PIPE) as tx:
        try:
            held = []
            for expected in range(1, 25):
                frame, source = peer.recvfrom(1500)
                check(len(frame) == 1200, len(frame))
                check(header.unpack_from(frame) == (b'PRTE', 1, 2, expected, 1188),
                      frame[:12])
                held.append((header.pack(b'PRTE', 1, 1, expected, 0), source))
                if expected < 4:
                    continue
                if expected == 4:
                    peer.settimeout(.10)
                    try:
                        peer.recvfrom(1500)
                    except socket.timeout:
                        pass
                    else:
                        raise RuntimeError('sender exceeded its initial window')
                    peer.settimeout(3)
                for ack, dest in held:
                    peer.sendto(ack, dest)
                held.clear()
            out = tx.communicate(timeout=4)[0]
            print(out)
            check(tx.returncode == 0 and 'acked=24 retries=0' in out, out)
            line = next(s for s in out.splitlines() if s.startswith('FLOW '))
            flow = dict(token.split('=') for token in line.split()[1:])
            check(int(flow['peak_bytes']) >= 4800 and int(flow['stalls']) >= 1, flow)
            check(int(flow['cwnd_bytes']) == 9600 and flow['inflight_bytes'] == '0', flow)
            check(int(flow['delivery_bps']) > 0 and flow['reductions'] == '0', flow)
        finally:
            if tx.poll() is None:
                tx.kill()
