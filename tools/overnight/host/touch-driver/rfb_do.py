#!/usr/bin/env python3
"""Run an RFB touch plan through a freshly launched, loopback-only host proxy."""

from __future__ import annotations

import argparse
import json
import math
import os
import re
import secrets
import shutil
import signal
import socket
import struct
import subprocess
import sys
import time
from dataclasses import dataclass
from datetime import datetime, timezone
from pathlib import Path
from typing import Any, Callable, Sequence


EXIT_OK = 0
EXIT_INTERNAL = 1
EXIT_USAGE = 2
EXIT_STALE = 3
EXIT_PROTOCOL = 4
EXIT_TOUCH = 5
EXIT_INTERRUPTED = 130

DRIVER_DIR = Path(__file__).resolve().parent
DEFAULT_PROXY = DRIVER_DIR.parent / "t168-vnc-tunnel" / "host" / "t168_vnc_host.py"
DEFAULT_LOG_DIR = DRIVER_DIR / "logs"
LOOPBACK = "127.0.0.1"
RFB_PORT = 5900
MAX_SECONDS = 120.0
MAX_DESKTOP_NAME = 1024 * 1024
LISTEN_RE = re.compile(r"^T168_HOST_LISTEN\s+(\S+)\s+port=(\S+)")
READY_PREFIX = "T168_HOST_LISTEN "
ERROR_PREFIX = "T168_HOST_ERROR "


class UsageError(Exception):
    def __init__(self, message: str, reason: str = "usage_error"):
        super().__init__(message)
        self.reason = reason


class DriverError(Exception):
    def __init__(self, message: str, reason: str = "driver_error"):
        super().__init__(message)
        self.reason = reason


class AttemptFailure(DriverError):
    """A proxy or transport failure before any pointer packet was sent."""

    def __init__(self, reason: str, detail: str = "", guest_bytes: int = 0, stage: str = ""):
        text = f"{reason}: {detail}" if detail else reason
        super().__init__(text, reason=reason)
        self.detail = detail
        self.guest_bytes = guest_bytes
        self.stage = stage


class ProtocolError(DriverError):
    def __init__(self, message: str, guest_bytes: int = 0, reason: str = "protocol_error"):
        super().__init__(message, reason=reason)
        self.guest_bytes = guest_bytes


class TouchIOError(DriverError):
    def __init__(self, message: str, pointer_packets: int = 0, guest_bytes: int = 0):
        super().__init__(message, reason="touch_io_error")
        self.pointer_packets = pointer_packets
        self.guest_bytes = guest_bytes


@dataclass(frozen=True)
class Config:
    proxy_script: Path
    target_port: str
    python_executable: str = sys.executable
    proxy_args: tuple[str, ...] = ()
    max_attempts: int = 4
    ready_timeout: float = 10.0
    connect_timeout: float = 3.0
    rfb_timeout: float = 8.0
    release_timeout: float = 1.0
    stop_timeout: float = 2.0
    tap_seconds: float = 0.08
    swipe_release_gap: float = 0.06
    settle_seconds: float = 0.30
    log_dir: Path = DEFAULT_LOG_DIR
    dry_run: bool = False


def utc_now() -> str:
    return datetime.now(timezone.utc).isoformat(timespec="milliseconds").replace("+00:00", "Z")


def _bounded_float(value: Any, label: str, *, low: float, high: float, low_inclusive: bool = True) -> float:
    if isinstance(value, bool):
        raise UsageError(f"{label} must be a number", "invalid_plan")
    try:
        number = float(value)
    except (TypeError, ValueError, OverflowError) as exc:
        raise UsageError(f"{label} must be a number", "invalid_plan") from exc
    if not math.isfinite(number):
        raise UsageError(f"{label} must be finite", "invalid_plan")
    if number > high or number < low or (number == low and not low_inclusive):
        relation = ">=" if low_inclusive else ">"
        raise UsageError(f"{label} must be {relation} {low:g} and <= {high:g}", "invalid_plan")
    return number


def _integer(value: Any, label: str) -> int:
    if isinstance(value, bool):
        raise UsageError(f"{label} must be an integer", "invalid_plan")
    if isinstance(value, int):
        number = value
    elif isinstance(value, str) and re.fullmatch(r"[+-]?\d+", value.strip()):
        number = int(value)
    else:
        raise UsageError(f"{label} must be an integer", "invalid_plan")
    if not 0 <= number <= 65535:
        raise UsageError(f"{label} must be in 0..65535", "invalid_plan")
    return number


def normalize_action(action: Any, index: int) -> dict[str, Any]:
    where = f"action {index}"
    if not isinstance(action, dict):
        raise UsageError(f"{where} must be an object", "invalid_plan")
    kind = action.get("type")
    if kind not in ("tap", "swipe", "hold"):
        raise UsageError(f"{where}.type must be tap, swipe, or hold", "invalid_plan")
    fields = {
        "tap": {"type", "x", "y"},
        "hold": {"type", "x", "y", "seconds"},
        "swipe": {"type", "x1", "y1", "x2", "y2", "seconds"},
    }[kind]
    missing = sorted(fields - action.keys())
    unknown = sorted(action.keys() - fields)
    if missing or unknown:
        parts = []
        if missing:
            parts.append("missing " + ", ".join(missing))
        if unknown:
            parts.append("unknown " + ", ".join(unknown))
        raise UsageError(f"{where} ({kind}): " + "; ".join(parts), "invalid_plan")
    if kind == "tap":
        return {"type": "tap", "x": _integer(action["x"], f"{where}.x"), "y": _integer(action["y"], f"{where}.y")}
    seconds = _bounded_float(action["seconds"], f"{where}.seconds", low=0.0, high=MAX_SECONDS, low_inclusive=kind == "hold")
    if kind == "hold":
        return {"type": "hold", "x": _integer(action["x"], f"{where}.x"), "y": _integer(action["y"], f"{where}.y"), "seconds": seconds}
    return {
        "type": "swipe",
        "x1": _integer(action["x1"], f"{where}.x1"),
        "y1": _integer(action["y1"], f"{where}.y1"),
        "x2": _integer(action["x2"], f"{where}.x2"),
        "y2": _integer(action["y2"], f"{where}.y2"),
        "seconds": seconds,
    }


def normalize_plan(payload: Any) -> list[dict[str, Any]]:
    if isinstance(payload, dict) and "actions" in payload:
        if set(payload) != {"actions"}:
            raise UsageError("plan object only accepts the 'actions' key", "invalid_plan")
        raw = payload["actions"]
    elif isinstance(payload, list):
        raw = payload
    elif isinstance(payload, dict):
        raw = [payload]
    else:
        raise UsageError("plan must be an action, a list of actions, or {'actions': [...]}", "invalid_plan")
    if not isinstance(raw, list) or not raw:
        raise UsageError("plan must contain at least one action", "invalid_plan")
    return [normalize_action(action, index) for index, action in enumerate(raw, 1)]


def validate_targets(actions: Sequence[dict[str, Any]], width: int, height: int) -> None:
    for index, action in enumerate(actions, 1):
        points = [(action["x"], action["y"])] if action["type"] != "swipe" else [
            (action["x1"], action["y1"]), (action["x2"], action["y2"])
        ]
        for x, y in points:
            if x >= width or y >= height:
                raise UsageError(
                    f"action {index} point ({x},{y}) is outside desktop {width}x{height}", "invalid_plan"
                )


def validate_config(config: Config) -> Config:
    if not str(config.target_port).strip() or any(c.isspace() or ord(c) < 32 for c in str(config.target_port)):
        raise UsageError("--port must be one non-empty adapter/port label", "invalid_config")
    script = Path(config.proxy_script)
    if not script.is_file():
        raise UsageError(f"proxy script not found: {script}", "invalid_config")
    if not config.python_executable or not Path(config.python_executable).is_file():
        raise UsageError(f"Python executable not found: {config.python_executable}", "invalid_config")
    if any("\x00" in arg for arg in config.proxy_args):
        raise UsageError("--proxy-arg cannot contain NUL", "invalid_config")
    if isinstance(config.max_attempts, bool) or not 1 <= config.max_attempts <= 20:
        raise UsageError("--attempts must be an integer in 1..20", "invalid_config")
    for value, label in (
        (config.ready_timeout, "--ready-timeout"), (config.connect_timeout, "--connect-timeout"),
        (config.rfb_timeout, "--rfb-timeout"), (config.release_timeout, "--release-timeout"),
        (config.stop_timeout, "--stop-timeout"),
    ):
        _bounded_float_any(value, label, low=0.0, high=3600.0, low_inclusive=False, reason="invalid_config")
    for value, label in (
        (config.tap_seconds, "--tap-seconds"), (config.swipe_release_gap, "--swipe-release-gap"),
        (config.settle_seconds, "--settle-seconds"),
    ):
        _bounded_float_any(value, label, low=0.0, high=MAX_SECONDS, reason="invalid_config")
    if not str(config.log_dir):
        raise UsageError("--log-dir cannot be empty", "invalid_config")
    return config


def _bounded_float_any(value: Any, label: str, *, low: float, high: float, reason: str, low_inclusive: bool = True) -> float:
    try:
        return _bounded_float(value, label, low=low, high=high, low_inclusive=low_inclusive)
    except UsageError as exc:
        raise UsageError(str(exc), reason) from exc


def build_proxy_command(spec: Config, listen_port: int | str) -> list[str]:
    if not (isinstance(listen_port, int) and 1 <= listen_port <= 65535) and listen_port != "<fresh-ephemeral-loopback-port>":
        raise ValueError("listen_port must be in 1..65535")
    return [
        str(spec.python_executable), str(spec.proxy_script),
        "--port", str(spec.target_port), "--listen", f"{LOOPBACK}:{listen_port}", "--once",
        *spec.proxy_args,
    ]


def allocate_loopback_port(exclude: set[int]) -> int:
    for _ in range(128):
        with socket.socket(socket.AF_INET, socket.SOCK_STREAM) as probe:
            probe.bind((LOOPBACK, 0))
            port = probe.getsockname()[1]
        if port not in exclude:
            exclude.add(port)
            return port
    raise DriverError("could not allocate a fresh loopback port", "port_allocation_failed")


class RunLogger:
    def __init__(self, log_dir: Path, stream: Any = sys.stderr):
        base = Path(log_dir)
        base.mkdir(parents=True, exist_ok=True)
        stamp = datetime.now(timezone.utc).strftime("%Y%m%dT%H%M%S%fZ")
        for _ in range(10):
            run_id = f"run-{stamp}-p{os.getpid()}-{secrets.token_hex(3)}"
            run_dir = base / run_id
            try:
                run_dir.mkdir()
                break
            except FileExistsError:
                continue
        else:
            raise OSError(f"could not create a unique run directory under {base}")
        self.run_id = run_id
        self.run_dir = run_dir
        self.events_path = run_dir / "events.jsonl"
        self.result_path = run_dir / "result.json"
        self.stream = stream
        self._fp = self.events_path.open("x", encoding="utf-8", buffering=1)

    def emit(self, level: str, event: str, **fields: Any) -> None:
        record = {"timestamp": utc_now(), "level": level, "event": event, **fields}
        self._fp.write(json.dumps(record, ensure_ascii=False, separators=(",", ":")) + "\n")
        self._fp.flush()
        parts = [f"{record['timestamp']} {level:<5} {event}"]
        for key, value in fields.items():
            rendered = value if isinstance(value, str) else json.dumps(value, ensure_ascii=False, separators=(",", ":"))
            parts.append(f"{key}={rendered}")
        try:
            print(" ".join(parts), file=self.stream, flush=True)
        except (OSError, ValueError):
            pass

    def close(self) -> None:
        if not self._fp.closed:
            self._fp.close()


class ManagedProxy:
    def __init__(self, command: Sequence[str], cwd: Path, log_path: Path):
        self.command = list(command)
        self.cwd = cwd
        self.log_path = log_path
        self.proc: subprocess.Popen[bytes] | None = None
        self.ready_endpoint: str | None = None
        self._offset = 0
        self._pending = b""
        self._tail: list[str] = []
        self._error_line: str | None = None

    def start(self) -> None:
        creationflags = 0
        if os.name == "nt":
            creationflags = subprocess.CREATE_NEW_PROCESS_GROUP | subprocess.CREATE_NO_WINDOW
        try:
            with self.log_path.open("xb", buffering=0) as output:
                self.proc = subprocess.Popen(
                    self.command, cwd=str(self.cwd), stdin=subprocess.DEVNULL, stdout=output,
                    stderr=subprocess.STDOUT, creationflags=creationflags,
                )
        except (OSError, ValueError) as exc:
            raise DriverError(f"could not launch proxy: {exc}", "proxy_launch_failed") from exc

    def _read_new(self) -> None:
        with self.log_path.open("rb") as fp:
            fp.seek(self._offset)
            chunk = fp.read()
            self._offset = fp.tell()
        if not chunk:
            return
        self._pending += chunk
        while b"\n" in self._pending:
            raw, self._pending = self._pending.split(b"\n", 1)
            line = raw.rstrip(b"\r").decode("utf-8", errors="replace")
            self._tail.append(line[:800])
            del self._tail[:-30]
            self._check_line(line)
            if line.startswith(ERROR_PREFIX) and self._error_line is None:
                self._error_line = line

    def _check_line(self, line: str) -> None:
        if self.ready_endpoint is not None or not line.startswith(READY_PREFIX):
            return
        match = LISTEN_RE.match(line)
        if not match:
            self.ready_endpoint = "invalid"
            return
        self.ready_endpoint = match.group(1)

    def wait_ready(self, port: int, timeout: float) -> str:
        if self.proc is None:
            raise DriverError("proxy was not started", "proxy_not_started")
        deadline = time.monotonic() + timeout
        expected = f"{LOOPBACK}:{port}"
        while True:
            self._read_new()
            if self.ready_endpoint is not None:
                if self.ready_endpoint != expected:
                    raise AttemptFailure("proxy_wrong_endpoint", f"expected {expected}, got {self.ready_endpoint}", stage="proxy_ready")
                return self.ready_endpoint
            returncode = self.proc.poll()
            if returncode is not None:
                self._read_new()
                if self.ready_endpoint == expected:
                    return self.ready_endpoint
                reason = "proxy_exited_with_error" if self._error_line else "proxy_exited_early"
                raise AttemptFailure(reason, f"exit code {returncode}: {' | '.join(self._tail[-3:])}", stage="proxy_start")
            if self._error_line:
                raise AttemptFailure("proxy_reported_error", self._error_line, stage="proxy_start")
            remaining = deadline - time.monotonic()
            if remaining <= 0:
                raise AttemptFailure("proxy_ready_timeout", f"no ready line for {expected} within {timeout:g}s", stage="proxy_start")
            time.sleep(min(0.02, remaining))

    def _terminate_tree(self) -> None:
        proc = self.proc
        if proc is None:
            return
        if proc.poll() is not None:
            return
        if os.name == "nt":
            try:
                subprocess.run(
                    ["taskkill", "/PID", str(proc.pid), "/T", "/F"], stdin=subprocess.DEVNULL,
                    stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, timeout=5.0,
                    creationflags=subprocess.CREATE_NO_WINDOW, check=False,
                )
            except (OSError, subprocess.SubprocessError):
                pass
        else:
            try:
                os.killpg(os.getpgid(proc.pid), 9)
            except OSError:
                pass
        if proc.poll() is None:
            try:
                proc.terminate()
                proc.wait(timeout=1.0)
            except (OSError, subprocess.TimeoutExpired):
                pass
        if proc.poll() is None:
            try:
                proc.kill()
            except OSError:
                pass
        try:
            proc.wait(timeout=3.0)
        except (OSError, subprocess.TimeoutExpired):
            pass

    def stop(self, grace: float) -> dict[str, Any]:
        proc = self.proc
        if proc is None:
            return {"started": False, "forced": False, "returncode": None}
        returncode = proc.poll()
        if returncode is None and grace > 0:
            try:
                returncode = proc.wait(timeout=grace)
            except subprocess.TimeoutExpired:
                pass
        forced = returncode is None
        if forced:
            self._terminate_tree()
        return {"started": True, "forced": forced, "returncode": proc.poll()}

    def tail(self, limit: int = 8) -> list[str]:
        try:
            self._read_new()
        except OSError:
            pass
        lines = list(self._tail[-limit:])
        if self._pending:
            lines.append(self._pending.decode("utf-8", errors="replace")[:800])
        return lines


class RfbSession:
    def __init__(self, host: str, port: int, connect_timeout: float, rfb_timeout: float, release_timeout: float):
        self.host = host
        self.port = port
        self.connect_timeout = connect_timeout
        self.rfb_timeout = rfb_timeout
        self.release_timeout = release_timeout
        self.sock: socket.socket | None = None
        self.guest_bytes = 0
        self.pointer_packets = 0
        self._down_position: tuple[int, int] | None = None
        self.last_release: dict[str, Any] | None = None
        self.desktop: dict[str, Any] | None = None

    def connect(self) -> None:
        try:
            self.sock = socket.create_connection((self.host, self.port), timeout=self.connect_timeout)
        except OSError as exc:
            self.sock = None
            raise AttemptFailure("rfb_connect_failed", str(exc), guest_bytes=0, stage="connect") from exc
        try:
            self.sock.settimeout(self.rfb_timeout)
            self.sock.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
        except OSError as exc:
            raise AttemptFailure("rfb_socket_setup_failed", str(exc), guest_bytes=self.guest_bytes, stage="connect") from exc

    def _recv_exact(self, count: int, stage: str) -> bytes:
        if self.sock is None:
            raise AttemptFailure("rfb_socket_closed", stage=stage, guest_bytes=self.guest_bytes)
        data = bytearray()
        while len(data) < count:
            try:
                part = self.sock.recv(count - len(data))
            except (TimeoutError, socket.timeout) as exc:
                raise AttemptFailure(f"rfb_{stage}_timeout", str(exc), guest_bytes=self.guest_bytes, stage=stage) from exc
            except OSError as exc:
                raise AttemptFailure(f"rfb_{stage}_io_error", str(exc), guest_bytes=self.guest_bytes, stage=stage) from exc
            if not part:
                raise AttemptFailure(f"rfb_{stage}_eof", f"EOF after {len(data)}/{count} bytes", guest_bytes=self.guest_bytes, stage=stage)
            self.guest_bytes += len(part)
            data.extend(part)
        return bytes(data)

    def _send(self, data: bytes, stage: str) -> None:
        if self.sock is None:
            raise AttemptFailure("rfb_socket_closed", stage=stage, guest_bytes=self.guest_bytes)
        try:
            self.sock.sendall(data)
        except OSError as exc:
            raise AttemptFailure(f"rfb_{stage}_send_failed", str(exc), guest_bytes=self.guest_bytes, stage=stage) from exc

    def _protocol_error(self, message: str, reason: str = "protocol_error") -> ProtocolError:
        return ProtocolError(message, guest_bytes=self.guest_bytes, reason=reason)

    def _read_reason(self) -> str:
        length = struct.unpack("!I", self._recv_exact(4, "security_reason_length"))[0]
        if length > MAX_DESKTOP_NAME:
            raise self._protocol_error(f"security reason too long: {length}")
        return self._recv_exact(length, "security_reason").decode("latin-1", errors="replace")

    def handshake(self) -> dict[str, Any]:
        greeting = self._recv_exact(12, "greeting")
        match = re.fullmatch(rb"RFB 003\.(\d{3})\n", greeting)
        if not match:
            raise self._protocol_error(f"unexpected RFB greeting {greeting!r}")
        minor = int(match.group(1))
        if minor >= 8:
            protocol = 8
            reply = b"RFB 003.008\n"
        elif minor == 7:
            protocol = 7
            reply = b"RFB 003.007\n"
        elif minor == 3:
            protocol = 3
            reply = b"RFB 003.003\n"
        else:
            raise self._protocol_error(f"unsupported RFB version 003.{minor:03d}")
        self._send(reply, "version")
        if protocol == 3:
            security_type = struct.unpack("!I", self._recv_exact(4, "security_type"))[0]
            if security_type == 0:
                reason = self._read_reason()
                raise self._protocol_error(f"security refused: {reason}", "security_refused")
            if security_type != 1:
                raise self._protocol_error(f"server requires unsupported security type {security_type}", "security_unsupported")
        else:
            count = self._recv_exact(1, "security_types")[0]
            if count == 0:
                reason = self._read_reason()
                raise self._protocol_error(f"security refused: {reason}", "security_refused")
            offered = self._recv_exact(count, "security_types")
            if 1 not in offered:
                raise self._protocol_error(f"None security not offered; types={offered.hex()}", "security_unsupported")
            self._send(b"\x01", "security_choice")
            if protocol >= 8:
                result = struct.unpack("!I", self._recv_exact(4, "security_result"))[0]
                if result != 0:
                    raise self._protocol_error(f"None security failed with code {result}", "security_failed")
        self._send(b"\x01", "client_init")
        server_init = self._recv_exact(24, "server_init")
        width, height = struct.unpack("!HH", server_init[:4])
        name_length = struct.unpack("!I", server_init[20:24])[0]
        if width == 0 or height == 0:
            raise self._protocol_error(f"invalid framebuffer size {width}x{height}")
        if name_length > MAX_DESKTOP_NAME:
            raise self._protocol_error(f"desktop name too long: {name_length}")
        name = self._recv_exact(name_length, "desktop_name").decode("utf-8", errors="replace") if name_length else ""
        self.desktop = {"width": width, "height": height, "name": name, "protocol": f"003.{protocol:03d}"}
        return dict(self.desktop)

    def _pointer(self, mask: int, x: int, y: int) -> None:
        if mask not in (0, 1):
            raise ValueError("only left-button masks 0 and 1 are permitted")
        if mask == 1:
            # A partially written down/motion packet might have reached the guest; assume held.
            self._down_position = (x, y)
        if self.sock is None:
            raise TouchIOError("pointer socket is closed", pointer_packets=self.pointer_packets, guest_bytes=self.guest_bytes)
        try:
            self.sock.sendall(struct.pack("!BBHH", 5, mask, x, y))
        except OSError as exc:
            raise TouchIOError(
                f"pointer send failed mask={mask} x={x} y={y}: {exc}",
                pointer_packets=self.pointer_packets, guest_bytes=self.guest_bytes,
            ) from exc
        self.pointer_packets += 1
        if mask == 0 and self._down_position == (x, y):
            self._down_position = None
            self.last_release = {"required": True, "delivered": True, "position": [x, y], "attempts": 1, "error": None, "via": "same_socket"}

    def _execute(self, actions: Sequence[dict[str, Any]], config: Config, notify: Callable[..., Any], sleeper: Callable[[float], Any]) -> None:
        for index, action in enumerate(actions, 1):
            kind = action["type"]
            notify("action_start", index=index, action=kind)
            if kind == "tap":
                x, y = action["x"], action["y"]
                self._pointer(1, x, y)
                if config.tap_seconds:
                    sleeper(config.tap_seconds)
                self._pointer(0, x, y)
            elif kind == "hold":
                x, y = action["x"], action["y"]
                self._pointer(1, x, y)
                if action["seconds"]:
                    sleeper(action["seconds"])
                self._pointer(0, x, y)
            else:
                x1, y1, x2, y2, seconds = action["x1"], action["y1"], action["x2"], action["y2"], action["seconds"]
                steps = max(2, int(seconds * 60))
                self._pointer(1, x1, y1)
                for step in range(1, steps + 1):
                    sleeper(seconds / steps)
                    x = round(x1 + (x2 - x1) * step / steps)
                    y = round(y1 + (y2 - y1) * step / steps)
                    self._pointer(1, x, y)
                if config.swipe_release_gap:
                    sleeper(config.swipe_release_gap)
                self._pointer(0, x2, y2)
            if config.settle_seconds:
                sleeper(config.settle_seconds)
            notify("action_done", index=index, action=kind, pointer_packets=self.pointer_packets)

    def release_if_needed(self) -> dict[str, Any]:
        if self._down_position is None:
            if self.last_release is not None:
                return dict(self.last_release, position=list(self.last_release["position"]))
            return {"required": False, "delivered": None, "position": None, "attempts": 0, "error": None}
        x, y = self._down_position
        report: dict[str, Any] = {"required": True, "delivered": False, "position": [x, y], "attempts": 0, "error": None}
        if self.sock is None:
            report["error"] = "socket is closed"
            return report
        try:
            self.sock.settimeout(self.release_timeout)
        except OSError as exc:
            report["error"] = f"cannot set release timeout: {exc}"
            return report
        for _ in range(2):
            report["attempts"] += 1
            try:
                self.sock.sendall(struct.pack("!BBHH", 5, 0, x, y))
            except OSError as exc:
                report["error"] = f"{type(exc).__name__}: {exc}"
                continue
            self.pointer_packets += 1
            self._down_position = None
            report.update(delivered=True, error=None, via="same_socket")
            self.last_release = dict(report, position=[x, y])
            return report
        return report

    def seed_release_only(self, x: int, y: int) -> dict[str, Any]:
        if self._down_position is not None:
            raise RuntimeError("release-only session already has a pending release")
        self._down_position = (x, y)
        return self.release_if_needed()

    def close(self) -> None:
        sock, self.sock = self.sock, None
        if sock is not None:
            try:
                sock.close()
            except OSError:
                pass


def run_actions_safely(session: RfbSession, actions: Sequence[dict[str, Any]], config: Config, notify: Callable[..., Any], sleeper: Callable[[float], Any]) -> tuple[BaseException | None, dict[str, Any]]:
    error: BaseException | None = None
    try:
        session._execute(actions, config, notify, sleeper)
    except BaseException as exc:  # Release is the entire reason to catch even interrupts here.
        error = exc
    try:
        release = session.release_if_needed()
    except BaseException as exc:
        release = {"required": True, "delivered": False, "position": None, "attempts": 0, "error": f"release raised {type(exc).__name__}: {exc}"}
    finally:
        session.close()
    return error, release


def _stop_and_close(proxy: ManagedProxy | None, session: RfbSession | None, grace: float) -> dict[str, Any]:
    if session is not None:
        session.close()
    if proxy is not None:
        return proxy.stop(grace)
    return {"started": False, "forced": False, "returncode": None}


def _recover_release(config: Config, logger: RunLogger, result: dict[str, Any], position: Sequence[int], used_ports: set[int]) -> dict[str, Any]:
    summary: dict[str, Any] = {"delivered": False, "via": None, "attempts": len(result["release_attempts"])}
    for attempt in range(1, config.max_attempts + 1):
        rec: dict[str, Any] = {"phase": "emergency_release", "attempt": attempt, "status": "starting"}
        result["release_attempts"].append(rec)
        proxy: ManagedProxy | None = None
        session: RfbSession | None = None
        started = time.monotonic()
        success = False
        try:
            port = allocate_loopback_port(used_ports)
            rec["listen_address"] = f"{LOOPBACK}:{port}"
            rec["proxy_log"] = f"release-{attempt:02d}-proxy.log"
            logger.emit("INFO", "release_attempt_start", attempt=attempt, listen_address=rec["listen_address"], position=list(position))
            proxy = ManagedProxy(build_proxy_command(config, port), config.proxy_script.parent, logger.run_dir / rec["proxy_log"])
            proxy.start()
            rec["proxy_pid"] = proxy.proc.pid if proxy.proc is not None else None
            proxy.wait_ready(port, config.ready_timeout)
            rec["proxy_ready"] = True
            session = RfbSession(LOOPBACK, port, config.connect_timeout, config.rfb_timeout, config.release_timeout)
            session.connect()
            desktop = session.handshake()
            rec["desktop"] = desktop
            x = min(max(int(position[0]), 0), desktop["width"] - 1)
            y = min(max(int(position[1]), 0), desktop["height"] - 1)
            rec["release_position"] = [x, y]
            release = session.seed_release_only(x, y)
            rec["release"] = release
            rec["pointer_packets"] = session.pointer_packets
            rec["guest_bytes"] = session.guest_bytes
            if release["delivered"]:
                rec["status"] = "ok"
                summary.update(delivered=True, via="fresh_session")
                logger.emit("INFO", "release_done", attempt=attempt, position=[x, y], pointer_packets=session.pointer_packets)
                success = True
            else:
                rec["status"] = "touch_error"
                rec["reason"] = "release_not_delivered"
                logger.emit("ERROR", "release_failed", attempt=attempt, detail=release["error"])
        except AttemptFailure as exc:
            rec.update(status="stale", reason=exc.reason, guest_bytes=exc.guest_bytes, detail=exc.detail)
            logger.emit("WARNING", "release_attempt_stale", attempt=attempt, reason=exc.reason, guest_bytes=exc.guest_bytes)
        except ProtocolError as exc:
            rec.update(status="protocol_error", reason=exc.reason, guest_bytes=exc.guest_bytes, detail=str(exc))
            logger.emit("ERROR", "release_protocol_error", attempt=attempt, detail=str(exc))
            break
        except Exception as exc:
            rec.update(status="internal_error", reason="unexpected_error", detail=f"{type(exc).__name__}: {exc}")
            logger.emit("ERROR", "release_internal_error", attempt=attempt, detail=rec["detail"])
            break
        finally:
            rec["proxy_stop"] = _stop_and_close(proxy, session, config.stop_timeout)
            rec["elapsed_ms"] = round((time.monotonic() - started) * 1000, 1)
            logger.emit("INFO", "release_attempt_end", attempt=attempt, status=rec["status"], proxy_forced=rec["proxy_stop"].get("forced"))
        if success:
            break
        if rec["status"] == "stale" and attempt == config.max_attempts:
            summary["error"] = "release attempts exhausted before a usable fresh session"
        elif rec["status"] != "stale":
            summary["error"] = rec.get("detail") or rec.get("reason")
    summary["attempts"] = len(result["release_attempts"])
    summary["guest_bytes_total"] = sum(int(item.get("guest_bytes", 0)) for item in result["release_attempts"])
    if not summary["delivered"]:
        summary.setdefault("error", "release could not be delivered")
    return summary


def run_driver(config: Config, actions: Sequence[dict[str, Any]], logger: RunLogger, sleeper: Callable[[float], Any] = time.sleep) -> dict[str, Any]:
    result: dict[str, Any] = {
        "schema_version": 1, "ok": False, "exit_code": EXIT_INTERNAL, "status": "internal_error",
        "message": "", "run_id": logger.run_id, "host": LOOPBACK, "port": config.target_port,
        "proxy_script": str(config.proxy_script), "attempt_limit": config.max_attempts,
        "actions": list(actions), "attempts": [], "release_attempts": [], "release": None,
        "logs": {"dir": str(logger.run_dir), "events": str(logger.events_path), "result": str(logger.result_path)},
    }
    logger.emit("INFO", "run_start", run_id=logger.run_id, port=config.target_port, actions=list(actions), attempt_limit=config.max_attempts, dry_run=config.dry_run)
    if config.dry_run:
        command = build_proxy_command(config, "<fresh-ephemeral-loopback-port>")
        result.update(
            ok=True, exit_code=EXIT_OK, status="dry_run", message="validated; no proxy or network connection launched",
            planned_proxy_command=command,
        )
        logger.emit("INFO", "dry_run", planned_proxy_command=command)
        return result
    used_ports: set[int] = set()
    last_release: dict[str, Any] | None = None
    for attempt in range(1, config.max_attempts + 1):
        rec: dict[str, Any] = {"phase": "execute", "attempt": attempt, "status": "starting"}
        result["attempts"].append(rec)
        proxy: ManagedProxy | None = None
        session: RfbSession | None = None
        started = time.monotonic()
        try:
            port = allocate_loopback_port(used_ports)
            rec["listen_address"] = f"{LOOPBACK}:{port}"
            rec["proxy_log"] = f"attempt-{attempt:02d}-proxy.log"
            notify = lambda event, **fields: logger.emit("INFO", event, attempt=attempt, **fields)
            logger.emit("INFO", "attempt_start", attempt=attempt, listen_address=rec["listen_address"], target_port=config.target_port)
            proxy = ManagedProxy(build_proxy_command(config, port), config.proxy_script.parent, logger.run_dir / rec["proxy_log"])
            proxy.start()
            rec["proxy_pid"] = proxy.proc.pid if proxy.proc is not None else None
            proxy.wait_ready(port, config.ready_timeout)
            rec["proxy_ready"] = True
            logger.emit("INFO", "proxy_ready", attempt=attempt, endpoint=rec["listen_address"], proxy_pid=rec["proxy_pid"])
            session = RfbSession(LOOPBACK, port, config.connect_timeout, config.rfb_timeout, config.release_timeout)
            session.connect()
            desktop = session.handshake()
            rec["desktop"] = desktop
            rec["guest_bytes"] = session.guest_bytes
            logger.emit("INFO", "rfb_ready", attempt=attempt, desktop=desktop, guest_bytes=session.guest_bytes)
            validate_targets(actions, desktop["width"], desktop["height"])
            error, release = run_actions_safely(session, actions, config, notify, sleeper)
            last_release = release
            rec["release"] = release
            rec["pointer_packets"] = session.pointer_packets
            rec["guest_bytes"] = session.guest_bytes
            logger.emit("INFO", "session_release", attempt=attempt, required=release["required"], delivered=release["delivered"], error=release.get("error"))
            if isinstance(error, KeyboardInterrupt):
                rec.update(status="interrupted", reason="keyboard_interrupt")
                result.update(ok=False, exit_code=EXIT_INTERRUPTED, status="interrupted", message="touch plan interrupted; release status recorded")
            elif error is not None:
                detail = str(error) if isinstance(error, TouchIOError) else f"{type(error).__name__}: {error}"
                rec.update(status="touch_error", reason=getattr(error, "reason", "action_error"), detail=detail)
                result.update(ok=False, exit_code=EXIT_TOUCH, status="touch_error", message=f"action failed after pointer input began: {detail}")
            elif release["required"] and not release["delivered"]:
                rec.update(status="touch_error", reason="release_not_delivered", detail=release.get("error"))
                result.update(ok=False, exit_code=EXIT_TOUCH, status="touch_error", message="touch plan finished but final release was not delivered")
            else:
                rec["status"] = "ok"
                result.update(ok=True, exit_code=EXIT_OK, status="ok", message="touch plan sent; final left-button release delivered")
            break
        except AttemptFailure as exc:
            rec.update(status="stale", reason=exc.reason, guest_bytes=exc.guest_bytes, detail=exc.detail)
            logger.emit("WARNING", "attempt_stale", attempt=attempt, reason=exc.reason, guest_bytes=exc.guest_bytes, detail=exc.detail)
            if attempt == config.max_attempts:
                result.update(
                    ok=False, exit_code=EXIT_STALE, status="stale_exhausted",
                    message=f"no RFB touch session after {config.max_attempts} attempts: {exc}",
                )
        except ProtocolError as exc:
            rec.update(status="protocol_error", reason=exc.reason, guest_bytes=exc.guest_bytes, detail=str(exc))
            result.update(ok=False, exit_code=EXIT_PROTOCOL, status="protocol_error", message=f"RFB protocol error: {exc}")
            logger.emit("ERROR", "protocol_error", attempt=attempt, reason=exc.reason, guest_bytes=exc.guest_bytes, detail=str(exc))
            break
        except UsageError as exc:
            rec.update(status="invalid_target", reason=exc.reason, detail=str(exc))
            result.update(ok=False, exit_code=EXIT_USAGE, status="invalid_plan", message=str(exc))
            logger.emit("ERROR", "invalid_target", attempt=attempt, reason=exc.reason, detail=str(exc))
            break
        except DriverError as exc:
            rec.update(status="error", reason=exc.reason, detail=str(exc))
            result.update(ok=False, exit_code=EXIT_INTERNAL, status="internal_error", message=str(exc))
            logger.emit("ERROR", "driver_error", attempt=attempt, reason=exc.reason, detail=str(exc))
            break
        except Exception as exc:
            detail = f"{type(exc).__name__}: {exc}"
            rec.update(status="internal_error", reason="unexpected_error", detail=detail)
            result.update(ok=False, exit_code=EXIT_INTERNAL, status="internal_error", message=detail)
            logger.emit("ERROR", "unexpected_error", attempt=attempt, detail=detail)
            break
        finally:
            rec["proxy_stop"] = _stop_and_close(proxy, session, config.stop_timeout)
            rec["elapsed_ms"] = round((time.monotonic() - started) * 1000, 1)
            logger.emit("INFO", "attempt_end", attempt=attempt, status=rec["status"], reason=rec.get("reason"), proxy_pid=rec.get("proxy_pid"), proxy_forced=rec["proxy_stop"].get("forced"))
    if last_release is not None:
        combined = dict(last_release)
        recovery: dict[str, Any] | None = None
        if combined["required"] and not combined["delivered"]:
            recovery = _recover_release(config, logger, result, combined["position"], used_ports)
            combined["original_delivery"] = False
            combined["delivered"] = recovery["delivered"]
            combined["recovery"] = recovery
            if not recovery["delivered"]:
                result["exit_code"] = EXIT_TOUCH
                if result["status"] == "interrupted":
                    result["status"] = "release_failed"
                    result["message"] = "touch plan interrupted and left-button release could not be delivered"
        result["release"] = combined
    result["guest_bytes_total"] = sum(int(item.get("guest_bytes", 0)) for item in result["attempts"])
    result["release_guest_bytes_total"] = sum(int(item.get("guest_bytes", 0)) for item in result["release_attempts"])
    logger.emit("INFO", "run_end", ok=result["ok"], exit_code=result["exit_code"], status=result["status"], attempts=len(result["attempts"]), release_attempts=len(result["release_attempts"]))
    return result


class _Parser(argparse.ArgumentParser):
    def error(self, message: str) -> None:
        raise UsageError(message)


def build_parser() -> argparse.ArgumentParser:
    parser = _Parser(description="Launch a fresh host RFB proxy per attempt and deliver a left-button touch plan.")
    source = parser.add_mutually_exclusive_group(required=True)
    source.add_argument("--plan", metavar="JSON", help="JSON plan path, or - for stdin (use '--plan -' for stdin)")
    source.add_argument("--tap", nargs=2, metavar=("X", "Y"), help="one left-button tap")
    source.add_argument("--swipe", nargs=5, metavar=("X1", "Y1", "X2", "Y2", "SECONDS"), help="one linear left-button swipe")
    source.add_argument("--hold", nargs=3, metavar=("X", "Y", "SECONDS"), help="one left-button hold")
    parser.add_argument("--port", required=True, metavar="LABEL", help="port label forwarded to --proxy (a real lab port label, or a mock label)")
    parser.add_argument("--python", default=sys.executable, help="Python executable used for the proxy subprocess")
    parser.add_argument("--proxy", default=str(DEFAULT_PROXY), help="proxy script (default: existing t168 host proxy)")
    parser.add_argument("--proxy-arg", action="append", default=[], metavar="ARG", help="extra proxy subprocess argument; repeat as needed for mock adapters")
    parser.add_argument("--attempts", type=int, default=4, help="total execute attempts (default 4; each uses a new port and proxy)")
    parser.add_argument("--ready-timeout", type=float, default=10.0, help="seconds to wait for the proxy ready line")
    parser.add_argument("--connect-timeout", type=float, default=3.0, help="seconds to connect to the loopback listener")
    parser.add_argument("--rfb-timeout", type=float, default=8.0, help="seconds for each pre-touch RFB receive/send")
    parser.add_argument("--release-timeout", type=float, default=1.0, help="seconds for each same-socket release write")
    parser.add_argument("--stop-timeout", type=float, default=2.0, help="graceful proxy exit wait before forcing the process tree down")
    parser.add_argument("--tap-seconds", type=float, default=0.08, help="tap down-to-up delay")
    parser.add_argument("--swipe-release-gap", type=float, default=0.06, help="delay from last swipe motion to release")
    parser.add_argument("--settle-seconds", type=float, default=0.30, help="post-release delay after each action")
    parser.add_argument("--log-dir", default=str(DEFAULT_LOG_DIR), help="parent directory for a new run log directory")
    parser.add_argument("--dry-run", action="store_true", help="validate plan/config and show the command without launching anything")
    return parser


def parse_cli(argv: Sequence[str] | None = None) -> tuple[Config, list[dict[str, Any]]]:
    args = build_parser().parse_args(argv)
    if args.plan is not None:
        try:
            text = sys.stdin.read() if args.plan == "-" else Path(args.plan).read_text(encoding="utf-8-sig")
            payload = json.loads(text)
        except (OSError, UnicodeError, json.JSONDecodeError) as exc:
            raise UsageError(f"could not read JSON plan {args.plan}: {exc}", "invalid_plan") from exc
    elif args.tap is not None:
        payload = {"type": "tap", "x": args.tap[0], "y": args.tap[1]}
    elif args.swipe is not None:
        payload = dict(zip(("type", "x1", "y1", "x2", "y2", "seconds"), ("swipe", *args.swipe)))
    else:
        payload = dict(zip(("type", "x", "y", "seconds"), ("hold", *args.hold)))
    actions = normalize_plan(payload)
    python_executable = args.python if Path(args.python).is_file() else (shutil.which(args.python) or args.python)
    config = Config(
        proxy_script=Path(args.proxy).expanduser().resolve(), target_port=args.port, python_executable=python_executable,
        proxy_args=tuple(args.proxy_arg), max_attempts=args.attempts, ready_timeout=args.ready_timeout,
        connect_timeout=args.connect_timeout, rfb_timeout=args.rfb_timeout, release_timeout=args.release_timeout,
        stop_timeout=args.stop_timeout, tap_seconds=args.tap_seconds, swipe_release_gap=args.swipe_release_gap,
        settle_seconds=args.settle_seconds, log_dir=Path(args.log_dir).expanduser().resolve(), dry_run=args.dry_run,
    )
    validate_config(config)
    return config, actions


def _write_result(logger: RunLogger, result: dict[str, Any]) -> None:
    text = json.dumps(result, ensure_ascii=False, indent=2) + "\n"
    temporary = logger.result_path.with_name(logger.result_path.name + ".tmp")
    temporary.write_text(text, encoding="utf-8")
    os.replace(temporary, logger.result_path)


def _raise_interrupt(signum: int, frame: Any) -> None:
    del signum, frame
    raise KeyboardInterrupt


def main(argv: Sequence[str] | None = None) -> int:
    for stream in (sys.stdout, sys.stderr):
        try:
            stream.reconfigure(encoding="utf-8", errors="replace")
        except (AttributeError, OSError, ValueError):
            pass
    stream = sys.stderr
    try:
        config, actions = parse_cli(argv)
    except UsageError as exc:
        result = {"schema_version": 1, "ok": False, "exit_code": EXIT_USAGE, "status": exc.reason, "message": str(exc)}
        print(json.dumps(result, ensure_ascii=False, separators=(",", ":")), flush=True)
        print(f"rfb_do: {exc}", file=stream, flush=True)
        return EXIT_USAGE
    try:
        logger = RunLogger(config.log_dir, stream=stream)
    except OSError as exc:
        result = {"schema_version": 1, "ok": False, "exit_code": EXIT_USAGE, "status": "log_dir_error", "message": str(exc)}
        print(json.dumps(result, ensure_ascii=False, separators=(",", ":")), flush=True)
        print(f"rfb_do: {exc}", file=stream, flush=True)
        return EXIT_USAGE
    previous_handler: Any = None
    try:
        previous_handler = signal.signal(signal.SIGTERM, _raise_interrupt)
    except (AttributeError, ValueError, OSError):
        pass
    try:
        try:
            result = run_driver(config, actions, logger)
        except BaseException as exc:
            detail = f"{type(exc).__name__}: {exc}"
            logger.emit("ERROR", "fatal_error", detail=detail)
            result = {
                "schema_version": 1, "ok": False, "exit_code": EXIT_INTERRUPTED if isinstance(exc, KeyboardInterrupt) else EXIT_INTERNAL,
                "status": "interrupted" if isinstance(exc, KeyboardInterrupt) else "internal_error", "message": detail,
                "run_id": logger.run_id, "logs": {"dir": str(logger.run_dir), "events": str(logger.events_path), "result": str(logger.result_path)},
            }
    finally:
        if previous_handler is not None:
            signal.signal(signal.SIGTERM, previous_handler)
    try:
        _write_result(logger, result)
    except OSError as exc:
        logger.emit("ERROR", "result_write_error", detail=str(exc))
    finally:
        logger.close()
    print(json.dumps(result, ensure_ascii=False, separators=(",", ":")), flush=True)
    return int(result["exit_code"])


if __name__ == "__main__":
    raise SystemExit(main())
