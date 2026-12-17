"""Exercise real daemons on local ephemeral ports with a test-only repository."""
import argparse
import contextlib
import json
import os
from pathlib import Path
import shutil
import socket
import struct
import subprocess
import tempfile
import time

HEADER = struct.Struct('<BBIIB')

def frame(message, body=b''):
    return HEADER.pack(123, message, HEADER.size + len(body), 0, 0) + body

def free_port(kind):
    with contextlib.closing(socket.socket(socket.AF_INET, kind)) as sock:
        sock.bind(('127.0.0.1', 0))
        return sock.getsockname()[1]

def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ('channel', 'bridge-fixture', 'probe', 'table'):
        parser.add_argument('--' + name, required=True, type=Path)
    parser.add_argument('--stun', type=Path)
    parser.add_argument('--loader')
    parser.add_argument('--library-path')
    parser.add_argument('--report', type=Path, required=True)
    args = parser.parse_args()
    launcher = [args.loader, '--library-path', args.library_path] if args.loader else []
    checks = []
    def run(program, words, cwd, timeout=25):
        result = subprocess.run(launcher + [str(program)] + words, cwd=str(cwd),
                                stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                                universal_newlines=True, timeout=timeout)
        return result
    def require(ok, message):
        if not ok:
            raise RuntimeError(message)
        checks.append(message)
    with tempfile.TemporaryDirectory(prefix='dnf-native-smoke-') as tmp:
        root = Path(tmp)
        bridge = root / 'bridge'; channel = root / 'channel'
        for folder in (bridge, channel):
            (folder / 'cfg').mkdir(parents=True)
            (folder / 'pid').mkdir()
            (folder / 'log').mkdir()
        (channel / 'channel_info').mkdir()
        table = args.table.read_bytes()
        (bridge / 'cfg/channel_info.etc').write_bytes(table)
        (channel / 'channel_info/channel_info.etc').write_bytes(table)
        (channel / 'channel_info/version').write_text('59\n')
        bt, bu = free_port(socket.SOCK_STREAM), free_port(socket.SOCK_DGRAM)
        ct, cu = free_port(socket.SOCK_STREAM), free_port(socket.SOCK_DGRAM)
        (bridge / 'cfg/smoke_bridge.cfg').write_text(
            '[server]\nmax_client=20\nthis_ip=127.0.0.1\nthis_tcp_port={}\nthis_udp_port={}\n'
            '[db]\ndb_ip=127.0.0.1\ndb_port=1\ndb_name=fixture\ndb_id=fixture\ndb_pwd=fixture\n'.format(bt, bu))
        (channel / 'cfg/smoke_channel.cfg').write_text(
            '[server]\nid=1\nmax_client=20\nthis_ip=127.0.0.1\nthis_tcp_port={}\nthis_udp_port={}\n'
            'bridge_ip=127.0.0.1\nbridge_port={}\n'.format(ct, cu, bt))
        processes = []
        detached = []
        try:
            out = (root / 'bridge-output.log').open('w')
            bp = subprocess.Popen(launcher + [str(args.bridge_fixture), 'smoke_bridge', 'run'],
                                  cwd=str(bridge), stdout=out, stderr=subprocess.STDOUT)
            processes.append((bp, out))
            if os.name == 'nt':
                result = run(args.channel, ['smoke_channel', 'start'], channel)
                require(result.returncode == 0, 'Windows detached Channel start with readiness handshake (exit={}, output={})'.format(result.returncode, result.stdout.strip()))
                detached.append((args.channel, ['smoke_channel', 'stop'], channel))
                require(run(args.channel, ['smoke_channel', 'start'], channel).returncode != 0,
                        'Windows duplicate instance rejected')
                shutil.copy2(str(channel/'cfg/smoke_channel.cfg'), str(channel/'cfg/collision.cfg'))
                require(run(args.channel, ['collision', 'start'], channel).returncode != 0,
                        'Windows occupied TCP port cannot be taken by another instance')
                (channel/'pid/foreign.pid').write_text(str(os.getpid()))
                require(run(args.channel, ['foreign', 'stop'], channel).returncode != 0,
                        'Windows stop rejects PID belonging to a different executable')
            else:
                out = (root / 'channel-output.log').open('w')
                cp = subprocess.Popen(launcher + [str(args.channel), 'smoke_channel', 'run'],
                                      cwd=str(channel), stdout=out, stderr=subprocess.STDOUT)
                processes.append((cp, out))
            # Keep the game status alive until the full wire probe has consumed
            # Bridge's periodic TCP forwarding. No real database is involved.
            update = frame(2, struct.pack('<iiiii16si', 3186, 1, 11, 1000, 3, b'127.0.0.1', ct))
            deadline = time.time() + 12
            with contextlib.closing(socket.socket(socket.AF_INET, socket.SOCK_DGRAM)) as sender:
                while time.time() < deadline:
                    sender.sendto(update, ('127.0.0.1', bu))
                    if (channel / 'channel_info/version').read_text().strip() == '60':
                        break
                    time.sleep(0.1)
                require((channel / 'channel_info/version').read_text().strip() == '60',
                        'Bridge to Channel script-version update writes real cache files')
                time.sleep(0.2)
                result = run(args.probe, [str(ct)], channel, timeout=12)
                require(result.returncode == 0, 'Actual TCP fragmentation, AES/zlib and Bridge UDP forwarding: ' + result.stdout.strip())
            require((channel / 'channel_info/channel_info.etc').read_bytes() == table,
                    'Published channel script preserves original bytes')
            if os.name == 'nt':
                require(run(args.channel, ['smoke_channel', 'stop'], channel).returncode == 0,
                        'Windows Channel stop exits cleanly')
                detached.pop()
                require(not (channel / 'pid/smoke_channel.pid').exists(), 'Windows PID file removed on exit')
                require(run(args.channel, ['smoke_channel', 'start'], channel).returncode == 0,
                        'Windows Channel restarts after stop')
                detached.append((args.channel, ['smoke_channel', 'stop'], channel))
            if args.stun:
                stun = root / 'stun'; stun.mkdir()
                require(run(args.stun, ['smoke_stun', 'start'], stun).returncode == 0, 'Windows STUN detached start')
                detached.append((args.stun, ['smoke_stun', 'stop'], stun))
                require(run(args.stun, ['collision', 'start'], stun).returncode != 0,
                        'STUN occupied UDP port returns startup failure')
                with contextlib.closing(socket.socket(socket.AF_INET, socket.SOCK_DGRAM)) as client:
                    client.bind(('127.0.0.1', 0)); client.settimeout(2)
                    # Exactly eight bytes previously wrote a terminator beyond
                    # the old receive buffer; the binary reply is seven bytes.
                    client.sendto(b'\x01' + b'\0' * 7, ('127.0.0.1', 2311))
                    payload, peer = client.recvfrom(2048)
                    require(payload == struct.pack('<BIH', 2, 0x7f000001, client.getsockname()[1]), 'STUN exact-capacity datagram and seven-byte binding reply')
                    client.sendto(b'x' * 1500, ('127.0.0.1', 2313))
                    payload, peer = client.recvfrom(2048)
                    require(payload == struct.pack('<H', 1500), 'STUN 1500-byte MTU echo')
                require(run(args.stun, ['smoke_stun', 'stop'], stun).returncode == 0, 'Windows STUN graceful stop')
                detached.pop()
        except BaseException:
            failure = args.report.parent / (args.report.stem + '-failure-' + str(int(time.time())))
            failure.mkdir(parents=True, exist_ok=True)
            for path in root.rglob('*.log'):
                target = failure / path.relative_to(root)
                target.parent.mkdir(parents=True, exist_ok=True)
                shutil.copy2(str(path), str(target))
            print('Failure logs:', str(failure))
            raise
        finally:
            for program, words, cwd in reversed(detached):
                run(program, words, cwd)
            for process, output in reversed(processes):
                process.terminate()
                try:
                    process.wait(timeout=10)
                except subprocess.TimeoutExpired:
                    process.kill(); process.wait()
                output.close()
        args.report.parent.mkdir(parents=True, exist_ok=True)
        args.report.write_text(json.dumps({'passed': True, 'checks': checks,
                                          'production_database_used': False}, indent=2))
        print(json.dumps({'passed': True, 'checks': len(checks), 'report': str(args.report)}))
    return 0

if __name__ == '__main__':
    raise SystemExit(main())
