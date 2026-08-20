#!/usr/bin/env python3
"""Read and query traces produced by the generated LD_PRELOAD tracer.

Each trace line is "<routine> <arg> <arg> ...", where an argument is either a
decoded pointer target "[i=.. f=.. d=..]" or a raw word that was not worth
dereferencing. Fortran passes by reference, so the useful reading of a slot
(int / float / double) depends on the routine's signature.

Usage:
  scripts/trace.py calls  oracle/run/trace.log
  scripts/trace.py args   oracle/run/trace.log perfne_ --slots 0:i 1:f 2:f 3:f
  scripts/trace.py codes  oracle/run/trace.log --routine aadine_
  scripts/trace.py window oracle/run/trace.log --around wflita_ --before 2 --after 12
"""
from __future__ import annotations

import argparse
import re
from collections import Counter, OrderedDict, defaultdict
from dataclasses import dataclass
from pathlib import Path

LINE_RE = re.compile(r"^(\w+)(?: @(0x[0-9a-f]+|\(nil\)))?(.*)$")
ARG_RE = re.compile(r"\[i=(-?\d+) f=(\S+) d=(\S+)\]|(\(nil\)|0x[0-9a-f]+(?:<unmapped>)?)")
BIAS_RE = re.compile(r"^# bias-probe (\w+) runtime=(0x[0-9a-f]+)")
SYMBOLS = Path(__file__).resolve().parent.parent / "oracle/symbols/all_symbols.txt"


@dataclass
class Arg:
    i: int | None = None
    f: float | None = None
    d: float | None = None
    raw: str | None = None

    def as_kind(self, kind: str):
        if self.raw is not None:
            return None
        return {"i": self.i, "f": self.f, "d": self.d}[kind]

    def __str__(self) -> str:
        if self.raw is not None:
            return self.raw
        return f"[i={self.i} f={self.f:g} d={self.d:g}]"


@dataclass
class Call:
    index: int
    name: str
    args: list[Arg]
    caller: int | None = None


class SymbolMap:
    """Maps runtime return addresses back to the routine that contains them."""

    def __init__(self, bias: int = 0):
        self.bias = bias
        entries = []
        if SYMBOLS.exists():
            for line in SYMBOLS.read_text(errors="replace").splitlines():
                parts = line.split()
                if len(parts) == 3 and parts[1] in ("T", "t"):
                    entries.append((int(parts[0], 16), parts[2]))
        entries.sort()
        self.addresses = [address for address, _ in entries]
        self.names = [name for _, name in entries]
        self.by_name = {name: address for address, name in entries}

    def resolve(self, runtime_address: int | None) -> str:
        if runtime_address is None or not self.addresses:
            return "?"
        import bisect

        link = runtime_address - self.bias
        slot = bisect.bisect_right(self.addresses, link) - 1
        if slot < 0:
            return f"0x{runtime_address:x}"
        return f"{self.names[slot]}+0x{link - self.addresses[slot]:x}"


def _number(text: str) -> float | None:
    try:
        return float(text)
    except ValueError:
        return None  # nan / -nan / inf render unparsed on some platforms


def read_trace(path: Path) -> tuple[list[Call], SymbolMap]:
    calls: list[Call] = []
    bias = 0
    symbols = SymbolMap()
    for index, line in enumerate(path.read_text(errors="replace").splitlines()):
        probe = BIAS_RE.match(line)
        if probe:
            link = symbols.by_name.get(probe.group(1))
            if link is not None:
                bias = int(probe.group(2), 16) - link
            continue
        match = LINE_RE.match(line)
        if not match:
            continue
        caller_text = match.group(2)
        caller = int(caller_text, 16) if caller_text and caller_text.startswith("0x") else None
        args: list[Arg] = []
        for found in ARG_RE.finditer(match.group(3)):
            if found.group(1) is not None:
                args.append(Arg(i=int(found.group(1)), f=_number(found.group(2)), d=_number(found.group(3))))
            else:
                args.append(Arg(raw=found.group(4)))
        calls.append(Call(index, match.group(1), args, caller))
    symbols.bias = bias
    return calls, symbols


def cmd_calls(calls: list[Call], args) -> None:
    counts = Counter(call.name for call in calls)
    print(f"{len(calls)} calls, {len(counts)} distinct routines\n")
    print(f"{'count':>7}  routine")
    for name, count in counts.most_common(args.top):
        print(f"{count:7d}  {name}")


def cmd_args(calls: list[Call], args) -> None:
    slots = [(int(spec.split(":")[0]), spec.split(":")[1]) for spec in args.slots]
    seen: OrderedDict[tuple, int] = OrderedDict()
    for call in calls:
        if call.name != args.routine:
            continue
        key = tuple(
            call.args[slot].as_kind(kind) if slot < len(call.args) else None
            for slot, kind in slots
        )
        seen[key] = seen.get(key, 0) + 1
    header = "  ".join(f"arg{slot}({kind})" for slot, kind in slots)
    print(f"{args.routine}: {len(seen)} distinct combinations\n")
    print(f"{'count':>6}  {header}")
    for key, count in list(seen.items())[: args.limit]:
        cells = "  ".join("-" if value is None else f"{value:g}" for value in key)
        print(f"{count:6d}  {cells}")


def cmd_codes(calls: list[Call], args) -> None:
    """Last value seen per integer code in arg0, with the count of calls."""
    last: dict[int, float] = {}
    counts: Counter = Counter()
    values: defaultdict[int, list[float]] = defaultdict(list)
    for call in calls:
        if call.name != args.routine or len(call.args) < 2:
            continue
        code, value = call.args[0].i, call.args[1].f
        if code is None or value is None:
            continue
        last[code] = value
        counts[code] += 1
        values[code].append(value)
    print(f"{args.routine}: {len(last)} codes\n")
    print(f"{'code':>5}  {'calls':>6}  {'final':>14}  {'min':>14}  {'max':>14}")
    for code in sorted(last):
        series = values[code]
        print(f"{code:5d}  {counts[code]:6d}  {last[code]:14.6g}  {min(series):14.6g}  {max(series):14.6g}")


def cmd_from(calls: list[Call], symbols: SymbolMap, args) -> None:
    """Who actually called a routine, resolved through the recorded return address."""
    counts: Counter = Counter()
    for call in calls:
        if args.routine and call.name != args.routine:
            continue
        counts[(call.name, symbols.resolve(call.caller))] += 1
    print(f"load bias 0x{symbols.bias:x}\n")
    print(f"{'count':>7}  {'routine':<12}  called from")
    for (name, site), count in counts.most_common(args.limit):
        print(f"{count:7d}  {name:<12}  {site}")


def cmd_window(calls: list[Call], args) -> None:
    hits = [call.index for call in calls if call.name == args.around]
    if args.occurrence is not None:
        hits = hits[args.occurrence : args.occurrence + 1]
    for hit in hits[: args.limit]:
        print(f"----- {args.around} at line {hit + 1} -----")
        for call in calls[max(0, hit - args.before) : hit + args.after + 1]:
            marker = ">>" if call.index == hit else "  "
            rendered = " ".join(str(a) for a in call.args[: args.slots])
            print(f"{marker} {call.name:10s} {rendered}")
        print()


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("command", choices=["calls", "args", "codes", "window", "from"])
    parser.add_argument("trace")
    parser.add_argument("routine", nargs="?")
    parser.add_argument("--top", type=int, default=40)
    parser.add_argument("--limit", type=int, default=60)
    parser.add_argument("--slots", nargs="*", default=["0:i", "1:f"])
    parser.add_argument("--around")
    parser.add_argument("--before", type=int, default=2)
    parser.add_argument("--after", type=int, default=10)
    parser.add_argument("--occurrence", type=int)
    args = parser.parse_args()

    calls, symbols = read_trace(Path(args.trace))
    if args.command == "calls":
        cmd_calls(calls, args)
    elif args.command == "args":
        cmd_args(calls, args)
    elif args.command == "codes":
        args.routine = args.routine or "aadine_"
        cmd_codes(calls, args)
    elif args.command == "from":
        cmd_from(calls, symbols, args)
    else:
        args.slots = 6
        cmd_window(calls, args)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
