#!/usr/bin/env python3
"""STM32F407 serial cache, HTTP service, and time synchronization gateway."""

from __future__ import annotations

import argparse
import json
import math
import queue
import signal
import sys
import threading
import time
from collections import deque
from dataclasses import asdict, dataclass
from datetime import datetime, timezone
from http import HTTPStatus
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
from typing import Any

try:
    import serial
    from serial.tools import list_ports
except ImportError:
    serial = None
    list_ports = None


STALE_SECONDS = 7.0
SYNC_TIMEOUT_SECONDS = 3.0
MAX_HISTORY = 180
PROBE = b"\xff" * 7


def iso_now() -> str:
    return datetime.now(timezone.utc).astimezone().isoformat(timespec="seconds")


def parse_line(raw: str) -> dict[str, Any] | None:
    line = raw.strip("\r\n")
    if line == "Hello World":
        return {"kind": "startup"}

    fields = line.split(",")
    if fields[0] == "ENV":
        if len(fields) != 5 or fields[4] != "OK":
            return None
        try:
            sequence = int(fields[1])
            temperature = float(fields[2])
            humidity = float(fields[3])
        except ValueError:
            return None
        if not 0 <= sequence <= 255:
            return None
        if not math.isfinite(temperature) or not math.isfinite(humidity):
            return None
        if not -40.0 <= temperature <= 80.0 or not 0.0 <= humidity <= 100.0:
            return None
        return {
            "kind": "env",
            "sequence": sequence,
            "temperature": temperature,
            "humidity": humidity,
        }

    if fields[0] == "ERR":
        if len(fields) != 3 or fields[1] != "DHT11":
            return None
        try:
            error_code = int(fields[2])
        except ValueError:
            return None
        if error_code <= 0:
            return None
        return {"kind": "err", "sensor": "DHT11", "error_code": error_code}

    if fields[0] == "ACK":
        if len(fields) != 2:
            return None
        try:
            count = int(fields[1])
        except ValueError:
            return None
        if not 0 <= count <= 255:
            return None
        return {"kind": "ack", "count": count}

    if fields[0] == "TIME":
        if len(fields) != 2 or fields[1] not in {"OK", "INVALID"}:
            return None
        return {"kind": "time", "value": fields[1]}

    return None


@dataclass
class Sample:
    sequence: int
    temperature: float
    humidity: float
    received_at: str


class DeviceCache:
    def __init__(self, stale_seconds: float = STALE_SECONDS) -> None:
        self.stale_seconds = stale_seconds
        self.lock = threading.RLock()
        self.connected = False
        self.port: str | None = None
        self.sensor_status = "WAITING"
        self.dht_error: int | None = None
        self.ack_count: int | None = None
        self.last_sequence: int | None = None
        self.last_message_at: str | None = None
        self.last_valid_at: str | None = None
        self.last_valid_monotonic: float | None = None
        self.last_sample: Sample | None = None
        self.history: deque[Sample] = deque(maxlen=MAX_HISTORY)
        self.sync: dict[str, Any] = {
            "state": "idle",
            "message": "尚未请求校时",
            "started_at": None,
            "completed_at": None,
        }

    def set_connection(self, connected: bool, port: str | None) -> None:
        with self.lock:
            self.connected = connected
            self.port = port
            if not connected and self.sync["state"] in {"pending", "running"}:
                self.sync = {
                    "state": "failed",
                    "message": "串口连接已断开",
                    "started_at": self.sync.get("started_at"),
                    "completed_at": iso_now(),
                }

    def begin_sync(self) -> bool:
        with self.lock:
            if not self.connected:
                return False
            if self.sync["state"] in {"pending", "running"}:
                return False
            self.sync = {
                "state": "pending",
                "message": "校时请求已排队",
                "started_at": None,
                "completed_at": None,
            }
            return True

    def mark_sync_running(self, message: str) -> None:
        with self.lock:
            self.sync = {
                "state": "running",
                "message": message,
                "started_at": iso_now(),
                "completed_at": None,
            }

    def finish_sync(self, success: bool, message: str) -> None:
        with self.lock:
            self.sync = {
                "state": "success" if success else "failed",
                "message": message,
                "started_at": self.sync.get("started_at"),
                "completed_at": iso_now(),
            }

    def update_sync_probe(self, position: int) -> None:
        with self.lock:
            self.sync["message"] = f"探测边界：TIME,INVALID 位于 ACK {position}"

    def ingest(self, raw: str, now_mono: float | None = None) -> dict[str, Any] | None:
        event = parse_line(raw)
        if event is None:
            return None

        now_mono = time.monotonic() if now_mono is None else now_mono
        with self.lock:
            self.last_message_at = iso_now()
            kind = event["kind"]

            if kind == "startup":
                self.sensor_status = "WAITING"
                self.dht_error = None
                self.last_sequence = None
                if self.sync["state"] not in {"pending", "running"}:
                    self.sync = {
                        "state": "idle",
                        "message": "检测到设备复位",
                        "started_at": None,
                        "completed_at": iso_now(),
                    }

            elif kind == "env":
                sequence = event["sequence"]
                if (
                    self.last_sequence is not None
                    and sequence != ((self.last_sequence + 1) & 0xFF)
                    and self.sync["state"] not in {"pending", "running"}
                ):
                    self.sync = {
                        "state": "idle",
                        "message": "样本序号不连续，已清除旧校时提示",
                        "started_at": None,
                        "completed_at": iso_now(),
                    }
                self.last_sequence = sequence
                sample = Sample(
                    sequence=sequence,
                    temperature=event["temperature"],
                    humidity=event["humidity"],
                    received_at=iso_now(),
                )
                self.last_sample = sample
                self.last_valid_at = sample.received_at
                self.last_valid_monotonic = now_mono
                self.history.append(sample)
                self.sensor_status = "OK"
                self.dht_error = None

            elif kind == "err":
                self.sensor_status = "ERR"
                self.dht_error = event["error_code"]

            elif kind == "ack":
                self.ack_count = event["count"]

        return event

    def snapshot(self, now_mono: float | None = None) -> dict[str, Any]:
        now_mono = time.monotonic() if now_mono is None else now_mono
        with self.lock:
            age = (
                None
                if self.last_valid_monotonic is None
                else max(0.0, now_mono - self.last_valid_monotonic)
            )
            stale = age is not None and age > self.stale_seconds
            return {
                "connected": self.connected,
                "port": self.port,
                "sensor_status": self.sensor_status,
                "dht_error": self.dht_error,
                "stale": stale,
                "stale_after_seconds": self.stale_seconds,
                "age_seconds": None if age is None else round(age, 1),
                "last_message_at": self.last_message_at,
                "last_valid_at": self.last_valid_at,
                "last_sample": (
                    None if self.last_sample is None else asdict(self.last_sample)
                ),
                "history": [asdict(item) for item in self.history],
                "ack_count": self.ack_count,
                "sync": dict(self.sync),
                "server_time": iso_now(),
            }


def make_date_packet(now: datetime | None = None) -> bytes:
    local = now or datetime.now().astimezone()
    return bytes(
        (
            local.year % 100,
            local.month,
            local.day,
            local.isoweekday(),
            local.hour,
            local.minute,
            local.second,
        )
    )


class SyncSession:
    """Implements probe, boundary cleanup, and actual-date confirmation."""

    def __init__(self, timeout_seconds: float = SYNC_TIMEOUT_SECONDS) -> None:
        self.timeout_seconds = timeout_seconds
        self.deadline = 0.0
        self.phase: str | None = None
        self.phase_ack_count = 0
        self.cleanup_expect = 0
        self.probe_position: int | None = None

    @property
    def active(self) -> bool:
        return self.phase is not None

    def start(self, now: float) -> bytes:
        self.deadline = now + self.timeout_seconds
        self.phase = "probe"
        self.phase_ack_count = 0
        self.cleanup_expect = 0
        self.probe_position = None
        return PROBE

    def expire(self, now: float) -> bool:
        return self.active and now >= self.deadline

    def cancel(self) -> None:
        self.phase = None

    def _send_actual(self, now: datetime | None = None) -> bytes:
        self.phase = "actual"
        self.phase_ack_count = 0
        return make_date_packet(now)

    def _finish_probe(self) -> tuple[bytes, dict[str, Any]]:
        position = self.probe_position
        outcome = {"probe_position": position}
        if position == 7:
            return self._send_actual(), outcome

        self.phase = "cleanup"
        self.phase_ack_count = 0
        self.cleanup_expect = int(position)
        return b"\xff" * self.cleanup_expect, outcome

    def handle(
        self, kind: str, value: str | None, now: float
    ) -> tuple[bytes, dict[str, Any] | None]:
        if not self.active:
            return b"", None
        if now >= self.deadline:
            self.phase = None
            return b"", {"done": True, "success": False, "reason": "三秒校时事务超时"}

        if kind == "ack":
            self.phase_ack_count += 1
            if (
                self.phase == "probe"
                and self.probe_position is not None
                and self.phase_ack_count >= 7
            ):
                outgoing, outcome = self._finish_probe()
                return outgoing, outcome
            return b"", None

        if kind != "time":
            return b"", None

        if self.phase == "probe":
            if self.probe_position is not None:
                return b"", None
            position = self.phase_ack_count
            if not 1 <= position <= 7:
                self.phase = None
                return b"", {
                    "done": True,
                    "success": False,
                    "reason": "探测阶段 TIME,INVALID 的位置无效",
                }
            self.probe_position = position
            if position < 7:
                return b"", {"probe_position": position}
            outgoing, outcome = self._finish_probe()
            return outgoing, outcome

        if self.phase == "cleanup":
            if self.phase_ack_count != self.cleanup_expect:
                self.phase = None
                return b"", {
                    "done": True,
                    "success": False,
                    "reason": "补齐字节数与探测位置不一致",
                }
            return self._send_actual(), {"cleanup_complete": True}

        if self.phase == "actual":
            success = value == "OK"
            self.phase = None
            return b"", {
                "done": True,
                "success": success,
                "reason": "实际日期包已确认" if success else "实际日期包被拒绝",
            }

        return b"", None


class SerialWorker(threading.Thread):
    def __init__(self, port: str, baud: int, cache: DeviceCache) -> None:
        super().__init__(name="serial-worker", daemon=True)
        self.requested_port = port
        self.baud = baud
        self.cache = cache
        self.requests: queue.Queue[str] = queue.Queue()
        self.stop_event = threading.Event()
        self.session = SyncSession()
        self.serial_handle: Any = None
        self.line_buffer = bytearray()
        self._request_lock = threading.Lock()

    def request_sync(self) -> bool:
        with self._request_lock:
            if not self.cache.begin_sync():
                return False
            self.requests.put("sync")
            return True

    def request_stop(self) -> None:
        self.stop_event.set()

    def _open_port(self) -> bool:
        if serial is None:
            return False
        try:
            serial_options = {
                "baudrate": self.baud,
                "timeout": 0.05,
                "write_timeout": 0.5,
            }
            if "://" in self.requested_port:
                self.serial_handle = serial.serial_for_url(
                    self.requested_port, **serial_options
                )
            else:
                self.serial_handle = serial.Serial(
                    self.requested_port, **serial_options
                )
            self.serial_handle.reset_input_buffer()
            self.line_buffer.clear()
            self.cache.set_connection(True, self.requested_port)
            print(f"[serial] connected: {self.requested_port} @ {self.baud}")
            return True
        except Exception as exc:  # serial errors differ between backends
            self.cache.set_connection(False, self.requested_port)
            print(f"[serial] waiting for {self.requested_port}: {exc}")
            return False

    def _close_port(self) -> None:
        if self.serial_handle is not None:
            try:
                self.serial_handle.close()
            except Exception:
                pass
        self.serial_handle = None
        self.session.cancel()
        self.cache.set_connection(False, self.requested_port)
        self.line_buffer.clear()

    def _start_requested_sync(self, now: float) -> None:
        try:
            self.requests.get_nowait()
        except queue.Empty:
            return
        if self.session.active:
            return
        if self.serial_handle is None:
            self.cache.finish_sync(False, "串口未连接")
            return
        probe = self.session.start(now)
        self.cache.mark_sync_running("正在发送 0xFF 探测包")
        try:
            self.serial_handle.write(probe)
            self.serial_handle.flush()
        except Exception as exc:
            self.session.cancel()
            self.cache.finish_sync(False, f"发送探测包失败：{exc}")

    def _handle_event(self, event: dict[str, Any], now: float) -> None:
        if event["kind"] == "startup" and self.session.active:
            self.session.cancel()
            self.cache.finish_sync(False, "校时过程中检测到设备复位")
            return

        kind = event["kind"]
        value = event.get("value")
        outgoing, outcome = self.session.handle(kind, value, now)
        if outgoing and self.serial_handle is not None:
            try:
                self.serial_handle.write(outgoing)
                self.serial_handle.flush()
            except Exception as exc:
                self.session.cancel()
                self.cache.finish_sync(False, f"发送校时数据失败：{exc}")
                return

        if outcome is None:
            return
        if "probe_position" in outcome:
            self.cache.update_sync_probe(outcome["probe_position"])
        if outcome.get("cleanup_complete"):
            self.cache.mark_sync_running("边界已恢复，正在发送真实日期")
        if outcome.get("done"):
            self.cache.finish_sync(outcome["success"], outcome["reason"])

    def _consume_bytes(self, data: bytes, now: float) -> None:
        for byte in data:
            if byte == 0x0A:
                if self.line_buffer:
                    raw = self.line_buffer.decode("ascii", errors="replace")
                    event = self.cache.ingest(raw, now)
                    if event is not None:
                        self._handle_event(event, now)
                    self.line_buffer.clear()
            elif byte != 0x0D:
                if len(self.line_buffer) < 4096:
                    self.line_buffer.append(byte)
                else:
                    self.line_buffer.clear()

    def run(self) -> None:
        while not self.stop_event.is_set():
            if self.serial_handle is None and not self._open_port():
                self.stop_event.wait(1.0)
                continue

            now = time.monotonic()
            self._start_requested_sync(now)
            if self.session.expire(now):
                self.session.cancel()
                self.cache.finish_sync(False, "三秒校时事务超时")

            try:
                waiting = self.serial_handle.in_waiting
                data = self.serial_handle.read(waiting if waiting else 1)
                if data:
                    self._consume_bytes(data, time.monotonic())
            except Exception as exc:
                self.cache.finish_sync(False, f"串口读取失败：{exc}")
                print(f"[serial] disconnected: {exc}")
                self._close_port()

        self._close_port()


class ApiHandler(BaseHTTPRequestHandler):
    cache: DeviceCache
    worker: SerialWorker
    static_dir: Path

    def log_message(self, fmt: str, *args: Any) -> None:
        print(f"[http] {self.address_string()} {fmt % args}")

    def _send_json(self, status: HTTPStatus, payload: dict[str, Any]) -> None:
        body = json.dumps(payload, ensure_ascii=False, allow_nan=False).encode("utf-8")
        self.send_response(status)
        self.send_header("Content-Type", "application/json; charset=utf-8")
        self.send_header("Content-Length", str(len(body)))
        self.send_header("Cache-Control", "no-store")
        self.end_headers()
        self.wfile.write(body)

    def _send_file(self, path: Path) -> None:
        if not path.is_file():
            self.send_error(HTTPStatus.NOT_FOUND)
            return
        content_types = {
            ".html": "text/html; charset=utf-8",
            ".css": "text/css; charset=utf-8",
            ".js": "application/javascript; charset=utf-8",
        }
        body = path.read_bytes()
        self.send_response(HTTPStatus.OK)
        self.send_header("Content-Type", content_types.get(path.suffix, "application/octet-stream"))
        self.send_header("Content-Length", str(len(body)))
        self.send_header("Cache-Control", "no-cache")
        self.end_headers()
        self.wfile.write(body)

    def do_GET(self) -> None:
        if self.path == "/api/data":
            self._send_json(HTTPStatus.OK, self.cache.snapshot())
            return
        if self.path in {"/", "/index.html"}:
            self._send_file(self.static_dir / "index.html")
            return
        if self.path in {"/app.js", "/styles.css"}:
            self._send_file(self.static_dir / self.path.lstrip("/"))
            return
        self.send_error(HTTPStatus.NOT_FOUND)

    def do_POST(self) -> None:
        length = int(self.headers.get("Content-Length", "0"))
        if length:
            self.rfile.read(min(length, 4096))
        if self.path != "/api/sync":
            self.send_error(HTTPStatus.NOT_FOUND)
            return
        if not self.cache.connected:
            self._send_json(
                HTTPStatus.CONFLICT,
                {"accepted": False, "reason": "串口未连接"},
            )
            return
        if not self.worker.request_sync():
            self._send_json(
                HTTPStatus.CONFLICT,
                {"accepted": False, "reason": "已有校时任务正在执行"},
            )
            return
        self._send_json(
            HTTPStatus.ACCEPTED,
            {"accepted": True, "state": "pending", "message": "校时请求已排队"},
        )


def make_server(host: str, port: int, cache: DeviceCache, worker: SerialWorker) -> ThreadingHTTPServer:
    Handler = type(
        "BoundApiHandler",
        (ApiHandler,),
        {
            "cache": cache,
            "worker": worker,
            "static_dir": Path(__file__).resolve().parent / "static",
        },
    )
    return ThreadingHTTPServer((host, port), Handler)


def list_serial_ports() -> int:
    if list_ports is None:
        print("pyserial 未安装。请先运行：py -m pip install -r requirements.txt")
        return 2
    ports = list(list_ports.comports())
    if not ports:
        print("未发现 COM 端口。")
        return 1
    for item in ports:
        print(f"{item.device}\t{item.description}\t{item.hwid}")
    return 0


def parse_args() -> argparse.Namespace:
    parser = argparse.ArgumentParser(description="STM32F407 温湿度与校时服务")
    parser.add_argument("port", nargs="?", help="开发板 USB 串口，例如 COM5")
    parser.add_argument("--port", dest="port_option", help="开发板 USB 串口")
    parser.add_argument("--baud", type=int, default=115200)
    parser.add_argument("--http-port", type=int, default=8765)
    parser.add_argument("--host", default="0.0.0.0")
    parser.add_argument("--list", action="store_true", help="列出串口后退出")
    return parser.parse_args()


def main() -> int:
    args = parse_args()
    if args.list:
        return list_serial_ports()
    if serial is None:
        print("pyserial 未安装。请先运行：py -m pip install -r requirements.txt")
        return 2

    port = args.port_option or args.port
    if not port:
        print("缺少串口参数。先运行 --list，再指定 COM 端口。", file=sys.stderr)
        return 2

    cache = DeviceCache()
    worker = SerialWorker(port, args.baud, cache)
    server = make_server(args.host, args.http_port, cache, worker)
    worker.start()

    def request_stop(_signum: int, _frame: Any) -> None:
        worker.request_stop()
        threading.Thread(target=server.shutdown, daemon=True).start()

    signal.signal(signal.SIGINT, request_stop)
    signal.signal(signal.SIGTERM, request_stop)

    print(f"[http] listening on http://0.0.0.0:{args.http_port}")
    print(f"[http] local:   http://127.0.0.1:{args.http_port}/")
    try:
        server.serve_forever(poll_interval=0.25)
    finally:
        worker.request_stop()
        worker.join(timeout=2)
        server.server_close()
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
