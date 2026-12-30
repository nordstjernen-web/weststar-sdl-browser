"""Copy clang-retro/mac-sdk headers and Open Transport glue for Retro68 GCC."""
# SPDX-License-Identifier: GPL-3.0-or-later
from pathlib import Path
import shutil
import sys

if len(sys.argv) != 3:
    sys.exit("usage: prepare-sdk.py MAC_SDK_CHECKOUT NEW_DIRECTORY")
source, output = map(Path, sys.argv[1:])
glue = (source / "runtime/libc/ot.c").read_bytes()
if b'__asm__("__imp_" #name) __attribute__((weak))' not in glue:
    sys.exit("Unexpected Open Transport glue. Check the SDK revision.")
output.mkdir()
shutil.copytree(source / "include", output / "include")
for path in (output / "include").rglob("*.h"):
    original = path.read_bytes()
    data = original.replace(b'MAC_IMPORT(name) __asm__("__imp_" #name)', b'MAC_IMPORT(name)')
    for kind, pack in [(b"mac68k", b"push, 2"), (b"power", b"push, 16"), (b"reset", b"pop")]:
        data = data.replace(b"#pragma options align=" + kind, b"#pragma pack(" + pack + b")")
    if data != original:
        path.write_bytes(data)

# Use Retro68's import libraries and CPU macro.
glue = glue.replace(b' __asm__("__imp_" #name) __attribute__((weak))', b'')
glue = glue.replace(b"defined(__powerpc__)", b"defined(__ppc__)")
(output / "ot.c").write_bytes(glue)
