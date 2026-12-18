# SPDX-License-Identifier: MPL-2.0
# Copyright (c) 2026 retromodding90 and the Open-rFactor contributors
"""Small functions several tools of this folder share, written once. A tool imports it with this folder put first on
its path (`python -I` leaves the script's own folder out):

    sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
    import helpers  # noqa: E402
"""
import hashlib
import re

# The copyright line each file of the engine carries after its SPDX line (NOTICE): the tools that write a source file
# write it too.
ENGINE_COPYRIGHT = "Copyright (c) 2026 retromodding90 and the Open-rFactor contributors"


def percentile(values, fraction):
    """The value at that fraction (0 to 1) of the values sorted, the nearest rank; 0.0 without values."""
    if not values:
        return 0.0
    ordered = sorted(values)
    return ordered[min(len(ordered) - 1, int(fraction * (len(ordered) - 1) + 0.5))]


def list_keys(text):
    """The public keys of game/listkeys.h (its text) that check the list servers' file: both, or an empty list."""
    keys = [re.search(r'^#define LISTFILE_KEY_%s "([0-9a-f]{64})"\s*$' % which, text, re.M) for which in ("MAIN", "BACKUP")]
    return [k.group(1) for k in keys] if all(keys) and keys[0].group(1) != keys[1].group(1) else []


def file_sha256(path):
    """The SHA-256 of a file's bytes, in hexadecimal, read a mebibyte at a time."""
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for block in iter(lambda: f.read(1 << 20), b""):
            h.update(block)
    return h.hexdigest()
