"""Exercise pack generation and the native read path with synthetic iOS stream chunks."""
from pathlib import Path
import subprocess
import tempfile
import unittest
import zlib

from pack_ios_streams import ENTRY, HEADER, MAGIC, pack


PROBE = r'''
#include "ios_streams.h"
int main(int argc, char **argv) {
    for (int i = 1; i < argc; i++) {
        unsigned char *body = (unsigned char *)1;
        size_t size = 1;
        if (ios_stream_read(argv[i], &body, &size)) {
            if (!body || fwrite(body, 1, size, stdout) != size) return 2;
            free(body);
        } else if (body || size) return 3;
    }
    return 0;
}
'''
PREFIX = "/android/wzm_2/23/"
PATH = "ff/0123456789abcdff_00000005_0"
ALT = PATH[:-1] + "1"


class StreamPackTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.tmp = tempfile.TemporaryDirectory()
        cls.root = Path(cls.tmp.name)
        cls.output = cls.root / "wzm_streams.pack"
        cls.probe = cls.root / "probe"
        include = Path(__file__).resolve().parents[1] / "runtime"
        subprocess.run(["clang", "-O2", "-Wall", "-Werror", "-I", include, "-o", cls.probe,
                        "-pthread", "-x", "c", "-"], input=PROBE.encode(), check=True)
        (cls.root / "ff").mkdir()
        for path, data in [(ALT, b"other"), (PATH + ".fill123.st", b"temp"),
                           (PATH, b"first"), ("ff/00000000000000ff_00000007_0", b"short")]:
            (cls.root / path).write_bytes(data)
        pack(cls.root, cls.output)
        cls.good = cls.output.read_bytes()

    @classmethod
    def tearDownClass(cls):
        cls.tmp.cleanup()

    def read(self, *suffixes):
        paths = [PREFIX + suffix for suffix in suffixes]
        return subprocess.check_output([self.probe, *paths], cwd=self.root)

    def test_roundtrip(self):
        self.output.write_bytes(self.good)
        self.assertEqual(len(self.good), HEADER.size + 2 * ENTRY.size + 10)
        self.assertEqual(self.read(PATH, ALT, PATH), b"firstotherfirst")
        self.assertEqual(self.read(PATH[1:], PATH + "x", PATH[:-1] + "2", "00" + PATH[2:],
                                   PATH.replace("00000005", "ffffffff"), "../" + PATH, ""), b"")

    def test_broken_pack(self):
        self.output.unlink(missing_ok=True)
        self.assertEqual(self.read(PATH), b"")
        for broken in (self.good[:8], self.good[:-1], self.good + b"!", self.good[:16] + b"X" + self.good[17:],
                       HEADER.pack(MAGIC, 0xffffffff, 0)):
            self.output.write_bytes(broken)
            self.assertEqual(self.read(PATH), b"")
        self.output.write_bytes(self.good[:-1] + b"!")
        self.assertEqual(self.read(ALT, PATH), b"first")

    def test_wrong_offset_or_size(self):
        for offset, tag in [(0, 10), (1 << 63, 10), (HEADER.size + ENTRY.size, 0xffffffff)]:
            index = ENTRY.pack(0x0123456789abcdff, offset, tag, zlib.crc32(b"first"))
            self.output.write_bytes(HEADER.pack(MAGIC, 1, zlib.crc32(index)) + index + b"first")
            self.assertEqual(self.read(PATH), b"")


if __name__ == "__main__":
    unittest.main()
