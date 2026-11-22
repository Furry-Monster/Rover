"""Check that camera integration success requires navigation and immutable scene evidence."""
import sys
from pathlib import Path
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from editor_camera_gpu_regression import inspect_log


class EditorCameraGpuReportTest(unittest.TestCase):
    def test_navigation_and_reset_evidence_is_required(self):
        partial = "validation=true\n" + "Scene readback verified:\n" * 8
        self.assertTrue(inspect_log(0, partial))
        success = partial + "Editor camera verified: 8 frames, 5 changed readbacks, focus/reset and unchanged World"
        self.assertFalse(inspect_log(0, success))
        self.assertTrue(inspect_log(0, success.replace("5 changed", "0 changed")))
        self.assertTrue(inspect_log(0, success + "\nSYNC-HAZARD"))
        self.assertTrue(inspect_log(1, success))


if __name__ == "__main__":
    unittest.main()
