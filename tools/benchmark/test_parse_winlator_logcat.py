import unittest
from parse_winlator_logcat import parse_lines


class ParseWinlatorLogcatTest(unittest.TestCase):
    def test_parses_launcher_stage_metrics(self):
        line = ("1796061600.125 3210 3210 I WinlatorLaunchPerf: "
                "emulator_setup_ms=120 dependency_check_ms=35 exec_guest_ms=80 total_ms=235 pid=4567")
        rows = list(parse_lines([line]))
        self.assertEqual(1, len(rows))
        self.assertEqual("launch_complete", rows[0]["event"])
        self.assertEqual("120", rows[0]["emulator_setup_ms"])
        self.assertEqual("235", rows[0]["total_ms"])
        self.assertEqual("4567", rows[0]["event_pid"])

    def test_parses_startup_milestones_and_labels_with_spaces(self):
        line = ("1796061601.250 3210 3210 I WinlatorStartupPerf: "
                "event=first_application_window_mapped elapsed_ms=1840 "
                "container=Main Gaming Container shortcut=My Game pid=4567 window_class=GameWindow")
        rows = list(parse_lines([line]))
        self.assertEqual(1, len(rows))
        self.assertEqual("first_application_window_mapped", rows[0]["event"])
        self.assertEqual("1840", rows[0]["elapsed_ms"])
        self.assertEqual("Main Gaming Container", rows[0]["container"])
        self.assertEqual("My Game", rows[0]["shortcut"])
        self.assertEqual("4567", rows[0]["event_pid"])
        self.assertEqual("GameWindow", rows[0]["window_class"])

    def test_ignores_unrelated_and_malformed_lines(self):
        lines = [
            "not a logcat line",
            "1796061601.250 3210 3210 I ActivityManager: Started activity",
            "1796061601.250 3210 3210 I WinlatorUnknown: event=ignored",
        ]
        self.assertEqual([], list(parse_lines(lines)))

    def test_preserves_multiple_events_in_input_order(self):
        lines = [
            "1796061600.000 3210 3210 I WinlatorStartupPerf: event=first_application_window_mapped elapsed_ms=1500 pid=4567",
            "1796061600.500 3210 3210 I WinlatorStartupPerf: event=first_application_content elapsed_ms=2000 pid=4567",
            "1796061600.750 3210 3210 I WinlatorStartupPerf: event=first_dri3_present elapsed_ms=2250 pid=4567 window_class=RenderSurface",
            "1796061600.900 3210 3210 I WinlatorStartupPerf: event=first_glx_present elapsed_ms=2400 pid=4567 window_class=GameWindow",
        ]
        self.assertEqual(
            ["first_application_window_mapped", "first_application_content", "first_dri3_present", "first_glx_present"],
            [row["event"] for row in parse_lines(lines)],
        )


if __name__ == "__main__":
    unittest.main()
