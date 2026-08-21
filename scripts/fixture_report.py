#!/usr/bin/env python3
"""Run every fixture that ships a text report through our engine and print how
far each reported quantity sits from the original's own answer.

The XML fixtures carry raw arrays rather than the report labels, so only the
text ones are compared here. That still covers the worst case, TEST_4.

Example:
    scripts/fixture_report.py
    scripts/fixture_report.py --labels "MAXIMUM TAKE-OFF WEIGHT"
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

DEFAULT_LABELS = [
    "MAXIMUM TAKE-OFF WEIGHT",
    "FIELD LENGTH LIMITED WEIGHT",
    "WEIGHT LIMITED BY FSG",
    "WEIGHT LIMITED BY SSG",
    "V1 (IAS)",
    "VR (IAS)",
    "V2 (IAS)",
]

VALUE = re.compile(r"^(?P<label>.+?)\s*->\s*(?P<value>-?[\d.]+(?:[eE][-+]?\d+)?)")


def read_report(path):
    """Pull every 'LABEL -> value' line out of a text report."""
    found = {}
    for line in pathlib.Path(path).read_text(errors="replace").splitlines():
        match = VALUE.match(line.strip())
        if match:
            found.setdefault(match.group("label").strip(), float(match.group("value")))
    return found


def fixtures():
    for folder in ("DLL test", "EXE test"):
        for reference in sorted((REPO / folder).glob("*.OUT")):
            source = reference.with_suffix(".IN")
            if source.exists():
                yield f"{folder}/{reference.stem}", source, reference


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--labels", nargs="*", default=DEFAULT_LABELS)
    args = parser.parse_args()

    width = max(len(label) for label in args.labels)
    worst = 0.0
    for name, source, reference in fixtures():
        expected = read_report(reference)
        with tempfile.TemporaryDirectory() as scratch:
            produced = pathlib.Path(scratch) / "out.OUT"
            run = subprocess.run([str(CLI), str(source), str(produced), str(DATA)],
                                 capture_output=True, text=True)
            if run.returncode != 0:
                print(f"{name}: engine failed: {run.stderr.strip()}")
                continue
            actual = read_report(produced)

        print(f"\n{name}")
        for label in args.labels:
            if label not in expected:
                continue
            want = expected[label]
            if label not in actual:
                print(f"  {label:<{width}}  {want:>12.3f}   missing")
                continue
            got = actual[label]
            delta = got - want
            relative = abs(delta) / max(abs(want), 1e-9)
            worst = max(worst, relative)
            print(f"  {label:<{width}}  {want:>12.3f} {got:>12.3f} {delta:>+12.3f}"
                  f" {relative * 100:>8.3f}%")

    print(f"\nlargest relative miss: {worst * 100:.3f}%")
    return 0


if __name__ == "__main__":
    sys.exit(main())
