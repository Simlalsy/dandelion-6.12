import argparse
from pathlib import Path
import socket
import struct
import time


def recv_exact(s, n):
    out = bytearray()
    while len(out) < n:
        part = s.recv(n - len(out))
        if not part:
            raise EOFError(f'closed after {len(out)}/{n}: {bytes(out)!r}')
        out += part
    return bytes(out)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--commands', required=True)
    ap.add_argument('--port', type=int, default=5901)
    ap.add_argument('--connect-timeout', type=float, default=45)
    args = ap.parse_args()
    cmd_path = Path(args.commands)
    s = socket.create_connection(('127.0.0.1', args.port), timeout=8)
    s.settimeout(args.connect_timeout)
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
    if 1 not in methods:
        raise RuntimeError('None auth unavailable')
    s.sendall(b'\x01')
    result = struct.unpack('!I', recv_exact(s, 4))[0]
    if result != 0:
        raise RuntimeError(f'None security failed {result}')
    s.sendall(b'\x01')
    init = recv_exact(s, 24)
    width, height = struct.unpack('!HH', init[:4])
    name = recv_exact(s, struct.unpack('!I', init[20:24])[0])
    print(f'SESSION_READY {width}x{height} {name!r}', flush=True)
    s.settimeout(0.05)
    seen = None
    while True:
        try:
            data = s.recv(4096)
            if not data:
                print('SERVER_EOF', flush=True)
                return
            print('SERVER_DATA', len(data), data[:40].hex(), flush=True)
        except TimeoutError:
            pass
        try:
            st = cmd_path.stat()
            key = (st.st_mtime_ns, st.st_size)
            if key != seen:
                seen = key
                lines = cmd_path.read_text(encoding='utf-8').splitlines()
                for line in lines:
                    words = line.split()
                    if not words or words[0].startswith('#'):
                        continue
                    if words[0] == 'key':
                        keysym = int(words[1], 16)
                        s.sendall(struct.pack('!BBHI', 4, 1, 0, keysym))
                        time.sleep(0.1)
                        s.sendall(struct.pack('!BBHI', 4, 0, 0, keysym))
                        print(f'KEY_SENT 0x{keysym:x}', flush=True)
                    elif words[0] == 'move':
                        x, y = int(words[1]), int(words[2])
                        s.sendall(struct.pack('!BBHH', 5, 0, x, y))
                        print(f'POINTER_MOVE {x},{y}', flush=True)
                    elif words[0] == 'tap':
                        x, y = int(words[1]), int(words[2])
                        s.sendall(struct.pack('!BBHH', 5, 1, x, y))
                        time.sleep(0.12)
                        s.sendall(struct.pack('!BBHH', 5, 0, x, y))
                        print(f'TAP_SENT {x},{y}', flush=True)
                    elif words[0] == 'down':
                        x, y = int(words[1]), int(words[2])
                        s.sendall(struct.pack('!BBHH', 5, 1, x, y))
                        print(f'POINTER_DOWN {x},{y}', flush=True)
                    elif words[0] == 'up':
                        x, y = int(words[1]), int(words[2])
                        s.sendall(struct.pack('!BBHH', 5, 0, x, y))
                        print(f'POINTER_UP {x},{y}', flush=True)
                    elif words[0] == 'quit':
                        print('QUIT', flush=True)
                        return
                    else:
                        print('UNKNOWN_COMMAND', line, flush=True)
        except FileNotFoundError:
            pass
        except (BrokenPipeError, ConnectionResetError, ConnectionAbortedError, OSError) as e:
            print('SESSION_ERROR', repr(e), flush=True)
            return
        time.sleep(0.05)


if __name__ == '__main__':
    main()
