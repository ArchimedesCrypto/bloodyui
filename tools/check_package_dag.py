#!/usr/bin/env python3
"""Enforce the acyclic package dependency DAG defined in docs/05-native-ui-and-roadmap.md."""

from __future__ import annotations

import pathlib
import re
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent

# Allowed direct internal dependencies per package (docs/05-native-ui-and-roadmap.md).
ALLOWED_DEPS: dict[str, set[str]] = {
    "bloody_core": set(),
    "bloody_gpu_hal": {"bloody_core"},
    "bloody_gpu_cuda": {"bloody_gpu_hal", "bloody_core"},
    "bloody_gpu_vulkan": {"bloody_gpu_hal", "bloody_core"},
    "bloody_gpu_metal": {"bloody_gpu_hal", "bloody_core"},
    "bloody_tensor": {"bloody_gpu_hal", "bloody_core"},
    "bloody_weights": {"bloody_tensor", "bloody_core"},
    "bloody_models": {"bloody_tensor", "bloody_weights", "bloody_core"},
    "bloody_samplers": {"bloody_tensor", "bloody_core"},
    "bloody_schema": {"bloody_core"},
    "bloody_workflow": {"bloody_schema", "bloody_core"},
    "bloody_graph": {"bloody_schema", "bloody_core"},
    "bloody_executor": {"bloody_graph", "bloody_schema", "bloody_core"},
    "bloody_plugin_abi": {"bloody_schema", "bloody_core"},
    "bloody_storage": {"bloody_core"},
    "bloody_nodes_core": {"bloody_graph", "bloody_schema", "bloody_tensor", "bloody_models", "bloody_samplers", "bloody_storage", "bloody_core"},
    "bloody_nodes_extras": {"bloody_nodes_core", "bloody_weights", "bloody_graph", "bloody_schema", "bloody_tensor", "bloody_models", "bloody_samplers", "bloody_storage", "bloody_core"},
    "bloody_plugin_host": {"bloody_plugin_abi", "bloody_graph", "bloody_tensor", "bloody_storage", "bloody_core"},
    "bloody_protocol": {"bloody_schema", "bloody_workflow", "bloody_core"},
    "bloody_runtime": {"bloody_executor", "bloody_nodes_core", "bloody_nodes_extras", "bloody_plugin_host", "bloody_storage", "bloody_protocol", "bloody_tensor", "bloody_core"},
    "bloody_server": {"bloody_runtime", "bloody_protocol", "bloody_storage", "bloody_core"},
    "bloody_client": {"bloody_protocol", "bloody_core"},
    "bloody_preview_bridge": {"bloody_gpu_hal", "bloody_core"},
    "bloody_ui_native": {"bloody_workflow", "bloody_schema", "bloody_protocol", "bloody_preview_bridge", "bloody_core"},
    "bloody_verify_models": {"bloody_graph", "bloody_executor", "bloody_gpu_hal", "bloody_preview_bridge", "bloody_core"},
    "bloody_cli": {
        "bloody_core", "bloody_gpu_hal", "bloody_gpu_cuda", "bloody_gpu_vulkan", "bloody_gpu_metal",
        "bloody_tensor", "bloody_weights", "bloody_models", "bloody_samplers", "bloody_workflow", "bloody_nodes_core",
        "bloody_runtime",
    },
    "bloody_server_app": {"bloody_server", "bloody_gpu_cuda", "bloody_gpu_vulkan", "bloody_gpu_metal", "bloody_core"},
    "bloody_desktop": {
        "bloody_ui_native", "bloody_runtime", "bloody_client", "bloody_preview_bridge",
        "bloody_gpu_cuda", "bloody_gpu_vulkan", "bloody_gpu_metal", "bloody_core",
    },
    "bloody_plugin_worker": {"bloody_plugin_abi", "bloody_plugin_host", "bloody_core"},
}

NAME_RE = re.compile(r'\bname\s*:\s*"([^"]+)"')
DEP_RE = re.compile(r'Dep\s*\{[^}]*\bname\s*:\s*"([^"]+)"')
MEMBER_RE = re.compile(r'"([^"]+)"')


def parse_workspace_members(ws_path: pathlib.Path) -> list[pathlib.Path]:
    text = ws_path.read_text(encoding="utf-8")
    m = re.search(r"members\s*:\s*\[([^\]]*)\]", text, re.S)
    if not m:
        raise ValueError(f"No members array found in {ws_path}")
    return [ROOT / rel for rel in MEMBER_RE.findall(m.group(1))]


def parse_package(pkg_dir: pathlib.Path) -> tuple[str, list[str]]:
    manifest = pkg_dir / "package.blood"
    text = manifest.read_text(encoding="utf-8")
    m = NAME_RE.search(text)
    if not m:
        raise ValueError(f"Missing package name in {manifest}")
    pkg_name = m.group(1)
    deps = DEP_RE.findall(text)
    return pkg_name, deps


def detect_cycles(graph: dict[str, set[str]]) -> list[list[str]]:
    state: dict[str, int] = {}  # 0=unvisited, 1=visiting, 2=done
    stack: list[str] = []
    cycles: list[list[str]] = []

    def dfs(u: str) -> None:
        state[u] = 1
        stack.append(u)
        for v in sorted(graph.get(u, ())):
            if v not in graph:
                continue
            st = state.get(v, 0)
            if st == 1:
                idx = stack.index(v)
                cycles.append(stack[idx:] + [v])
            elif st == 0:
                dfs(v)
        stack.pop()
        state[u] = 2

    for node in sorted(graph):
        if state.get(node, 0) == 0:
            dfs(node)
    return cycles


def main() -> int:
    members = parse_workspace_members(ROOT / "workspace.blood")
    internal_graph: dict[str, set[str]] = {}
    errors: list[str] = []

    parsed = [parse_package(d) for d in members]
    internal_names = {name for name, _ in parsed}

    for name, deps in parsed:
        internal_deps = {d for d in deps if d in internal_names}
        internal_graph[name] = internal_deps
        if name not in ALLOWED_DEPS:
            errors.append(f"Undeclared workspace package '{name}' missing from ALLOWED_DEPS")
            continue
        illegal = internal_deps - ALLOWED_DEPS[name]
        for bad in sorted(illegal):
            errors.append(f"Illegal dependency edge: {name} -> {bad}")

    for cyc in detect_cycles(internal_graph):
        errors.append("Dependency cycle detected: " + " -> ".join(cyc))

    if errors:
        for e in errors:
            print(f"ERROR: {e}", file=sys.stderr)
        return 1

    print(f"OK: verified {len(internal_graph)} workspace packages; DAG is acyclic and matches blueprint boundaries.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
