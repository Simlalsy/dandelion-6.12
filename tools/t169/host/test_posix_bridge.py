#!/usr/bin/env python3
"""Offline POSIX-pty smoke test for the actual host helper (not a Windows COM or phone test)."""
import os
import pty
import re
import socket
import subprocess
import sys
import threading
import time


def recv_exact(sock, count):
    out = bytearray()
    while len(out) < count:
        piece = sock.recv(min(65536, count - len(out)))
        if not piece:
            raise EOFError(f"socket ended at {len(out)}/{count}")
        out += piece
    return bytes(out)


def read_exact(fd, count):
    out = bytearray()
    while len(out) < count:
        piece = os.read(fd, count - len(out))
        if not piece:
            raise EOFError(f"pty ended at {len(out)}/{count}")
        out += piece
    return bytes(out)


def main():
    helper = os.path.join(os.path.dirname(os.path.abspath(__file__)), "t168_vnc_host.py")
    master, slave = pty.openpty()
    probe = socket.socket()
    probe.bind(("127.0.0.1", 0))
    port = probe.getsockname()[1]
    probe.close()
    proc = subprocess.Popen([sys.executable, helper, "--port", os.ttyname(slave), "--listen", f"127.0.0.1:{port}", "--once"], stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
    os.close(slave)
    try:
        banner = ""
        for _ in range(4):
            banner = proc.stdout.readline().strip()
            if banner.startswith("T168_HOST_LISTEN "):
                break
        print(banner)
        assert f":{port} " in banner, banner
        greeting = b"RFB 003.008\n"
        # The helper opens COM and sends wake only when a viewer connects.
        viewer = socket.create_connection(("127.0.0.1", port), timeout=5)
        wake = b""
        deadline = time.monotonic() + 3
        while len(wake) < len(b"T168VNC1\n"):
            try:
                wake += os.read(master, 64)
            except OSError as exc:
                # Linux pty masters return EIO while no slave handle is open yet.
                if exc.errno != 5 or time.monotonic() > deadline:
                    raise
                time.sleep(0.005)
        assert wake == b"T168VNC1\n", wake
        os.write(master, greeting)
        assert recv_exact(viewer, len(greeting)) == greeting
        # Python's deterministic byte pattern includes NUL, CR/LF, high bytes and RFB-like text.
        request = bytes(range(256)) * 2048 + b"RFB-in-request\x00\n"
        reply = bytes(reversed(range(256))) * 2048 + b"RFB-out-reply\x00\n"
        results = []
        errors = []

        def emit():
            try:
                viewer.sendall(request)
                viewer.shutdown(socket.SHUT_WR)
                results.append(("request", len(request)))
            except Exception as exc:
                errors.append(exc)

        def guest_rx():
            try:
                got = read_exact(master, len(request))
                assert got == request
                results.append(("guest", len(got)))
            except Exception as exc:
                errors.append(exc)

        def guest_tx():
            try:
                os.write(master, reply)
                results.append(("reply", len(reply)))
            except Exception as exc:
                errors.append(exc)

        def viewer_rx():
            try:
                got = recv_exact(viewer, len(reply))
                assert got == reply
                results.append(("viewer", len(got)))
            except Exception as exc:
                errors.append(exc)

        threads = [threading.Thread(target=f) for f in (emit, guest_rx, guest_tx, viewer_rx)]
        for t in threads:
            t.start()
        for t in threads:
            t.join(timeout=15)
            assert not t.is_alive(), "bridge stalled"
        assert not errors, errors
        print("OFFLINE_BYTES_EXACT", results)
        viewer.close()
        rc = proc.wait(timeout=5)
        tail = proc.stdout.read()
        print(tail.strip())
        print("OFFLINE_HELPER_RC", rc, "SESSION_DONE", "SESSION_DONE" in tail)
        assert rc == 0 and "SESSION_DONE" in tail
    finally:
        if proc.poll() is None:
            proc.kill()
            proc.wait(timeout=5)
        print("HELPER_RC", proc.returncode, "STDOUT_REMAINDER", proc.stdout.read().strip())
        err = proc.stderr.read()
        if err:
            print("STDERR", err)
        os.close(master)


if __name__ == "__main__":
    main()
