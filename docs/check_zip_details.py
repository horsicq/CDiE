# SPDX-License-Identifier: MIT
"""Regression scenario for Advanced > ZIP (#227).

Run "python3 check_zip_details.py create DIR" to make a new scratch folder.
Open each ZIP in CDiE and check the printed Advanced caption. Click that
button to open Binary. The tree should start at the ZIP root, with the
archive comment and the member paths in Strings. Under Central directory,
select the nested text file. Check its method, sizes, CRC32 and local header
offset in Inspector against the printed values. Strings should show its
path, comment and text. Select End of central directory and check that
the archive comment replaces the file text. Return to the root and close.
Run "python3 check_zip_details.py check DIR" to verify that the input files
are intact and no unpacked files appeared. Test Files and Unpack separately
with check_zip_files.py.
"""
import argparse
from io import BytesIO
from pathlib import Path
from zipfile import ZIP_DEFLATED, ZIP_STORED, ZipFile, ZipInfo


METHODS = {ZIP_STORED: "Store", ZIP_DEFLATED: "Deflate"}
CASES = {
    "stored": ("[Store]", [ZIP_STORED]),
    "deflated": ("[Deflate]", [ZIP_DEFLATED]),
    "mixed": ("[Store, Deflate]", [ZIP_DEFLATED, ZIP_STORED, ZIP_DEFLATED]),
    "blank": ("", []),
}


def fixture(methods):
    buf = BytesIO()
    with ZipFile(buf, "w") as archive:
        archive.comment = b"ZIP notes"
        archive.writestr(ZipInfo("notes/"), b"")
        archive.writestr(ZipInfo("notes/blank.txt"), b"", ZIP_DEFLATED)
        for index, method in enumerate(methods):
            name = "notes/nested/пример.txt" if not index else f"notes/file{index}.txt"
            info = ZipInfo(name)
            info.comment = f"Note {index}".encode()
            archive.writestr(info, "Hello, мир!\n" * 10, method)
            print(name, METHODS[method], info.file_size, "bytes,", info.compress_size,
                  "packed, CRC32", f"{info.CRC:08X}", "offset", info.header_offset)
    return buf.getvalue()


def run(folder, create):
    if create:
        folder.mkdir()
    elif {p.name for p in folder.iterdir()} != {name + ".zip" for name in CASES}:
        raise SystemExit("Unexpected or missing files")
    for name, (suffix, methods) in CASES.items():
        path = folder / (name + ".zip")
        print(path.name, "ZIP(2.0)" + suffix)
        data = fixture(methods)
        if create:
            path.write_bytes(data)
        elif path.read_bytes() != data:
            raise SystemExit("Source changed in " + str(path))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("action", choices=("create", "check"))
    parser.add_argument("directory", type=Path)
    args = parser.parse_args()
    run(args.directory, args.action == "create")
