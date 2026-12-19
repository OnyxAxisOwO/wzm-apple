# WZM-Apple — Warzone Mobile 3.10 Native Port for Apple Silicon (macOS & iOS)

> **🍎 macOS（Apple Silicon）简体中文一键部署与运行教程**：请直接查看 **[README_macOS.md](./README_macOS.md)**，或直接双击 / 运行傻瓜式一键脚本 **[`./mac-setup-and-run.command`](./mac-setup-and-run.command)**！
>
> **亮点概览**：macOS ARM64 原生 Metal/MoltenVK 渲染 · 2K/3.2K HiDPI Retina · 自动解锁 120–190 FPS（Metal FIFO 防合成器饿死） · 游戏内零冲突右上角实时 FPS 浮层 · R↔B 偏色 & MoltenVK 缓存投毒彻底修复 · 双层全简体中文化（`WZM_LANG=auto|zh|en`） · 实验性 iOS ARM64 移植（`--target ios`）。

---

## Upstream Technical Overview (WZM Recomp)

Same model as Savage Wind / NX2navi: this project contains **no game code or data**.
It is a toolkit that turns **your own** `libgame.so` (ARM64 Android) into C source,
compiles that into a native x86-64 program, and supplies a runtime that stands in for Android.
Don't share generated code or builds.

## Status (2026-11-21)

**Boot progress (tested on Linux x86-64 in the build session):**

| Stage | State |
|---|---|
| 1. Map `libgame.so`, apply 141k relocations, resolve 467 imports | **done** |
| 2. Run all 1,970 static constructors (C++ runtime, engine registries, locales) | **done**: all 1,970 run natively |
| 3. `JNI_OnLoad` on the emulated Java VM (`runtime/jni.c`) | **done**: returns JNI 1.4 and registers 66 native methods (`registered_natives.txt`) |
| 4. Start the game: MainActivity setup, `GameActivity.initializeNativeCode`, start/resume/surface/focus, permission bootstrap | **done**: the engine's own main thread runs, indexes 2,687 assets from the APKs, and asks for Vulkan |
| 5. Vulkan on Windows | **working**: instance, device on the real GPU, memory, buffers, Win32 window surface and a 1600x900 swapchain (3 images); tested headless on lavapipe (`tests/t6.c`) |
| 6. Engine start-up | 29 engine threads run (audio mixer, Bink, file-system and CDN-install workers, database, job workers). The engine then needs its content zones and stops with `DEV ERROR 10486`: the index that maps file names to the bundled shards came from the (dead) CDN. See `CONTENT.md` |
| 7. Lab mod (local lobby/bots/equipment) as native hooks | not started (`lab_patch_map.csv` maps every hook) |

**Components:**

| Part | State |
|---|---|
| ARM64 → C translator (`tools/arm64rec.py`) | all 201,005 functions / 18.4 M instructions translate. Every generated file compiles with 0 errors |
| Tests (`tests/`) | 5 differential suites, all passing (below) |
| Runtime: loader, dispatcher, setjmp/longjmp, Linux syscall layer, emulated JNI | working |
| Shims: libc strings/stdio/printf (AArch64 varargs), libm, pthread/sem, time, memory, process, wide chars, signals (recorded) | working for everything boot stages 1–3 use |
| Encrypted functions | 2,869 functions (~1.4 %) are encrypted on disk by the protector; none are needed for stages 1–3. About 2,000 are reached through vtables, so gameplay will need them: see "Encrypted functions" |

**Important build note:** compile the generated code with `-O1` (the default in `build.py`). At `-O0` the
full game is 2.6 GB of machine code, more than x86-64's 2 GB PC-relative limit. At `-O1` it is about 1.2 GB.

## Verification

Every test builds C code twice: for ARM64 (clang, then through the recompiler) and natively for x86-64.
Both versions run on the same inputs, and results must match bit for bit.

* `t1.c` — integer/flags/bitfields/128-bit/div/overflow, switch jump tables, recursion, function pointers,
  stack arguments, struct returns, scalar FP, conversions, memory ops, GNU vector code, auto-vectorized
  loops, atomics. **196,575 checks, 0 failures** at -O0, -O1, -O2, -O3, -Os and with LSE/crypto/fp16.
* `t2.c` — NEON intrinsics (saturating, halving, rounding shifts, narrowing/widening, tables,
  permutes, pairwise, reductions, structured loads/stores, FP min/max/NaN propagation, conversions,
  rounding modes) against plain-C references written from the Arm rules. **21,000 checks, 0 failures**.
* `t3.c` — printf family through the AArch64 varargs shims vs host libc. **3,000 checks, 0 failures**.
* `t4.c` — 6 guest threads with mutexes, condition variables, `pthread_once`, TLS keys, atomics. **0 failures**.
* `t5.c` — `setjmp`/`longjmp` through deep recursion of recompiled frames. **3,000 checks, 0 failures**.
* FRECPE/FRSQRTE checked against Arm's published values.

Run: `cd tests && ./run.sh t1.c list_t1.h O2 -O2` (Linux, needs clang + lld).

## Building (Windows)

Double-click `WZM-Builder.bat` (or drop the .apks on it). It sets up Python and llvm-mingw in `_toolchain`,
extracts `libgame.so`, translates, compiles and links, and puts `wzm.exe`, `libgame.so`, `apk_paths.txt`
and `Start WZM.bat` into `output\WZM`. The first build compiles ~2.5 CPU-hours at -O1; later builds only
recompile files that changed.

`WZM-Test.bat` does the same, then runs the game once for `WZM_RUN_SECONDS` (default 90) and writes
`output\WZM\wzm_log.txt` plus a one-line result in `output\WZM\test_done.txt`.

Environment switches for `wzm.exe`: `WZM_RUN_SECONDS`, `WZM_ROOT` (folder that stands for the Android
file system, default `fs` next to wzm.exe), `WZM_APKS` (APK list instead of `apk_paths.txt`), `WZM_IO_LOG=1`
(log every file and asset access), `WZM_JNI_QUIET=1`, `WZM_ENCRYPTED=stop`, `WZM_TRACE=1`, `WZM_OFFLINE=1` (no network).

Networking: the game's own libcurl/OpenSSL talk to the network through real sockets (Winsock), the same way the phone
does; every lookup and connection is logged as `[net] ...`. The game's content CDN (`prod.cdni.callofduty.com`) still
answers, so missing content can be fetched as on a phone. CA certificates (Mozilla set) are installed at the Android
path `fs/system/etc/security/cacerts/` by the builder.

On a hardware fault the runtime prints a `[crash]` report: faulting address, the recompiled game function, the guest
return address and every thread's state. After a fatal `DEV ERROR` the engine crashes on purpose
(`str wzr, [#0x13]`, as on a phone) so its crash reporter can take a dump; exit code 0xC0000005 then is expected.

## Encrypted functions

About 2,936 functions are stored encrypted on disk by the protector. The translator recognises them by
content (undecodable words, SVE instructions, `udf` with a payload, branches out of the code) and compiles
each one as a guard instead of translating noise. When the game calls one, the guard prints
`[enc] call #N into encrypted function 0x...` with its caller and appends it to `encrypted_calls.txt`;
by default it returns 0 and the game continues (`WZM_ENCRYPTED=stop` ends the run there instead). The full
list is in `output\work\build\gen\encrypted_functions.txt`.

If you have a runtime memory image of your own loaded `libgame.so`, run
`tools/patch_image.py libgame.so image.bin libgame.patched.so --encrypted encrypted_functions.txt`. It refuses an
image from a different build, or one taken with the Lab/Frida hooks active. A patched library translates like any
other: the guards disappear by themselves. This project does not provide or describe dumping or decryption tools.

## Layout

```
tools/arm64rec.py    translator (one C function per guest function; registers cached in locals)
tools/elfmodel.py    ELF/eh_frame/PLT/relocation reader, extra entry discovery
tools/patch_image.py merge a user-provided runtime image
runtime/rt.h         CPU context, flags, memory, Arm-exact FP/NEON/atomic helpers
runtime/rt.c         loader, relocations, dispatcher, estimates, AES/SHA/CRC
runtime/shims_*.c    host implementations of Android imports
runtime/shims_io.c   file descriptors, Android paths -> fs\, pipes, poll, stat/dirent in bionic layout, stdio
runtime/shims_android.c  ALooper, AAssetManager (reads the APKs directly), ANativeWindow, sensors, AAudio, dl*
runtime/shims_misc.c fortified string functions, fnmatch, processes (refused), networking (offline)
runtime/inflate.c    DEFLATE decoder for compressed assets
runtime/main.c       boot sequence (stages 1-4)
tests/               differential test suites
build.py             end-to-end build
```

## Protected functions (libzgslppm.so) and extra modules

120 functions are reached through stubs `mov x14, #index; adrp x15, 0xee48000; br x15`. The code at 0xee48000 is a
small resolver shipped in libgame.so: it `dlopen()`s **libzgslppm.so** (packaged in the APK next to libgame.so) and
jumps to the export whose 7-letter name is stored at 0xee48200 + 8 x index (#32 = `kbzvwnn`). libzgslppm.so is an
ordinary, unencrypted AArch64 library (8 MB of code, eh_frame present; its functions run a bytecode interpreter).
It needs **libvmpc.so**, which the Java side loads with `System.loadLibrary("vmpc")`; its JNI_OnLoad keeps the
JavaVM that libzgslppm.so asks for.

Both libraries are translated like libgame.so, as extra modules:

- `tools/builder.py` extracts them from the APK; `build.py --extra libzgslppm.so:1 --extra libvmpc.so:2` translates
  them (`arm64rec.py --module N`: functions `m<N>_f_*`, table `rt_fn_table_m<N>`, own load base `rt_mod_base[N]`,
  calls to imports go through the module's own GOT, filled by the loader) into `gen_m1/`, `gen_m2/`.
- `runtime/rt.c` loads each module at its own base, applies its relocations (symbols defined by another module first,
  then the host shims), runs its initialisers, and `rt_call` dispatches into it. `dlopen`/`dlsym` return the
  modules and their exports.
- At start-up `main.c` loads libvmpc.so and calls its JNI_OnLoad, as the Java side does. The first call through a
  protector stub loads libzgslppm.so and resolves the export, as the resolver at 0xee48000 does (`[enc] protected
  function #N = libzgslppm.so!name -> resolved`).

Why it matters: #32 runs right after `code_post_gfx` is loaded and fills in the loaded asset pointer
(`ldr x8,[x19]; str x8,[x20]` after the call at 0x39d363c). With it stubbed out the engine finds required
`code_post_gfx` assets missing and stops with `DEV ERROR 10486`.

The 2,932 "encrypted" functions in libgame.so (and 627 in libzgslppm.so) are a separate matter: byte ranges the
classifier judges to be data or noise; none has been reached.

## Next steps (in order)

1. Run with the extra modules; check that #32 and the rest of start-up get past `DEV ERROR 10486`.
2. Content still missing after that: let the game's CDN installer fetch it (networking and TLS work), or copy the data
   folder of a device that installed the game while the servers were up.
3. First frame, audio (AAudio -> WASAPI), input.
4. Port the Lab script to native hooks (`lab_patch_map.csv`); in particular its legacy-GPU-list override (0x2854a30
   returns 1 when called from 0x19ea3d0 / 0x15ab9ac once Vulkan is up), which also gates the CDN download.
5. C++ exceptions: libunwind's jump-to-landing-pad routine via host setjmp frames.

## Entry points found at run time

Jump tables the translator cannot resolve statically are caught at run time: the address goes to
`output\WZM\missing_entries.txt`, the next build moves it to `known_entries.txt` and translates it as an entry point.
