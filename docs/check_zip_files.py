# SPDX-License-Identifier: MIT
"""Regression check for Advanced > ZIP > Files and Unpack (#206).

1. Run "python3 check_zip_files.py create DIR" with a new scratch folder.
2. Open each ZIP in CDiE and enable Advanced. Files should list readme.txt,
   empty/ and notes/. Open notes/nested/, check the UTF-8 name and sizes,
   then go up to the root and close. Click Unpack and cancel the folder
   picker. Run "python3 check_zip_files.py cancelled DIR".
3. Unpack stored.zip into DIR/stored and deflated.zip into DIR/deflated.
   Repeat Unpack to the same folder and expect a file conflict. Run
   "python3 check_zip_files.py check DIR" to verify the complete trees.
   Switching from ZIP to the generic Archive type hides both actions.
"""
import argparse
from pathlib import Path
import zipfile


METHODS = {"stored": zipfile.ZIP_STORED, "deflated": zipfile.ZIP_DEFLATED}
FILES = {
    "readme.txt": b"ZIP contents\r\n",
    "notes/nested/пример.txt": "Tea, чай, 茶\n".encode("utf-8") * 20,
    "notes/blank.txt": b"",
    "empty/": b"",
}


def create(folder):
    folder.mkdir()
    for stem, method in METHODS.items():
        (folder / stem).mkdir()
        with zipfile.ZipFile(folder / (stem + ".zip"), "x", method) as archive:
            for name, data in FILES.items():
                archive.writestr(name, data)
                info = archive.getinfo(name)
                print(stem, name, info.file_size, "bytes,", info.compress_size, "packed")


def check(folder, cancelled):
    expected = set()
    for stem, method in METHODS.items():
        source = folder / (stem + ".zip")
        target = folder / stem
        expected.update((source, target))
        if not target.is_dir():
            raise SystemExit("Missing folder " + str(target))
        with zipfile.ZipFile(source) as archive:
            if archive.namelist() != list(FILES):
                raise SystemExit("Unexpected ZIP directory in " + str(source))
            for name, data in FILES.items():
                if archive.getinfo(name).compress_type != method or archive.read(name) != data:
                    raise SystemExit("Source changed in " + str(source) + " at " + name)
                if cancelled:
                    continue
                path = target / name
                if name.endswith("/"):
                    if not path.is_dir():
                        raise SystemExit("Missing directory " + str(path))
                elif not path.is_file() or path.read_bytes() != data:
                    raise SystemExit("Missing or different file " + str(path))
                while path != target:
                    expected.add(path)
                    path = path.parent
    difference = expected.symmetric_difference(folder.rglob("*"))
    if difference:
        raise SystemExit("Unexpected or missing paths " + str(sorted(difference)))
    print("Verified cancellation" if cancelled else "Verified stored and deflated ZIP output")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("action", choices=("create", "cancelled", "check"))
    parser.add_argument("directory", type=Path)
    args = parser.parse_args()
    if args.action == "create":
        create(args.directory)
    else:
        check(args.directory, args.action == "cancelled")
