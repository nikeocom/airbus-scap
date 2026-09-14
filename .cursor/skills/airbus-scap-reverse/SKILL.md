---
name: airbus-scap-reverse
description: >-
  Reverse-engineer Airbus SCAP/OCTOPUS takeoff performance from
  scap_octopus_linux.so using disassembly, call graphs, and LD_PRELOAD
  tracing, then port verified algorithms into src/scap_core. Use when
  investigating the original library, decoding Fortran routines, matching
  .OUT fixtures, tracing biroot_/dwcata_/molita_/feasta_, or continuing
  honest RE work in this repository (not oracle fitting).
---

# Airbus SCAP reverse engineering

## Goal

Match the original `scap_octopus_linux.so` by reproducing its **internal
algorithms**, not by fitting outputs. Every change in `src/scap_core/` must be
traceable to disassembly or a traced run.

**Do**
- Read symbols/disassembly, run the tracer, port the rule, add a replay test.
- Update `oracle/FINDINGS.md` when a mechanism is verified.
- Commit `oracle/FINDINGS.md` in its **own commit**, separate from code changes
  in `src/`, `tests/`, or scripts — one commit for findings, another for the port.
- Work in single precision when the original does (Fortran REAL / float32).

**Don't**
- Hardcode `.OUT` numbers, blend heuristics to match fixtures, or add
  `preferNeuralWeight`-style gates to hide disagreement.
- Treat a hypothesis as fact until a trace or disassembly confirms it.
- Commit findings without code when the user asked for implementation.

## Project map

| Area | Path | Role |
| --- | --- | --- |
| Original library | `SCAP_LINUX+WIN/SCAP-LINUX-SO/scap_octopus_linux.so` | 32-bit i386 ELF, rich symbols, minimal DWARF |
| Disassembly | `oracle/symbols/full_disasm.txt` | objdump listing |
| Symbols | `oracle/symbols/all_symbols.txt`, `relocations.txt` | COMMON blocks, GOT slots |
| Findings log | `oracle/FINDINGS.md` | Verified mechanisms — read before guessing |
| Call graph | `scripts/callgraph.py` | PLT-resolved callers/callees |
| Tracer generator | `scripts/gen_tracer.py` | LD_PRELOAD stubs |
| Trace runner | `oracle/trace_case.sh` | Docker i386 traced `.IN` runs |
| Trace query | `scripts/trace.py` | Parse logs, resolve callers |
| Port target | `src/scap_core/` | C++ engine + tests in `tests/` |
| Golden inputs | `DLL test/*.IN`, `*.OUT` | Fixture comparison only |
| Accuracy score | `scripts/accuracy.py` | Headline vs `oracle/accuracy.json` |
| Accuracy chart | `oracle/accuracy.svg` | History plotted into `README.md` |

## Workflow

Copy this checklist and track progress:

```
RE task:
- [ ] Read oracle/FINDINGS.md for related work
- [ ] Locate routine in callgraph / disassembly
- [ ] Form a concrete hypothesis (signature, data, algorithm)
- [ ] Trace one fixture and capture inputs/outputs
- [ ] Reproduce rule offline (Python) against trace
- [ ] Port to src/scap_core with replay test
- [ ] Record verified fact in oracle/FINDINGS.md
- [ ] If the port can change a reported field: `python3 scripts/accuracy.py --record "why"`
```

### 1. Find the routine

```bash
python3 scripts/callgraph.py callers dwcata_
python3 scripts/callgraph.py body molita_ --out oracle/symbols/molita.asm
python3 scripts/callgraph.py path takopt_ feasta_ dwcata_
```

Internal calls use **PLT + GOT** (`GOT_BASE = 0x6DC120`). COMMON blocks often
address through GOT slots (`ebx + 0x3550`), not direct displacements — search
relocations when grep finds nothing.

Fortran on i386: arguments are **pointers on the stack**; REAL FUNCTIONs
return in `st(0)`.

### 2. Trace a case

Build the Docker image once:

```bash
docker build -f oracle/Dockerfile.trace -t scap-trace:i386 oracle/
```

Generate and run:

```bash
python3 scripts/gen_tracer.py --symbols molita_ --returns molita_ \
    --watch-on molita_ --watch 'molita_$ACTCON:i:10' \
    --out oracle/trace_gen.c

ARGS=4 ARRAYS="molita_:1:45,molita_:3:4" \
    ./oracle/trace_case.sh moli "DLL test/TEST_1.IN"
```

Useful env vars: `ARGS`, `ONLY`, `STACK`, `ARRAYS=routine:arg:count`.

Query:

```bash
python3 scripts/trace.py calls oracle/run/traces/moli.trace
python3 scripts/trace.py from oracle/run/traces/moli.trace setwai_
```

Traced `.OUT` must match an untraced run — the tracer is transparent.

### 3. Port and test

Put reusable logic in `src/scap_core/` (see existing modules:
`WeightLimitSolver`, `LimitationSelector`). Add a **replay test** with arrays
copied from trace logs, not hand-tuned numbers.

Run native tests:

```bash
cmake --build build --target scap_tests
./build/tests/scap_tests
```

Run WASM after engine changes:

```bash
source /path/to/emsdk/emsdk_env.sh
emcmake cmake -S . -B build-wasm
cmake --build build-wasm --target scap_app
```

After **every engine-facing port** (anything in `src/scap_core` that can move a
reported `.OUT` field), rebuild the CLI and record accuracy so the README
chart stays current:

```bash
cmake --build build --target scap_cli
python3 scripts/accuracy.py --record "one-line why"
```

That appends `oracle/accuracy_history.json`, redraws `oracle/accuracy.svg`, and
refreshes the chart block in `README.md`. Include those three files in the
**port** commit. Skip `--record` on findings-only commits. Do not `--save`
unless this score should become the diff baseline.

`--record` is required even when the headline did not move: a flat segment is
how the README shows that a port was real but not yet on the report path.

## Known architecture (starting points)

Read `oracle/FINDINGS.md` for detail. High-level chain:

```
takopt_ -> feasta_ (MTOW loop) -> casnta_ / dwcata_ / setwai_
takopt_ -> siopta_ -> ouprta_ -> biroot_ -> wflita_   (FSG solve)
ouprta_ -> lim2ta_ -> molita_                         (limitation ranking)
runscap_                                             (prints .OUT)
```

| Routine | Role | Port status |
| --- | --- | --- |
| `biroot_` | False-position / golden-section root finder | `WeightLimitSolver` |
| `dwcata_` | Linearized weight step over constraints | `selectWeightStep` |
| `molita_` | Relative-margin ranking + priority list | `LimitationSelector` |
| `feasta_` | Main MTOW iteration | **open** — replace `std::min` in engine |
| `casnta_` | Margin + rate arrays for `dwcata_` | **open** |
| `runscap_` | Slot → printed code (19, 12, …) | **open** |

Constraint vector: `calcta_` (45 slots). Internal limitation index ≠ printed
report code; `molita_` returns slots, `runscap_` translates at print time.

## Evidence standards

Record in `FINDINGS.md`:

1. **Claim** — one sentence.
2. **Evidence** — trace snippet, disasm offset, or symbol name.
3. **Re-check** — command to reproduce.

Retract claims when traces disprove them (see `colita_` correction in
FINDINGS).

## When stuck

| Symptom | Likely cause | Next step |
| --- | --- | --- |
| Zero callers in callgraph | PLT-only entry, reverse-comm (`biroot_`) | Stack scan (`SCAP_TRACE_STACK`) or manual chain |
| COMMON block invisible in disasm | GOT-indirect | `grep colita_ relocations.txt`, find `ebx+0xNNNN` loads |
| Trace segfaults on args | Bad pointer decode | Lower `ARGS`, use `--returns` + `--watch` |
| Port matches trace but not `.OUT` | Wrong stage (report vs compute) | Trace downstream (`ouprta_`, `runscap_`) |
| Good on TEST_1–3, bad on TEST_4/5 | QNH/wind not in original path yet | Trace env inputs, not fixture tuning |

## Additional resources

- Command cookbook: [examples.md](examples.md)
- Routine index, constants, test patterns: [reference.md](reference.md)
- Living findings: [oracle/FINDINGS.md](../../../oracle/FINDINGS.md)
