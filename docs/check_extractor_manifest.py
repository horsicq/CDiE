# SPDX-License-Identifier: MIT
"""Regression scenario for Extractor > Dump all (#238).

Run this script with 'create DIR' for a new scratch directory. Open
DIR/embedded.bin in CDiE and use Advanced > Extractor with the default deep
scan. Dump all into DIR/output and run 'check DIR'. Repeat Dump all into
the same output folder. Expect an error and an unchanged, still valid list.

To exercise partial failure, start with a fresh output directory containing
just the second exported file. Dump all should report the name collision.
The manifest should contain just the first file. Cancelling a larger export
likewise lists only files already written, with no list if none completed.
"""
import argparse
import json
from pathlib import Path
import struct
import zlib


def chunk(tag, data):
    return struct.pack(">I", len(data)) + tag + data + struct.pack(">I", zlib.crc32(tag + data))


def fixture():
    # Two RGB pixels and a one-pixel indexed image.
    png = (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", 2, 1, 8, 2, 0, 0, 0))
           + chunk(b"IDAT", zlib.compress(bytes(range(7)))) + chunk(b"IEND", b""))
    gif = bytes.fromhex("47494638396101000100800000000000ffffff2c00000000010001000002014c003b")
    assert len(png) == 72 and len(gif) == 34
    return bytes(64) + png + bytes(128) + gif + bytes(64)


def check(directory):
    source = (directory / "embedded.bin").read_bytes()
    assert source == fixture()
    output = directory / "output"
    manifest = output / "embedded.patch.json"
    records = json.loads(manifest.read_text(encoding="utf-8"))
    assert isinstance(records, list)
    objects = set()
    for entry in records:
        offset, size, name = entry["offset"], entry["size"], entry["filename"]
        assert type(offset) is int and type(size) is int
        assert offset >= 0 and size > 0 and offset + size <= len(source)
        path = Path(name)
        assert path.is_absolute() and path.parent.samefile(output)
        assert path.read_bytes() == source[offset:offset + size]
        objects.add(path.resolve())
    assert len(objects) == len(records)
    assert objects == {p.resolve() for p in output.iterdir() if p != manifest}
    assert {(64, 72), (264, 34)} <= {(r["offset"], r["size"]) for r in records}
    print("Verified", len(records), "exported objects")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("action", choices=("create", "check"))
    parser.add_argument("directory", type=Path)
    args = parser.parse_args()
    if args.action == "create":
        args.directory.mkdir()
        (args.directory / "embedded.bin").write_bytes(fixture())
        (args.directory / "output").mkdir()
    else:
        check(args.directory)
