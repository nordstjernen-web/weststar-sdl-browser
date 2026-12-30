"""Make a Finder-ready HFS disk and check both forks with hfsutils."""
# SPDX-License-Identifier: GPL-3.0-or-later
import os
from pathlib import Path
import struct
import subprocess
import sys
import tempfile


def forks(path):
    raw = path.read_bytes()
    data, resources = struct.unpack_from(">II", raw, 83)
    start = 128 + ((data + 127) & ~127)
    if not data or not resources or start + resources > len(raw):
        sys.exit(f"{path}: missing or truncated MacBinary fork")
    return raw[65:73], raw[128:128 + data], raw[start:start + resources]


source, output = map(Path, sys.argv[1:])
original = forks(source)
with tempfile.TemporaryDirectory(dir=output.parent) as directory:
    def run(*args):
        subprocess.run(args, env=dict(os.environ, HOME=directory), check=True)

    disk = Path(directory) / "disk.dsk"
    copied = Path(directory) / "check.bin"
    with disk.open("wb") as stream:
        stream.truncate(((source.stat().st_size >> 20) + 2) << 20)
    run("hformat", "-l", "Weststar", disk)
    try:
        run("hcopy", "-m", source, ":Weststar")
        run("hcopy", "-m", ":Weststar", copied)
    finally:
        run("humount")
    if forks(copied) != original:
        sys.exit("HFS verification failed")
    disk.replace(output)
