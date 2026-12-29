"""Tests of the badge tool and the guide checker, without a badge or toolchain."""

import argparse
import json
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock

ROOT = Path(__file__).resolve().parents[2]
sys.path[:0] = [str(ROOT / "tools"), str(ROOT / "scripts")]

import badge  # noqa: E402
import check_guides  # noqa: E402


class NewPlugin(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.plugins = Path(folder.name)
        patch = mock.patch.object(badge, "PLUGINS", self.plugins)
        patch.start()
        self.addCleanup(patch.stop)

    def new(self, name):
        with mock.patch("builtins.print"):
            badge.cmd_new(argparse.Namespace(name=name))

    def test_the_name_reaches_every_file(self):
        self.new("my_game")
        made = self.plugins / "my_game"
        meta = json.loads((made / "meta.json").read_text(encoding="utf-8"))
        self.assertEqual(meta["id"], "my_game")
        self.assertEqual(meta["i18n"]["meta"]["name"]["de"], "my_game")
        self.assertIn('name = "my_game"', (made / "Cargo.toml").read_text(encoding="utf-8"))
        self.assertIn('TAG: &str = "my_game"', (made / "src/lib.rs").read_text(encoding="utf-8"))
        self.assertTrue((made / ".cargo/config.toml").is_file())

    def test_a_name_the_badge_refuses_creates_nothing(self):
        for name in ("My-Game", "../x", "1st", "a" * 32, ""):
            with self.subTest(name=name), self.assertRaises(SystemExit):
                self.new(name)
        self.assertEqual(list(self.plugins.iterdir()), [])


class Flash(unittest.TestCase):
    def flash(self, name, **options):
        args = {"no_build": False, "start": True, "monitor": False, "pin": None, "port": None}
        calls = []
        with mock.patch.object(badge, "build_wasm") as build, \
                mock.patch.object(badge, "run", lambda cmd, _problem, **kw: calls.append((cmd, kw))), \
                mock.patch("builtins.print"):
            badge.cmd_flash(argparse.Namespace(name=name, **{**args, **options}))
        return build, calls

    def test_it_builds_every_time(self):
        build, _ = self.flash("starter", pin="1")
        build.assert_called_once()

    def test_the_pin_is_not_an_argument(self):
        _, calls = self.flash("starter", pin="4711")
        self.assertEqual(len(calls), 2)
        for cmd, options in calls:
            self.assertNotIn("4711", cmd)
            self.assertEqual(options["env"]["BADGE_PIN"], "4711")

    def test_a_vendored_plugin_brings_its_language_file(self):
        _, calls = self.flash("qr_totp", pin="1")
        self.assertIn("--lang", calls[0][0])


class Guides(unittest.TestCase):
    def check(self, text):
        with tempfile.TemporaryDirectory(dir=ROOT) as folder:
            guide = Path(folder) / "guide.md"
            guide.write_text(text, encoding="utf-8")
            with mock.patch.object(check_guides, "GUIDES", [guide]), \
                    mock.patch.object(check_guides, "SKILL", Path(folder) / "none"):
                return check_guides.problems()

    def test_correct_lines_pass(self):
        self.assertEqual(self.check("nvs::get_u32(key: &str) -> Result<Option<u32>>;\n"
                                    "`host_ui_*`, `ui::pop()`, `examples/hello_world`\n"), [])

    def test_every_kind_of_mistake_is_found(self):
        for line in ("ui::no_such_call()", "nvs::get_u32(key: &str) -> Option<u32>;",
                     "host_no_such_call", "examples/no_such_plugin", "host API 0.1.0"):
            with self.subTest(line=line):
                self.assertEqual(len(self.check(line + "\n")), 1)


if __name__ == "__main__":
    unittest.main()
