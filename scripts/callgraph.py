#!/usr/bin/env python3
"""Build a call graph from an objdump -d listing of the original OCTOPUS library.

The shipped scap_octopus_linux.so has no usable DWARF, but its symbol table is
intact, so every Fortran routine keeps its name. Parsing the disassembly into
functions and their `call` edges gives the real structure of the computation,
which is what the reimplementation has to follow.

Internal calls go through the PLT (the library is PIC and calls itself via
imported symbols), so a stub address has to be resolved through the GOT slot it
jumps to and the matching R_386_JUMP_SLOT relocation.

Prepare the inputs once:
  objdump -d --no-show-raw-insn <lib> > oracle/symbols/full_disasm.txt
  objdump -R <lib> | grep JUMP_SLOT   > oracle/symbols/jump_slots.txt

Usage:
  scripts/callgraph.py tree runscap_ --depth 4
  scripts/callgraph.py callers perfne_
  scripts/callgraph.py body cbelta_ --out /tmp/cbelta.asm
  scripts/callgraph.py stats --top 40
  scripts/callgraph.py path runscap_ perfne_
"""
from __future__ import annotations

import argparse
import re
import sys
from collections import defaultdict, deque
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
DISASM = ROOT / "oracle/symbols/full_disasm.txt"
JUMP_SLOTS = ROOT / "oracle/symbols/jump_slots.txt"

# .got VMA from the section table; PIC stubs address their slot relative to it.
GOT_BASE = 0x6DC120

FUNC_RE = re.compile(r"^([0-9a-f]+) <([^>]+)>:$")
INSN_RE = re.compile(r"^\s*([0-9a-f]+):\s+(.*)$")
CALL_RE = re.compile(r"^call l?\s*|^calll?\s+")
CALL_TARGET_RE = re.compile(r"^calll?\s+0x([0-9a-f]+)")
PLT_JMP_RE = re.compile(r"^jmpl?\s+\*0x([0-9a-f]+)\(%ebx\)")

# Intel Fortran runtime, libc and compiler helpers: not part of the algorithm.
NOISE_PREFIXES = (
    "for_", "__", "_intel_", "_gfortran", "call_gmon", "mem", "str", "malloc",
    "free", "exit", "abort", "signal", "getenv", "time", "clock", "rand",
)
NOISE_EXACT = {
    "sin", "cos", "tan", "asin", "acos", "atan", "atan2", "exp", "log", "log10",
    "sqrt", "pow", "fabs", "floor", "ceil", "sinh", "cosh", "tanh",
}


def is_library_noise(name: str) -> bool:
    return name.startswith(NOISE_PREFIXES) or name in NOISE_EXACT


class Program:
    def __init__(self, disasm: Path, jump_slots: Path):
        self.bodies: dict[str, list[str]] = {}
        self.order: list[str] = []
        self.calls: dict[str, list[str]] = {}
        self.callers: dict[str, set[str]] = defaultdict(set)
        self.slots = self._load_slots(jump_slots)
        self.plt: dict[int, str] = {}
        self._parse(disasm)

    @staticmethod
    def _load_slots(path: Path) -> dict[int, str]:
        slots: dict[int, str] = {}
        if not path.exists():
            return slots
        for line in path.read_text(errors="replace").splitlines():
            parts = line.split()
            if len(parts) >= 3 and parts[1] == "R_386_JUMP_SLOT":
                slots[int(parts[0], 16)] = parts[2]
        return slots

    def _parse(self, path: Path) -> None:
        # Pass 1: PLT stubs, so call targets can be named in pass 2.
        in_plt = False
        stub_addr: int | None = None
        with path.open(errors="replace") as handle:
            for line in handle:
                match = FUNC_RE.match(line.rstrip("\n"))
                if match:
                    in_plt = match.group(2) == ".plt"
                    continue
                if not in_plt:
                    continue
                insn = INSN_RE.match(line.rstrip("\n"))
                if not insn:
                    continue
                addr, text = int(insn.group(1), 16), insn.group(2).strip()
                jump = PLT_JMP_RE.match(text)
                if jump:
                    stub_addr = addr
                    name = self.slots.get(GOT_BASE + int(jump.group(1), 16))
                    if name:
                        self.plt[stub_addr] = name

        # Pass 2: function bodies and resolved call edges.
        current: str | None = None
        body: list[str] = []
        seen: list[str] = []
        with path.open(errors="replace") as handle:
            for line in handle:
                line = line.rstrip("\n")
                match = FUNC_RE.match(line)
                if match:
                    if current is not None:
                        self._finish(current, body, seen)
                    current = match.group(2)
                    body, seen = [], []
                    self.order.append(current)
                    continue
                if current is None or current == ".plt":
                    continue
                body.append(line)
                insn = INSN_RE.match(line)
                if not insn:
                    continue
                target = self._call_target(insn.group(2).strip())
                if target and target != current:
                    seen.append(target)
        if current is not None:
            self._finish(current, body, seen)

    def _call_target(self, text: str) -> str | None:
        match = CALL_TARGET_RE.match(text)
        if not match:
            return None
        addr = int(match.group(1), 16)
        if addr in self.plt:
            return self.plt[addr]
        named = re.search(r"<([^>+]+)(\+0x[0-9a-f]+)?>", text)
        if named and not named.group(2):
            return named.group(1)
        return None

    def _finish(self, name: str, body: list[str], seen: list[str]) -> None:
        self.bodies[name] = body
        ordered: list[str] = []
        for target in seen:
            if target not in ordered:
                ordered.append(target)
        self.calls[name] = ordered
        for target in ordered:
            self.callers[target].add(name)

    def instruction_count(self, name: str) -> int:
        return sum(1 for line in self.bodies.get(name, []) if INSN_RE.match(line))

    def edges(self, name: str, include_noise: bool = False) -> list[str]:
        targets = self.calls.get(name, [])
        if include_noise:
            return targets
        return [t for t in targets if not is_library_noise(t)]


def cmd_tree(program: Program, args) -> None:
    expanded: set[str] = set()

    def walk(name: str, depth: int, prefix: str) -> None:
        count = program.instruction_count(name)
        size = f"[{count} insn]" if count else "[extern]"
        repeat = "  (expanded above)" if name in expanded and program.edges(name) else ""
        print(f"{prefix}{name}  {size}{repeat}")
        if repeat or depth >= args.depth:
            return
        expanded.add(name)
        targets = program.edges(name, args.all)
        for index, target in enumerate(targets):
            last = index == len(targets) - 1
            child = prefix.replace("|-- ", "|   ").replace("`-- ", "    ")
            walk(target, depth + 1, child + ("`-- " if last else "|-- "))

    walk(args.symbol, 0, "")


def cmd_callers(program: Program, args) -> None:
    for name in sorted(program.callers.get(args.symbol, [])):
        print(f"{name}  [{program.instruction_count(name)} insn]")


def cmd_body(program: Program, args) -> None:
    # Calls into the library's own routines read as bare PLT stub addresses,
    # which makes a long body impossible to follow. The stubs are already
    # resolved for the graph, so spend them here too.
    lines = []
    for line in program.bodies.get(args.symbol, []):
        callee = program._call_target(line.split("\t", 1)[-1].strip())
        lines.append(f"{line}  # {callee}" if callee and "<.plt" in line else line)
    text = "\n".join(lines)
    if args.out:
        Path(args.out).write_text(text)
        print(f"wrote {args.out} ({program.instruction_count(args.symbol)} instructions)")
    else:
        print(text)


def cmd_stats(program: Program, args) -> None:
    sizes = [
        (program.instruction_count(name), name)
        for name in program.order
        if not is_library_noise(name) and name != ".plt"
    ]
    sizes.sort(reverse=True)
    print(f"{len(program.order)} symbols, {len(program.plt)} PLT stubs resolved\n")
    print(f"{'insn':>7}  {'callers':>7}  {'calls':>6}  symbol")
    for count, name in sizes[: args.top]:
        print(f"{count:7d}  {len(program.callers.get(name, [])):7d}  {len(program.edges(name)):6d}  {name}")


def cmd_path(program: Program, args) -> None:
    start, goal = args.source, args.target
    previous: dict[str, str | None] = {start: None}
    queue = deque([start])
    while queue:
        node = queue.popleft()
        if node == goal:
            chain: list[str] = []
            step: str | None = node
            while step is not None:
                chain.append(step)
                step = previous[step]
            for depth, name in enumerate(reversed(chain)):
                print("  " * depth + name)
            return
        for target in program.edges(node):
            if target not in previous:
                previous[target] = node
                queue.append(target)
    print(f"no path from {start} to {goal}")


def main() -> int:
    parser = argparse.ArgumentParser(
        description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter
    )
    parser.add_argument("--disasm", default=str(DISASM))
    parser.add_argument("--slots", default=str(JUMP_SLOTS))
    sub = parser.add_subparsers(dest="command", required=True)

    tree = sub.add_parser("tree", help="print the call tree below a symbol")
    tree.add_argument("symbol")
    tree.add_argument("--depth", type=int, default=3)
    tree.add_argument("--all", action="store_true", help="include runtime/libc calls")
    tree.set_defaults(func=cmd_tree)

    callers = sub.add_parser("callers", help="print direct callers of a symbol")
    callers.add_argument("symbol")
    callers.set_defaults(func=cmd_callers)

    body = sub.add_parser("body", help="print the disassembly of one routine")
    body.add_argument("symbol")
    body.add_argument("--out")
    body.set_defaults(func=cmd_body)

    stats = sub.add_parser("stats", help="largest routines by instruction count")
    stats.add_argument("--top", type=int, default=40)
    stats.set_defaults(func=cmd_stats)

    path = sub.add_parser("path", help="shortest call path between two routines")
    path.add_argument("source")
    path.add_argument("target")
    path.set_defaults(func=cmd_path)

    args = parser.parse_args()
    program = Program(Path(args.disasm), Path(args.slots))
    args.func(program, args)
    return 0


if __name__ == "__main__":
    sys.exit(main())
