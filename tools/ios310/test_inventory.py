"""Small, offline fixtures for the native 3.10.0 archive inventory."""
import hashlib
from io import BytesIO
from pathlib import Path
import plistlib
import sys
import unittest
from unittest.mock import Mock, patch
import zipfile

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
try:
    from ios310 import inventory
    from ios361.test_check import macho
finally:
    sys.path.pop(0)

ROOT = "Payload/game.app/"
MANIFEST = "shard/manifest.json"
SHARD = "shard/ab/ab0123456789cdef.shard"
DATA = {
    MANIFEST: b"\xffopaque\x00",
    SHARD: b"sample",
    "discdata/bootstrap/index.html": b"""
      <script src="local.js"></script><script>
        window.env = undefined || 'prod';
        window.feature = undefined || 'prelogin';
        script.setAttribute('src', `https://${window.env}.example.org/manifest/select.js`);
      </script>""",
    "discdata/bootstrap/splash.html": b'<link rel="icon" href="https://example.org/icon.ico">',
    "discdata/bootstrap/local.js": b"// local",
}


def sha(data):
    return hashlib.sha256(data).hexdigest()


def fixture(version="3.10.0", build="202409120", framework=True, resources=DATA):
    buf = BytesIO()
    with zipfile.ZipFile(buf, "w") as z:
        info = dict(CFBundleSupportedPlatforms=["iPhoneOS"], CFBundleExecutable="game",
                    CFBundleIdentifier=inventory.BUNDLE_ID, CFBundleShortVersionString=version,
                    CFBundleVersion=build, MinimumOSVersion="16.7")
        z.writestr(ROOT + "Info.plist", plistlib.dumps(info))
        z.writestr(ROOT + "game", macho(dependency="Sample"))
        if framework:
            prefix = ROOT + "Frameworks/Sample.framework/"
            info.update(CFBundleExecutable="Sample", CFBundleIdentifier="org.example.Sample")
            z.writestr(prefix + "Info.plist", plistlib.dumps(info))
            z.writestr(prefix + "Sample", macho(kind=6))
        z.writestr(ROOT + "Extra.txt", b"check-all-members")
        for name, data in resources.items():
            z.writestr(ROOT + name, data)
    return buf.getvalue()


def inspect(data):
    with zipfile.ZipFile(BytesIO(data)) as archive:
        return inventory.inspect_archive(archive)


class InventoryTest(unittest.TestCase):
    def setUp(self):
        tree = "".join(f"{sha(v)}  {k}\n" for k, v in sorted(DATA.items()))
        known = patch.multiple(inventory, SHARD_COUNT=1, SHARD_BYTES=len(DATA[SHARD]),
                               RESOURCE_SHA256=sha(tree.encode()), MANIFEST_SHA256=sha(DATA[MANIFEST]))
        known.start()
        self.addCleanup(known.stop)

    def test_report(self):
        report = inspect(fixture())
        self.assertEqual(report["zip_entries"], 10)
        self.assertTrue(report["zip_crc_verified"])
        self.assertEqual(report["binaries"]["game"]["required_frameworks"],
                         ["Frameworks/Sample.framework/Sample"])
        self.assertEqual(report["resources"]["shard_bytes"], 6)
        self.assertEqual(report["resources"]["manifest_sha256"], sha(DATA[MANIFEST]))
        self.assertEqual(report["bootstrap"]["remote_scripts"], ["https://prod.example.org/manifest/select.js"])
        self.assertEqual(report["bootstrap"]["splash_remote_icons"], ["https://example.org/icon.ico"])
        self.assertEqual(report["bootstrap"]["bundled_selector_paths"], [])
        self.assertEqual(report["bootstrap"]["missing_local_page_refs"], [])
        self.assertFalse(report["device_tested"])
        self.assertEqual(report["offline_playability"], "unverified")

    def test_other_build_or_missing_framework(self):
        for kwargs in (dict(version="4.5.2"), dict(build="202405300"), dict(framework=False)):
            with self.subTest(kwargs=kwargs), self.assertRaises(ValueError):
                inspect(fixture(**kwargs))

    def test_crc_including_nonresource_files(self):
        data = fixture()
        for token in (b"check-all-members", DATA[SHARD]):
            with self.subTest(token=token), self.assertRaises(zipfile.BadZipFile):
                inspect(data.replace(token, b"-" * len(token)))

    def test_changed_resource_with_valid_zip_crc(self):
        for change in ({MANIFEST: b"replaced"}, {SHARD: b"foobar"}, {SHARD: b"short"}):
            with self.subTest(change=change), self.assertRaises(ValueError):
                inspect(fixture(resources={**DATA, **change}))

    def test_duplicate_member_and_misplaced_shard(self):
        for bad in (SHARD.upper(), SHARD.replace("/ab/", "/ff/")):
            with self.subTest(path=bad), self.assertRaises(ValueError):
                inspect(fixture(resources={**DATA, bad: b"sample"}))

    def test_full_archive_digest(self):
        data = fixture()
        src = Mock(name="input")
        src.name = "fixture.ipa"
        src.open.side_effect = lambda mode: BytesIO(data)
        with patch.object(inventory, "IPA_SHA256", sha(data)):
            self.assertEqual(inventory.inspect_file(src)["ipa_sha256"], sha(data))
        with self.assertRaisesRegex(ValueError, "IPA digest"):
            inventory.inspect_file(src)


if __name__ == "__main__":
    unittest.main()
