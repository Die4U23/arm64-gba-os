#!/usr/bin/env python3
"""QMP connection for screen capture and separate key-down/key-up events."""
import json
import socket
import time
from pathlib import Path


class QMP:
    def __init__(self, path, timeout=5):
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
        self.socket.sendall(json.dumps(packet).encode() + b"\n")
        while True:
            reply = self._read()
            if "error" in reply:
                raise RuntimeError(f"QMP {name}: {reply['error']}")
            if "return" in reply:
                return reply["return"]

    def screendump(self, path):
        self.command("screendump", {"filename": str(Path(path).resolve())})

    def key(self, qcode, down):
        self.command("input-send-event", {"events": [
            {"type": "key", "data": {"key": {"type": "qcode", "data": qcode}, "down": down}}
        ]})

    def close(self):
        self.stream.close()
        self.socket.close()
