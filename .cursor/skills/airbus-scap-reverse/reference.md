# SCAP reverse-engineering reference

## Binary facts

- **File**: `SCAP_LINUX+WIN/SCAP-LINUX-SO/scap_octopus_linux.so`
- **Arch**: i386, PIC, self-PLT (internal calls via GOT)
- **GOT base VMA**: `0x6DC120` (used by `scripts/callgraph.py`)
- **Symbols**: Fortran routine names preserved (`*_ta_`, `*_mo_`, `*_pe_`, …)
- **DWARF**: minimal — rely on symbols + disassembly + traces
- **Run environment**: Docker i386 (`oracle/Dockerfile.trace`)

## Key COMMON / SAVE blocks

| Symbol | Role |
| --- | --- |
| `calcta_` | Constraint bounds vector (45 entries, ceilings negated) |
| `afmlim_` | AFM limits from `.LIM` file |
| `resuta_` | Report output structure (weights as floats, codes as ints in places) |
| `colita_` | Two-word scan result from `ouprta_` (not `dwcata_` output) |
| `biroot_$Y0`, `$XLOW`, `$XUP`, `$METHOD` | Root solver state |
| `molita_$LISCON` | 35-entry priority order (built by immediate stores) |
| `molita_$MARREL` | Relative margins per constraint |
| `molita_$ACTCON`, `$CLOCON` | Active / close limitation lists |

## Verified algorithms (constants from binary)

### biroot_ (METHOD=2)

- False position between bracket endpoints; stops on ordinate (`PRECIY`).
- `PRECIX = PRECIX = 1` kg / unit in traced FSG solve.
- Port: `WeightLimitSolver`, test `replaysBirootFirstSegmentIteration`.

### dwcata_

```
dW = 1e10, code = 0
for i = 1..N:
    if B[i] <= 0: continue
    t = -A[i] / B[i]
    if t < dW: dW = t; code = i
if dW > 1e9: dW = 1e10
```

- `A` = margins, `B` = d(margin)/dW from `casnta_` (200 kg probe, 2 kg near).
- Port: `selectWeightStep`, test `selectsWeightStepTheWayDwcataDoes`.

### molita_

Signature: `molita_(constants, A, N, out)` — margins in arg 1, out pairs in arg 3.

Relative margin for slot `i` (1..43):

- Default: `|margin / bound|` (float32)
- Bound `< 1e-4`: slot 11 → `|margin * 50|`; else → `|margin / 10|`
- Slots 39, 41: always `|margin / 10|`

Thresholds: active `< 0.001`, close `< 0.01`. Walk `LimitationPriorityOrder`
(35 entries — see `LimitationSelector.cpp`). Seed `ACTCON[0]` from `colita_[0]`
when flag word is odd.

Port: `LimitationSelector`, test `ranksLimitationsTheWayMolitaDoes`.

### molita_$LISCON order

```
5 6 15 16 13 14 3 18 4 19 17 7 8 9 35 36 37 38 40 39 41 43 42
11 12 23 25 22 24 31 32 33 34 30 29
```

## Quantity codes (partial)

| aadine_/perfne_ | .OUT / role |
| --- | --- |
| 15 | FSG residual (`geodpe_(20)`) |
| 11–14, 17 | CLIMIT entries |
| 19 | V1/VR ratio floor |

## Porting checklist

1. Add header under `src/scap_core/include/scap/`.
2. Implement in `src/scap_core/src/`, register in `CMakeLists.txt`.
3. Replay test in `tests/ScapCoreTests.cpp` with trace-captured arrays.
4. Wire into `ScapEngine.cpp` only when the upstream stage exists.
5. Document mechanism + re-check command in `oracle/FINDINGS.md`.
6. If the port can change a reported field: `python3 scripts/accuracy.py --record "why"`
   and include `oracle/accuracy_history.json`, `oracle/accuracy.svg`, and the
   README chart block in the port commit.

## Open work (priority)

1. **`feasta_` loop** — replace `std::min` MTOW in `ScapEngine.cpp:527`.
2. **`casnta_`** — build margin/rate arrays for `dwcata_`.
3. **`runscap_`** — slot → printed code (19, 12, 6, …).
4. **QNH / wind** — trace from inputs through perf path (TEST_4/5 regressions).
5. **AFMLIM(2)=1798** — origin of FSG target (user deferred).

## Test fixtures

| Case | Notes |
| --- | --- |
| TEST_1–3 | Baseline; good for biroot/dwcata/molita replay |
| TEST_4, TEST_5 | QNH sensitivity — engine currently wrong |
| UUEE_MTOW, UUEE_74000 | MTOW=0, missing Balanced V1 — not yet gated |

Compare with `scripts/compare_oracle.py` when available; do not tune to pass.
