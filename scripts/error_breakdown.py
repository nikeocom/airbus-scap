#!/usr/bin/env python3
"""Group the recorded misses by what they measure, and project what fixing each
group would do to the headline.

The median alone hides where the error lives. Most fields are already close;
the headline is held up by a few families that the engine does not compute at
all and fills with whatever value is to hand, which scores as a near-100%
error rather than as a missing feature.

    python3 scripts/error_breakdown.py
"""
import collections
import json
import pathlib
import statistics as st

BASELINE = pathlib.Path(__file__).resolve().parents[1] / "oracle" / "accuracy.json"

FAMILIES = (
    ("take-off distances", (
        "TOR associated", "TOD associated", "ASD associated",
        "All engine TOR", "All engine TOD", "All engine ASD")),
    ("segment / obstacle geometry", (
        "OD1G", "OD1N", "OH1N", "OD2 min", "OD2 max", "V1 associated with")),
)


def family(label):
    for name, needles in FAMILIES:
        if any(n in label for n in needles):
            return name
    return "everything else"


def main():
    misses = json.load(BASELINE.open())["misses"]
    buckets = collections.defaultdict(list)
    for key, rel in misses.items():
        buckets[family(key.split("|", 1)[1])].append(rel)

    print(f"{'family':<32} {'fields':>7} {'median':>10} {'worst':>10}")
    for name, values in sorted(buckets.items(), key=lambda kv: -st.median(kv[1])):
        print(f"  {name:<30} {len(values):>7} {st.median(values):>10.4%} {max(values):>10.4%}")

    every = list(misses.values())
    print(f"\nall {len(every)} scored misses: median {st.median(every):.4%}")

    drop = []
    for name, _ in FAMILIES:
        drop.append(name)
        keep = [v for k, v in misses.items() if family(k.split("|", 1)[1]) not in drop]
        moved = len(every) - len(keep)
        projected = keep + [0.0] * moved
        print(f"  with {' + '.join(drop):<45} exact: median {st.median(projected):>9.4%}"
              f"  ({moved} fields move)")


if __name__ == "__main__":
    main()
