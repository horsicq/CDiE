# SPDX-License-Identifier: MIT
"""Check Advanced > Entropy exports and Count (#216).

Use "python3 check_entropy_exports.py create DIR" to make a new scratch folder.
For each input in DIR, open it in CDiE with Advanced enabled. In Entropy,
leave the region filter empty and use Save for regions.csv and Save diagram
for before.svg in that input's folder. Cancel a save and attempt to save over
the input. Neither should change the file or close the Entropy window.

Try Count 0 and 1001. Both must leave the diagram unchanged. Enter 7, click
Reload and save the new plot as seven.svg. The larger file should now show
Block 00002492. Select Bytes and save bytes.csv and bytes.svg. Close the
window and use "python3 check_entropy_exports.py check DIR" to verify both
sets of reports. Use English labels and the default chart colors.
"""
import argparse
from collections import Counter
import csv
import math
from pathlib import Path
from xml.etree import ElementTree
import zipfile


TEXT = b"ABCDEFGHIJKLMNOPQRSTUVWXYZabc"
LARGE = b"A" * 32768 + bytes(range(256)) * 128 + b"Z"
SVG = "{http://www.w3.org/2000/svg}"


def create(root):
    root.mkdir()
    (root / "small").mkdir()
    with zipfile.ZipFile(root / "small" / "sample.zip", "x", zipfile.ZIP_DEFLATED) as archive:
        archive.writestr("hello.txt", TEXT)
    (root / "large").mkdir()
    (root / "large" / "sample.dat").write_bytes(LARGE)


def require(ok, path):
    if not ok:
        raise ValueError(f"Unexpected contents in {path}")


def check_table(path, data, counts):
    with path.open(encoding="utf-8", newline="") as stream:
        header, *rows = csv.reader(stream)
    require(header == ["Offset", "Size", "Entropy", "Status", "Name"] and len(rows) == 1, path)
    offset, size, entropy, _, name = rows[0]
    expected = -sum(n / len(data) * math.log2(n / len(data)) for n in counts.values())
    require(name == "Data" and int(offset, 16) == 0 and int(size, 16) == len(data), path)
    require(abs(float(entropy.replace(",", ".")) - expected) < 0.00001, path)


def check_plot(path, kind, color, count):
    plot = ElementTree.parse(path).getroot()
    require(plot.tag == SVG + "svg" and plot.get("viewBox") == "0 0 1200 720", path)
    attribute = "stroke" if kind == "line" else "fill"
    items = [item for item in plot.findall(SVG + kind) if item.get(attribute) == color]
    require(len(items) == count, path)
    if kind == "line":
        require(all(float(item.get("x2")) > float(item.get("x1")) for item in items), path)
        require(all(a.get("x2") == b.get("x1") for a, b in zip(items, items[1:])), path)


def check(path, initial):
    folder = path.parent
    data = path.read_bytes()
    if path.suffix == ".zip":
        with zipfile.ZipFile(path) as archive:
            require(len(data) == 147 and archive.read("hello.txt") == TEXT, path)
    else:
        require(data == LARGE, path)
    counts = Counter(data)
    check_table(folder / "regions.csv", data, counts)
    check_plot(folder / "before.svg", "line", "#d62222", initial)
    check_plot(folder / "seven.svg", "line", "#d62222", 7)
    table = folder / "bytes.csv"
    with table.open(encoding="utf-8", newline="") as stream:
        header, *rows = csv.reader(stream)
    require(header[:2] == ["Byte", "Count"] and len(rows) == 256, table)
    require({int(row[0], 16): int(row[1]) for row in rows} == {i: counts[i] for i in range(256)}, table)
    check_plot(folder / "bytes.svg", "rect", "#2778c4", len(counts))
    print(f"Verified both CSV tables and all three plots for {path}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("action", choices=("create", "check"))
    parser.add_argument("folder", type=Path)
    args = parser.parse_args()
    if args.action == "create":
        create(args.folder)
    else:
        check(args.folder / "small" / "sample.zip", 1)
        check(args.folder / "large" / "sample.dat", 100)
