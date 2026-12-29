# SPDX-License-Identifier: MIT
"""Regression check for Advanced > MANIFEST.MF (#237).

Run "python3 check_jar_manifest.py create DIR" to make a new scratch folder.
Open each JAR in CDiE and enable Advanced. Click MANIFEST.MF, check the
Unicode comment, toggle wrapping and cancel Save. The suggested name must
be MANIFEST.MF. Save to a new file named stored.mf or deflated.mf matching
the JAR stem. A second Save to the same file should leave it intact.

Switch to plain.zip. The MANIFEST.MF action must disappear. Reopen either
JAR and check that the action comes back. Close the preview and run
"python3 check_jar_manifest.py check DIR" to compare the original contents
and the exported files, including the final blank line.
"""
import argparse
from pathlib import Path
import zipfile


TEXT = "Manifest-Version: 1.0\r\nCreated-By: parity test\r\nComment: чай Ω 猫\r\n\r\n".encode("utf-8")
MEMBER = "META-INF/MANIFEST.MF"
ARCHIVES = {"stored": zipfile.ZIP_STORED, "deflated": zipfile.ZIP_DEFLATED}


def create(folder):
    folder.mkdir()
    with zipfile.ZipFile(folder / "plain.zip", "x") as archive:
        archive.writestr("data/note.txt", "hello world")
    for stem, method in ARCHIVES.items():
        with zipfile.ZipFile(folder / (stem + ".jar"), "x", method) as archive:
            archive.writestr(MEMBER, TEXT)
            archive.writestr("data/note.txt", "hello world")


def check(folder):
    for stem, method in ARCHIVES.items():
        with zipfile.ZipFile(folder / (stem + ".jar")) as archive:
            if archive.getinfo(MEMBER).compress_type != method or archive.read(MEMBER) != TEXT:
                raise SystemExit("Unexpected source manifest in " + stem + ".jar")
        if (folder / (stem + ".mf")).read_bytes() != TEXT:
            raise SystemExit("Manifest bytes differ in " + stem + ".mf")
        print("Verified", stem + ".mf", len(TEXT), "bytes")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("action", choices=("create", "check"))
    parser.add_argument("directory", type=Path)
    args = parser.parse_args()
    if args.action == "create":
        create(args.directory)
    else:
        check(args.directory)
