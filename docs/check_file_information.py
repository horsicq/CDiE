# SPDX-License-Identifier: MIT
"""Check the CDiE generic File Information dialog (#217).

Run "python3 check_file_information.py create DIR" to make a new folder.
Use English labels. Open each sample and use Advanced > File Information
or Ctrl+I. Copy all, then paste into a UTF-8 file named after the sample
with .info appended, e.g. example.zip.info. Run the script with "check DIR".
"""
import argparse
from pathlib import Path
import zipfile


SAMPLES = {
    "example.zip": ("ZIP", "zip", "2.0", "application/zip"),
    "note.txt": ("Text", "txt", "-", "text/plain"),
    "empty": ("Empty", "-", "-", "inode/x-empty"),
}


def create(folder):
    folder.mkdir()
    with zipfile.ZipFile(folder / "example.zip", "x", zipfile.ZIP_DEFLATED) as archive:
        archive.writestr("hello.txt", "ABCDEFGHIJKLMNOPQRSTUVWXYZabc")
    (folder / "note.txt").write_bytes(b"Hello world\r\n")
    (folder / "empty").touch()


def check(folder):
    for name, (kind, extension, version, mime) in SAMPLES.items():
        path = folder / name
        size = path.stat().st_size
        if name == "example.zip" and size != 147:
            raise SystemExit("Expected the 147-byte ZIP fixture")
        lines = (folder / (name + ".info")).read_text(encoding="utf-8-sig").splitlines()
        if not lines or not lines[0].startswith("Path: ") or not Path(lines[0][6:]).samefile(path):
            raise SystemExit("Unexpected path for " + name)
        expected = [f"File size: {size} bytes", "File type: " + kind, "Extension: " + extension,
                    "Version: " + version, "MIME: " + mime]
        if lines[1:] != expected:
            raise SystemExit("Unexpected metadata for " + name + " " + repr(lines[1:]))
        print("Verified", name, size, "bytes", mime)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("action", choices=("create", "check"))
    parser.add_argument("folder", type=Path)
    args = parser.parse_args()
    if args.action == "create":
        create(args.folder)
    else:
        check(args.folder)
