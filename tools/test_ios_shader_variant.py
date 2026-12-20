"""Replay the 3.10 selector from a local build; no game data is checked in.

python3 tools/test_ios_shader_variant.py ../out-ios/work/build
"""
from pathlib import Path
import subprocess
import sys
import tempfile

from elfmodel import Elf


def main(build):
    elf = Elf(build / 'libgame.patched.so')
    with tempfile.TemporaryDirectory() as tmp:
        work = Path(tmp)
        with (work / 'selector.inc').open('w') as out:
            for address in ('2922494', '2923068', '2922c30', '2923220', '29223d0'):
                sig = 'void f_' + address + '(Ctx *__restrict c) {'
                for path in (build / 'gen').glob('rec_*.c'):
                    data = path.read_bytes()
                    start = data.find(sig.encode())
                    if start >= 0:
                        out.write(data[start:data.index(b'\n}',start)+2].decode() + '\n')
                        break
                else:
                    raise RuntimeError('Missing generated function ' + address)
        (work / 'rows').write_bytes(elf.read(0x5564868, 18 * 0x38))
        tools = Path(__file__).resolve().parent
        subprocess.run(['clang','-std=c11','-O1','-fsanitize=address,undefined',
                        '-I',str(work),'-I',str(tools.parent/'runtime'),
                        str(tools/'test_ios_shader_variant.c'),'-o',str(work/'test')],check=True)
        subprocess.run([str(work/'test')],cwd=work,check=True)


if __name__ == '__main__':
    main(Path(sys.argv[1]))
