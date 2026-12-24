import argparse
import socket
import struct
import time


def recv_exact(s, n):
    out = bytearray()
    while len(out) < n:
        part = s.recv(n - len(out))
        if not part:
            raise EOFError(f'closed after {len(out)}/{n} bytes: {bytes(out)!r}')
        out += part
    return bytes(out)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--host', default='127.0.0.1')
    ap.add_argument('--port', type=int, default=5901)
    ap.add_argument('--key', action='append', default=[], help='X11 keysym in hex, e.g. ff50 for HOME')
    ap.add_argument('--tap', nargs=2, type=int, action='append', default=[])
    ap.add_argument('--request', action='store_true')
    ap.add_argument('--wait', type=float, default=0.5)
    args = ap.parse_args()
    with socket.create_connection((args.host, args.port), timeout=8) as s:
        s.settimeout(8)
        version = recv_exact(s, 12)
        print('greeting', version, flush=True)
        if not version.startswith(b'RFB 003.'):
            raise RuntimeError(f'unexpected greeting {version!r}')
        s.sendall(b'RFB 003.008\n')
        n = recv_exact(s, 1)[0]
        if n == 0:
            ln = struct.unpack('!I', recv_exact(s, 4))[0]
            raise RuntimeError(f'security refusal: {recv_exact(s, ln)!r}')
        methods = recv_exact(s, n)
        print('security_types', methods.hex(), flush=True)
        if 1 not in methods:
            raise RuntimeError('server does not offer None auth')
        s.sendall(b'\x01')
        result = struct.unpack('!I', recv_exact(s, 4))[0]
        if result != 0:
            raise RuntimeError(f'None security failed: {result}')
        print('security_result', result, flush=True)
        s.sendall(b'\x01')
        init = recv_exact(s, 24)
        width, height = struct.unpack('!HH', init[:4])
        name = recv_exact(s, struct.unpack('!I', init[20:24])[0])
        print(f'server_init desktop={width}x{height} name={name!r}', flush=True)
        for spec in args.key:
            key = int(spec, 16)
            s.sendall(struct.pack('!BBHI', 4, 1, 0, key))
            time.sleep(0.08)
            s.sendall(struct.pack('!BBHI', 4, 0, 0, key))
            print(f'key_sent keysym=0x{key:x}', flush=True)
            time.sleep(0.25)
        for x, y in args.tap:
            s.sendall(struct.pack('!BBHH', 5, 1, x, y))
            time.sleep(0.08)
            s.sendall(struct.pack('!BBHH', 5, 0, x, y))
            print(f'tap_sent x={x} y={y}', flush=True)
            time.sleep(0.25)
        if args.request:
            s.sendall(struct.pack('!BBHHHH', 3, 0, 0, 0, width, height))
            hdr = recv_exact(s, 4)
            print('update_header', hdr.hex(), flush=True)
        if args.wait:
            time.sleep(args.wait)
    print('client_done', flush=True)


if __name__ == '__main__':
    main()
