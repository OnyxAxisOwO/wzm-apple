"""Synthetic arm64 package fixtures. No game files or signing identities required."""

from io import BytesIO
import plistlib
import struct
import unittest
import zipfile

from check import inspect_archive, inspect_macho


def macho(cryptid=0, dependency=None, kind=2):
    commands = [struct.pack("<6I", 0x2c, 24, 0, 0, cryptid, 0)]
    commands.append(struct.pack("<II16s4Q4I", 0x19, 72, b"__TEXT", 0, 4096, 0, 128, 5, 5, 0, 0))
    if dependency:
        name = f"@rpath/{dependency}.framework/{dependency}".encode() + b"\0"
        name += bytes(-len(name) % 8)
        commands.append(struct.pack("<6I", 0xc, 24 + len(name), 24, 0, 0, 0) + name)
    body = b"".join(commands)
    return struct.pack("<8I", 0xfeedfacf, 0x100000c, 0, kind, len(commands), len(body), 0, 0) + body


def inspect_fixture(framework, game=0, version="3.6.1", verify=False):
    with zipfile.ZipFile(BytesIO(), "w") as z:
        app = "Payload/game.app/"
        z.writestr(app + "Info.plist", plistlib.dumps(dict(
            CFBundleExecutable="game", CFBundleShortVersionString=version,
            CFBundleSupportedPlatforms=["iPhoneOS"], CFBundleVersion="202405300")))
        z.writestr(app + "game", macho(game, "Example"))
        z.writestr(app + "shard/manifest.json", b"fixture")
        if framework is not None:
            path = app + "Frameworks/Example.framework/"
            z.writestr(path + "Info.plist", plistlib.dumps({"CFBundleExecutable": "Example"}))
            z.writestr(path + "Example", macho(framework, kind=6))
        return inspect_archive(z, verify)


class PreflightTests(unittest.TestCase):
    def test_protected_framework_with_unprotected_main(self):
        report = inspect_fixture(1)
        self.assertEqual(report["protected_binaries"], ["Frameworks/Example.framework/Example"])
        self.assertEqual(report["status"], "blocked")

    def test_missing_framework(self):
        result = inspect_fixture(None)
        self.assertEqual(result["missing_frameworks"], ["Frameworks/Example.framework/Example"])
        self.assertEqual(result["status"], "blocked")

    def test_no_claim_of_playability(self):
        self.assertEqual(inspect_fixture(0)["status"], "requires_device_test")
        self.assertEqual(inspect_fixture(0, game=1)["status"], "blocked")

    def test_wrong_version_or_incomplete_content(self):
        with self.assertRaises(ValueError):
            inspect_fixture(0, version="3.10.0")
        with self.assertRaises(ValueError):
            inspect_fixture(0, verify=True)

    def test_malformed_binaries(self):
        valid = macho()
        for data in (b"", valid[:31], valid[:-1], valid[:36] + bytes(4) + valid[40:]):
            with self.assertRaises(ValueError):
                inspect_macho(BytesIO(data), len(data), 2)

    def test_wrong_kind_or_short_segment(self):
        valid = macho()
        with self.assertRaises(ValueError):
            inspect_macho(BytesIO(valid), len(valid), 6)
        with self.assertRaises(ValueError):
            inspect_macho(BytesIO(valid), 100, 2)


if __name__ == "__main__":
    unittest.main()
