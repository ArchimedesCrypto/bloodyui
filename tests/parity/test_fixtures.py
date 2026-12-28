"""Offline integrity and cross-format checks for the frozen parity baseline."""
import hashlib
import json
from pathlib import Path
import struct
import unittest

ROOT = Path(__file__).parent


def load(name):
    return json.loads((ROOT / name).read_text(encoding="utf-8"))


class ParityFixtures(unittest.TestCase):
    def test_manifest(self):
        manifest = load("manifest.json")
        self.assertEqual(manifest["schema_version"], 1)
        self.assertEqual(set(manifest["fixtures"]), {
            p.relative_to(ROOT).as_posix() for p in ROOT.glob("*/*.json")
        })
        for path, entry in manifest["fixtures"].items():
            with self.subTest(path=path):
                data = (ROOT / path).read_text(encoding="utf-8").encode()
                self.assertEqual(hashlib.sha256(data).hexdigest(), entry["sha256"])
                self.assertEqual(entry["schema_version"], 1)
                json.loads(data)

    def test_prompt_matches_workflow_and_schema(self):
        schemas = load("protocol/object_info_tier0.json")
        prompt = load("workflows/sd15_txt2img_api.json")
        graph = load("workflows/sd15_txt2img_workflow.json")
        nodes = {n["id"]: n for n in graph["nodes"]}
        self.assertEqual(set(prompt), set(map(str, nodes)))
        self.assertEqual(set(schemas), {n["type"] for n in nodes.values()})
        links = {link[0]: link[1:] for link in graph["links"]}
        self.assertEqual(len(links), 9)
        for node_id, node in nodes.items():
            api = prompt[str(node_id)]
            schema = schemas[node["type"]]
            self.assertEqual(api["class_type"], node["type"])
            required = schema["input"]["required"]
            self.assertEqual(schema["input_order"]["required"], list(required))
            self.assertEqual(set(api["inputs"]), set(required))
            widgets = []
            for key, value in api["inputs"].items():
                if isinstance(value, list):
                    continue
                choices = required[key][0]
                if isinstance(choices, list):
                    self.assertIn(value, choices)
                widgets.append(value)
                if key == "seed":
                    widgets.append("fixed")
            self.assertEqual(widgets, node.get("widgets_values", []))
            for index, port in enumerate(node.get("inputs", [])):
                src, slot, dst, target, kind = links.pop(port["link"])
                self.assertEqual((dst, target, kind), (node_id, index, port["type"]))
                self.assertIn(port["link"], nodes[src]["outputs"][slot]["links"])
                self.assertEqual(schemas[nodes[src]["type"]]["output"][slot], kind)
                self.assertEqual(required[port["name"]][0], kind)
                self.assertEqual(api["inputs"][port["name"]], [str(src), slot])
        self.assertFalse(links)
        sd = load("tensors/numerical_tolerances.json")["sd15"]
        for key in ("seed", "steps"):
            self.assertEqual(sd[key], prompt["3"]["inputs"][key])

    def test_binary_frames(self):
        vectors = load("protocol/ws_events.json")["binary"]
        self.assertCountEqual([v["event"] for v in vectors], [1, 1, 3, 3, 4])
        for v in vectors:
            data = bytes.fromhex(v["hex"])
            event, = struct.unpack(">I", data[:4])
            self.assertEqual(event, v["event"])
            data = data[4:]
            if event == 1:
                code, = struct.unpack(">I", data[:4])
                self.assertEqual({1: "JPEG", 2: "PNG"}[code], v["format"])
                self.assertTrue(data[4:].startswith(
                    b"\xff\xd8" if code == 1 else b"\x89PNG\r\n\x1a\n"))
            elif event == 3:
                for key in ("prompt_id", "node_id"):
                    if v[key] is not None:
                        size, = struct.unpack(">I", data[:4])
                        self.assertEqual(data[4:4 + size].decode(), v[key])
                        data = data[4 + size:]
                self.assertEqual(data.decode(), v["text"])
            else:
                size, = struct.unpack(">I", data[:4])
                self.assertEqual(json.loads(data[4:4 + size]), v["metadata"])
                self.assertTrue(data[4 + size:].startswith(b"\x89PNG\r\n\x1a\n"))


if __name__ == "__main__":
    unittest.main()
