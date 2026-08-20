#!/usr/bin/env python3
"""Sweep XMET inputs (temperature, wind, QNH) and report how the engine reacts.

Used to check that every meteorological input actually reaches the takeoff
computation instead of being silently ignored.
"""
import argparse
import pathlib
import re
import subprocess
import sys
import tempfile

REPO = pathlib.Path(__file__).resolve().parents[1]
CLI = REPO / "build" / "src" / "scap_cli" / "scap_cli"
DATA = REPO / "Data"

LABELS = [
    "MAXIMUM TAKE-OFF WEIGHT",
    "FIELD LENGTH LIMITED WEIGHT",
    "WEIGHT LIMITED BY FSG",
    "WEIGHT LIMITED BY SSG",
    "MINIMUM V1 (IAS)",
    "VR (IAS)",
    "V2 (IAS)",
]

SHORT = {
    "MAXIMUM TAKE-OFF WEIGHT": "MTOW",
    "FIELD LENGTH LIMITED WEIGHT": "FIELD",
    "WEIGHT LIMITED BY FSG": "FSG",
    "WEIGHT LIMITED BY SSG": "SSG",
    "MINIMUM V1 (IAS)": "V1",
    "VR (IAS)": "VR",
    "V2 (IAS)": "V2",
}


def set_block(text, block, index, value):
    pattern = re.compile(rf"^{block}\s+{index}\s+=.*$", re.MULTILINE)
    replacement = f"{block}  {index}  = {value}"
    new_text, count = pattern.subn(replacement, text)
    if count == 0:
        raise SystemExit(f"{block} {index} not found in input")
    return new_text


def run(text):
    with tempfile.TemporaryDirectory() as tmp:
        tmp = pathlib.Path(tmp)
        src = tmp / "case.IN"
        dst = tmp / "case.OUT"
        src.write_text(text)
        proc = subprocess.run(
            [str(CLI), str(src), str(dst), str(DATA)],
            capture_output=True,
            text=True,
        )
        if proc.returncode != 0:
            raise SystemExit(f"scap_cli failed: {proc.stderr}")
        return dst.read_text()


def extract(out_text):
    values = {}
    for line in out_text.splitlines():
        if "->" not in line:
            continue
        label, _, tail = line.partition("->")
        label = label.strip()
        if label in LABELS:
            numbers = re.findall(r"-?\d+\.\d+(?:E[+-]\d+)?", tail)
            if numbers:
                values.setdefault(label, float(numbers[0]))
    return values


def sweep(base_text, block, index, points, title):
    print(f"\n=== {title} ({block} {index}) ===")
    rows = []
    for point in points:
        values = extract(run(set_block(base_text, block, index, point)))
        rows.append((point, values))
    print(f"{'value':>10} " + " ".join(f"{SHORT[label]:>13}" for label in LABELS))
    for point, values in rows:
        cells = " ".join(f"{values.get(label, float('nan')):>13.3f}" for label in LABELS)
        print(f"{point:>10} {cells}")
    for label in LABELS:
        series = [v for _, values in rows if (v := values.get(label)) is not None]
        if len(series) > 1 and max(series) - min(series) < 1e-6:
            print(f"  NO REACTION: {SHORT[label]}")


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("input", nargs="?", default=str(REPO / "DLL test" / "TEST_1.IN"))
    args = parser.parse_args()

    base = pathlib.Path(args.input).read_text()
    sweep(base, "XMET", 5, ["960.00", "1013.25", "1030.00", "1058.00"], "QNH")
    sweep(base, "XMET", 2, ["-15.000", "-7.000", "0.000", "7.000", "15.000"], "Wind")
    sweep(base, "XMET", 1, ["0.000", "15.000", "30.000", "44.000"], "Temperature")
    sweep(base, "RWYD", 1, ["-75.0", "621.0", "2000.0", "4941.0"], "Elevation")


if __name__ == "__main__":
    sys.exit(main())
