#!/usr/bin/env python3
"""Decode oracle/run/perfne.log (raw hex words captured from the original
perfne_) into physical values, and summarise what each group converged to.

Columns in the log are the first four bytes of each perfne_ argument:
a2 = trial weight (kg), a3 = V1/VR ratio, a4 = V2/Vs ratio, out = group result.
"""
import argparse
import collections
import pathlib
import re
import struct
import sys

REPO = pathlib.Path(__file__).resolve().parents[1]

LINE = re.compile(
    r"call=(\d+) group=(-?\d+) a2=([0-9a-f]{8}) a3=([0-9a-f]{8}) a4=([0-9a-f]{8})"
    r" c1=([0-9a-f]{8}) c2=([0-9a-f]{8}) out=([0-9a-f]{8})"
)


def f32(hex_word):
    return struct.unpack("<f", struct.pack("<I", int(hex_word, 16)))[0]


def parse(path):
    rows = []
    for line in pathlib.Path(path).read_text().splitlines():
        m = LINE.match(line.strip())
        if not m:
            continue
        call, group = int(m.group(1)), int(m.group(2))
        rows.append(
            {
                "call": call,
                "group": group,
                "weight": f32(m.group(3)),
                "v1vr": f32(m.group(4)),
                "v2vs": f32(m.group(5)),
                "out": f32(m.group(8)),
            }
        )
    return rows


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("log", nargs="?", default=str(REPO / "oracle" / "run" / "perfne.log"))
    parser.add_argument("--group", type=int, action="append",
                        help="show every call for this group (repeatable)")
    args = parser.parse_args()

    rows = parse(args.log)
    print(f"{len(rows)} calls\n")

    by_group = collections.defaultdict(list)
    for row in rows:
        by_group[row["group"]].append(row)

    print(f"{'group':>6} {'calls':>6} {'w_first':>10} {'w_last':>10} {'out_first':>12} {'out_last':>12}")
    for group in sorted(by_group):
        calls = by_group[group]
        print(f"{group:>6} {len(calls):>6} {calls[0]['weight']:>10.1f} {calls[-1]['weight']:>10.1f}"
              f" {calls[0]['out']:>12.5f} {calls[-1]['out']:>12.5f}")

    for group in args.group or []:
        print(f"\n=== every call for group {group} ===")
        print(f"{'call':>6} {'weight':>11} {'v1vr':>7} {'v2vs':>7} {'out':>13}")
        for row in by_group.get(group, []):
            print(f"{row['call']:>6} {row['weight']:>11.2f} {row['v1vr']:>7.4f}"
                  f" {row['v2vs']:>7.4f} {row['out']:>13.6f}")


if __name__ == "__main__":
    sys.exit(main())
