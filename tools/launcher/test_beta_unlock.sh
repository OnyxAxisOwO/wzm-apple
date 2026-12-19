#!/bin/bash
# Build the real launcher with the hidden-beta test thread (test_beta_unlock.c) and run its four phases.
# Everything lives in _logs/beta_unlock_test/ (ignored by git). A launcher window opens for a few seconds per phase.
cd "$(dirname "$0")/../.." || exit 1
TC=_toolchain/llvm-mingw/bin; D=_logs/beta_unlock_test
mkdir -p "$D"
$TC/x86_64-w64-mingw32-clang.exe -O1 -Wall -municode -mwindows -Itools/launcher -o "$D/test_beta_unlock.exe" tools/launcher/test_beta_unlock.c \
    -luser32 -lgdi32 -ldwmapi -lshell32 -lcomdlg32 -lwinhttp > "$D/build.log" 2>&1 || { cat "$D/build.log"; echo BUILD FAILED; exit 1; }
grep -c warning "$D/build.log" | sed 's/^/warnings: /'
rc=0
for ph in fresh persist betainstall betachannel; do "$D/test_beta_unlock.exe" $ph || rc=1; done
cat "$D/test_result.txt"; exit $rc
