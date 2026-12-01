import contextlib
import io
import tempfile
import unittest
from pathlib import Path

from compare_capture_metadata import compare_metadata, load_metadata, main, missing_required_metadata


class CompareCaptureMetadataTest(unittest.TestCase):
    def write_metadata(self, directory, name, thermal_status="0", cpu_online="0-7", renderer="ARM, Mali-G720 MC7"):
        path = Path(directory) / name
        path.write_text(
            "[device_properties_and_cpu_topology]\n"
            "ro.product.model=FakeModel\n"
            "ro.product.device=FakeDevice\n"
            "ro.build.fingerprint=vendor/device/build\n"
            "ro.build.version.sdk=36\n"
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

    def test_missing_required_identity_and_cpu_metadata_is_incomplete(self):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "partial.txt"
            path.write_text(
                "[device_properties_and_cpu_topology]\n"
                "ro.product.model=FakeModel\n"
                "cpu_online=0-7\n"
                "[surfaceflinger_gles]\n"
                "GLES: ARM, Mali-G720 MC7\n",
                encoding="utf-8",
            )
            metadata, _ = load_metadata(path)
        missing = missing_required_metadata(metadata)
        self.assertIn("device_properties_and_cpu_topology.ro.product.device", missing)
        self.assertIn("device_properties_and_cpu_topology.ro.build.fingerprint", missing)
        self.assertIn("device_properties_and_cpu_topology.ro.build.version.sdk", missing)
        self.assertIn("CPU cpufreq policy related_cpus", missing)

    def test_cli_does_not_claim_match_for_two_incomplete_sidecars(self):
        with tempfile.TemporaryDirectory() as directory:
            first = Path(directory) / "first.txt"
            second = Path(directory) / "second.txt"
            partial = "[device_properties_and_cpu_topology]\\nro.product.model=FakeModel\\n"
            first.write_text(partial, encoding="utf-8")
            second.write_text(partial, encoding="utf-8")
            output = io.StringIO()
            with contextlib.redirect_stdout(output):
                result = main([str(first), str(second)])
        self.assertEqual(2, result)
        self.assertIn("NOT EVALUATED (incomplete)", output.getvalue())
        self.assertNotIn("metadata: MATCH", output.getvalue())

    def test_complete_mali_capture_has_required_identity_and_topology(self):
        with tempfile.TemporaryDirectory() as directory:
            path = self.write_metadata(directory, "complete.txt")
            metadata, _ = load_metadata(path)
        self.assertEqual([], missing_required_metadata(metadata))


if __name__ == "__main__":
    unittest.main()
