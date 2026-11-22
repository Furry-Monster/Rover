"""Ensure the static asset GPU verifier rejects absent sampling and wrong UV orientation."""
import sys
from pathlib import Path
import tempfile
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from static_asset_gpu_regression import inspect_log, inspect_texture


class StaticAssetGpuReportTest(unittest.TestCase):
    def test_missing_readbacks_and_validation_errors_fail(self):
        good = "validation=true\n" + "Scene readback verified:\n" * 2
        self.assertFalse(inspect_log(0, good, 2))
        self.assertTrue(inspect_log(0, good, 3))
        self.assertTrue(inspect_log(0, good + "SYNC-HAZARD", 2))
        self.assertTrue(inspect_log(1, good, 2))

    def test_texture_colors_orientation_and_constant_color_are_distinguished(self):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "capture.ppm"
            colors = [(136, 0, 0), (0, 136, 0), (0, 0, 136), (136, 136, 136)]
            def write(palette):
                pixels = bytearray()
                for row in range(64):
                    for column in range(64):
                        pixels.extend(palette[(2 if row >= 32 else 0) + (column >= 32)])
                path.write_bytes(b"P6\n64 64\n255\n" + pixels)
            write(colors)
            self.assertFalse(inspect_texture(path))
            self.assertTrue(inspect_texture(path, mirrored=True))
            write([colors[1], colors[0], colors[3], colors[2]])
            self.assertFalse(inspect_texture(path, mirrored=True))
            write([(136, 136, 136)] * 4)
            self.assertTrue(inspect_texture(path))


if __name__ == "__main__":
    unittest.main()
