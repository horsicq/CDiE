# SPDX-License-Identifier: MIT
"""Reproduce the Hash dialog range check (#218).

Run "python3 check_hash_range.py create DIR" to make a new folder. Open
sample.zip, press Ctrl+H and save the initial result as whole.txt. Select
Custom range, set Offset to 0x11 and Size to 37 and click Reload. Save as
range.txt. With the same range, choose MD5 and reload using Enter in Size.
Save as md5.txt. Choose Data, set Method to All, reload and verify that the
whole-file results return. Out-of-range and negative values should leave
the last valid results available. Cancel Save and check the input is intact.

Open part.txt using the same workflow and save its whole-file hashes as
part-hashes.txt. Run "python3 check_hash_range.py check DIR" to compare
both inputs against the saved ranges and check the selected method.
"""
import argparse
import hashlib
from pathlib import Path
import zipfile
import zlib


OFFSET, SIZE = 17, 37
TEXT = b"Simple text for a ZIP range selection.\n" * 10


def create(folder):
    folder.mkdir()
    sample = folder / "sample.zip"
    with zipfile.ZipFile(sample, "x", zipfile.ZIP_DEFLATED) as archive:
        archive.writestr("note.txt", TEXT)
    (folder / "part.txt").write_bytes(sample.read_bytes()[OFFSET:OFFSET + SIZE])


def verify(path, data, offset, method=None):
    rows = path.read_text(encoding="utf-8").splitlines()
    expected = [f"Offset: 0x{offset:X}", f"Size: 0x{len(data):X}"]
    values = {"CRC32": f"{zlib.crc32(data):08x}"}
    for name in ("MD5", "SHA1", "SHA256"):
        values[name] = hashlib.new(name.lower(), data).hexdigest()
    expected += [f"{name}: {value}" for name, value in values.items() if not method or name == method]
    if rows != expected:
        raise ValueError(f"Incorrect report in {path}")
    return rows[2:]


def check(folder):
    sample = folder / "sample.zip"
    data = sample.read_bytes()
    part = (folder / "part.txt").read_bytes()
    with zipfile.ZipFile(sample) as archive:
        if archive.read("note.txt") != TEXT or part != data[OFFSET:OFFSET + SIZE]:
            raise ValueError("Input files changed")
    verify(folder / "whole.txt", data, 0)
    selected = verify(folder / "range.txt", part, OFFSET)
    verify(folder / "md5.txt", part, OFFSET, "MD5")
    if selected != verify(folder / "part-hashes.txt", part, 0):
        raise ValueError("The range and the separate file must have identical digests")
    print("Verified the whole ZIP, custom range, MD5 selection and separate input")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("action", choices=("create", "check"))
    parser.add_argument("folder", type=Path)
    args = parser.parse_args()
    (create if args.action == "create" else check)(args.folder)
