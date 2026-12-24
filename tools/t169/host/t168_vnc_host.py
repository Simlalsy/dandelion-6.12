#!/usr/bin/env python3
"""T168 host VNC tunnel: localhost TCP <-> raw Windows CDC-ACM COM (stdlib only).

Run on Windows beside a VNC viewer. The viewer connects to 127.0.0.1:5901; the helper
opens the fresh rv3 composite gadget's second ACM port, sends the guest wake preamble,
and forwards arbitrary bytes in both directions with blocking backpressure.
"""
from __future__ import annotations

import argparse
import ctypes
import ctypes.wintypes as wt
import os
import socket
import sys
import threading
import time

PREAMBLE = b"T168VNC1\n"
DEFAULT_SERIAL = "DAND168VNCRAW"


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


def serve_one(com, client: socket.socket, verbose: bool = True) -> tuple[int, int]:
    """Return forwarded COM->viewer and viewer->COM bytes. Any failure closes both sides."""
    stop = threading.Event()
    counts = [0, 0]
    buf_holder = [None]

    def report(text: str):
        if verbose:
            print("T168_HOST " + text, flush=True)

    def reader():
        try:
            while not stop.is_set():
                data = com.read()
                if not data:
                    if stop.is_set():
                        break
                    # Windows ERROR_ABORTED only; a real zero-byte timeout returns b"" too when no data.
                    # ReadFile timeout with no bytes is success with got=0, so distinguish via idle loop.
                    if os.name != "nt":
                        report("COM_EOF")
                        break
                    # On Windows read() returns b"" for timeout OR cancellation; probe stop next iteration.
                    time.sleep(0.002)
                    continue
                counts[0] += len(data)
                client.sendall(data)
        except (OSError, ComError) as exc:
            if not stop.is_set():
                report("COM_READER_STOP " + str(exc).replace("\n", " "))
        finally:
            stop.set()
            try:
                client.shutdown(socket.SHUT_RDWR)
            except OSError:
                pass

    t = threading.Thread(target=reader, name="com-to-viewer", daemon=True)
    t.start()
    wake = memoryview(PREAMBLE)
    while wake:
        n = com.write(bytes(wake))
        wake = wake[n:]
    report(f"WAKE_SENT bytes={len(PREAMBLE)}")
    try:
        while not stop.is_set():
            data = client.recv(4096)
            if not data:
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
        try:
            client.shutdown(socket.SHUT_RDWR)
        except OSError:
            pass
    t.join(timeout=2.0)
    return counts[0], counts[1]


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--port", help="explicit second ACM port, e.g. COM8; required when discovery is ambiguous")
    ap.add_argument("--log-port", help="optional known log-port COM, e.g. COM33; avoids confusing the two interfaces while --port is chosen")
    ap.add_argument("--serial", default=DEFAULT_SERIAL, help="fresh composite gadget serial for COM discovery")
    ap.add_argument("--listen", default="127.0.0.1:5901", help="viewer-facing TCP listen address (default loopback only)")
    ap.add_argument("--once", action="store_true", help="exit after one viewer session")
    ap.add_argument("--quiet", action="store_true")
    args = ap.parse_args(argv)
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
                com = None
                try:
                    com = transport(port)
                    up, down = serve_one(com, client, verbose=not args.quiet)
                    print(f"T168_HOST_SESSION_DONE viewer_to_guest={down} guest_to_viewer={up}", flush=True)
                except (OSError, ComError) as exc:
                    print("T168_HOST_SESSION_ERROR " + str(exc), file=sys.stderr, flush=True)
                    # A missing/unopenable COM is a helper/configuration failure, not a normal reconnectable session.
                    if com is None:
                        rc = 3
                        break
                finally:
                    if com is not None:
                        try:
                            com.close()
                        except Exception:
                            pass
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
