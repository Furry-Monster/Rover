"""Replay editor navigation on perspective/orthographic scenes and retain Vulkan readback evidence."""
from __future__ import annotations

import argparse
import json
import os
from pathlib import Path
import re
import subprocess

ROOT = Path(__file__).resolve().parents[2]


def inspect_log(code: int, log: str) -> list[str]:
    errors = [line for line in log.splitlines() if re.search(r"\[error\]|VUID-|SYNC-HAZARD", line)]
    if code:
        errors.append(f"process exit code: {code}")
    if "validation=true" not in log:
        errors.append("Vulkan validation was not enabled")
    if log.count("Scene readback verified:") != 8:
        errors.append("expected 8 verified scene readbacks")
    verified = re.search(r"Editor camera verified: 8 frames, (\d+) changed readbacks, focus/reset and unchanged World", log)
    if not verified or int(verified[1]) == 0:
        errors.append("navigation/focus/reset/World verification is missing")
    return errors


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--exe", type=Path, default=ROOT / "bin/debug/rover")
    parser.add_argument("--output-dir", type=Path, default=Path("/tmp/rover-editor-camera-gpu"))
    args = parser.parse_args()
    executable = args.exe.resolve()
    if not executable.is_file():
        parser.error(f"Executable does not exist: {executable}")
    output = args.output_dir.resolve()
    output.mkdir(parents=True, exist_ok=True)
    env = dict(os.environ, VK_INSTANCE_LAYERS="VK_LAYER_KHRONOS_validation", VK_LAYER_VALIDATE_SYNC="1")
    report = {"executable": str(executable), "cases": []}
    for name, scene in [("perspective", "cube.rscene"), ("orthographic", "highway_camp.rscene")]:
        path = ROOT / "main/builtin_assets/scenes/demos" / scene
        before = path.read_bytes()
        try:
            run = subprocess.run([str(executable), "--scene", str(path), "--verify-camera", "--frames", "8",
                                  "--capture", str(output / f"{name}.ppm")],
                                 cwd=ROOT, env=env, capture_output=True, text=True, timeout=60)
            code, log = run.returncode, run.stdout + run.stderr
        except subprocess.TimeoutExpired as error:
            code = 124
            log = (error.stdout or b"").decode(errors="replace") + (error.stderr or b"").decode(errors="replace")
        errors = inspect_log(code, log)
        if path.read_bytes() != before:
            errors.append("navigation changed the source scene file")
        (output / f"{name}.log").write_text(log)
        report["cases"].append({"name": name, "exit_code": code, "errors": errors, "passed": not errors})
        (output / "report.json").write_text(json.dumps(report, indent=2))
        print(f"{name}: {'FAIL' if errors else 'PASS'}", flush=True)
        for error in errors:
            print(f"  {error}", flush=True)
    return int(any(not case["passed"] for case in report["cases"]))


if __name__ == "__main__":
    raise SystemExit(main())
