"""Verify static model textures, material surfaces, cache reuse and registry restart on Vulkan."""
from __future__ import annotations

import argparse
import json
import math
import os
from pathlib import Path
import re
import subprocess

ROOT = Path(__file__).resolve().parents[2]


def inspect_texture(path: Path, mirrored: bool = False) -> list[str]:
    data = path.read_bytes()
    magic, dimensions, maximum, pixels = data.split(b"\n", 3)
    width, height = map(int, dimensions.split())
    if magic != b"P6" or maximum != b"255" or len(pixels) != width * height * 3:
        return ["invalid PPM capture"]
    # Quad at z=0, camera at z=4, 60 degree vertical field of view.
    scale = height / (2 * math.tan(1.0472 / 2) * 4)
    lit = round(255 * 1.15 / 2.15)
    colors = [(lit, 0, 0), (0, lit, 0), (0, 0, lit), (lit, lit, lit)]
    if mirrored:
        colors = [colors[1], colors[0], colors[3], colors[2]]
    errors = []
    for (x, y), expected in zip([(-.5, .4), (.5, .4), (-.5, -.4), (.5, -.4)], colors):
        px, py = round(width / 2 + x * scale), round(height / 2 - y * scale)
        offset = (py * width + px) * 3
        actual = tuple(pixels[offset:offset+3])
        if any(abs(a-b) > 2 for a, b in zip(actual, expected)):
            errors.append(f"texture quadrant at {px},{py}: got {actual}, expected {expected}")
    return errors


def inspect_log(code: int, log: str, frames: int) -> list[str]:
    errors = [line for line in log.splitlines() if re.search(r"\[error\]|VUID-|SYNC-HAZARD", line)]
    if code:
        errors.append(f"process exit code: {code}")
    if "validation=true" not in log:
        errors.append("Vulkan validation was not enabled")
    if log.count("Scene readback verified:") != frames:
        errors.append(f"expected {frames} verified readbacks")
    return errors


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--exe", type=Path, default=ROOT / "bin/debug/rover")
    parser.add_argument("--output-dir", type=Path, default=Path("/tmp/rover-static-assets-gpu"))
    args = parser.parse_args()
    executable = args.exe.resolve()
    if not executable.is_file():
        parser.error(f"Executable does not exist: {executable}")
    output = args.output_dir.resolve()
    output.mkdir(parents=True, exist_ok=True)
    registry = output / "registry.json"
    env = dict(os.environ, VK_INSTANCE_LAYERS="VK_LAYER_KHRONOS_validation", VK_LAYER_VALIDATE_SYNC="1")
    scenes = ROOT / "main/builtin_assets/scenes"
    plan = [
        ("texture", scenes / "tests/texture_check.rscene", 2),
        ("mirrored", scenes / "tests/texture_mirrored.rscene", 2),
        ("backpacks", scenes / "demos/backpacks.rscene", 3),
        ("restart", scenes / "demos/backpacks.rscene", 3),
        ("gas-pump", scenes / "demos/gas_pump.rscene", 3),
    ]
    report = {"executable": str(executable), "cases": []}
    previous_registry = None
    for name, scene, frames in plan:
        capture = output / f"{name}.ppm"
        options = [str(executable), "--scene", str(scene), "--frames", str(frames),
                   "--verify-rendering", "--capture", str(capture)]
        if name in ("backpacks", "restart"):
            options.extend(["--asset-registry", str(registry)])
        before = scene.read_bytes()
        try:
            run = subprocess.run(options, cwd=ROOT, env=env, capture_output=True, text=True, timeout=45)
            code, log = run.returncode, run.stdout + run.stderr
        except subprocess.TimeoutExpired as error:
            code = 124
            log = (error.stdout or b"").decode(errors="replace") + (error.stderr or b"").decode(errors="replace")
        errors = inspect_log(code, log, frames)
        if scene.read_bytes() != before:
            errors.append("loading changed the source scene")
        if name in ("texture", "mirrored") and not errors:
            try:
                errors.extend(inspect_texture(capture, name == "mirrored"))
            except (OSError, ValueError) as error:
                errors.append(str(error))
        if name in ("backpacks", "restart", "gas-pump"):
            expected = "2 geometries, 2 surfaces, 2 textures" if name == "gas-pump" else "1 geometries, 1 surfaces, 1 textures"
            if log.count(expected) != 1 or "Asset cache ready: 1 unique assets" not in log or "(4 entities)" not in log:
                errors.append("expected a single cached model shared by both entities")
        if name in ("backpacks", "restart") and not errors:
            snapshot = json.loads(registry.read_text())
            if not any(entry["path"].endswith("/Bag.glb") and entry["dependencies"] for entry in snapshot["assets"]):
                errors.append("model and texture registry entries are missing")
            if name == "restart" and snapshot != previous_registry:
                errors.append("registry IDs/dependencies changed after restarting")
            previous_registry = snapshot
        (output / f"{name}.log").write_text(log)
        report["cases"].append({"name": name, "exit_code": code, "passed": not errors, "errors": errors})
        (output / "report.json").write_text(json.dumps(report, indent=2))
        print(f"{name}: {'FAIL' if errors else 'PASS'}", flush=True)
        for error in errors:
            print(f"  {error}", flush=True)
    return int(any(not result["passed"] for result in report["cases"]))


if __name__ == "__main__":
    raise SystemExit(main())
