"""Provision connected UDP sockets in a private two-namespace NetEm lab."""
import contextlib
import os
from pathlib import Path
import socket
import subprocess
import uuid


def run(*args):
    subprocess.run(args, check=True)


def check_capabilities():
    effective = next(line.split()[1] for line in Path('/proc/self/status').read_text().splitlines()
                     if line.startswith('CapEff:'))
    if not hasattr(os, 'setns') or not all(int(effective, 16) & (1 << cap) for cap in (12, 21)):
        raise RuntimeError('NetEm requires Python 3.12+, CAP_NET_ADMIN and CAP_SYS_ADMIN')


@contextlib.contextmanager
def enter(name):
    with open('/proc/self/ns/net', 'rb') as origin, open('/run/netns/' + name, 'rb') as ns:
        os.setns(ns.fileno(), os.CLONE_NEWNET)
        try:
            yield
        finally:
            os.setns(origin.fileno(), os.CLONE_NEWNET)


@contextlib.contextmanager
def endpoints(profile=None):
    with contextlib.ExitStack() as cleanup:
        hosts = ['127.0.0.1', '127.0.0.1']
        if profile:
            check_capabilities()
            kbps, delay, jitter, loss = profile
            prefix = 'pulse-' + uuid.uuid4().hex[:12]
            names = [prefix + suffix for suffix in ('-a', '-b')]
            hosts = ['192.0.2.1', '192.0.2.2']
            for name in names:
                run('ip', 'netns', 'add', name)
                cleanup.callback(run, 'ip', 'netns', 'del', name)
            run('ip', '-n', names[0], 'link', 'add', 'pr0', 'type', 'veth',
                'peer', 'name', 'pr1', 'netns', names[1])

        sockets = []
        for i, host in enumerate(hosts):
            with enter(names[i]) if profile else contextlib.nullcontext():
                if profile:
                    dev = f'pr{i}'
                    run('ip', 'addr', 'add', host + '/30', 'dev', dev)
                    run('ip', 'link', 'set', dev, 'up')
                    args = ['tc', 'qdisc', 'add', 'dev', dev, 'root', 'netem']
                    if delay:
                        args += ['delay', f'{delay}us']
                        if jitter:
                            args.append(f'{jitter}us')
                    if loss:
                        args += ['loss', f'{loss/10000:.4f}%']
                    run(*args, 'rate', f'{kbps}kbit')
                sock = cleanup.enter_context(socket.socket(socket.AF_INET, socket.SOCK_DGRAM))
                sock.bind((host, 0))
                sockets.append(sock)
        for i, sock in enumerate(sockets):
            sock.connect(sockets[1-i].getsockname())
        yield tuple(sock.fileno() for sock in sockets)
