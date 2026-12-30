#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Provision private RNG state on the host, once per installation."""
import hashlib
import os
from pathlib import Path
import secrets
import sys


def record():
    seed = secrets.token_bytes(64)
    return seed + hashlib.sha256(seed).digest()


if __name__ == "__main__":
    if len(sys.argv) != 2:
        sys.exit("usage: seed.py PATH/Weststar.seed")
    path = Path(sys.argv[1])
    data = record()
    with os.fdopen(os.open(path, os.O_CREAT | os.O_EXCL | os.O_WRONLY, 0o600), "wb") as f:
        f.write(data)
        f.flush()
        os.fsync(f.fileno())
