"""Validate both Blood catalogs and compile Vulkan 1.3 shaders with SDK tools."""
import re
import subprocess
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


def catalog(backend):
    text = (ROOT / "pkg" / f"gpu_{backend}" / "catalog.blood").read_text()
    entries = re.findall(r'entry: "([^"]+)", tile_x: (\d+)(?:, tile_y: (\d+))?', text)
    specs = {name: (int(x), int(y or 1)) for name, x, y in entries}
    if not specs or len(specs) != len(entries):
        raise ValueError(f"Empty or duplicate {backend} catalog")
    return specs


def main():
    metal = (ROOT / "kernels/metal/p0_kernels.metal").read_text()
    names = re.findall(r"kernel void (\w+)\(", metal)
    if sorted(names) != sorted(catalog("metal")):
        raise ValueError("Metal catalog drift")
    src = ROOT / "kernels/spirv"
    specs = catalog("vulkan")
    if sorted(specs) != sorted(p.name for p in src.glob("*.comp")):
        raise ValueError("Vulkan catalog drift")
    out = ROOT / "target/spirv"
    out.mkdir(parents=True, exist_ok=True)
    for name, tile in specs.items():
        shader = src / name
        size = re.search(r"local_size_x=(\d+), local_size_y=(\d+)", shader.read_text())
        if not size or tuple(map(int, size.groups())) != tile:
            raise ValueError(f"Workgroup mismatch in {name}")
        binary = out / (name + ".spv")
        subprocess.run(["glslangValidator", "-V", "--target-env", "vulkan1.3",
                        shader, "-o", binary], check=True)
        subprocess.run(["spirv-val", "--target-env", "vulkan1.3", binary], check=True)


if __name__ == "__main__":
    main()
