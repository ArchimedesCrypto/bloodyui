"""Black-box smoke test for the built server, using only Python's standard library."""

from __future__ import annotations

import base64
import json
import os
import pathlib
import socket
import subprocess
import tempfile
from contextlib import ExitStack
from typing import BinaryIO
from urllib.request import Request, urlopen

ROOT = pathlib.Path(__file__).resolve().parents[1]


def read_frame(stream: BinaryIO) -> tuple[int, bytes]:
    opcode, size = stream.read(2)
    assert opcode in (0x81, 0x82) and size < 128
    if size in (126, 127):
        size = int.from_bytes(stream.read(2 if size == 126 else 8), "big")
    assert size <= 16 * 1024 * 1024
    data = stream.read(size)
    assert len(data) == size
    return opcode, data


def connect(stack: ExitStack, port: int) -> tuple[socket.socket, BinaryIO]:
    sock = stack.enter_context(socket.create_connection(("127.0.0.1", port), timeout=20))
    key = base64.b64encode(os.urandom(16)).decode()
    sock.sendall((
        f"GET /ws?clientId=smoke HTTP/1.1\r\nHost: 127.0.0.1:{port}\r\n"
        "Upgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Version: 13\r\n"
        f"Sec-WebSocket-Key: {key}\r\n\r\n"
    ).encode())
    stream = stack.enter_context(sock.makefile("rb"))
    assert stream.readline().startswith(b"HTTP/1.1 101 ")
    while stream.readline().strip():
        pass
    status = json.loads(read_frame(stream)[1])
    assert status["type"] == "status" and status["data"]["sid"] == "smoke"
    return sock, stream


def run(port: int, stack: ExitStack) -> None:
    def fetch(path: str, data: dict | None = None) -> bytes:
        body = None if data is None else json.dumps(data).encode()
        req = Request(f"http://127.0.0.1:{port}{path}", data=body, headers={"Content-Type": "application/json"})
        with urlopen(req, timeout=20) as response:
            return response.read()

    assert b"bloodyUI" in fetch("/")
    assert len(json.loads(fetch("/api/object_info"))) == 43
    print("Devices", json.loads(fetch("/api/system_stats"))["devices"])
    _, prior = connect(stack, port)
    sock, stream = connect(stack, port)
    assert prior.read(1) == b""
    hello = b'{"type":"feature_flags","data":{"supports_preview_metadata":true,"supports_progress_text_metadata":true}}'
    mask = os.urandom(4)
    sock.sendall(bytes([129, len(hello) | 128]) + mask + bytes(b ^ mask[i % 4] for i, b in enumerate(hello)))
    assert json.loads(read_frame(stream)[1])["type"] == "feature_flags"
    graph = json.loads(fetch("/api/default_workflow"))
    for run_index in range(2):
        job = json.loads(fetch("/api/prompt", {"client_id": "smoke", "prompt": graph}))["prompt_id"]
        events = set()
        for _ in range(256):
            op, payload = read_frame(stream)
            if op == 0x81:
                name = json.loads(payload)["type"]
                events.add(name)
                assert name != "execution_error", payload
                if name == "execution_success":
                    break
            else:
                tag = int.from_bytes(payload[:4], "big")
                length = int.from_bytes(payload[4:8], "big")
                field = payload[8:8 + length]
                assert tag in (3, 4)
                if tag == 4:
                    assert json.loads(field)["prompt_id"] == job
                    assert payload[8 + length:].startswith(b"\x89PNG")
                else:
                    assert field.decode() == job
                events.add(tag)
        assert {"execution_start", "executing", "executed", "execution_success"} <= events
        if run_index == 0:
            assert {3, 4} <= events
        else:
            assert "execution_cached" in events
        result = json.loads(fetch("/api/history/" + job))[job]
        name = result["outputs"]["9"]["images"][0]["filename"]
        assert fetch("/view?filename=" + name).startswith(b"\x89PNG")
        assert json.loads(fetch("/api/jobs/" + job))["status"] == "completed"
        print("Verified", job, name)


def main() -> None:
    exe = ROOT / "target" / ("bloody-server.exe" if os.name == "nt" else "bloody-server")
    with tempfile.TemporaryDirectory() as work, ExitStack() as stack:
        server = stack.enter_context(subprocess.Popen(
            [exe, "--port", "0", "--front-end-root", ROOT / "web"], cwd=work,
            stdout=subprocess.PIPE, creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0),
        ))
        stack.callback(server.terminate)
        assert server.stdout is not None
        line = server.stdout.readline()
        assert line.startswith(b"bloodyUI listening on port "), line
        run(int(line.split()[-1]), stack)


if __name__ == "__main__":
    main()
