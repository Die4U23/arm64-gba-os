#!/usr/bin/env python3
"""QMP connection for screen capture and separate key-down/key-up events."""
import json
import socket
import time
from pathlib import Path


class GuestNotRunning(RuntimeError):
    """QEMU rejected a key event because the virtual CPU is already stopped."""


class QMP:
    def __init__(self, path, timeout=5):
        self.timeout = timeout
        self.socket = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
        self.socket.settimeout(timeout)
        deadline = time.monotonic() + timeout
        while True:
            try:
                self.socket.connect(str(path))
                break
            except (FileNotFoundError, ConnectionRefusedError):
                if time.monotonic() >= deadline:
                    self.socket.close()
                    raise
                time.sleep(0.02)
        self.stream = self.socket.makefile("rb")
        try:
            if "QMP" not in self._read():
                raise RuntimeError("missing QMP greeting")
            self.command("qmp_capabilities")
        except Exception:
            self.close()
            raise

    def _read(self):
        line = self.stream.readline()
        if not line:
            raise EOFError("QMP disconnected")
        return json.loads(line)

    def command(self, name, args=None):
        packet = {"execute": name, "arguments": args or {}}
        deadline = time.monotonic() + self.timeout
        self.socket.settimeout(self.timeout)
        self.socket.sendall(json.dumps(packet).encode() + b"\n")
        while True:
            remaining = deadline - time.monotonic()
            if remaining <= 0:
                raise TimeoutError(f"QMP {name}: response timed out")
            self.socket.settimeout(remaining)
            reply = self._read()
            if "error" in reply:
                reason = reply["error"]
                if name == "input-send-event" and reason.get("desc") == "VM not running":
                    raise GuestNotRunning(f"QMP {name}: {reason}")
                raise RuntimeError(f"QMP {name}: {reason}")
            if "return" in reply:
                return reply["return"]

    def screendump(self, path):
        target = Path(path).resolve()
        target.unlink(missing_ok=True)
        self.command("screendump", {"filename": str(target)})

    def key(self, qcode, down):
        self.command("input-send-event", {"events": [
            {"type": "key", "data": {"key": {"type": "qcode", "data": qcode}, "down": down}}
        ]})

    def close(self):
        self.stream.close()
        self.socket.close()
