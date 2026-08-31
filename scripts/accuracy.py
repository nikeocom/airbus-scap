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


ITEM = re.compile(
    r"<item index=\"\s*(?P<index>\d+)\s*\">\s*<value>\s*(?P<value>\S+)\s*</value>"
    r".*?<description>\s*(?P<description>.*?)\s*</description>",
    re.S)
ARRAY = re.compile(r"<array name=\"\s*(?P<name>[^\"]+?)\s*\">(?P<body>.*?)</array>",
                   re.S)


def read_xml(path):
    """Every array item of an XML report, keyed by array and index.

    The fixtures label their own items, and the array names are the ones the
    library's exported getters carry, so the description can be used as the
    field name rather than inventing one.
    """
    found = {}
    text = pathlib.Path(path).read_text(errors="replace")
    for array in ARRAY.finditer(text):
        name = array.group("name")
        for item in ITEM.finditer(array.group("body")):
            try:
                value = float(item.group("value"))
            except ValueError:
                continue
            key = f"{name}({int(item.group('index'))})"
            description = item.group("description").strip()
            found[key] = (value, description)
    return found


def fixtures():
    for folder in ("DLL test", "EXE test"):
        for reference in sorted((REPO / folder).glob("*.OUT*")):
            if reference.suffix not in (".OUT", ".xml"):
                continue
            stem = reference.name.split(".OUT")[0]
            source = reference.parent / f"{stem}.IN"
            if source.exists():
                yield f"{folder}/{stem}", source, reference


def is_code(label):
    """Limitation codes are labels, not measurements. A relative error on one
    means nothing — printing 19 where the original prints 6 is not 217% wrong,
    it is simply the wrong limitation — so they are scored as right or wrong
    and kept out of the numeric summary."""
    return "limitation code" in label.lower()


def run_engine(source, reference, scratch):
    """Produce a report in the same shape as the reference and read it back."""
    xml = reference.suffix == ".xml"
    produced = pathlib.Path(scratch) / ("out.OUT.xml" if xml else "out.OUT")
    run = subprocess.run([str(CLI), str(source), str(produced), str(DATA)],
                         capture_output=True, text=True)
    if run.returncode != 0:
        return None, run.stderr.strip()
    if not xml:
        return {label: (value, label) for label, value in read_report(produced).items()}, None
    return read_xml(produced), None


def score():
    """Relative miss for every comparable field of every fixture."""
    misses = {}
    for name, source, reference in fixtures():
        if reference.suffix == ".xml":
            expected = read_xml(reference)
        else:
            expected = {label: (value, label)
                        for label, value in read_report(reference).items()}
        with tempfile.TemporaryDirectory() as scratch:
            actual, failure = run_engine(source, reference, scratch)
        if actual is None:
            print(f"{name}: engine failed: {failure}", file=sys.stderr)
            continue

        for key, (want, description) in expected.items():
            if abs(want) >= NOT_APPLICABLE:
                continue
            entry = actual.get(key)
            if entry is None or abs(entry[0]) >= NOT_APPLICABLE:
                continue
            label = f"{key} {description}".strip() if description != key else key
            # Scaled by the larger of the two rather than by the reference, so
            # a field the original reports as zero cannot produce an unbounded
            # miss and drown out everything else. This reads the same as a
            # relative error wherever a relative error means anything, and
            # saturates at 100% where it does not.
            scale = max(abs(want), abs(entry[0]), 1e-6)
            misses[f"{name}|{label}"] = abs(entry[0] - want) / scale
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
    readiness = {}
    print(f"{'fixture / limit':<28} {'original':>11} {'bank':>11} "
          f"{'fallback':>11} {'reported':>11}  gate")
    for name, source, reference in fixtures():
        # The three gated limits are named lines, so the text reports say this
        # on their own and the XML fixtures would only repeat it by index.
        if reference.suffix == ".xml":
            continue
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
            if fallback is not None:
                readiness.setdefault(limit, []).append(
                    (name, abs(bank - want), abs(fallback - want)))
            # Only worth flagging when the discarded answer was the better one.
            if took == "fallback" and abs(bank - want) < abs(chosen - want):
                took += "  <- bank was closer"
            print(f"  {limit:<26} {want:>11.1f} {bank:>11.1f} "
                  f"{(fallback if fallback is not None else float('nan')):>11.1f} "
                  f"{chosen:>11.1f}  {took}")

    # A field can be ungated once the reverse-engineered bank is at least as
    # close as the fitted fallback everywhere, which is a check rather than a
    # judgement, so it is worth running rather than remembering.
    print("\nready to ungate?")
    for limit, rows in readiness.items():
        losing = [(name, bank, fall) for name, bank, fall in rows if bank > fall]
        if not losing:
            print(f"  {limit:<8} yes — the bank is at least as close everywhere")
            continue
        worst = max(losing, key=lambda r: r[1] - r[2])
        print(f"  {limit:<8} no — behind on {len(losing)} of {len(rows)}, "
              f"worst {worst[0]} by {worst[1] - worst[2]:.0f} kg")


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
        if not keys:
            continue
        shown = sorted(keys)[:6]
        more = f", and {len(keys) - len(shown)} more" if len(keys) > len(shown) else ""
        print(f"{title} ({len(keys)}): {', '.join(shown)}{more}\n")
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
