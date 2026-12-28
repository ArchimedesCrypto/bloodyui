"""Exercise the pinned ComfyUI frontend distribution and the native HTTP/WS server.

Run fetch_frontend.ps1 and build bloody-server first. Uses only the standard library.
"""

from __future__ import annotations

import hashlib
import json
import os
import struct
import subprocess
import tempfile
import zipfile
import zlib
from contextlib import ExitStack
from html.parser import HTMLParser
from http.client import HTTPConnection
from pathlib import Path
from urllib.parse import urlencode, urljoin

from check_server_wire import ROOT, connect, read_frame

BUNDLE = ROOT / "target/comfyui_frontend_v1.62.4"
WHEEL = ROOT / "target/comfyui_frontend_package-1.62.4-py3-none-any.whl"
WORKFLOWS = ROOT / "tests/parity/workflows"
TYPES = {
    ".html": "text/html", ".js": "text/javascript", ".mjs": "text/javascript",
    ".css": "text/css", ".json": "application/json", ".wasm": "application/wasm",
    ".woff2": "font/woff2", ".svg": "image/svg+xml", ".png": "image/png",
    ".ico": "image/x-icon", ".woff": "font/woff", ".ttf": "font/ttf",
    ".eot": "application/vnd.ms-fontobject", ".txt": "text/plain",
    ".webm": "video/webm", ".webp": "image/webp",
}


class Client:
    def __init__(self, port):
        self.port = port
        self.origin = f"http://127.0.0.1:{port}"

    def request(self, path, method="GET", data=None, headers=None, expected=(200,)):
        conn = HTTPConnection("127.0.0.1", self.port, timeout=60)
        try:
            conn.request(method, path, data, {"Origin": self.origin, **(headers or {})})
            response = conn.getresponse()
            body = response.read()
            assert response.status in expected, (method, path, response.status, body[:300])
            if response.status < 400:
                assert response.headers["Access-Control-Allow-Origin"] == self.origin
                assert response.headers["X-Content-Type-Options"] == "nosniff"
            return response.headers, body
        finally:
            conn.close()

    def api(self, path, data=None):
        body = json.dumps(data).encode() if data is not None else None
        headers, raw = self.request("/api/" + path, "POST" if body else "GET", body,
                                    {"Content-Type": "application/json", "Comfy-User": "default"})
        assert headers.get_content_type() == "application/json", path
        return json.loads(raw)


class References(HTMLParser):
    def __init__(self):
        super().__init__()
        self.paths = set()

    def handle_starttag(self, tag, attrs):
        if tag in ("link", "script"):
            ref = dict(attrs).get("src" if tag == "script" else "href")
            if ref:
                self.paths.add(urljoin("/", ref))


def frontend(client):
    assert hashlib.sha256(WHEEL.read_bytes()).hexdigest() == (
        "1443289248527d0ae69784f4b454c43dfd0a095e608007ee1bcf4436ab556c77"
    )
    with zipfile.ZipFile(WHEEL) as archive:
        prefix = "comfyui_frontend_package/static/"
        files = ["/" + name[len(prefix):] for name in archive.namelist()
                 if name.startswith(prefix) and not name.endswith("/")]
        refs = References()
        refs.feed(archive.read(prefix + "index.html").decode())
        assert {".js", ".css"} <= {Path(path).suffix for path in refs.paths}
        paths = refs.paths | {"/"} | set(files)
        for path in sorted(paths):
            mime = TYPES[Path(path).suffix or ".html"]
            headers, body = client.request(path)
            assert headers.get_content_type() == mime, (path, headers)
            name = "index.html" if path == "/" else path[1:]
            expected = b"" if path == "/user.css" else archive.read(prefix + name)
            assert body == expected, path
            assert headers["Cache-Control"] == "no-cache" and headers["ETag"], path
            if path != "/" and path not in refs.paths:
                continue
            cached, empty = client.request(path, headers={"If-None-Match": headers["ETag"]}, expected=(304,))
            assert cached["ETag"] == headers["ETag"] and empty == b""
    client.request("/api/index.html", expected=(404,))
    client.request("/api/unknown", expected=(404,))
    headers, _ = client.request("/api/prompt", "OPTIONS", headers={
        "Access-Control-Request-Method": "POST",
        "Access-Control-Request-Headers": "comfy-user,content-type",
    }, expected=(204,))
    assert "POST" in headers["Access-Control-Allow-Methods"]
    assert "comfy-user" in headers["Access-Control-Allow-Headers"].lower()
    denied, _ = client.request("/api/features", headers={"Origin": "https://example.org"}, expected=(400, 403))
    assert not denied["Access-Control-Allow-Origin"]
    print(f"PASS ComfyUI_frontend v1.62.4, {len(files)} files, {len(refs.paths)} HTML references, MIME, ETag/304, CORS, API 404")


def startup(client):
    shapes = {
        "features": dict, "system_stats": dict, "object_info": dict, "embeddings": list,
        "extensions": list, "models": list, "settings": dict, "users": dict, "userdata": list,
        "v2/userdata": list, "workflow_templates": dict, "node_replacements": list,
        "global_subgraphs": list, "default_workflow": dict, "i18n": dict, "queue": dict,
        "history": dict, "jobs": dict,
    }
    data = {}
    for path, kind in shapes.items():
        data[path] = client.api(path)
        assert isinstance(data[path], kind), (path, data[path])
    flags = data["features"]
    assert flags["supports_preview_metadata"] is True and flags["server_boot_id"]
    stats = data["system_stats"]
    assert stats["system"]["comfyui_version"] == "0.50.0" and isinstance(stats["devices"], list)
    for device in stats["devices"]:
        assert isinstance(device["name"], str) and device["vram_total"] >= device["vram_free"] >= 0
    assert data["users"]["storage"] == "server" and isinstance(data["users"]["users"], dict)
    assert "checkpoints" in data["models"] and all(isinstance(x, str) for x in data["models"])
    assert data["queue"] == {"queue_running": [], "queue_pending": []}
    assert data["jobs"]["jobs"] == [] and data["jobs"]["pagination"]["total"] == 0
    for key in ("history", "userdata", "v2/userdata", "settings", "embeddings", "extensions",
                "workflow_templates", "node_replacements", "global_subgraphs", "i18n"):
        assert not data[key], key
    nodes = data["object_info"]
    assert len(nodes) == 43
    for name, spec in nodes.items():
        assert spec["name"] == name and isinstance(spec["input"], dict)
        assert isinstance(spec["output_node"], bool) and isinstance(spec["output"], list)
        assert len(spec["output"]) == len(spec["output_name"]) == len(spec["output_is_list"])
    assert nodes["SaveImage"]["output_node"] and "tiny-sd15" in json.dumps(nodes["CheckpointLoaderSimple"])
    assert data["default_workflow"]
    for node in data["default_workflow"].values():
        assert node["class_type"] in nodes and isinstance(node["inputs"], dict)
    print(f"PASS {len(shapes)} startup routes, {len(nodes)} node schemas, CUDA devices={len(stats['devices'])}")


def png(data):
    assert data[:8] == b"\x89PNG\r\n\x1a\n"
    pos, metadata, compressed = 8, {}, bytearray()
    while pos < len(data):
        size, kind = struct.unpack_from(">I4s", data, pos)
        end = pos + 8 + size
        chunk = data[pos+8:end]
        assert zlib.crc32(data[pos+4:end]) == struct.unpack_from(">I", data, end)[0]
        pos = end + 4
        if kind == b"IHDR":
            width, height, depth, color = struct.unpack_from(">IIBB", chunk)
            assert width and height and depth == 8 and color in (2, 6)
        elif kind == b"IDAT":
            compressed.extend(chunk)
        elif kind == b"iTXt":
            key, value = chunk.split(b"\x00" * 5, 1)
            metadata[key.decode()] = json.loads(value)
        elif kind == b"IEND":
            assert pos == len(data)
            assert len(zlib.decompress(compressed)) == height * (1 + width * (4 if color == 6 else 3))
            return metadata
    raise AssertionError("missing PNG end chunk")


def uploads(client, image):
    for kind in ("image", "mask"):
        form = bytearray()
        if kind == "mask":
            form.extend(b'--test\r\nContent-Disposition: form-data; name="original_ref"\r\n\r\n'
                        b'{"filename":"image.png","type":"input"}\r\n')
        form.extend(f'--test\r\nContent-Disposition: form-data; name="image"; filename="{kind}.png"\r\n'
                    'Content-Type: image/png\r\n\r\n'.encode())
        form.extend(image + b"\r\n--test--\r\n")
        _, raw = client.request("/api/upload/" + kind, "POST", form,
                                {"Content-Type": "multipart/form-data; boundary=test"})
        assert json.loads(raw) == {"name": f"{kind}.png", "type": "input", "subfolder": ""}
        png(client.request(f"/api/view?type=input&filename={kind}.png")[1])
    client.request("/api/view?filename=../../etc/passwd", expected=(400, 403, 404))
    print("PASS image and mask uploads, round-trip PNGs, traversal rejection")


def lifecycle(stream, job, terminal="execution_success"):
    events = []
    for _ in range(256):
        op, payload = read_frame(stream)
        if op == 0x82:
            tag, size = struct.unpack_from(">II", payload)
            assert tag in (3, 4)
            if tag == 4:
                meta = json.loads(payload[8:8+size])
                assert meta["prompt_id"] == job and meta["image_type"] == "image/png"
                png(payload[8+size:])
            events.append(tag)
            continue
        message = json.loads(payload)
        event, data = message["type"], message["data"]
        if event == "status" or (event == "executing" and data["node"] is None):
            continue
        assert data["prompt_id"] == job, message
        if event == "execution_cached":
            assert data["nodes"]
        events.append(event)
        if event in ("execution_success", "execution_interrupted", "execution_error"):
            assert event == terminal, message
            assert events[0] == "execution_start", events
            return events
    raise AssertionError((job, events))


def process_usage(server):
    """Sample Windows private bytes and outstanding kernel handles after warmup."""
    import ctypes as c
    from ctypes.wintypes import DWORD, HANDLE

    class Counters(c.Structure):
        _fields_ = [("size", DWORD), ("faults", DWORD)] + [
            (key, c.c_size_t) for key in ("peak_ws", "ws", "peak_paged", "paged",
                                         "peak_nonpaged", "nonpaged", "pagefile", "peak_pagefile", "private")
        ]

    handle = HANDLE(int(server._handle))
    memory, count = Counters(), DWORD()
    memory.size = c.sizeof(memory)
    if not c.windll.psapi.GetProcessMemoryInfo(handle, c.byref(memory), memory.size):
        raise c.WinError()
    if not c.windll.kernel32.GetProcessHandleCount(handle, c.byref(count)):
        raise c.WinError()
    return memory.private, count.value


def run(port, stack, server):
    client = Client(port)
    frontend(client)
    startup(client)
    sock, stream = connect(stack, port)
    sock.settimeout(120)
    hello = b'{"type":"feature_flags","data":{"supports_preview_metadata":true,"supports_progress_text_metadata":true}}'
    mask = os.urandom(4)
    sock.sendall(bytes([129, len(hello) | 128]) + mask + bytes(b ^ mask[i % 4] for i, b in enumerate(hello)))
    flags = json.loads(read_frame(stream)[1])
    assert flags["type"] == "feature_flags" and flags["data"]["supports_preview_metadata"] is True
    graph = json.loads((WORKFLOWS / "sd15_txt2img_api.json").read_bytes())
    workflow = json.loads((WORKFLOWS / "sd15_txt2img_workflow.json").read_bytes())
    graph["4"]["inputs"]["ckpt_name"] = "tiny-sd15"
    graph["5"]["inputs"].update(width=32, height=32)

    def submit():
        result = client.api("prompt", {"client_id": "smoke", "prompt": graph,
                                       "extra_data": {"extra_pnginfo": {"workflow": workflow}}})
        assert not result["node_errors"] and result["prompt_id"]
        return result["prompt_id"]

    job = submit()
    events = lifecycle(stream, job)
    assert events.index("executing") < events.index(4) < len(events) - 1 and "executed" in events
    entry = client.api("history/" + job)[job]
    assert entry["status"]["completed"] is True
    image = entry["outputs"]["9"]["images"][0]
    headers, data = client.request("/api/view?" + urlencode(image))
    assert headers.get_content_type() == "image/png"
    meta = png(data)
    assert meta["prompt"] == graph and meta["workflow"] == workflow
    assert "execution_cached" in lifecycle(stream, submit())
    print("PASS status, feature_flags, tiny-sd15 lifecycle, Event 4 preview, PNG prompt/workflow, cache hit")
    uploads(client, data)

    for action in ("interrupt", "jobs/cancel"):
        job = submit()
        if action == "interrupt":
            client.api(action, {"prompt_id": job})
        else:
            assert client.api(action, {"job_ids": [job]}) == {job: True}
        lifecycle(stream, job, "execution_interrupted")
        assert client.api("jobs/" + job)["status"] == "cancelled"
    print("PASS interrupt and jobs/cancel with terminal events")

    if os.name == "nt":
        before, handles = process_usage(server)
    jobs = [submit() for _ in range(20)]
    assert len(set(jobs)) == 20
    for job in jobs:
        lifecycle(stream, job)
    assert client.api("queue") == {"queue_running": [], "queue_pending": []}
    assert client.api("prompt")["exec_info"]["queue_remaining"] == 0
    completed = client.api("jobs?status=completed")["jobs"]
    assert {j["id"] for j in completed} >= set(jobs)
    history = client.api("history")
    for job in jobs:
        assert history[job]["status"]["completed"] is True
        assert history[job]["outputs"]["9"]["images"]
    assert client.api("internal/logs") == []
    if os.name == "nt":
        after, remaining = process_usage(server)
        # Allow for retained job records, SQLite pages and allocator arenas.
        assert remaining <= handles + 2 and after - before < 64 * 1024**2, (before, after, handles, remaining)
        print(f"PASS soak resource bounds, handles {handles} -> {remaining}, private bytes delta {after-before:+d}")
    print("PASS 20/20 queued prompts completed, persisted outputs, 0 pending/running, 0 storage errors")


def main():
    if not __debug__:
        raise RuntimeError("Run without -O to enable parity checks")
    exe = ROOT / "target" / ("bloody-server.exe" if os.name == "nt" else "bloody-server")
    with tempfile.TemporaryDirectory() as work, ExitStack() as stack:
        server = stack.enter_context(subprocess.Popen(
            [exe, "--front-end-root", BUNDLE, "--port", "0"], cwd=work,
            stdout=subprocess.PIPE, creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0),
        ))
        stack.callback(server.terminate)
        line = server.stdout.readline()
        assert line.startswith(b"bloodyUI listening on port "), line
        run(int(line.split()[-1]), stack, server)


if __name__ == "__main__":
    main()
