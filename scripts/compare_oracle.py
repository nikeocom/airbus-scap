#!/usr/bin/env python3
"""Sweep a SCAP input parameter and compare our engine against the original
OCTOPUS library (run via oracle/sweep_oracle.sh).

The original library is the ground truth, so this turns any parameter into a
calibration data set instead of relying on the three shipped fixtures.

Example:
    scripts/compare_oracle.py --block XMET --index 5 \
        --values 960 990 1013.25 1030 1058
"""
import argparse
import os
import pathlib
import re
import shutil
import subprocess
import sys

REPO = pathlib.Path(__file__).resolve().parents[1]
CLI = REPO / "build" / "src" / "scap_cli" / "scap_cli"
DATA = REPO / "Data"
SWEEP = REPO / "oracle" / "sweep_oracle.sh"

LABELS = [
    "MAXIMUM TAKE-OFF WEIGHT",
    "FIELD LENGTH LIMITED WEIGHT",
    "WEIGHT LIMITED BY FSG",
    "WEIGHT LIMITED BY SSG",
    "VR (IAS)",
    "V2 (IAS)",
]
SHORT = {
    "MAXIMUM TAKE-OFF WEIGHT": "MTOW",
    "FIELD LENGTH LIMITED WEIGHT": "FIELD",
    "WEIGHT LIMITED BY FSG": "FSG",
    "WEIGHT LIMITED BY SSG": "SSG",
    "VR (IAS)": "VR",
    "V2 (IAS)": "V2",
}


# OCTOPUS reports "not applicable" as 0.9E+21; anything near it is not a result.
SENTINEL = 1e20


def set_block(text, block, index, value):
    # The Fortran reader needs an explicit decimal point, otherwise it rejects
    # the whole case and every output comes back as the 0.9E+21 sentinel.
    formatted = f"{float(value):.5f}".rstrip("0")
    if formatted.endswith("."):
        formatted += "0"
    pattern = re.compile(rf"^{block}\s+{index}\s+=.*$", re.MULTILINE)
    new_text, count = pattern.subn(f"{block}  {index}  = {formatted}", text)
    if count == 0:
        raise SystemExit(f"{block} {index} not found in input")
    return new_text


def extract(text):
    values = {}
    for line in text.splitlines():
        if "->" not in line:
            continue
        label, _, tail = line.partition("->")
        if label.strip() in LABELS:
            numbers = re.findall(r"-?\d+\.\d+(?:E[+-]\d+)?", tail)
            if numbers and abs(float(numbers[0])) < SENTINEL:
                values.setdefault(label.strip(), float(numbers[0]))
    return values


def run_ours(in_path, work):
    out = work / (in_path.stem + ".OUT.ours")
    proc = subprocess.run(
        [str(CLI), str(in_path), str(out), str(DATA)], capture_output=True, text=True
    )
    if proc.returncode != 0:
        raise SystemExit(f"scap_cli failed on {in_path.name}: {proc.stderr}")
    return extract(out.read_text())


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--input", default=str(REPO / "DLL test" / "TEST_1.IN"))
    parser.add_argument("--block", required=True)
    parser.add_argument("--index", required=True)
    parser.add_argument("--values", nargs="+", required=True)
    parser.add_argument("--engine", default=os.environ.get("ENGINE", "docker"))
    parser.add_argument("--workdir", default=None)
    args = parser.parse_args()

    base = pathlib.Path(args.input).read_text()
    work = pathlib.Path(args.workdir) if args.workdir else REPO / "build" / "oracle-sweep"
    if work.exists():
        shutil.rmtree(work)
    work.mkdir(parents=True)

    generated = []
    for value in args.values:
        name = f"{args.block}{args.index}_{value}".replace(".", "p").replace("-", "m")
        path = work / f"{name}.IN"
        path.write_text(set_block(base, args.block, args.index, value))
        generated.append((value, path))

    env = dict(os.environ, ENGINE=args.engine)
    subprocess.run(
        [str(SWEEP), str(work)] + [str(p) for _, p in generated],
        check=True,
        env=env,
    )

    print(f"\n=== {args.block} {args.index} : oracle (original OCTOPUS) vs ours ===")
    for label in LABELS:
        print(f"\n-- {SHORT[label]}")
        print(f"{'value':>10} {'oracle':>13} {'ours':>13} {'delta':>11}")
        for value, path in generated:
            oracle_path = work / (path.stem + ".OUT.oracle")
            if not oracle_path.exists():
                print(f"{value:>10}  (no oracle output)")
                continue
            a = extract(oracle_path.read_text()).get(label)
            b = run_ours(path, work).get(label)
            cells = f"{a:>13.3f}" if a is not None else f"{'n/a':>13}"
            cells += f" {b:>13.3f}" if b is not None else f" {'n/a':>13}"
            cells += f" {b - a:>11.1f}" if a is not None and b is not None else f" {'-':>11}"
            print(f"{value:>10} {cells}")


if __name__ == "__main__":
    sys.exit(main())
