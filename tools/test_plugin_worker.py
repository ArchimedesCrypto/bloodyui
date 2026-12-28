"""Exercise the worker and compiled native gain example from the repo root."""
import os
import struct
import subprocess


def test_worker():
    worker = os.path.abspath("target/bloody-plugin-worker.exe")
    plugin = os.path.abspath("plugins/examples/native_gain_node/node.dll")
    command = [worker, "--trusted", plugin]
    frame = struct.pack("<IQI", 17, 123, 4) + b"gain\x17"
    result = subprocess.run(command, input=frame * 2, capture_output=True, timeout=10, check=True)
    assert result.stdout == (struct.pack("<II", 5, 0) + b".") * 2
    for args, data in [([worker, plugin], frame), (command, frame[:-1]), (command, b"\xff"*4)]:
        result = subprocess.run(args, input=data, capture_output=True, timeout=10)
        assert result.returncode == 2 and not result.stdout


if __name__ == "__main__":
    test_worker()
