#!/usr/bin/env python3
"""T168 host VNC tunnel: localhost TCP <-> raw Windows CDC-ACM COM (stdlib only).

Run on Windows beside a VNC viewer. The viewer connects to 127.0.0.1:5901; the helper
opens the fresh rv3 composite gadget's second ACM port, sends the guest wake preamble,
and forwards arbitrary bytes in both directions with blocking backpressure.

For a new viewer the helper probes each COM attachment before committing it. If the
guest returns no RFB greeting (for example a #150 bridge still attached to the previous
viewer's TCP session), it closes and reopens the same COM itself, sends a fresh wake,
and continues on the SAME viewer socket. No extra manual invocation or viewer reconnect
is required for those stale startup attempts.
"""
from __future__ import annotations

import argparse
import ctypes
import ctypes.wintypes as wt
import os
import select
import socket
import sys
import threading
import time

PREAMBLE = b"T168VNC1\n"
DEFAULT_SERIAL = "DAND168VNCRAW"
RFB_GREETING_LEN = 12
_RFB_TEMPLATE = b"RFB 000.000\n"
RETRYABLE_STARTUP = frozenset({"no_data", "bad_greeting"})


class ComError(RuntimeError):
    pass


def _win_error(what: str, code: int | None = None) -> ComError:
    if code is None:
        code = ctypes.get_last_error()
    return ComError(f"{what}: Windows error {code}: {ctypes.FormatError(code).strip()}")


if os.name == "nt":
    k32 = ctypes.WinDLL("kernel32", use_last_error=True)
    HANDLE = wt.HANDLE
    INVALID_HANDLE_VALUE = ctypes.c_void_p(-1).value
    MAXDWORD = 0xFFFFFFFF
    ERROR_TIMEOUT = 1460
    ERROR_OPERATION_ABORTED = 995

    class DCB(ctypes.Structure):
        _fields_ = [
            ("DCBlength", wt.DWORD), ("BaudRate", wt.DWORD),
            ("fBinary", wt.DWORD, 1), ("fParity", wt.DWORD, 1),
            ("fOutxCtsFlow", wt.DWORD, 1), ("fOutxDsrFlow", wt.DWORD, 1),
            ("fDtrControl", wt.DWORD, 2), ("fDsrSensitivity", wt.DWORD, 1),
            ("fTXContinueOnXoff", wt.DWORD, 1), ("fOutX", wt.DWORD, 1),
            ("fInX", wt.DWORD, 1), ("fErrorChar", wt.DWORD, 1),
            ("fNull", wt.DWORD, 1), ("fRtsControl", wt.DWORD, 2),
            ("fAbortOnError", wt.DWORD, 1), ("fDummy2", wt.DWORD, 17),
            ("wReserved", wt.WORD), ("XonLim", wt.WORD), ("XoffLim", wt.WORD),
            ("ByteSize", wt.BYTE), ("Parity", wt.BYTE), ("StopBits", wt.BYTE),
            ("XonChar", ctypes.c_char), ("XoffChar", ctypes.c_char),
            ("ErrorChar", ctypes.c_char), ("EOFChar", ctypes.c_char), ("EvtChar", ctypes.c_char),
            ("wReserved1", wt.WORD),
        ]

    class COMMTIMEOUTS(ctypes.Structure):
        _fields_ = [
            ("ReadIntervalTimeout", wt.DWORD), ("ReadTotalTimeoutMultiplier", wt.DWORD),
            ("ReadTotalTimeoutConstant", wt.DWORD), ("WriteTotalTimeoutMultiplier", wt.DWORD),
            ("WriteTotalTimeoutConstant", wt.DWORD),
        ]

    k32.CreateFileW.argtypes = [wt.LPCWSTR, wt.DWORD, wt.DWORD, ctypes.c_void_p, wt.DWORD, wt.DWORD, HANDLE]
    k32.CreateFileW.restype = HANDLE
    k32.SetCommState.argtypes = [HANDLE, ctypes.POINTER(DCB)]
    k32.SetCommState.restype = wt.BOOL
    k32.SetCommTimeouts.argtypes = [HANDLE, ctypes.POINTER(COMMTIMEOUTS)]
    k32.SetCommTimeouts.restype = wt.BOOL
    k32.PurgeComm.argtypes = [HANDLE, wt.DWORD]
    k32.PurgeComm.restype = wt.BOOL
    k32.EscapeCommFunction.argtypes = [HANDLE, wt.DWORD]
    k32.EscapeCommFunction.restype = wt.BOOL
    k32.ReadFile.argtypes = [HANDLE, ctypes.c_void_p, wt.DWORD, ctypes.POINTER(wt.DWORD), ctypes.c_void_p]
    k32.ReadFile.restype = wt.BOOL
    k32.WriteFile.argtypes = [HANDLE, ctypes.c_void_p, wt.DWORD, ctypes.POINTER(wt.DWORD), ctypes.c_void_p]
    k32.WriteFile.restype = wt.BOOL
    k32.CancelIoEx.argtypes = [HANDLE, ctypes.c_void_p]
    k32.CancelIoEx.restype = wt.BOOL
    k32.CloseHandle.argtypes = [HANDLE]
    k32.CloseHandle.restype = wt.BOOL


def _reg_values(key):
    import winreg
    values = {}
    i = 0
    while True:
        try:
            name, value, _ = winreg.EnumValue(key, i)
        except OSError:
            break
        i += 1
        values[name.upper()] = value
    return values


def _find_reg_ports(root, path: str, found: list[dict]):
    """Collect interface instances, including their parent serial and friendly name."""
    import winreg
    try:
        with winreg.OpenKey(root, path) as key:
            values = _reg_values(key)
            try:
                with winreg.OpenKey(key, "Device Parameters") as params:
                    name = _reg_values(params).get("PORTNAME")
                    if isinstance(name, str) and name.upper().startswith("COM"):
                        found.append({"path": path.upper(), "port": name.upper(), "friendly": str(values.get("FRIENDLYNAME", "")), "parent": str(values.get("PARENTIDPREFIX", ""))})
            except OSError:
                pass
            i = 0
            while True:
                try:
                    child = winreg.EnumKey(key, i)
                except OSError:
                    break
                i += 1
                _find_reg_ports(root, path + "\\" + child, found)
    except OSError:
        pass


def discover_port(serial: str) -> str:
    """Find the fresh composite interface COM. Explicit --port always overrides this guess."""
    if os.name != "nt":
        raise ComError("auto-discovery is Windows-only; specify --port")
    import winreg
    found: list[dict] = []
    with winreg.OpenKey(winreg.HKEY_LOCAL_MACHINE, r"SYSTEM\CurrentControlSet\Enum\USB") as root:
        _find_reg_ports(root, "", found)
    # Windows normal single-ACM hardware keys use vid_pid&MI_nn. A composite gadget's
    # friendly name may include its serial or its product string. Do not use the bare
    # DAND168VNCRAW serial key (old single-port registrations) for a different MI.
    second = []
    for item in found:
        path = item["path"]
        if "VID_1D6B&PID_0104&MI_02\\" not in path:
            continue
        if serial.upper() in path or serial.upper() in item["friendly"].upper():
            second.append(item)
    ports = sorted(set(item["port"] for item in second))
    if len(ports) == 1:
        return ports[0]
    if len(ports) > 1:
        raise ComError("multiple second-interface COM candidates: " + ", ".join(ports) + "; pass --port explicitly")
    raise ComError(f"second ACM COM for {serial} was not found; check Device Manager and pass --port explicitly (do NOT use log COM)")

class WinCom:
    def __init__(self, port: str):
        if not port.upper().startswith("COM"):
            raise ComError("Windows port must be COMx")
        self.name = "\\\\.\\" + port
        h = k32.CreateFileW(self.name, 0xC0000000, 0, None, 3, 0, None)
        if h == INVALID_HANDLE_VALUE:
            raise _win_error(f"open {port}")
        self.handle = h
        try:
            dcb = DCB()
            dcb.DCBlength = ctypes.sizeof(DCB)
            dcb.BaudRate = 115200
            dcb.fBinary = 1
            dcb.fParity = 0
            dcb.fOutxCtsFlow = dcb.fOutxDsrFlow = 0
            dcb.fDtrControl = 1  # enable DTR: opens/wakes the gadget port
            dcb.fDsrSensitivity = 0
            dcb.fTXContinueOnXoff = 0
            dcb.fOutX = dcb.fInX = 0
            dcb.fErrorChar = dcb.fNull = 0
            dcb.fRtsControl = 1
            dcb.fAbortOnError = 0
            dcb.ByteSize = 8
            dcb.Parity = 0       # NOPARITY
            dcb.StopBits = 0     # ONESTOPBIT
            if not k32.SetCommState(h, ctypes.byref(dcb)):
                raise _win_error("SetCommState raw")
            to = COMMTIMEOUTS(MAXDWORD, MAXDWORD, 100, 0, 0)
            if not k32.SetCommTimeouts(h, ctypes.byref(to)):
                raise _win_error("SetCommTimeouts")
            k32.PurgeComm(h, 0x000F)
            k32.EscapeCommFunction(h, 5)  # SETDTR
            k32.EscapeCommFunction(h, 3)  # SETRTS
        except Exception:
            k32.CloseHandle(h)
            raise

    def read(self, size: int = 4096) -> bytes:
        buf = ctypes.create_string_buffer(size)
        got = wt.DWORD()
        if not k32.ReadFile(self.handle, buf, size, ctypes.byref(got), None):
            err = ctypes.get_last_error()
            if err == ERROR_OPERATION_ABORTED:
                return b""
            raise _win_error("ReadFile COM", err)
        return buf.raw[:got.value]

    def write(self, data: bytes) -> int:
        view = memoryview(data).cast("B")
        while view:
            chunk = view[:65535]
            buf = ctypes.create_string_buffer(bytes(chunk), len(chunk))
            wrote = wt.DWORD()
            if not k32.WriteFile(self.handle, buf, len(chunk), ctypes.byref(wrote), None):
                raise _win_error("WriteFile COM")
            if wrote.value == 0:
                raise ComError("WriteFile COM made no progress")
            view = view[wrote.value:]
        return len(data)

    def cancel(self) -> None:
        k32.CancelIoEx(self.handle, None)

    def close(self) -> None:
        if self.handle is not None:
            self.cancel()
            k32.CloseHandle(self.handle)
            self.handle = None


class PosixCom:
    """For offline pty tests and POSIX/WSL hosts; --port /dev/ttyACM0 etc."""
    def __init__(self, port: str):
        import termios
        self.fd = os.open(port, os.O_RDWR | os.O_NOCTTY | os.O_NONBLOCK)
        attr = termios.tcgetattr(self.fd)
        attr[0] = attr[1] = attr[3] = 0
        attr[2] = termios.B115200 | termios.CS8 | termios.CREAD | termios.CLOCAL
        attr[6][termios.VMIN] = 1
        attr[6][termios.VTIME] = 0
        termios.tcsetattr(self.fd, termios.TCSANOW, attr)
        self._stop = False

    def read(self, size: int = 4096) -> bytes:
        import select
        while not self._stop:
            ready, _, _ = select.select([self.fd], [], [], 0.1)
            if not ready:
                continue
            try:
                return os.read(self.fd, size)
            except BlockingIOError:
                continue
        return b""

    def write(self, data: bytes) -> None:
        view = memoryview(data)
        while view:
            try:
                view = view[os.write(self.fd, view):]
            except BlockingIOError:
                time.sleep(0.001)
            except InterruptedError:
                continue
        return len(data)

    def cancel(self) -> None:
        self._stop = True

    def close(self) -> None:
        if self.fd >= 0:
            self.cancel()
            try:
                os.close(self.fd)
            finally:
                self.fd = -1


def transport(port: str):
    return WinCom(port) if os.name == "nt" else PosixCom(port)


def open_listener(spec: str) -> socket.socket:
    host, sep, value = spec.rpartition(":")
    if not sep or not host:
        raise ValueError("--listen must be HOST:PORT")
    port = int(value)
    if not 1 <= port <= 65535:
        raise ValueError("listen port must be 1..65535")
    sock = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
    sock.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    sock.bind((host, port))
    sock.listen(1)
    return sock


def _rfb_greeting_prefix_ok(prefix: bytes) -> bool:
    """Whether these initial bytes can still be a 12-byte RFB ProtocolVersion greeting."""
    if len(prefix) > RFB_GREETING_LEN:
        return False
    for index, byte in enumerate(prefix):
        if index in (4, 5, 6, 8, 9, 10):
            if not 48 <= byte <= 57:  # ASCII digits in xxx.yyy
                return False
        elif byte != _RFB_TEMPLATE[index]:
            return False
    return True


def _viewer_closed(client: socket.socket) -> bool:
    """Detect viewer EOF without consuming any early viewer bytes."""
    try:
        readable, _, _ = select.select([client], [], [], 0)
    except (OSError, ValueError):
        return True
    if not readable:
        return False
    try:
        peek = client.recv(1, socket.MSG_PEEK)
    except (BlockingIOError, InterruptedError):
        return False
    except OSError:
        return True
    return peek == b""


def serve_one(com, client: socket.socket, verbose: bool = True,
              startup_timeout: float | None = None,
              require_rfb: bool = True) -> tuple[int, int, str]:
    """Serve one COM attachment; return (guest_to_viewer, viewer_to_guest, status).

    The wake is written before the COM reader starts. During startup the viewer receives
    nothing until a complete RFB greeting (or, with require_rfb=False, any first guest
    bytes) has been received, so stale bytes can be rejected without corrupting the viewer
    stream. A startup timeout/bad greeting leaves the viewer open for run_viewer to retry.
    Once a greeting is committed, a failure ends the session and closes both data paths.
    """
    stop = threading.Event()
    outcome = threading.Event()
    state = {"status": "pending"}
    seen = [0]
    counts = [0, 0]

    def report(text: str):
        if verbose:
            print("T168_HOST " + text, flush=True)

    def shutdown_client():
        try:
            client.shutdown(socket.SHUT_RDWR)
        except OSError:
            pass

    def reader():
        established = False
        banner = bytearray()
        try:
            while not stop.is_set():
                data = com.read()
                if not data:
                    if stop.is_set():
                        break
                    # Windows returns b"" for a zero-byte read timeout or cancellation; probe stop next iteration.
                    if os.name != "nt":
                        report("COM_EOF")
                        if not established:
                            state["status"] = "com_eof"
                        stop.set()
                        outcome.set()
                        if established:
                            shutdown_client()
                        break
                    time.sleep(0.002)
                    continue
                if not established:
                    seen[0] += len(data)
                    if require_rfb:
                        banner.extend(data)
                        if not _rfb_greeting_prefix_ok(bytes(banner[:RFB_GREETING_LEN])):
                            if not stop.is_set():
                                report(f"GUEST_GREETING_REJECTED bytes={seen[0]}")
                            state["status"] = "bad_greeting"
                            stop.set()
                            outcome.set()
                            break
                        if len(banner) < RFB_GREETING_LEN:
                            continue
                        payload = bytes(banner)
                        banner.clear()
                    else:
                        payload = data
                    try:
                        client.sendall(payload)
                    except OSError as exc:
                        if not stop.is_set():
                            report("VIEWER_WRITE_STOP " + str(exc).replace("\n", " "))
                        state["status"] = "viewer_error"
                        stop.set()
                        outcome.set()
                        break
                    counts[0] += len(payload)
                    established = True
                    state["status"] = "established"
                    outcome.set()
                    continue
                try:
                    client.sendall(data)
                except OSError as exc:
                    if not stop.is_set():
                        report("VIEWER_WRITE_STOP " + str(exc).replace("\n", " "))
                    stop.set()
                    break
                counts[0] += len(data)
        except (OSError, ComError) as exc:
            if not stop.is_set():
                report("COM_READER_STOP " + str(exc).replace("\n", " "))
            if state["status"] == "pending":
                state["status"] = "read_error"
            stop.set()
        finally:
            outcome.set()
            if established:
                shutdown_client()

    wake = memoryview(PREAMBLE)
    while wake:
        n = com.write(bytes(wake))
        if n <= 0:
            raise ComError("wake write made no progress")
        wake = wake[n:]
    report(f"WAKE_SENT bytes={len(PREAMBLE)}")
    t = threading.Thread(target=reader, name="com-to-viewer", daemon=True)
    t.start()

    def stop_reader():
        stop.set()
        com.cancel()
        t.join(timeout=2.0)
        if t.is_alive():
            report("COM_READER_JOIN_TIMEOUT")

    if startup_timeout is None:
        while not outcome.is_set():
            if _viewer_closed(client):
                stop_reader()
                if state["status"] != "established":
                    return counts[0], counts[1], "viewer_closed"
                break
            outcome.wait(0.02)
    else:
        deadline = time.monotonic() + startup_timeout
        while not outcome.is_set():
            remaining = deadline - time.monotonic()
            if remaining <= 0:
                stop_reader()
                break
            outcome.wait(min(remaining, 0.02))
            if not outcome.is_set() and _viewer_closed(client):
                stop_reader()
                if state["status"] != "established":
                    return counts[0], counts[1], "viewer_closed"
                break

    if state["status"] != "established":
        stop_reader()
        status = state["status"]
        if status == "pending":
            status = "bad_greeting" if seen[0] else "no_data"
        return counts[0], counts[1], status

    try:
        while not stop.is_set():
            data = client.recv(4096)
            if not data:
                if not stop.is_set():
                    report("VIEWER_EOF")
                break
            com.write(data)
            counts[1] += len(data)
    except (OSError, ComError) as exc:
        if not stop.is_set():
            report("VIEWER_OR_COM_WRITE_STOP " + str(exc).replace("\n", " "))
    finally:
        stop.set()
        com.cancel()
        shutdown_client()
    t.join(timeout=2.0)
    return counts[0], counts[1], "done"


def run_viewer(port: str, client: socket.socket, *, max_attempts: int,
               startup_timeout: float, retry_delay: float, require_rfb: bool,
               verbose: bool) -> tuple[int, int, str, bool]:
    """Keep one viewer socket alive across fresh COM attachments when startup is stale.

    Each retry closes the old COM handle, sleeps, opens the same port again, and sends a
    new preamble in this process. Only pre-commit startup failures are retried; a session
    whose RFB greeting was already delivered is never silently replayed. The last allowed
    attempt waits indefinitely for the server (preserving slow Android boot behavior).
    """
    total_up = total_down = 0
    for attempt in range(1, max_attempts + 1):
        com = None
        timeout = None if attempt == max_attempts else startup_timeout
        try:
            com = transport(port)
            print(f"T168_HOST_ATTEMPT attempt={attempt}/{max_attempts} "
                  f"probe_timeout={'unlimited' if timeout is None else timeout} rfb_check={int(require_rfb)}", flush=True)
            up, down, status = serve_one(com, client, verbose=verbose,
                                         startup_timeout=timeout, require_rfb=require_rfb)
            total_up += up
            total_down += down
        except (OSError, ComError) as exc:
            print("T168_HOST_SESSION_ERROR " + str(exc).replace("\n", " "), file=sys.stderr, flush=True)
            return total_up, total_down, "transport_error", com is None
        finally:
            if com is not None:
                try:
                    com.close()
                except Exception:
                    pass
        if status in RETRYABLE_STARTUP and attempt < max_attempts:
            print(f"T168_HOST_RETRY attempt={attempt}/{max_attempts} reason={status} "
                  f"wait={retry_delay}s; reopening {port} for the same viewer", flush=True)
            time.sleep(retry_delay)
            continue
        return total_up, total_down, status, False
    return total_up, total_down, "retry_exhausted", False


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--port", help="explicit second ACM port, e.g. COM8; required when discovery is ambiguous")
    ap.add_argument("--log-port", help="optional known log-port COM, e.g. COM33; avoids confusing the two interfaces while --port is chosen")
    ap.add_argument("--serial", default=DEFAULT_SERIAL, help="fresh composite gadget serial for COM discovery")
    ap.add_argument("--listen", default="127.0.0.1:5901", help="viewer-facing TCP listen address (default loopback only)")
    ap.add_argument("--once", action="store_true", help="exit after one viewer session")
    ap.add_argument("--quiet", action="store_true")
    ap.add_argument("--max-attempts", type=int, default=4,
                    help="COM attachments allowed for one viewer; stale startup attempts reopen automatically (default 4; 1 disables retry)")
    ap.add_argument("--startup-timeout", type=float, default=1.5,
                    help="seconds to wait for a valid first guest greeting before reopening COM (default 1.5; the final attempt waits indefinitely)")
    ap.add_argument("--retry-delay", type=float, default=0.25,
                    help="seconds between closing a stale COM attachment and reopening it (default 0.25)")
    ap.add_argument("--no-rfb-check", action="store_true",
                    help="raw mode: commit on any first guest bytes instead of requiring an RFB greeting; only zero-byte startup timeouts retry")
    args = ap.parse_args(argv)
    if args.max_attempts < 1 or not (args.startup_timeout > 0) or not (args.retry_delay >= 0):
        print("T168_HOST_ERROR --max-attempts must be >=1, --startup-timeout >0, --retry-delay >=0", file=sys.stderr, flush=True)
        return 2
    if os.name != "nt":
        print("T168_HOST_WARNING non-Windows POSIX mode; primary target is Windows COM", flush=True)
    try:
        port = (args.port or discover_port(args.serial)).upper() if os.name == "nt" else (args.port or discover_port(args.serial))
        listener = open_listener(args.listen)
    except (OSError, ValueError, ComError) as exc:
        print("T168_HOST_ERROR " + str(exc), file=sys.stderr, flush=True)
        return 2
    print(f"T168_HOST_LISTEN {listener.getsockname()[0]}:{listener.getsockname()[1]} port={port}", flush=True)
    if args.log_port:
        print(f"T168_HOST_LOG_PORT {args.log_port.upper()} (leave for existing logs; tunnel uses {port})", flush=True)
    print("T168_HOST_VIEWER connect a VNC viewer to the LISTEN address (not COM, not guest5900)", flush=True)
    rc = 0
    sessions = 0
    try:
        with listener:
            while True:
                client, peer = listener.accept()
                sessions += 1
                print(f"T168_HOST_VIEWER_CONNECTED peer={peer[0]}:{peer[1]}", flush=True)
                try:
                    up, down, status, open_failed = run_viewer(
                        port, client, max_attempts=args.max_attempts,
                        startup_timeout=args.startup_timeout, retry_delay=args.retry_delay,
                        require_rfb=not args.no_rfb_check, verbose=not args.quiet,
                    )
                    # A missing/unopenable COM is a helper/configuration failure, not a normal reconnectable session.
                    if open_failed:
                        rc = 3
                        break
                    if status != "transport_error":
                        print(f"T168_HOST_SESSION_DONE viewer_to_guest={down} guest_to_viewer={up}", flush=True)
                finally:
                    try:
                        client.close()
                    except OSError:
                        pass
                if args.once:
                    break
                # Let the gadget observe the COM close before the next viewer opens a fresh RFB session.
                time.sleep(0.25)
    except KeyboardInterrupt:
        print("T168_HOST_STOPPED", flush=True)
    return rc


if __name__ == "__main__":
    raise SystemExit(main())
