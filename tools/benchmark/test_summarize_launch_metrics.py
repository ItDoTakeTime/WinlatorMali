import csv
import tempfile
import unittest
from pathlib import Path

from summarize_launch_metrics import summarize


class SummarizeLaunchMetricsTest(unittest.TestCase):
    def write_capture(self, directory, name, rows):
        path = Path(directory) / name
        columns = ["event", "elapsed_ms", "emulator_setup_ms", "dependency_check_ms", "exec_guest_ms", "total_ms"]
        with path.open("w", newline="", encoding="utf-8") as output:
            writer = csv.DictWriter(output, fieldnames=columns)
            writer.writeheader()
            writer.writerows(rows)
        return path

    def test_aggregates_repeated_trials_by_event_and_metric(self):
        with tempfile.TemporaryDirectory() as directory:
            first = self.write_capture(directory, "cold-a.csv", [
                {"event": "launch_complete", "emulator_setup_ms": "10", "dependency_check_ms": "20", "exec_guest_ms": "30", "total_ms": "60"},
                {"event": "first_application_content", "elapsed_ms": "100"},
                {"event": "first_dri3_present", "elapsed_ms": "75"},
                {"event": "first_glx_present", "elapsed_ms": "90"},
            ])
            second = self.write_capture(directory, "cold-b.csv", [
                {"event": "launch_complete", "emulator_setup_ms": "20", "dependency_check_ms": "20", "exec_guest_ms": "40", "total_ms": "80"},
                {"event": "first_application_content", "elapsed_ms": "200"},
                {"event": "first_dri3_present", "elapsed_ms": "125"},
                {"event": "first_glx_present", "elapsed_ms": "150"},
            ])
            rows = summarize([first, second])
        indexed = {(row["event"], row["metric"]): row for row in rows}
        total = indexed[("launch_complete", "total_ms")]
        self.assertEqual(2, total["samples"])
        self.assertEqual("70.000", total["median_ms"])
        self.assertEqual("60.000", total["min_ms"])
        self.assertEqual("80.000", total["max_ms"])
        self.assertEqual("80.000", total["p90_ms"])
        self.assertEqual("150.000", indexed[("first_application_content", "elapsed_ms")]["median_ms"])
        self.assertEqual("100.000", indexed[("first_dri3_present", "elapsed_ms")]["median_ms"])
        self.assertEqual("120.000", indexed[("first_glx_present", "elapsed_ms")]["median_ms"])

    def test_ignores_unrecognized_events_and_empty_metrics(self):
        with tempfile.TemporaryDirectory() as directory:
            path = self.write_capture(directory, "empty.csv", [{"event": "unrelated"}])
            self.assertEqual([], summarize([path]))

    def test_rejects_invalid_numeric_values(self):
        with tempfile.TemporaryDirectory() as directory:
            path = self.write_capture(directory, "bad.csv", [{"event": "launch_complete", "total_ms": "NaN"}])
            with self.assertRaisesRegex(ValueError, "finite non-negative"):
                summarize([path])

    def test_rejects_missing_required_columns(self):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "bad.csv"
            path.write_text("event,total_ms\nlaunch_complete,5\n", encoding="utf-8")
            with self.assertRaisesRegex(ValueError, "missing required"):
                summarize([path])


if __name__ == "__main__":
    unittest.main()
