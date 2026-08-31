#!/usr/bin/env python3
"""Score the engine against every fixture and say what moved since last time.

Reading a report next to the original's own is enough to see whether a number
is right, but not whether a change helped: the fixtures the heuristics were
fitted on are already exact and cannot improve, and the one that is badly wrong
is wrong by so much that a real gain looks like noise beside it. So this keeps
a baseline in oracle/accuracy.json and prints the difference against it, which
is the part worth reading after a change.

    scripts/accuracy.py                 # score, and diff against the baseline
    scripts/accuracy.py --save          # score, and make this the baseline
    scripts/accuracy.py --full          # every field, not just what moved

Every label the original prints is compared, not a chosen few, so a change
cannot improve a watched number by spoiling an unwatched one without saying so.
"""
import argparse
import json
import os
import pathlib
import re
import statistics
import subprocess
import sys
import tempfile

REPO = pathlib.Path(__file__).resolve().parents[1]
CLI = REPO / "build" / "src" / "scap_cli" / "scap_cli"
DATA = REPO / "Data"
BASELINE = REPO / "oracle" / "accuracy.json"

VALUE = re.compile(r"^(?P<label>.+?)\s*->\s*(?P<value>-?[\d.]+(?:[eE][-+]?\d+)?)")

# The original files a quantity that does not apply as 9e20 rather than
# leaving it out, and comparing those says nothing.
NOT_APPLICABLE = 1e20

# Anything below this is the difference between the Windows executable that
# produced the fixtures and the Linux library, not an error of ours.
PLATFORM_FLOOR = 1e-5


def read_report(path):
    found = {}
    for line in pathlib.Path(path).read_text(errors="replace").splitlines():
        match = VALUE.match(line.strip())
        if match:
            found.setdefault(match.group("label").strip(),
                             float(match.group("value")))
    return found


def fixtures():
    for folder in ("DLL test", "EXE test"):
        for reference in sorted((REPO / folder).glob("*.OUT")):
            source = reference.with_suffix(".IN")
            if source.exists():
                yield f"{folder}/{reference.stem}", source, reference


def is_code(label):
    """Limitation codes are labels, not measurements. A relative error on one
    means nothing — printing 19 where the original prints 6 is not 217% wrong,
    it is simply the wrong limitation — so they are scored as right or wrong
    and kept out of the numeric summary."""
    return "LIMITATION CODE" in label


def score():
    """Relative miss for every comparable field of every fixture."""
    misses = {}
    for name, source, reference in fixtures():
        expected = read_report(reference)
        with tempfile.TemporaryDirectory() as scratch:
            produced = pathlib.Path(scratch) / "out.OUT"
            run = subprocess.run(
                [str(CLI), str(source), str(produced), str(DATA)],
                capture_output=True, text=True)
            if run.returncode != 0:
                print(f"{name}: engine failed: {run.stderr.strip()}",
                      file=sys.stderr)
                continue
            actual = read_report(produced)

        for label, want in expected.items():
            if abs(want) >= NOT_APPLICABLE:
                continue
            got = actual.get(label)
            if got is None or abs(got) >= NOT_APPLICABLE:
                continue
            misses[f"{name}|{label}"] = abs(got - want) / max(abs(want), 1e-9)
    return misses


def headline(misses):
    codes = {k: v for k, v in misses.items() if is_code(k.split("|", 1)[-1])}
    values = sorted(v for k, v in misses.items() if k not in codes)
    if not values:
        return {}
    return {
        "fields": len(values),
        "exact": sum(1 for v in values if v <= PLATFORM_FLOOR),
        "within_0.1pc": sum(1 for v in values if v <= 1e-3),
        "within_1pc": sum(1 for v in values if v <= 1e-2),
        "median": statistics.median(values),
        "worst": values[-1],
        "codes_right": sum(1 for v in codes.values() if v == 0.0),
        "codes": len(codes),
    }


def show_headline(now, before):
    print(f"{'':22} {'now':>12} {'baseline':>12}")
    for key, value in headline(now).items():
        was = headline(before).get(key) if before else None
        fmt = (lambda v: f"{v * 100:.4f}%") if key in ("median", "worst") \
            else (lambda v: f"{int(v):d}")
        print(f"  {key:<20} {fmt(value):>12} "
              f"{(fmt(was) if was is not None else '-'):>12}")


# The reported limit weights do not come straight from the reverse-engineered
# bank: preferNeuralWeight hands the answer back to a fitted fallback whenever
# the two disagree by more than its tolerance. So work on the bank can be real
# and still leave every reported number untouched, which is what makes a
# release look unchanged. These are the labels to read the two paths against.
GATED = {
    "field": "FIELD LENGTH LIMITED WEIGHT",
    "fsg": "WEIGHT LIMITED BY FSG",
    "ssg": "WEIGHT LIMITED BY SSG",
}


def show_gate():
    print(f"{'fixture / limit':<28} {'original':>11} {'bank':>11} "
          f"{'fallback':>11} {'reported':>11}  gate")
    for name, source, reference in fixtures():
        expected = read_report(reference)
        with tempfile.TemporaryDirectory() as scratch:
            run = subprocess.run(
                [str(CLI), str(source), str(pathlib.Path(scratch) / "out.OUT"),
                 str(DATA)],
                capture_output=True, text=True,
                env={**os.environ, "SCAP_DEBUG_WEIGHTS": "1"})
        seen = {}
        for line in run.stderr.splitlines():
            parts = line.rsplit(None, 1)
            if len(parts) == 2:
                try:
                    seen[parts[0].strip()] = float(parts[1])
                except ValueError:
                    pass
        print(name)
        for limit, label in GATED.items():
            want = expected.get(label)
            bank = seen.get(f"{limit}, neural")
            fallback = seen.get(f"{limit}, heuristic")
            chosen = seen.get(f"{limit}, chosen")
            if want is None or bank is None or chosen is None:
                continue
            took = "bank" if abs(chosen - bank) < 1e-6 else "fallback"
            # Only worth flagging when the discarded answer was the better one.
            if took == "fallback" and abs(bank - want) < abs(chosen - want):
                took += "  <- bank was closer"
            print(f"  {limit:<26} {want:>11.1f} {bank:>11.1f} "
                  f"{(fallback if fallback is not None else float('nan')):>11.1f} "
                  f"{chosen:>11.1f}  {took}")


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--save", action="store_true",
                        help="record this run as the baseline")
    parser.add_argument("--full", action="store_true",
                        help="list every field, not only what moved")
    parser.add_argument("--moved", type=float, default=1e-6,
                        help="smallest change in relative miss worth printing")
    parser.add_argument("--gate", action="store_true",
                        help="show what the gate discards before it reports")
    args = parser.parse_args()

    if not CLI.exists():
        print(f"build the CLI first: {CLI}", file=sys.stderr)
        return 2

    if args.gate:
        show_gate()
        return 0

    now = score()
    before = json.loads(BASELINE.read_text())["misses"] if BASELINE.exists() else {}

    if args.full:
        print(f"{'field':<58} {'miss':>10}")
        for key in sorted(now, key=lambda k: -now[k]):
            print(f"  {key:<56} {now[key] * 100:>9.4f}%")
        print()

    better, worse, appeared, vanished = [], [], [], []
    # With no baseline every field is new, which is not worth saying.
    for key, value in before and now.items() or ():
        was = before.get(key)
        if was is None:
            appeared.append(key)
        elif value < was - args.moved:
            better.append((key, was, value))
        elif value > was + args.moved:
            worse.append((key, was, value))
    vanished = [k for k in before if k not in now]

    for title, rows in (("improved", better), ("regressed", worse)):
        if not rows:
            continue
        print(f"{title}:")
        for key, was, value in sorted(rows, key=lambda r: r[1] - r[2]):
            print(f"  {key:<56} {was * 100:>9.4f}% -> {value * 100:.4f}%")
        print()
    for title, keys in (("new fields", appeared), ("fields gone", vanished)):
        if keys:
            print(f"{title}: {', '.join(sorted(keys))}\n")
    if before and not (better or worse or appeared or vanished):
        print("nothing moved since the baseline\n")

    show_headline(now, before)

    if args.save:
        BASELINE.parent.mkdir(parents=True, exist_ok=True)
        BASELINE.write_text(json.dumps(
            {"misses": now, "headline": headline(now)}, indent=2, sort_keys=True) + "\n")
        print(f"\nbaseline written to {BASELINE.relative_to(REPO)}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
