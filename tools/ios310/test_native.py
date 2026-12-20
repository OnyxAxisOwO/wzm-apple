"""Offline regression tests for native test packaging and crash summarization."""
from io import BytesIO, StringIO
import json
from pathlib import Path
import tempfile
import unittest
import zipfile
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
try:
    from ios310 import activity, build, mapcheck, report
finally:
    sys.path.pop(0)


class NativeTests(unittest.TestCase):
    def test_memory_request(self):
        import plistlib
        path = Path(__file__).with_name("Memory.entitlements")
        self.assertEqual(plistlib.loads(path.read_bytes()), {build.RAM_CAP: True})

    def test_reject_profile_without_memory_before_signing(self):
        with tempfile.TemporaryDirectory() as td:
            app = Path(td) / "game.app"
            (app / "Frameworks/LocalPlay.framework").mkdir(parents=True)
            for ent in ({}, {build.RAM_CAP: False}):
                with self.assertRaisesRegex(ValueError, "Increased Memory Limit"):
                    build.sign(app, Path(td) / "profile", ("test", ent, ""))
            self.assertFalse((app / "embedded.mobileprovision").exists())

    def test_read_counts(self):
        fields = ["syscall", "path", "errno", "return"]
        schema = "".join(f"<col><mnemonic>{field}</mnemonic></col>" for field in fields)
        path = "/private/test/game.app/shard/ab/ab00000000000000.shard"
        rows = f"""
            <row><x id="1">pread</x><x id="2">{path}</x><x>0x0</x><x>0x10</x></row>
            <row><x ref="1"/><x ref="2"/><x>0x0</x><x>0x20</x></row>
            <row><x ref="1"/><x ref="2"/><x>0x2</x><x>0x50</x></row>
            <row><x ref="1"/><x ref="2"/><x>0x0</x><x>0x0</x></row>
            <row><x>stat64</x><x ref="2"/><x>0x0</x><x>0x50</x></row>
        """
        data = f'<trace><node><schema name="FsSyscall">{schema}</schema>{rows}</node></trace>'
        result = activity.summarize(StringIO(data))
        self.assertEqual(result["shards_with_reads"], 1)
        self.assertEqual(result["shard_read_calls"], 2)
        self.assertEqual(result["shard_bytes_read"], 48)
        self.assertNotIn(path, json.dumps(result))
        self.assertNotIn("shard_ids", result)
        detailed = activity.summarize(StringIO(data), include_shards=True)
        self.assertEqual(detailed["shard_ids"], ["ab00000000000000"])

    def test_map_references(self):
        blob = BytesIO()
        with zipfile.ZipFile(blob, "w") as archive:
            archive.writestr("Payload/game.app/shard/ab/ab00000000000000.shard", b"assets/mp_mgl_rust.dds")
            archive.writestr("Payload/game.app/game", b"mp_mgl_other")
        with zipfile.ZipFile(blob) as archive:
            refs = mapcheck.scan(archive, """maps = {'mp_mgl_rust', "mp_mgl_other"}""")
        self.assertEqual(refs, {"mp_mgl_rust": ["ab00000000000000"], "mp_mgl_other": []})
        self.assertEqual(mapcheck.compare(refs, {"shard_ids": []})["mp_mgl_rust"], [])
        self.assertEqual(mapcheck.compare(refs, {"shard_ids": ["ab00000000000000"]}), refs)

    def test_pack(self):
        with tempfile.TemporaryDirectory() as td:
            app = Path(td) / "game.app"
            (app / "zone").mkdir(parents=True)
            exe = app / "game"
            exe.write_bytes(b"sample")
            exe.chmod(0o755)
            ipa = Path(td) / "demo.ipa"
            build.package(app, ipa)
            with zipfile.ZipFile(ipa) as z:
                self.assertIn("Payload/game.app/zone/", z.namelist())
                self.assertEqual(z.read("Payload/game.app/game"), b"sample")
                self.assertEqual(z.getinfo("Payload/game.app/game").external_attr >> 16 & 0o777, 0o755)
            self.assertEqual(ipa.stat().st_mode & 0o777, 0o600)
            for bad in (ipa, app / "test.ipa"):
                with self.assertRaises(ValueError):
                    build.package(app, bad)

    def setUp(self):
        self.crash = dict(
            bundleInfo=dict(CFBundleIdentifier="lab.game", CFBundleShortVersionString="3.10.0",
                            CFBundleVersion="202409120"), procName="game", pid=23,
            procLaunch="2026-12-01 00:00:00.0000 +0800", captureTime="2026-12-01 00:00:10.0100 +0800",
            modelCode="test", osVersion={"train": "test"}, usedImages=[dict(name="game", uuid="example")],
            threads=[dict(name="Main", frames=[dict(imageIndex=0, imageOffset=123456)])], faultingThread=0,
            exception=dict(type="EXC_BAD_ACCESS", signal="SIGSEGV"), private="private value")
        self.log = "game[23:42] Meta Fetch Failed: Code=-1009 private value"

    def test_report_privacy(self):
        out = report.summarize(self.crash, self.log, "lab.game")
        self.assertEqual(out["seconds_to_crash"], 10.01)
        self.assertEqual(out["meta_fetch"], "no_network")
        self.assertNotIn("private value", json.dumps(out))
        self.assertNotIn("imageOffset", json.dumps(out))
        log = "game[23:92] Meta Fetch Success"
        again = report.summarize(self.crash, log, "lab.game")
        self.assertEqual(again["meta_fetch"], "success")
        self.assertEqual(again["stack_fingerprint"], out["stack_fingerprint"])

    def test_reject_unrelated_reports(self):
        with self.assertRaises(ValueError):
            report.summarize(self.crash, self.log, "wrong.bundle")
        with self.assertRaises(ValueError):
            report.summarize(self.crash, "game[99:34] Meta Fetch Success", "lab.game")
        self.crash["bundleInfo"]["CFBundleVersion"] = "2"
        with self.assertRaises(ValueError):
            report.summarize(self.crash, self.log, "lab.game")


if __name__ == "__main__":
    unittest.main()
