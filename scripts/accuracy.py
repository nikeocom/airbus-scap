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
    scripts/accuracy.py --record "why"  # append history, redraw README chart
    scripts/accuracy.py --chart         # redraw the chart from history only

Every label the original prints is compared, not a chosen few, so a change
cannot improve a watched number by spoiling an unwatched one without saying so.
"""
import argparse
import datetime as dt
import json
import os
import pathlib
import re
import statistics
import subprocess
import sys
import tempfile
from xml.sax.saxutils import escape as xml_escape

REPO = pathlib.Path(__file__).resolve().parents[1]
CLI = REPO / "build" / "src" / "scap_cli" / "scap_cli"
DATA = REPO / "Data"
BASELINE = REPO / "oracle" / "accuracy.json"
HISTORY = REPO / "oracle" / "accuracy_history.json"
CHART = REPO / "oracle" / "accuracy.svg"
README = REPO / "README.md"

# TEST_4 is the fixture the fitted fallback does not already match, so those
# three weights are the ones the chart has to keep visible even when the
# headline median is dominated by XML CLIMIT noise.
WATCHED = {
    "test4_mtow": "EXE test/TEST_4|MAXIMUM TAKE-OFF WEIGHT",
    "test4_fllw": "EXE test/TEST_4|FIELD LENGTH LIMITED WEIGHT",
    "test4_obs": "EXE test/TEST_4|WEIGHT LIMITED OBS (V1MAX)",
}

README_START = "<!-- accuracy-chart:start -->"
README_END = "<!-- accuracy-chart:end -->"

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


def pct(rel, digits=2):
    value = rel * 100.0
    if 0.0 < value < 0.01:
        return f"{value:.4f}%"
    return f"{value:.{digits}f}%"


def git_head():
    run = subprocess.run(["git", "rev-parse", "--short", "HEAD"],
                         cwd=REPO, capture_output=True, text=True)
    return run.stdout.strip() if run.returncode == 0 else ""


def load_history():
    if not HISTORY.exists():
        return []
    return json.loads(HISTORY.read_text()).get("points", [])


def watched_from(misses):
    return {name: misses[key] for name, key in WATCHED.items() if key in misses}


def make_point(misses, note=""):
    return {
        "at": dt.datetime.now(dt.timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ"),
        "commit": git_head(),
        "note": note,
        "headline": headline(misses),
        "watched": watched_from(misses),
    }


def save_history(points):
    HISTORY.parent.mkdir(parents=True, exist_ok=True)
    HISTORY.write_text(json.dumps({"points": points}, indent=2) + "\n")


def _scale(value, lo, hi, y0, y1):
    if hi <= lo:
        hi = lo + 1e-9
    t = (value - lo) / (hi - lo)
    return y0 + (1.0 - t) * (y1 - y0)


def _polyline(xs, ys, color):
    points = " ".join(f"{x:.1f},{y:.1f}" for x, y in zip(xs, ys))
    return (
        f'<polyline fill="none" stroke="{color}" stroke-width="2" '
        f'points="{points}"/>'
    )


def _dots(xs, ys, color):
    return "".join(
        f'<circle cx="{x:.1f}" cy="{y:.1f}" r="3.5" fill="{color}"/>'
        for x, y in zip(xs, ys)
    )


def render_svg(points):
    """Two stacked charts, no extra libraries: TEST_4 weights and the headline."""
    width, height = 720, 500
    left, right = 58, 688
    panels = (
        (52, 220, "TEST_4 miss", (
            ("test4_mtow", "#c0392b", "MTOW"),
            ("test4_fllw", "#e67e22", "FLLW"),
        )),
        (268, 436, "all fixtures", (
            ("median", "#2980b9", "median"),
            ("exact_frac", "#27ae60", "exact / fields"),
            ("codes_frac", "#8e44ad", "codes right"),
        )),
    )

    def series_values(key):
        values = []
        for point in points:
            if key in ("median",):
                values.append(point.get("headline", {}).get("median", 0.0) * 100.0)
            elif key == "exact_frac":
                head = point.get("headline", {})
                fields = head.get("fields") or 1
                values.append(100.0 * head.get("exact", 0) / fields)
            elif key == "codes_frac":
                head = point.get("headline", {})
                codes = head.get("codes") or 1
                values.append(100.0 * head.get("codes_right", 0) / codes)
            else:
                values.append(point.get("watched", {}).get(key, 0.0) * 100.0)
        return values

    n = max(len(points), 1)
    xs = [left if n == 1 else left + i * (right - left) / (n - 1)
          for i in range(len(points))]

    parts = [
        f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 {width} {height}" '
        f'role="img" aria-label="Engine accuracy across reverse-engineering iterations">',
        '<rect width="100%" height="100%" fill="#fafafa"/>',
        '<text x="360" y="22" text-anchor="middle" font-family="system-ui,sans-serif" '
        'font-size="15" fill="#222">Engine accuracy by iteration</text>',
    ]

    for y0, y1, title, series in panels:
        parts.append(
            f'<text x="{left}" y="{y0 - 10}" font-family="system-ui,sans-serif" '
            f'font-size="11" fill="#555">{xml_escape(title)}</text>'
        )
        values_by_key = {key: series_values(key) for key, _, _ in series}
        hi = max((v for vals in values_by_key.values() for v in vals), default=1.0)
        hi = max(hi, 1.0)
        lo = 0.0
        for frac in (0.0, 0.5, 1.0):
            y = _scale(lo + frac * (hi - lo), lo, hi, y0, y1)
            label = f"{lo + frac * (hi - lo):.1f}%"
            parts.append(
                f'<line x1="{left}" y1="{y:.1f}" x2="{right}" y2="{y:.1f}" '
                f'stroke="#e6e6e6"/>'
            )
            parts.append(
                f'<text x="{left - 6}" y="{y + 3:.1f}" text-anchor="end" '
                f'font-family="system-ui,sans-serif" font-size="10" fill="#888">'
                f'{label}</text>'
            )
        parts.append(
            f'<rect x="{left}" y="{y0}" width="{right - left}" height="{y1 - y0}" '
            f'fill="none" stroke="#ccc"/>'
        )
        legend_x = left + 8
        for key, color, label in series:
            ys = [_scale(v, lo, hi, y0, y1) for v in values_by_key[key]]
            if xs:
                parts.append(_polyline(xs, ys, color))
                parts.append(_dots(xs, ys, color))
            parts.append(
                f'<rect x="{legend_x}" y="{y1 + 8}" width="10" height="10" fill="{color}"/>'
                f'<text x="{legend_x + 14}" y="{y1 + 17}" font-family="system-ui,sans-serif" '
                f'font-size="11" fill="#333">{xml_escape(label)}</text>'
            )
            legend_x += 110

    for i, (x, point) in enumerate(zip(xs, points)):
        label = point.get("commit") or f"#{i + 1}"
        anchor = "start" if i == 0 else "end" if i == len(xs) - 1 else "middle"
        parts.append(
            f'<text x="{x:.1f}" y="478" text-anchor="{anchor}" '
            f'font-family="system-ui,sans-serif" font-size="10" fill="#666">'
            f'{xml_escape(label)}</text>'
        )

    parts.append("</svg>\n")
    CHART.write_text("".join(parts))
    return CHART


def readme_chart_block(points):
    latest = points[-1] if points else {}
    head = latest.get("headline", {})
    watched = latest.get("watched", {})
    median = head.get("median", 0.0) * 100.0
    exact = head.get("exact", 0)
    fields = head.get("fields", 0)
    codes_right = head.get("codes_right", 0)
    codes = head.get("codes", 0)
    rows = [
        "| when | commit | median | exact | codes | TEST_4 MTOW | TEST_4 FLLW | note |",
        "| --- | --- | ---: | ---: | ---: | ---: | ---: | --- |",
    ]
    for point in points:
        h = point.get("headline", {})
        w = point.get("watched", {})
        note = (point.get("note") or "").replace("|", "/")
        rows.append(
            "| {when} | `{commit}` | {median} | {exact}/{fields} | "
            "{codes_right}/{codes} | {mtow} | {fllw} | {note} |".format(
                when=(point.get("at") or "")[:10],
                commit=point.get("commit") or "—",
                median=pct(h.get("median", 0.0)),
                exact=h.get("exact", 0),
                fields=h.get("fields", 0),
                codes_right=h.get("codes_right", 0),
                codes=h.get("codes", 0),
                mtow=pct(w.get("test4_mtow", 0.0), 1),
                fllw=pct(w.get("test4_fllw", 0.0), 1),
                note=note,
            )
        )
    table = "\n".join(rows)
    return (
        f"{README_START}\n"
        f"![Engine accuracy across iterations](oracle/accuracy.svg)\n\n"
        f"Latest: median **{median:.2f}%**, {exact} exact of {fields} fields, "
        f"limitation codes **{codes_right}/{codes}**. TEST_4 MTOW miss "
        f"**{watched.get('test4_mtow', 0.0) * 100.0:.1f}%**, FLLW "
        f"**{watched.get('test4_fllw', 0.0) * 100.0:.1f}%**.\n\n"
        f"{table}\n\n"
        f"Redraw after an engine-facing port with "
        f"`python3 scripts/accuracy.py --record \"why this iteration\"`.\n"
        f"{README_END}"
    )


def update_readme(points):
    block = readme_chart_block(points)
    if README.exists():
        text = README.read_text()
        if README_START in text and README_END in text:
            pre, rest = text.split(README_START, 1)
            _, post = rest.split(README_END, 1)
            README.write_text(pre + block + post)
            return README
        README.write_text(text.rstrip() + "\n\n## Engine accuracy\n\n" + block + "\n")
        return README
    README.write_text(
        "# revers-airbus\n\n"
        "C++ port of Airbus SCAP/OCTOPUS takeoff performance, reverse-engineered "
        "from `scap_octopus_linux.so`. Match internals, not fitted `.OUT` numbers. "
        "Verified mechanisms live in [`oracle/FINDINGS.md`](oracle/FINDINGS.md).\n\n"
        "## Engine accuracy\n\n"
        + block + "\n"
    )
    return README


def record_point(misses, note=""):
    point = make_point(misses, note)
    points = load_history()
    if points:
        last = points[-1]
        if last.get("commit") == point["commit"] and last.get("headline") == point["headline"]:
            render_svg(points)
            update_readme(points)
            print(f"already recorded {point['commit']}; chart refreshed")
            return points
    points.append(point)
    save_history(points)
    render_svg(points)
    update_readme(points)
    print(f"recorded {point['commit']} -> {CHART.relative_to(REPO)}")
    return points


def refresh_chart():
    points = load_history()
    if not points:
        print(f"no history at {HISTORY.relative_to(REPO)}; run with --record first",
              file=sys.stderr)
        return 1
    render_svg(points)
    update_readme(points)
    print(f"chart written to {CHART.relative_to(REPO)}")
    return 0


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
    parser.add_argument("--record", nargs="?", const="", metavar="NOTE",
                        help="append this run to the accuracy history and redraw README.md")
    parser.add_argument("--chart", action="store_true",
                        help="redraw oracle/accuracy.svg and README.md from history")
    args = parser.parse_args()

    if args.chart:
        return refresh_chart()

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
    if args.record is not None:
        record_point(now, args.record)
    return 0


if __name__ == "__main__":
    sys.exit(main())
