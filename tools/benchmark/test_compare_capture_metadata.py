import tempfile
import unittest
from pathlib import Path

from compare_capture_metadata import compare_metadata


class CompareCaptureMetadataTest(unittest.TestCase):
    def write_metadata(self, directory, name, thermal_status="0", cpu_online="0-7", renderer="ARM, Mali-G720 MC7"):
        path = Path(directory) / name
        path.write_text(
            "[device_properties_and_cpu_topology]\n"
            "ro.product.model=FakeModel\n"
            f"cpu_online={cpu_online}\n"
            "[policy0]\n"
            "related_cpus=0-7\n"
            "cpuinfo_max_freq=3250000\n"
            "[surfaceflinger_gles]\n"
            f"GLES: {renderer}\n"
            "[thermalservice_at_capture_start]\n"
            f"Thermal Status: {thermal_status}\n"
            "logcat_capture_started_utc=2026-12-01T00:00:00Z\n",
            encoding="utf-8",
        )
        return path

    def test_ignores_capture_time_and_reports_thermal_difference_separately(self):
        with tempfile.TemporaryDirectory() as directory:
            first = self.write_metadata(directory, "first.txt", thermal_status="0")
            second = self.write_metadata(directory, "second.txt", thermal_status="2")
            second.write_text(second.read_text(encoding="utf-8").replace(
                "2026-12-01T00:00:00Z", "2026-12-01T00:05:00Z"), encoding="utf-8")
            differences, thermal_changed = compare_metadata(first, second)
        self.assertEqual([], differences)
        self.assertTrue(thermal_changed)

    def test_detects_cpu_and_renderer_mismatches(self):
        with tempfile.TemporaryDirectory() as directory:
            first = self.write_metadata(directory, "first.txt")
            second = self.write_metadata(directory, "second.txt", cpu_online="0-5", renderer="ARM, Mali-G715")
            differences, thermal_changed = compare_metadata(first, second)
        self.assertEqual(
            ["device_properties_and_cpu_topology.cpu_online", "surfaceflinger_gles"],
            [item[0] for item in differences],
        )
        self.assertFalse(thermal_changed)

    def test_detects_missing_stable_fields(self):
        with tempfile.TemporaryDirectory() as directory:
            first = self.write_metadata(directory, "first.txt")
            second = Path(directory) / "second.txt"
            second.write_text("[device_properties_and_cpu_topology]\nro.product.model=FakeModel\n", encoding="utf-8")
            differences, _ = compare_metadata(first, second)
        self.assertTrue(any(key == "policy0.cpuinfo_max_freq" for key, _, _ in differences))


if __name__ == "__main__":
    unittest.main()
