"""Normal play repairs defects; parity and legacy replays retain original behavior.

ROM-free process checks: fix listing exits before opening a window or loading
game data. Timing checks record a synthetic infinite-loop COM through dummy SDL
drivers, covering session defaults, overrides and replay metadata precedence.
"""
import argparse
import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile
import unittest

REPAIRS = {"D110", "D110T", "D111", "D112", "D113", "D114", "D115", "D116", "D117", "D118", "D119", "D120", "D121", "D122", "D123", "D124", "D125", "D126", "D127", "D128", "D129", "D130", "D131",
           "D132", "D133", "D141", "D142", "D143", "D146", "D155", "D158", "D159", "D162", "D163", "D200", "D201", "D202", "D203", "D204", "D205", "D206", "D208", "D209", "D210", "D211", "D212", "D213", "D214", "D215", "D216", "D217", "D218", "D219", "D221", "D222", "D223", "D224", "D227", "D167", "D168", "D169", "D169N", "D170", "D172", "D173", "D174", "D175", "D176", "D177", "D177R", "D178",
           "D134", "D135", "D136", "D137", "D138", "D140", "D147", "D148", "D150", "D151", "D152", "D153", "D154", "D156", "D157", "D165", "SA14", "D180", "D181", "D182", "D183", "D184", "D185", "D186", "D187", "D188", "D190", "D191", "D192", "D195", "D196", "D199", "D197", "D198",
           "D1", "D1TTL", "D1SLOT", "D1ACCEL", "D2", "D3", "D4", "D5", "D11", "D12", "D34", "Q7", "Q12", "Q14", "Q15", "Q16", "Q17", "Q18", "Q19", "Q20", "Q13a", "Q21", "Q22", "Q4", "Q13b", "D18", "Q23", "D101", "D104", "D105", "D106", "D107", "D108", "D109", "Q12b", "SEA"}
OPTIONS = {"D1REAL", "D1PROX"}
EXPLICIT = {"QUIZ", "TERRAIN"}      # off unless named; TERRAIN is the setting terrain-masking
APP = RUNNER = None


def enabled(exe, args, app=False):
    env = dict(os.environ, SDL_VIDEODRIVER="dummy", SDL_AUDIODRIVER="dummy")
    command = [str(exe)] + (["--no-config"] if app else []) + args + ["--list-fixes"]
    result = subprocess.run(command, capture_output=True, text=True, env=env, timeout=15)
    if result.returncode:
        raise AssertionError("%s: %s" % (command, result.stdout + result.stderr))
    rows = dict(re.findall(r"^(\w+)\s+(on|off)\s", result.stdout, re.M))
    if set(rows) != REPAIRS | OPTIONS | EXPLICIT:
        raise AssertionError("missing or unexpected fix rows: %s" % result.stdout)
    return {name for name, state in rows.items() if state == "on"}


class DefaultsTests(unittest.TestCase):
    def test_sea_follows_normal_repairs(self):
        self.assertIn("SEA", enabled(APP, [], True))
        self.assertNotIn("SEA", enabled(RUNNER, []))
        for exe in (APP, RUNNER):
            self.assertNotIn("SEA", enabled(exe, ["--fix", "none"], exe == APP))
            self.assertIn("SEA", enabled(exe, ["--fix", "all"], exe == APP))
            self.assertEqual(enabled(exe, ["--fix", "none", "--fix", "SEA"], exe == APP), {"SEA"})

    def test_original_presentation_overrides_a_remastered_config(self):
        with tempfile.TemporaryDirectory() as folder:
            root=Path(folder);data=root/"data";data.mkdir();(data/"F117.COM").write_bytes(b"\xeb\xfe")
            config=root/"settings.ini";config.write_text("presentation = remastered\n")
            env={k:v for k,v in os.environ.items() if not k.startswith("F117_")}
            env.update(SDL_VIDEODRIVER="dummy",SDL_AUDIODRIVER="dummy",F117_SETTINGS_TRACE="1")
            result=subprocess.run([str(APP),"--config",str(config),"--data",str(data),"--save",str(root/"save"),
                "--no-record","--presentation","original","--exit-after","50000"],capture_output=True,text=True,env=env,timeout=15)
            self.assertEqual(result.returncode,0,result.stderr)
            self.assertRegex(result.stderr,r"\[settings-start\] child=0 sound=\? presentation=original ")

    def test_session_timing_defaults_overrides_and_replay_compatibility(self):
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder)
            data = root / "data"
            data.mkdir()
            (data / "F117.COM").write_bytes(b"\xeb\xfe")
            config = root / "fallback.ini"
            config.write_text("ips = 20000000\nsim-hz = 8\n")
            legacy = root / "legacy.input"
            legacy.write_text("# f117r-input ips=9000000 time_us=1000000\n")
            retired = root / "retired.input"
            retired.write_text(legacy.read_text() + "# f117r-fixes D6 D5\n")
            modern = root / "modern.input"
            modern.write_text("# f117r-input ips=40000000 time_us=1000000\n"
                              "# f117r-sim-hz 15\n")
            cases = [
                (["--no-config"], 60_000_000, 15),
                (["--no-config", "--sim-hz", "8", "--ips", "20000000"], 20_000_000, 8),
                (["--config", str(config)], 20_000_000, 8),
                (["--config", str(config), "--sim-hz", "15", "--ips", "60000000"], 60_000_000, 15),
                (["--no-config", "--replay", str(retired)], 9_000_000, 8),
                (["--no-config", "--replay", str(legacy)], 9_000_000, 8),
                (["--no-config", "--sim-hz", "8", "--ips", "20000000",
                  "--replay", str(modern)], 40_000_000, 15),
            ]
            for index, (options, ips, cadence) in enumerate(cases):
                with self.subTest(options=options):
                    record = root / ("session-%d.input" % index)
                    result = subprocess.run([str(APP), *options, "--data", str(data),
                        "--save", str(root / ("save-%d" % index)), "--roland", "off",
                        "--engine", "interp", "--record", str(record), "--exit-after", "600000"],
                        capture_output=True, text=True, timeout=15,
                        env=dict(os.environ, SDL_VIDEODRIVER="dummy", SDL_AUDIODRIVER="dummy"))
                    self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
                    headers = record.read_text()
                    if str(retired) in options:
                        self.assertIn("# f117r-fixes D5\n", headers)
                        self.assertNotIn("D6", headers)
                    self.assertIn("# f117r-input ips=%d " % ips, headers)
                    self.assertEqual("# f117r-sim-hz 15\n" in headers, cadence == 15)

    def test_a_recording_names_every_fix_and_its_replay_restores_them(self):
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder); data = root / "data"; data.mkdir(); (data / "F117.COM").write_bytes(b"\xeb\xfe")
            first = root / "first.input"; second = root / "second.input"
            for record, options in ((first, []), (second, ["--replay", str(first)])):
                result = subprocess.run([str(APP), "--no-config", *options, "--data", str(data), "--save", str(root / record.stem),
                    "--roland", "off", "--engine", "interp", "--record", str(record), "--exit-after", "600000"],
                    capture_output=True, text=True, timeout=15, env=dict(os.environ, SDL_VIDEODRIVER="dummy", SDL_AUDIODRIVER="dummy"))
                self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
                named = re.search(r"^# f117r-fixes (.*)$", record.read_text(), re.M).group(1).split()
                self.assertEqual(set(named), REPAIRS | OPTIONS)
                self.assertEqual(len(named), len(REPAIRS | OPTIONS))
            self.assertEqual(set((root / "first.fixset").read_text().split()), REPAIRS | OPTIONS)

    def test_a_recorded_flight_runs_only_the_fixes_it_was_flown_with(self):
        """Watching a flight, or replaying one beside a settings file: neither normal play's fixes nor the file's come on top."""
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder); data = root / "data"; data.mkdir(); (data / "F117.COM").write_bytes(b"\xeb\xfe")
            session = root / "home" / "sessions" / "session-1"; (session / "save-start").mkdir(parents=True)
            log = session / "input.log"
            recommended = root / "recommended.ini"; recommended.write_text("fixes = recommended\n")
            custom = root / "custom.ini"; custom.write_text("fixes = custom\nfix = D4, D12\n")
            for number, (flown, options, expected) in enumerate((
                    ("D5 D11", ["--no-config", "--watch", "session-1"], {"D5", "D11"}),
                    ("", ["--no-config", "--watch", "latest"], set()),
                    ("D5 D11", ["--config", str(recommended), "--watch", "session-1"], {"D5", "D11"}),
                    ("D5 D11", ["--config", str(custom), "--watch", "session-1"], {"D5", "D11"}),
                    ("D5 D11", ["--config", str(recommended), "--replay", str(log)], {"D5", "D11"}),
                    ("D5 D11", ["--config", str(custom), "--replay", str(log)], {"D5", "D11"}),
                    ("D5 D11", ["--config", str(custom), "--watch", "session-1", "--fix", "D2"], {"D2", "D5", "D11"}),
                    ("D5 D11", ["--no-config", "--replay", str(log), "--replay-fixes", "cli", "--fix", "D2"], {"D2"}))):
                with self.subTest(flown=flown, options=options):
                    log.write_text("# f117r-input ips=9000000 time_us=1000000\n" + ("# f117r-fixes %s\n" % flown if flown else ""))
                    record = root / ("again-%d.input" % number)
                    result = subprocess.run([str(APP), *options, "--data", str(data), "--save", str(root / "home" / "save"),
                        "--roland", "off", "--engine", "interp", "--record", str(record), "--exit-after", "600000"],
                        capture_output=True, text=True, timeout=15, env=dict(os.environ, SDL_VIDEODRIVER="dummy", SDL_AUDIODRIVER="dummy"))
                    self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
                    named = re.search(r"^# f117r-fixes ?(.*)$", record.read_text(), re.M)
                    self.assertEqual(set(named.group(1).split()) if named else set(), expected)

    def test_normal_play_enables_every_fix(self):
        self.assertEqual(enabled(APP, [], app=True), REPAIRS | OPTIONS)

    def test_optional_timing_and_balance_changes_can_be_enabled(self):
        self.assertEqual(enabled(APP, ["--fix", "all"], app=True), REPAIRS | OPTIONS)

    def test_middle_east_ground_patch_is_opt_in(self):
        self.assertEqual(enabled(APP, ["--fix", "D109"], app=True), REPAIRS | OPTIONS)
        self.assertEqual(enabled(RUNNER, ["--fix", "D109"]), {"D109"})
        self.assertEqual(enabled(APP, ["--fix", "D109", "--fix", "none"], app=True), set())

    def test_the_quiz_option_is_off_unless_named(self):
        self.assertNotIn("QUIZ", enabled(APP, [], app=True))                    # normal play
        self.assertNotIn("QUIZ", enabled(APP, ["--fix", "all"], app=True))      # `all` is the repairs and options, not the quiz
        self.assertEqual(enabled(APP, ["--fix", "none", "--fix", "QUIZ"], app=True), {"QUIZ"})
        self.assertEqual(enabled(RUNNER, ["--fix", "QUIZ"]), {"QUIZ"})
        self.assertEqual(enabled(APP, ["--fix", "QUIZ", "--fix", "all"], app=True), REPAIRS | OPTIONS | {"QUIZ"})

    def test_terrain_masking_is_a_setting_of_its_own(self):
        """Off under every fix choice, on when the setting says so, written to the recording, and a replay follows the recording."""
        self.assertEqual(enabled(APP, ["--fix", "none", "--fix", "TERRAIN"], app=True), {"TERRAIN"})
        self.assertEqual(enabled(RUNNER, ["--fix", "all"]), REPAIRS | OPTIONS)
        env = {k: v for k, v in os.environ.items() if not k.startswith("F117_")}
        env.update(SDL_VIDEODRIVER="dummy", SDL_AUDIODRIVER="dummy")
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder); data = root / "data"; data.mkdir(); (data / "F117.COM").write_bytes(b"\xeb\xfe")
            realistic = root / "realistic.ini"; realistic.write_text("terrain-masking = realistic\nfixes = recommended\n")
            original = root / "original.ini"; original.write_text("terrain-masking = original\nfixes = original\n")
            silent = root / "silent.ini"; silent.write_text("fixes = original\n")
            on, off = root / "on.input", root / "off.input"
            for number, (options, expected, fixset) in enumerate((
                    (["--config", str(realistic), "--record", str(on)], REPAIRS | OPTIONS | {"TERRAIN"}, REPAIRS | OPTIONS),
                    (["--config", str(original), "--record", str(off)], set(), set()),
                    (["--config", str(silent)], set(), set()),                                     # never chosen and nobody to ask: as the original
                    (["--config", str(original), "--terrain-masking", "realistic"], {"TERRAIN"}, set()),
                    (["--config", str(realistic), "--fixes", "original"], {"TERRAIN"}, set()),
                    (["--no-config", "--terrain-masking", "original"], REPAIRS | OPTIONS, REPAIRS | OPTIONS),
                    (["--config", str(original), "--replay", str(on)], REPAIRS | OPTIONS | {"TERRAIN"}, None),
                    (["--config", str(realistic), "--replay", str(off)], set(), None),
                    (["--config", str(original), "--replay", str(off), "--terrain-masking", "realistic"], {"TERRAIN"}, None))):
                with self.subTest(options=options):
                    record = root / ("again-%d.input" % number)
                    where = [] if "--record" in options else ["--record", str(record)]
                    result = subprocess.run([str(APP), *options, *where, "--data", str(data), "--save", str(root / ("save-%d" % number)),
                        "--roland", "off", "--engine", "interp", "--exit-after", "600000"], capture_output=True, text=True, timeout=15, env=env)
                    self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
                    written = Path(options[options.index("--record") + 1]) if "--record" in options else record
                    named = re.search(r"^# f117r-fixes ?(.*)$", written.read_text(), re.M)
                    self.assertEqual(set(named.group(1).split()) if named else set(), expected)
                    if fixset is not None:                                                         # a save does not remember it
                        self.assertEqual(set((root / ("save-%d.fixset" % number)).read_text().split()), fixset)
            result = subprocess.run([str(APP), "--no-config", "--terrain-masking", "maybe", "--list-fixes"], capture_output=True, text=True, timeout=15, env=env)
            self.assertEqual(result.returncode, 2)

    def test_retired_d6_is_inert_in_old_commands_and_configs(self):
        self.assertEqual(enabled(APP, ["--fix", "none", "--fix", "D6"], app=True), set())
        self.assertEqual(enabled(RUNNER, ["--fix", "D6", "--fix", "D5"]), {"D5"})
        with tempfile.TemporaryDirectory() as folder:
            config = Path(folder) / "old.ini"
            config.write_text("fixes = custom\nfix = D6\nfix = D5\n")
            self.assertEqual(enabled(APP, ["--config", str(config)]), {"D5"})

    def test_retired_q11_is_not_listed_but_still_accepted(self):
        self.assertNotIn("Q11", enabled(APP, [], app=True))                      # not a fix any more (the listing check rejects an extra row)
        self.assertEqual(enabled(APP, ["--fix", "none", "--fix", "Q11"], app=True), set())   # old command lines and logs still run, with no effect
        self.assertNotIn("D8", enabled(APP, [], app=True))                       # the bomb's reach is the manual's
        self.assertEqual(enabled(APP, ["--fix", "none", "--fix", "D8"], app=True), set())
        self.assertNotIn("D189", enabled(APP, [], app=True))                     # Original keeps the original's painting order
        self.assertEqual(enabled(APP, ["--fix", "none", "--fix", "D189"], app=True), set())

    def test_original_mode_and_custom_subset_override_normal_defaults(self):
        self.assertEqual(enabled(APP, ["--fix", "none"], app=True), set())
        self.assertEqual(enabled(APP, ["--fix", "none", "--fix", "D5"], app=True), {"D5"})

    def test_legacy_replay_does_not_inherit_normal_play_defaults(self):
        self.assertEqual(enabled(APP, ["--replay", "unused.input"], app=True), set())
        self.assertEqual(enabled(APP, ["--replay", "unused.input", "--fix", "D5"], app=True), {"D5"})

    def test_headless_reference_stays_original(self):
        self.assertEqual(enabled(RUNNER, []), set())

    def test_cadence_does_not_enable_repairs_in_reference_runner(self):
        self.assertEqual(enabled(RUNNER, ["--sim-hz", "15"]), set())

    def test_invalid_cadences_fail_before_loading_game(self):
        for exe in (APP, RUNNER):
            for value in ("0", "14", "30", "15junk", "-1"):
                command = [str(exe)] + (["--no-config"] if exe == APP else [])
                result = subprocess.run(command + ["--sim-hz", value, "--list-fixes"],
                                        capture_output=True, text=True, timeout=15)
                self.assertEqual(result.returncode, 2)
                self.assertIn("--sim-hz requires 8 or 15", result.stderr)

    def test_parity_reset_precedes_fix_specific_route_options(self):
        self.assertEqual(enabled(RUNNER, ["--fix", "all", "--fix", "none"]), set())
        self.assertEqual(enabled(RUNNER, ["--fix", "none", "--fix", "D5"]), {"D5"})


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--app", required=True, type=Path)
    parser.add_argument("--runner", required=True, type=Path)
    args, remaining = parser.parse_known_args()
    APP, RUNNER = args.app.resolve(), args.runner.resolve()
    unittest.main(argv=[sys.argv[0]] + remaining)
