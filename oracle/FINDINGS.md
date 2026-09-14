# What the original OCTOPUS library actually does

Everything here was read out of `scap_octopus_linux.so` itself — from its
symbol table, its disassembly, and traced runs of the real library — not
inferred from matching `.OUT` numbers. Each claim notes how it was established
so it can be re-checked.

Reproduce the traces with:

```bash
python3 scripts/gen_tracer.py --tags ta --returns wflita_ \
    --watch-on wflita_ --watch 'biroot_$Y0:f' 'biroot_$XLOW:f' 'biroot_$XUP:f' \
    --out oracle/trace_gen.c
ARGS=1 ONLY=wflita_ oracle/trace_case.sh TEST_1 "DLL test/TEST_1.IN"
python3 scripts/trace.py from oracle/run/traces/TEST_1.trace wflita_
```

## The weight iteration is `biroot_`, and it is plain false position

The solve traced below is the one that produces `WEIGHT LIMITED BY FSG`. Its
answer is close enough to `FIELD LENGTH LIMITED WEIGHT` in TEST_1 (84828.508
against 84828.891) to be mistaken for it; TEST_2 separates them cleanly
(83438.555 against 81080.406), and the solver's last trial matches the FSG
figure exactly in both.

`biroot_` is a self-contained root solver (0x96e9a, 3446 bytes). Nothing calls
it directly and it has no relocation, so it is reached through a function
pointer; a stack scan at the residual call shows the chain

    takopt_ -> siopta_ -> ouprta_ -> biroot_ -> wflita_

It is configured through a small API — `setmbr_` (method), `secobr_`,
`setpbr_` (precisions), `setibr_`, `setobr_` (bounds), `setybr_` (target) —
and then run by `calcbr_`, which takes the residual routine as its argument.

Its state during the TEST_1 field-length solve, read straight out of its SAVE
variables at every callback:

| variable | value | meaning |
| --- | --- | --- |
| `METHOD` | 2 | selects the false-position branch |
| `XLOW`, `XUP` | 78755.367, 86163.828 | bracket, in kg |
| `Y0` | 1798 | target the residual is driven to |
| `PRECIX`, `PRECIY` | 1, 1 | tolerances on abscissa and ordinate |
| `R1`, `R2` | 0.381966, 0.618034 | golden-section constants, unused by method 2 |
| `ABSCIS`, `ORDINA` | see below | history of trial weights and residuals |

The recorded history is

| # | trial weight | residual |
| --- | --- | --- |
| bracket | 78755.3672 | 752.306274 |
| bracket | 86163.8281 | 2591.5835 |
| 1 | 82967.3359 | 1191.74951 |
| 2 | 84351.6953 | 1572.31506 |
| 3 | 84752.9375 | 1756.62195 |
| 4 | 84822.8516 | 1794.64014 |
| 5 | 84828.5078 | 1797.77661 |

Each trial is exactly the false-position point between the two endpoints that
currently bracket `Y0`:

    x = xa + (Y0 - ya) * (xb - xa) / (yb - ya)

Replaying that formula in single precision reproduces every trial to the last
digit printed by the trace. There is no bisection safeguard, so the upper
endpoint never moves and the bracket width does not shrink; convergence is
judged on the ordinate instead. Trial 5 lands at 1797.777, which is within
`PRECIY` of 1798, and the solver stops there and reports that trial — 84828.51,
printed as `WEIGHT LIMITED BY FSG` (84828.508). TEST_2 behaves the same way
and stops at 83438.56 against a printed 83438.555. So the answer is always a
weight the residual was actually evaluated at, never an extrapolation.

This is implemented in `WeightLimitSolver` and pinned by the
`replaysBirootFirstSegmentIteration` test, which replays both runs.

## The residual: `wflita_`

`wflita_` is 21 instructions and is a REAL FUNCTION of one argument:

```fortran
REAL FUNCTION WFLITA(W)
    CALL SETWAI(W)              ! adopt the trial weight
    CALL CALVMO()               ! recompute the speed set
    CALL GITDTA(2, 20, WFLITA)  ! read back the governing quantity
END
```

`gitdta_(kind, code, out)` is a dispatcher on `kind`:

| kind | routine | reads |
| --- | --- | --- |
| 1 | `getdpe_` | distance |
| 2 | `geodpe_` | the quantity the field-length solve drives |
| 3 | `getgpe_` | gradient |

`geodpe_(20, ·)` returns the same numbers that `aadine_(15, ·)` stores in the
neural layer, so quantity 20 in the PE numbering is quantity 15 in the NE
numbering.

## Quantity codes

`perfne_(code, weight, rating, V2/VS)` computes a quantity and `aadine_(code,
value)` stores it, so a traced run exposes the library's own answer per code.
Matching the final values against the reference `.OUT` identifies:

| code | value at MTOW | field in `.OUT` |
| --- | --- | --- |
| 11 | 2300.98 | `CLIMIT[26]` |
| 12 | 2622.56 | `CLIMIT[11]`, `CLIMIT[17]` |
| 13 | 2172.88 | `CLIMIT[25]` |
| 14 | 2190.21 | `CLIMIT[10]`, `CLIMIT[16]` |
| 15 | — | residual of the field-length solve |
| 17 | 2961.19 | `CLIMIT[12]`, `CLIMIT[18]` |
| 19 | 1.0 | `MINIMUM V1/VR`, `MAXIMUM V1/VR` |

Codes 2, 4, 5, 6, 8, 9 carry speeds in m/s; 21 and 22 carry gradients as
fractions. About 25 codes are in use, up to 48.

## Where the target comes from

`Y0` is 1798 for both TEST_1 and TEST_2 even though their runways, elevations
and atmospheres differ, and it does not move when TORA, TODA, ASDA, the
obstacle distance or the slope are changed. Following it back through the
relocations that name the GOT slots:

    ouprta_:  Y0 = -CALCTA(30)                  (setybr_)
    incota_:  CALCTA(30) = -AFMLIM(2)
    AFMLIM is filled from the aircraft's .LIM file

`calcta_` is the active constraint vector, 408 reals, with upper bounds stored
negated. Watching it during a run identifies entries directly against the
inputs and against the `.LIM` file of the aircraft:

| index | TEST_1 | TEST_2 | source |
| --- | --- | --- | --- |
| 0 | -1.4 | -1.4 | `V2VSMX` max 1.400 |
| 1 | 1.13001 | 1.13001 | `V2VSMN` 1.130 |
| 2, 17 | -4099.9 | -3419.9 | ASDA |
| 3, 12, 13, 18 | -3699.9 | -3219.9 | TODA / TORA |
| 4, 5 | -100.574 | -100.574 | `TIRSPE` 195.520 kt |
| 19 | 0.84 | 0.84 | `V1VRMN` 0.840 |
| 24 | 457.3 | 457.3 | `TUSTVA` 1500 ft |
| 29 | -1798 | -1798 | `AFMLIM(2)`, the target of this solve |

The same value reaches the performance engine doubled: `insita_` calls
`slenpe_` with `2 * AFMLIM(2)` = 3596. What quantity 1798 measures is still
open — it is not in the `.LIM` file, nor a float constant in the library image
or the data files, so it is computed while `afmlim_` is filled.

## The outer search for the maximum take-off weight

`biroot_` is only the last stage. Listing the trial weights `perfne_` is
called with, in call order and with the site that made the call, shows three
distinct searches at work in one TEST_1 run.

`cwenmo_` produces a limit weight directly, in a fixed eight-step pattern that
starts by trisecting the whole weight range and then takes finite differences:

    54666.67  72333.34   <- 37000 + (90000-37000)/3, and twice that
    78506.83  88506.83   <- a first estimate, then the same +10000
    83223.68  83623.68   <- refined, then the same +400
    83330.30  83276.98

Run three times, it returns 86163.83, 85437.14 and 83276.98. The middle one is
exactly the run's `WEIGHT LIMITED BY SSG` (85437.141), and the first becomes
the upper bracket handed to the `biroot_` solve above.

The maximum take-off weight itself is found at `intomo_`, by Newton iteration
with a numerical derivative. The trial weights come in pairs separated by a
fixed probe step — 200 kg at first, 2 kg once close:

    77856.35  78056.35  78001.40  78201.40  78001.11  ...
    78774.50  78974.50  78755.41  78757.41  78755.37

78755.37 is the reported `MAXIMUM TAKE-OFF WEIGHT`.

A third search uses `biroot_`'s golden-section constants over the full
[37000, 90000] range, halving the bracket the textbook way:

    57244.20 = 37000 + 0.381966 * 53000
    69755.80 = 37000 + 0.618034 * 53000
    49511.60, 44732.59, 41779.01, ... converging on 39718.70

which is the value left behind in `biroot_$X0`. So `METHOD` selects between
false position and golden section inside the same routine, and `R1`/`R2` are
not dead state.

## `biroot_` has two branches, and the callback tells them apart

Hooking `setwai_` — the routine that adopts a trial weight — and scanning the
stack at each call attributes every trial in a run to the routine that asked
for it. Three separate solves come out of `biroot_`, distinguished by which
call site inside it invoked the callback:

| callback | call site | shape of the search |
| --- | --- | --- |
| `wflita_` | `biroot_+0x79f` | false position |
| `wfsota_` | `biroot_+0xb71` | golden section |
| `k2vuta_` | `biroot_+0xb71` | golden section |

The obstacle solve through `wfsota_` runs with `METHOD = 1`, bracket
[84828.891, 135000], target 100 and `PRECIX = 100`. Its residual is 1e10 at
every one of the fourteen trials — the value the library uses for "no answer
here" — so the search never has anything to compare and simply contracts
towards the lower end until the interval falls under `PRECIX`:

    x = XLOW + 0.618034 * (x_previous - XLOW)

Two things worth keeping from that solve: 1e10 is the infeasible marker, and
its lower bracket, 84828.891, is the run's `FIELD LENGTH LIMITED WEIGHT`,
which is therefore computed before this point and is a different quantity from
the 84828.508 the FSG solve produces.

`k2vuta_` returns a V2/VS ratio and is searched over the full [37000, 90000]
weight range with the same golden-section constants, settling near 39718.7
where the ratio is 1.17555 — the `V2/VS RATIO` the run reports is 1.1755266.
During that solve every `biroot_` SAVE variable except `METHOD` reads zero, so
this call is driven by arguments rather than through the `set*br_` API, and
the update rule when two trials differ is not yet pinned down.

## How the weight step is chosen

The step is not a Newton correction on one residual, which is why searching
for one never worked. `dwcata_` is 134 instructions and reads plainly. It
takes a flag, two parallel arrays, a REAL to write the step into and an
INTEGER to write an index into, and does this:

    dW = 1e10
    code = 0
    for i = 1 .. N:
        if B[i] <= 0: skip
        t = -A[i] / B[i]
        if t < dW: dW = t; code = i
    if dW > 1e9: dW = 1e10

`A[i]` is a constraint's margin at the current weight and `B[i]` is how fast
that margin grows per kilogram, which is what `casnta_` measures by evaluating
again 200 kg away, 2 kg once close. So the step is the distance to the nearest
binding constraint under a linear model of all of them at once, and the index
it writes out is the limitation code the report prints. Constraints whose
margin does not grow with weight take no part: the comparison is against a
literal zero, not a tolerance.

The three constants come straight out of the binary at `GOT - 0x2574`,
`-0x2578` and `-0x257c`: 1e10 as the starting value, 0 as the divisor test and
1e9 as the ceiling past which the step is discarded and the sentinel stands.
1e10 is the same "no answer" value the obstacle solve returns at every trial.

Traced from the TEST_1 feasibility loop, `dwcata_` returned 11590.12 and then
145.0454 — exactly the steps 63500 -> 75090.12 and 77856.35 -> 78001.40 that
`setwai_` shows — with 45 as the winning index. Its output argument is only
written during the call, so it reads as the previous step on entry; that is
how the trace exposes it at all.

Dumping the two arrays at each call and re-running the rule over them
reproduces all four steps of that loop to the digit: 11590.1151, 2766.2350,
145.0454, -0.2909. Both arrays hold 45 entries with the rest zero.

## What the constraint index means

The margin array lines up with `calcta_`, one-based against `calcta_`'s
zero-based index, so the number `dwcata_` writes out is a position in the
constraint vector. Two entries settle it. `calcta_[0]` is -1.4 for the V2/VS
ceiling of 1.400, and margin 1 reads -0.269990 at a V2/VS of 1.130, which is
-(1.400 - 1.130). `calcta_[19]` is 0.84 for the V1/VR floor, and margin 20
reads -0.160000 throughout, which is -(1.000 - 0.840) at a V1/VR of 1. So the
array stores the negated margin, and the step it picks, `-A/B`, is the
distance to where that margin closes.

Margin 20 is a constraint weight cannot move — its rate is zero in every
recorded call — which is why the strict test against zero matters.

What the index is *not* is the limitation code the report prints. TEST_1
prints 19 and 12, while the slot that actually closes is 45: at the last trial
of the feasibility loop its margin is -0.0019 against a rate of 0.0065 per kg,
and nothing else is near. Earlier notes in this file guessed that code 19 came
from the TODA slot; the traced arrays say otherwise, and the mapping from slot
to printed code is unknown.

## From slot to printed limitation code

`molita_` is what picks the limitation. It takes four arguments —
`molita_(constants, A, N, out)` — where `A` is the constraint margin vector,
`N` its length, and `out` a pair of integers it fills with the first and
second limiting slot. The first argument is a block of physical constants
(9.8067, 0.025), not data. The routine is 402 instructions, called from
`takopt_` and `lim2ta_`. It walks the vector from 1 to 43 forming
`|margin / bound|` for each — relative closeness to the bound, unlike
`dwcata_`, which works in absolute weight — and keeps the smallest, with
separate branches at indices 11, 39 and 41.

The original variable names survive in the symbol table, which makes the
routine readable: `molita_$LISCON`, `molita_$MARREL`, `molita_$ACTCON` and
`molita_$CLOCON` — the constraint list, the relative margins, and the active
and close constraints it produces.

`LISCON` is built at run time by thirty-five immediate stores, so it is a
fixed priority order rather than data. In full:

```
5 6 15 16 13 14 3 18 4 19 17 7 8 9 35 36 37 38 40 39 41 43 42
11 12 23 25 22 24 31 32 33 34 30 29
```

`MARREL` is filled first, over positions 1 to 43 only. For each constraint the
routine forms `|margin / bound|`, which makes constraints in different units
comparable. When the bound is smaller than 1e-4 it cannot divide, and falls
back to `|margin / 10|`, except at position 11, where it scales the other way
with `|margin * 50|`. Positions 39 and 41 always take the fallback divisor even
though their bounds, both 0.01, are perfectly usable.

`molita_` then walks `LISCON` in order and compares each constraint's relative
margin against two thresholds: below 0.001 it joins `ACTCON`, between 0.001
and 0.01 it joins `CLOCON`. Each list caps at ten entries, and once `ACTCON`
is full the overflow goes to `CLOCON`.

All five constants come from the literal pool next to the routine. Replaying
four recorded calls through this rule reproduces every one of the 180 `MARREL`
entries and both output lists exactly, so the selection is settled.

`ACTCON` does not start empty. If the second word of `colita_` is odd,
`molita_` seeds `ACTCON[0]` from `colita_[0]` and begins filling at index one.
That is how slot 45 reaches the head of the list on TEST_1, since 45 is not in
`LISCON` at all — it comes from `ouprta_`'s own scan.

`ouprta_` calls the wrapper `lim2ta_(A, N, out)` at four sites, one per code
field, and copies the four returned entries into `resuta_` at word offsets 103
through 106, striding four words per record. Reading `resuta_` back as
integers at report time shows 45 and 15 sitting in those fields on TEST_1 —
the internal slots, not the printed codes.

The translation does not happen in `runscap_`, which only prints what it is
handed. It happens in `scapta_`, and it is a lookup table. That is worked
through in full below.

### The published code list

The limitation codes the report prints are documented, which turns the problem
around: instead of collecting map points one fixture at a time, each code can
be matched against a constraint whose meaning is already known.

| code | limitation | code | limitation |
| ---- | ---------- | ---- | ---------- |
| 1  | Weight < maximum takeoff weight | 17 | Acceleration third segment |
| 2  | TOD all engine < TODA           | 18 | Final takeoff gradient |
| 3  | TOD 1 engine out < TODA         | 19 | Obstacles regulatory clearance |
| 5  | ASD 1 engine out < ASDA         | 20 | TOR 1 engine out < TORA |
| 6  | ASD all engine < ASDA           | 21 | TOR all engine < TORA |
| 9  | Vmcg < Vef                      | 22 | V1/VR > V1/VR min |
| 10 | Vlof < V tire limit             | 23 | V1/VR < V1/VR max |
| 12 | Braking energy < maximum energy | 27 | Climb gradient during second segment path |
| 13 | VR and V2 versus Vmca           | 28 | Gross level-off constraint |
| 14 | First segment gradient          | 29 | Height of turn |
| 15 | Second segment gradient         | 30 | V2 and V35 ft versus VMU |

Codes 4, 7, 8, 11, 16, 24, 25 and 26 are unused.

### The last `ACTCON` is not the printed pair — retraction

Reading the report next to whatever `molita_` left in `ACTCON` on its final
call looked like it gave the translation directly, and produced this:

| case   | final `ACTCON` | printed codes |
| ------ | -------------- | ------------- |
| TEST_1 | 45, 15         | 19, 12        |
| TEST_2 | 46, 13         | 19, 6         |
| TEST_3 | 45, 13         | 19, 6         |
| TEST_4 | 13, 17         | 6, 9          |

Slot 13 appearing against code 6 in three separate cases made that pairing
look settled. The published list disproves it. Code 6 is `ASD all engine <
ASDA`, but slot 13 is bounded by TODA, not ASDA — see the distance slots
below, where TEST_4's geometry separates the two. So the shortcut is wrong and
every pairing drawn from it is withdrawn.

What survives is what agrees on meaning rather than on this reading. Slot 45
holds an obstacle clearance in metres and code 19 is the obstacle clearance;
slot 17 holds a speed floor of 54.38 m/s, which is 105.7 kt, and code 9 is
`Vmcg < Vef`. Both are consistent, but neither is established until the write
inside `runscap_` is read.

Reproduce the TEST_4 trace with:

```bash
python3 scripts/gen_tracer.py --symbols molita_ --returns molita_ \
    --watch-on molita_ --watch 'molita_$ACTCON:i:10' 'molita_$CLOCON:i:10' \
    --out oracle/trace_gen.c
ARGS=4 ARRAYS="molita_:1:45" ./oracle/trace_case.sh moli_T4 "EXE test/TEST_4.IN"
```

That run also shows 47 seeded into `ACTCON` through the `colita_` path, a
third value in the obstacle family after 45 and 46. Its traced weight is
49740.324 against the 49739.844 in the fixture, which came from the Windows
executable; the printed codes agree exactly, so the half-kilogram is a
platform difference and not the tracer, which stays transparent.

It is a lookup after all, and the reason searching the binary for it failed is
that the table is not in the binary: it is loaded with the aeroplane's data
and lives on the heap. The next section reads it out. With the table in hand
the retraction above can be settled — the pairing 13 → 6 was right, and the
objection to it was wrong, because slot 13 is not the slot the code names.
Several constraints share one printed code, so the printed code cannot be
inverted back to a slot, which is what the objection tried to do.

One correction to an earlier note here: `colita_` holding 45 is not evidence
that the slot `dwcata_` chose reaches the report. `ouprta_` fills that block
itself, with a loop that starts at slot 44 and scans upward for a maximum, so
45 is simply where that scan begins.

## The report record, and where its fields are named

`runscap_` prints from copies on its own stack, so the record it prints from
cannot be found by looking at the printing. It can be found by its contents.
Scanning the writable mappings for three numbers the report shows on TEST_1 —
84828.891, 85437.141, 78755.367 — turns up a heap block whose contents match
the report's numeric dump element for element. The library reaches that block
through the GOT slot at `ebx+0x3310`.

Nothing in the block is in `.bss`, which is why earlier scans of the link-time
data found nothing: every COMMON block here is reached through a pointer in a
GOT slot and allocated at run time.

The block's fields are named by the library itself. Nine exported getters read
it, each copying two hundred REALs out of a fixed offset, and each named for
what it copies:

| offset | array | 200 REALs each |
| ------ | ----- | -------------- |
| 0x0000 | `get_clim_`    | the CLIMIT table |
| 0x0320 | `get_rwys_`    | the per-runway results |
| 0x0640 | `get_firs_`    | first segment |
| 0x0960 | `get_secs_`    | second segment |
| 0x0c80 | `get_accs_`    | acceleration segment |
| 0x0fa0 | `get_fins_`    | final segment |
| 0x12c0 | `get_obsl_`    | obstacles |
| 0x1c20 | `get_aeclmb_`  | all-engine climb |
| 0x1f40 | `get_aeflph_`  | all-engine flight phase |

The two arrays at 0x15e0 and 0x1900 have no getter, so they are internal.

The reported weights sit in `RWYS`, and the numeric dump in the `.OUT` is that
array printed five to a line, so the dump indexes the array directly:

| `RWYS` | TEST_1 | report line |
| ------ | ------ | ----------- |
| 1  | 78755.367 | maximum take-off weight |
| 2  | 78755.367 | brake energy weight (V1MIN) |
| 4  | 111.646   | minimum V1 |
| 5  | 90000     | structural maximum |
| 6  | 84828.891 | field length limited weight |
| 8  | 155.323   | V2 |
| 9  | 19        | first limitation code |
| 10 | 153.377   | speed limited by VMU |

Recover the layout with:

```bash
SCAP_REPORT_FIND="84828.891" SCAP_REPORT_AROUND=34 \
SCAP_REPORT_FILE=... LD_PRELOAD=.../trace_report32.so ...
```

## Slot to printed code: `scapta_` and its table

`caclsa_` is what fills the limitation code fields, and it does not compute
them. It calls `gelcta_(kind, out)` and converts the two integers it gets back
with `fildl`, storing them into `RWYS(9)` and into the arrays at 0x1920 and
0x192c. `kind` is 1 to 4, one per reported V1 case, and the four literals
`caclsa_` passes are 1, 2, 3 and 4.

`gelcta_` is 46 instructions and reads only. It indexes the block behind
`ebx+0x3144` at `0x1e8 + 4*kind + 16 + 0x10*(j-1)` for `j` = 1 to 5, so the
first code lives at `0x1f8 + 4*kind` and the second at `0x208 + 4*kind`. The
codes are already in printed form by then.

`scapta_` is what puts them there, and it is where the translation is:

```
esi = LIM[0x1ac + 4*kind - 4]     ; the constraint position molita_ chose
if esi == 0: skip
edi = TABLE[0x4e0 + 4*esi]        ; TABLE is the block behind ebx+0x34c4
if edi == 0: skip
LIM[0x1f8 + 4*kind] = edi         ; the printed first limitation code
```

The second code goes through the same table from `0x1ac + 0xc + 4*kind`.

So the map is a table indexed by constraint position, one-based. Read out of a
TEST_1 run:

| slot | code | slot | code | slot | code | slot | code |
| ---- | ---- | ---- | ---- | ---- | ---- | ---- | ---- |
| 1  | –  | 12 | 15 | 23 | 18 | 34 | 29 |
| 2  | –  | 13 | 6  | 24 | 27 | 35 | 32 |
| 3  | 2  | 14 | 5  | 25 | 16 | 36 | 33 |
| 4  | 21 | 15 | 12 | 26 | –  | 37 | 34 |
| 5  | 10 | 16 | 12 | 27 | –  | 38 | 37 |
| 6  | 10 | 17 | 9  | 28 | –  | 39 | 35 |
| 7  | 13 | 18 | 3  | 29 | 99 | 40 | 38 |
| 8  | 13 | 19 | 20 | 30 | 99 | 41 | 36 |
| 9  | 30 | 20 | 22 | 31 | 31 | 42 | 53 |
| 10 | –  | 21 | 23 | 32 | 31 | 43 | 52 |
| 11 | 14 | 22 | 17 | 33 | 31 | 44 | 19 |

Everything from 45 upward is 19, with no end: the obstacle list is variable
length, and `scapta_` tests `esi >= 45` rather than indexing something finite.
When that test passes it also files which obstacle it was, from a second table
behind `ebx+0x2f98`, which is why the report can name the obstacle.

The four pairs that were already known from traces all check out: 45 → 19 and
15 → 12 on TEST_1, 46 → 19 on TEST_2, 13 → 6 on TEST_2 and TEST_3. The dashes
are slots the report never names, and 99 marks the two slots the published
code list does not cover.

Note that the map is many-to-one: the two field length slots both print 10,
the two brake energy slots both print 12, and the whole obstacle band prints
19. A printed code therefore cannot be turned back into a slot, which is what
made the earlier attempt to read the map backwards go wrong.

Read the table again with:

```bash
SCAP_REPORT_GOT="0x34c4:0x4e0:80" \
SCAP_REPORT_FILE=... LD_PRELOAD=.../trace_report32.so ...
```

Ported as `scap::reportedLimitationCode` in `LimitationSelector`.

## What the 45 constraint slots hold

Reading each slot as a bound and a current value — negative `calcta_` entries
are ceilings stored negated, positive ones are floors — makes most of the
vector legible. Values below are TEST_1 at about 78000 kg.

| slot | bound | current | what it looks like |
| --- | --- | --- | --- |
| 1, 2 | 1.400 / 1.130 | 1.136 | V2/VS ceiling and floor |
| 3, 18 | 4099.9 | 2128 / 2520 | accelerate-stop against ASDA |
| 13, 14 | 3699.9 | 1990 … 2704 | take-off distance against TODA |
| 4, 19 | 3699.9 | 1990 … 2704 | take-off run against TORA |
| 5, 6 | 100.574 | 82.7 / 80.5 | tyre speed, in m/s — the limit is 195.52 kt |
| 7, 8, 17, 26 | 55.2 … 61.9 | 75 … 79 | speed floors in m/s, VMCG/VMCA family |
| 15, 16, 20, 21 | 0.99995 / 0.84 / 1 | 0.86 … 1.0 | V1/VR ratios |
| 25 | 457.3 | 975 | a distance against 1500 ft |
| 30 | 1798 | 808 | the quantity the FSG solve drives, target `AFMLIM(2)` |
| 31, 32, 33 | 0.523594 | 0 | 30 degrees, three bank-angle slots |
| 45 | 10.718 | 10.716 | obstacle clearance in metres, the binding one |

The three distance families are told apart by running two fixtures whose
runways differ in the right way. TEST_1 has ASDA 4100 against TORA and TODA
both 3700, which isolates ASDA; TEST_4 has TODA 2500 against ASDA and TORA
both 2220, which isolates TODA. Neither case alone is enough, and together
they leave no ambiguity:

| slot | TEST_1 bound | TEST_4 bound | input slot | family | matching codes |
| ---- | ------------ | ------------ | ---------- | ------ | -------------- |
| 3, 18 | 4099.9 | 2219.9 | `RWYD(5)` | TODA | 2, 3 |
| 13, 14 | 3699.9 | 2499.9 | `RWYD(4)` | ASDA | 5, 6 |
| 4, 19 | 3699.9 | 2219.9 | `RWYD(3)` | TORA | 20, 21 |

Each family maps to exactly one input slot, since no other slot carries that
pair of values. The family names follow from the slots, which the reports label
themselves — an earlier revision named the families first and had ASDA and TODA
swapped.

Each family holds two slots and the published list gives each exactly two
codes, one all-engine and one engine-out, which is a good sign the reading is
right. Which slot of a pair is the engine-out one still needs the values.

## Which runway distance sits in which input slot

The golden reports settle this without inference, because the XML fixtures
label their own `CLIMIT` entries: 10, 11 and 12 are the take-off run, the
take-off distance and the accelerate-stop distance associated with V1 min, and
16, 17, 18 repeat them for V1 max.

TEST_4 is the case that decides it, being the only fixture whose three declared
distances differ and whose field limit binds. Its report puts the
accelerate-stop distance at 2499.5745, and the only declared distance it can be
sitting on is 2500, which is `RWYD(4)`. TEST_3 says the same thing
independently: its traced accelerate-stop distance stops at 2219.900 and its
`RWYD(4)` is 2220. TORA and TODA then follow, because a take-off distance
available can never be shorter than the run available and TEST_1 declares 3700
and 4100:

| slot | TEST_1 | TEST_4 | what it is |
| ---- | ------ | ------ | ---------- |
| `RWYD(3)` | 3700 | 2220 | take-off run available |
| `RWYD(4)` | 3700 | 2500 | accelerate-stop distance available |
| `RWYD(5)` | 4100 | 2220 | take-off distance available |

An earlier revision of this file had the last two the other way round. That
reading came from naming the constraint-vector families first and reading the
input slots off them, and the family names were themselves inferred. The
reports label the quantities directly, so they win.

The constraint bounds sit a tenth of a metre under the declared value — 4099.9
for 4100, 2499.9 for 2500 — in every case seen so far. Where that margin is
applied is not yet known.

## A group's networks are blocks, one per runway condition

`perfne_` never blends. It picks one network, and it picks it by arithmetic —
the routine contains no floating-point comparison at all, so nothing is being
tested against a trained box. Which network it reached can be read out of a
trace directly: the tracer dereferences `exe1ne_`'s weight pointer, so each
call prints the first weight of the network it ran, and matching that against
the bank names the network.

Doing that for a whole run says the choice is made once and kept:

| case | `POPT(14)` | group 11, 143 networks | group 17, 286 networks |
| ---- | ---------- | ---------------------- | ---------------------- |
| TEST_1 | 0 | 0 | 0 |
| TEST_2 | 1 | 0 then 11 | 0 then 22, 28 |
| TEST_3 | 5 | 0 then 88 | 0 then 176, 182 |
| TEST_4 | 1 | 0 then 11 | 0 then 22, 28 |

Every run opens on network 0 and then moves to one other network, never back.
The numbers are multiples of a block size: group 11 is 13 blocks of 11 and
group 17 is 13 blocks of 22, and the runs sit in blocks 0, 1 and 8. The group's
metadata says as much — after the group code it carries a count and a list of
that many condition codes, 13 of them for these groups, and `networkCount`
divides by the list length in every group of every bank shipped here. Groups
that cannot care about the runway, like the VMU group 9, carry one block.

`POPT(14)` chooses the block, through the codes in that list. Rerunning TEST_4
with the state swept gives 0 → code 1, 1 → code 2, 4 → code 7 and 5 → code 9;
states 2 and 3 abort before a network is reached, and the depth `POPT(15)` does
not move the block. Codes 1 and 2 are the dry and the wet runway, and the
contaminated states take the odd codes from 7 up, which leaves the even ones
between them for the second depth each contaminant was trained at.

That the block is the whole story for a dry runway is exact: TEST_1's traced
2961.191 out of group 17 comes back as 2961.192 from block 0, and every other
block is 8 to 76 percent away.

This replaces an earlier reading of the same four groups as carrying two sets
of 143 networks, one per runway state. It was wrong. Networks 22 and 28 both
sit in the first 143, and the second half is blocks 7 through 12 — snow and
ice. The 0.55 percent that the "second set" scored on TEST_4 was block 8, a
contaminated block, agreeing with a wet answer by accident.

## Groups run a second network on top of the first

`perfne_` calls `exe1ne_` from two places, and the trace tells them apart by
caller address. The second one ran only for the 286-network groups and only in
the second phase: TEST_4's group 17 evaluated network 22 from the first call
site 105 times and network 28 from the second the same 105 times, in step.

Network 28 takes one input more than network 22 — eleven against ten — and the
extra input's range, 1384.47 to 4535.83, is the output range of the network
before it. So the second call refines the first, taking its answer as an input.

Every block has the same shape: one network trained over the whole block
followed by refinements, and the group header says what each refinement stands
for. After the condition list it gives a count of keys and then each key with
its levels, and the levels add up to the number of refinements in a block
exactly — 10 in group 11, 21 in group 17, in every group of every bank here.
Flattening the keys in file order puts each refinement behind the block network
in the order the file lists them.

The refinement any takeoff reaches is the one keyed 19, and it is the sixth in
groups 17 to 20. Which quantity the key names has not been read out of the
original, but what it selects is settled from both sides: the four groups
carrying it are exactly the four that ever ran a refinement across seventeen
traced runs, and the thirty carrying none never refined. It runs on every
runway but the dry one, and forcing a dry fixture wet switches it on.

## What `perfne_` is handed

`perfne_(code, weight, V1/VR, V2/Vs, ...)`. Only these move between calls; the
air, the runway and the configuration are set once into `neuron_$PENALT` and
read from there. Taking the last call of each fixture gives the query the
original had converged on, and against those the bank now agrees with it on the
accelerate-stop distance everywhere:

| case | condition | block | ours | original | miss |
| ---- | --------- | ----- | ---- | -------- | ---- |
| TEST_1 | dry | 0 | 2961.192 | 2961.191 | 0.00% |
| TEST_2 | wet | 1 | 3212.391 | 3185.752 | 0.84% |
| TEST_3 | contaminated | 8 | 2228.149 | 2219.900 | 0.37% |
| TEST_4 | wet | 1 | 2510.118 | 2495.345 | 0.59% |

This retires the entry that said TEST_2 and TEST_3 matched neither answer. They
were being asked at the wrong weight and speed ratios and out of the wrong part
of the bank at once. The dry case is exact because it is the block network
alone; the rest carry the refinement.

What is left over on the refined rows is not a missing input, which is what
this entry used to claim. The case-level inputs live in `neuron_$INPREA`,
indexed by the same variable codes the bank asks for, and the weight and the
two speed ratios arrive as `perfne_` arguments. Between them every code groups
17 to 22 take is accounted for:

| group | codes |
| ----- | ----- |
| 17–20 | 8, 9, 7 as arguments; 2, 3, 4, 5, 6, 14, 16 from `INPREA` |
| 21    | 9, 7 as arguments; 2, 3, 4, 6, 14, 16 from `INPREA` |
| 22    | 9, 7 as arguments; 2, 3, 4, 14, 16 from `INPREA` |

So the residual on the refined runways is in the refinement cascade, not in
what the bank is handed. Check it with `tools/probe_input_codes`.

Two things fall out of the table. The first segment gradient group takes no
wind, and the second segment gradient group takes neither wind nor slope, so a
weight limited by either gradient genuinely does not move when the wind
changes — a non-reaction that had been read as a defect. The second is that
code 29 exists but reaches only groups 12, 14, 15, 30, 42 and 43, and is in
neither `INPREA` nor the argument list, so it is still unaccounted for; the
engine estimates it and that estimate touches nothing the fixtures report.

`INPREA` on TEST_1, which also confirms the engine's own code mapping:

| code | value | what |
| ---- | ----- | ---- |
| 2 | 2 | configuration |
| 3 | 0.919921875 | ISA deviation |
| 4 | 141.525925 | pressure altitude in metres, exactly `qnhpat_`'s answer |
| 5 | 1.02888894 | wind in m/s, the 2 kt headwind negated |
| 6 | -0.000299999985 | slope, `RWYD(6)` over 100 |
| 14, 16 | 1, 2 | anti-ice and packs |

Codes 7, 8 and 9 are zero there, being the arguments. The array does not
change once a run starts.

## The speed ratios, not the bank, are what the field limit is missing

The bank's own field length solve was 3.3% out on TEST_4 and 20% out on
TEST_3, which looked like a defect in the bank. It is not. Both ratios the
bank is queried with are wrong, and the weight the solve lands on is very
sensitive to them.

The engine feeds `POPT(4)` as V1/VR, which is 1.000 in every fixture, and a
fitted offset over `POPT(8)` as V2/Vs. The original converges both. Its last
`perfne_` call per fixture carries what it converged on:

| case | V1/VR | V2/Vs |
| ---- | ----- | ----- |
| TEST_1 | 1.0000000 | 1.175526 |
| TEST_2 | 0.9844481 | 1.143245 |
| TEST_3 | 0.8597772 | 1.165010 |
| TEST_4 | 0.9679211 | 1.207099 |

Feeding those to the accelerate-stop solve instead, with nothing else changed:

| case | solve | original MTOW | miss | was |
| ---- | ----- | ------------- | ---- | --- |
| TEST_2 | 74114.9 | 74012.5 | 0.14% | 8000 kg low |
| TEST_3 | 76319.3 | 76566.5 | 0.32% | 13000 kg low |
| TEST_4 | 49657.2 | 49739.8 | 0.17% | 3.3% high |

So the bank, the block selection and the refinement cascade are all close
enough to reproduce the original's own maximum take-off weight to within a
third of a percent on every fixture where accelerate-stop binds. What is
missing is upstream of them.

Two things follow. The solve lands on the reported maximum take-off weight,
not on the reported field length limited weight, which settles that entry in
the open list: the engine files it under the wrong heading. TEST_1 is the one
case it does not track, and there the maximum take-off weight is limited by an
obstacle rather than by the runway, so there is nothing for an
accelerate-stop solve to match.

The other is that the remaining half percent on refined runways cannot be
separated from this yet. The refinement was the only suspect left because the
inputs were thought to be right; they are not, and at the traced converged
ratios the refined rows were already inside a percent.

This also rules out fitting: the four converged V1/VR values are 1.000, 0.984,
0.860 and 0.968, with no pattern in the cases that would produce them. They
have to be solved for the way the original solves them.

### The ratios are the report's own V1/VR and V2/Vs

They are not hidden. `MINIMUM V1/VR`, `MAXIMUM V1/VR` and `V2/VS RATIO` in the
golden reports carry exactly the values the last `perfne_` call is handed, and
the minimum and maximum are equal in all four fixtures, so what the report
calls a range is a single converged answer. `BALANCED V1/VR` is the
0.9e21 not-applicable sentinel throughout, so the balanced field case never
runs in these fixtures.

The bounds it converges within are inputs, and `takopt_` names them: `K1MIN`
and `K1MAX` for V1/VR, `K2MIN`, `K2MAX` and `K2TYPE` for V2/Vs, alongside
`WMIN`, `WMAX` and `PRECIS` for the weight march. These are `POPT(3)` and
`POPT(4)`, which the dictionary already had as the V1/VR minimum and maximum.
All four fixtures request the same [0.840, 1.000] and the same V2/Vs floor of
1.130, so every difference between their answers is produced by the
convergence and none of it by the input. The bank's own normalisation range
for the V1/VR input is [0.84, 1.0], the same pair.

The engine feeds `POPT(4)`, the upper bound, as though it were the answer.
That is right only for TEST_1, where the converged value happens to sit on the
bound.

### What does not pick V1/VR

Sweeping V1/VR across its whole range and solving for the field limit at each
point gives a curve that falls monotonically, from 78887 kg at 0.84 to 63135
at 1.0 on TEST_3, with no interior maximum. So the original is not choosing
the ratio that maximises the limit; that rule would return `K1MIN` every time.

Nor is the field length limited weight simply the limit evaluated at `K1MIN`.
That looked promising on TEST_3, where 0.84 gives 78887 against a reported
79127, but TEST_2 gives 77383 against a reported 81079 and TEST_1 gives 81592
against 84828. The agreement on TEST_3 is a coincidence.

### Where V1/VR is converged: `dk1ta_`, and the ratio test

`sidtsa_` turned out to be the wrong place. It is called only by `scap_` and is
a flat run of about a hundred setters that pushes the parsed deck into every
module's COMMON, `sv1nta_` and `sv1xta_` among them; it stores `K1MIN` and
`K1MAX` and computes nothing. The other three routines that write those bounds
are the same kind of thing one level up: `sk1osa_` switches on an integer from
`intsa_` and compares strings with `equasa_` against constants, so the whole
`sa` module is the input deck parser and `sk1osa_` is parsing the keyword that
selects the K1 option.

The convergence is in the `ta` module, alongside everything else already read
there, and the callers say what each piece is for:

| routine | called by | |
| ------- | --------- | - |
| `dk1ta_` | `ouprta_` | step in K1 |
| `dk2ta_` | `feasta_` | step in K2 |
| `gk1vta_` | `siopta_` | is K1 free |
| `lik2ta_` | `balota_` | limit on K2 |
| `tek1ta_` | `casnta_` | |

`dk1ta_(down, deriv, margin, step, index)` is a ratio test, the same shape as
the weight step in `dwcata_`. It walks the constraints, `block[0x1c]` of them,
and considers only those whose margin is negative, that is violated. For each
it forms `-margin[i] / deriv[i]`, the Newton step that would bring that one
constraint back to zero on its own, and keeps the one nearest zero, returning
its index through the fifth argument. The first argument picks the direction:
when it is true only constraints with a negative derivative count and the
result is clamped to be non-positive, otherwise only positive derivatives count
and the result is clamped to be non-negative. Both branches start their
running best at -1.0e10 and the clamp is against 0.0, the two constants the
routine loads.

So V1/VR is not optimised. It is moved by the smallest step that satisfies
whichever constraint is violated, and it comes to rest against that
constraint.

### Except that on these fixtures `dk1ta_` never runs

Tracing TEST_4 for the whole cluster settles it: `casnta_` is entered 31 times,
`latata_` and `getata_` 79 times each and `svripe_` 179, while **`dk1ta_` and
`dk2ta_` are never called at all**. So the ratio test above is real code and
correctly read, but it is not what produces the converged ratio in any fixture
we have. It must be reached only under an option none of these decks select.

`gk1vta_` is called twice, and the trace shows its arguments are 0.840 and
1.000, the deck's `K1MIN` and `K1MAX` exactly, which confirms the reading of
its signature. Its window is 0.85 to 0.9999990 and the deck's range extends
past both ends, so whatever verdict that produces is the same in all four
fixtures — and none of them go on to step K1.

The trace also settles what `svripe_` sets. Its argument runs 59.8, 63.2,
63.4, 64.2 and similar, which are metres per second, around 120 knots against
TEST_4's reported VR of 113.4. So it is a speed, not a ratio, and `casnta_`'s
finite differences perturb a speed.

What remains true is that the sensitivity machinery does run, hard: 79 full
re-runs of the take-off computation on one case. What is no longer supported is
the claim that a ratio test on those sensitivities is what sets V1/VR here.

### The outer solver, read straight off `latata_`'s arguments

Tracing the whole `ta` module and reading `latata_`'s first three real
arguments gives the outer iteration directly, because they are the weight, K1
and K2 it is being asked to evaluate at. On TEST_4 the run opens at

    W=64419.62   K1=1.0000000   K2=1.130010

and closes at

    W=49740.32   K1=0.9689456   K2=1.207099

against a report of 49739.844, 0.96894759 and 1.2071048. The other fixtures
close the same way, K1 and K2 landing on the reported values exactly:

| case | final W | reported MTOW | final K1 | reported | final K2 | reported |
| ---- | ------- | ------------- | -------- | -------- | -------- | -------- |
| TEST_1 | 78955.37 | 78755.359 | 1.0000000 | 1.0000000 | 1.175526 | 1.1755266 |
| TEST_3 | 76766.55 | 76566.539 | 0.8597772 | 0.85977739 | 1.165010 | 1.1650100 |

The weight in that last row is 200.01 above the reported answer in both cases,
because the final call is the probe rather than the base point. That settles
where the 200 kg offset from the open list lives: it is the weight probe of
this loop.

The calls come in threes, and differencing them gives the step sizes. Around a
base point the run evaluates the weight 200 kg below it, then the same weight
with K2 raised by 0.001, then again with K1 lowered by 0.001. So all three
variables are probed, at 200 kg, 0.001 and 0.001, and the 79 `latata_` calls on
one case are about twenty-six such triples.

The three calls in each triple come from three fixed sites, `casnta_+0x360`,
`casnta_+0x5b4` and `casnta_+0x99c`, which confirms from the running program
what the disassembly suggested: `casnta_` is the routine that builds the
Jacobian, and it does so in the three variables of the outer solve.

Two things follow that matter more than the mechanism.

The loop starts at the deck's bounds. K1 opens at 1.000, which is `K1MAX`, and
K2 at 1.130010, which is `POPT(8)` plus 1e-5. **Those are precisely the values
the engine currently feeds the bank as though they were answers.** So the
engine is not using a wrong rule for the ratios; it is reporting the solver's
starting point.

Not every variable moves in every case. TEST_3 opens at K2 = 1.165010 and ends
there unchanged, so its V2/Vs was fixed before this loop ran and only the
weight and K1 were searched. TEST_1 and TEST_4 open at 1.130010 and move.

### The tail is a weight march in fixed 3180 kg steps

The end of the TEST_4 trajectory is not a search at all. Its base points run

    52542.75  K1=0.9386402
    55722.75  K1=0.9029287
    58902.75  K1=0.8724607
    62082.75  K1=0.8460372

where each weight is exactly 3180.00 above the last, and K1 falls as the weight
rises — the same direction the bank gives when the field limit is swept against
V1/VR. The march then stops, the run jumps back to 49940.32 / 0.9689456, the
best point it had already found, and finishes with two small refinements
landing on 50012.18 / 0.9679211.

That 3180 is `balota_`'s second argument, and it is the same 3180 in all three
fixtures, so it comes from the aeroplane data rather than the deck, which does
not contain it. `balota_`'s signature reads

    balota_(mode, 3180.0, tol, ?, W, K1)

with mode 1 or 5 and tol either 0.025 or 0.050. Its last call per case carries
the finished answer: TEST_1 gets 78755.37 against a reported 78755.359 and K1 =
1, TEST_3 gets 76566.55 against 76566.539 and K1 = 0.8597772, both exact to the
printed digits.

So the outer solve is a march with a fixed step, a return to the best feasible
point, and a refinement — not a Newton iteration, which is why the K1 path
looked erratic.

### The solver state record, partly named

`casnta_`'s eighth argument is the solver's state, and dumping it as a REAL
array alongside the traced call arguments names several elements outright,
because three of them are the arguments themselves. A call logged with weight
64708.17 and K2 1.140724 dumps

    ... 3180  1  -1e+10  0  139.466675  0  0  64708.168  1  1.14072394 ...
       (14) (15)  (16) (17)    (18)   (19)(20)   (21)   (22)    (23)

so element 21 is the weight, 22 is K1 and 23 is K2, matching the logged
arguments digit for digit. Element 14 holds 3180, the march step `balota_` is
handed, and element 16 holds -1.0e10, the same sentinel `dk1ta_` starts its
reduction from. Elements 4 and 5 run 64.16 and 58.82, metres per second, so the
record carries the current speeds too.

Element 3 sits at 3.99951 and barely moves; the same near-four value shows up
as `latata_`'s sixth argument, at 3.999437, 3.999355 and 3.999645, so it is a
real varying quantity rather than an integer 4. Element 18 moves a lot,
139.467, 201.829, 141.739 across successive calls.

Those two are the pair compared in `casnta_`, and the same offsets are compared
in `ouprta_` and `siopta_`, which for a while did not add up: the dumped values
differ by 135 and more throughout, which would make `casnta_`'s `|rec[3] -
rec[18]| < 100` always false and `siopta_`'s `rec[18] > rec[3]` always true,
while the trace shows `siopta_`'s refinement branch never taken. The record was
simply the wrong one. `siopta_` does not index its own argument there; it loads
a fixed static, and that static has a name. See the next section, where the
same two offsets land on 1354.73 and 1272.60, which satisfy both tests.

### The record `siopta_` reads is `siopta_$TABOPT`, and next to it is `$MARGIN`

`siopta_` does not take the compared record as an argument. Its prologue copies
the incoming arguments into the low stack slots and then, after the usual PIC
thunk, computes the slot it later indexes from a fixed displacement:

    calll   ...; popl %ebx; addl $0x413b3e, %ebx   # ebx = 0x6dc120
    leal    0xb1d7c0(%ebx), %edx
    movl    %edx, 0x54(%esp)
    leal    0xb1d940(%ebx), %ebp

0x6dc120 + 0xb1d7c0 is 0x11f98e0 and 0x6dc120 + 0xb1d940 is 0x11f9a60, and the
symbol table names both: `siopta_$TABOPT` and `siopta_$MARGIN`, module-level
statics 0x180 bytes apart, so 96 REALs each. `TABOPT` is the constraint value
vector and `MARGIN` is the matching slack vector. Two more pairs follow at
`siopta_$TAOB12` and `siopta_$MAOB12`.

Watching both at every `balota_` call on TEST_4, the converged pass reads

    TABOPT  1.20709884  -1.20709884  1354.73303  1233.89014  ...  2499.57397
            2281.052  ...  -54.3893318  1272.59583  1272.59583  -0.968945622
            0.968945622  -1e+10 ...
    MARGIN  0  0  -865.16687  -986.009766  ...  -0.325927734  -218.8479  ...
            -0.00516891479  -947.304077  -947.304077  -0.128945649
            -0.0310543776  -1e+10 ...

which settles the previous section at once. The two compared offsets are
`TABOPT[18]` = 1272.60 and `TABOPT[3]` = 1354.73: their difference is 82.1, so
`casnta_`'s `< 100` test is true, and 1272.60 is not greater than 1354.73, so
`siopta_` does not refine — exactly what the trace shows.

The vectors also read straight off as physics, because margin is value minus
limit:

| slot | TABOPT | MARGIN | implied limit | quantity |
| ---: | ---: | ---: | ---: | --- |
| 1, 2 | ±1.20709884 | 0 | ±1.207099 | K2, pinned at its bounds |
| 3, 4 | 1354.73, 1233.89 | -865.17, -986.01 | 2219.9 | take-off distances vs TODA |
| 13, 14 | 2499.57, 2281.05 | -0.326, -218.85 | 2499.9 | accelerate-stop vs ASDA |
| 18, 19 | 1272.60, 1272.60 | -947.30, -947.30 | 2219.9 | take-off runs vs TORA |
| 20, 21 | ∓0.968945622 | -0.128946, -0.031054 | -0.84, 1.000 | K1 against the deck's bounds |

The deck's `K1MIN` is 0.840 and `K1MAX` is 1.000, so slots 20 and 21 are the
two sides of the V1/VR window and the value between them is K1 = 0.968946. The
report prints `MINIMUM V1/VR -> 0.96894759`, which agrees to six figures rather
than bit for bit, the watch being taken at `balota_`'s entry rather than after
the last step it takes. The declared ASDA is 2500 and the
report's accelerate-stop distance is 2499.57. `TABOPT[1]` is 1.2070988 and the
report prints `V2/VS RATIO -> 1.2071048`. So the converged ratios are readable
directly out of this vector, and K1 sits 0.031 clear of its upper bound, i.e.
it is not resting on a bound — the optimisation itself places it.

### `MINIMUM` and `MAXIMUM V1/VR` are the ends of a window, and it usually shuts

The report does not converge one ratio; it reports a band. Across all seven
fixtures the two printed ends behave the same way:

| fixture | V1/VR min | V1/VR max | balanced | weight | first code |
| --- | ---: | ---: | ---: | ---: | ---: |
| EXE TEST_1 | 0.89566988 | 1.0000000 | 0.96415466 | 74000.000 | 1 |
| EXE TEST_2 | 0.98662370 | 0.98662370 | — | 80349.617 | |
| EXE TEST_3 | 0.94934791 | 0.94934791 | — | 75034.055 | |
| EXE TEST_4 | 0.96894759 | 0.96894759 | — | 49739.844 | 6 |
| DLL TEST_1 | 1.0000000 | 1.0000000 | — | 78755.359 | |
| DLL TEST_2 | 0.98444802 | 0.98444802 | — | 74012.469 | |
| DLL TEST_3 | 0.85977739 | 0.85977739 | — | 76566.539 | |

Six of the seven print the same number twice, and their weights are all
performance numbers. The one that prints a genuine range is the one whose
weight is 74000.000 exactly and whose first limitation code is 1, "weight <
maximum take-off weight" — the structural cap, not a performance limit. Its
`(V1MIN)` and `(V1MAX)` blocks both report codes 1 and 1.

So the reading is that these are the lowest and highest V1/VR that satisfy
every constraint at the reported weight. Raise the weight and the band shrinks;
at the performance-limited weight it has closed, which is why the two ends
coincide and why the weight at closure is the answer. Hold the weight below the
performance limit, as the structural cap does in EXE TEST_1, and the band is
still open and gets printed as a range.

Two details corroborate it rather than just fitting it. EXE TEST_1's lower end
is 0.89566988 while the deck's `K1MIN` is 0.840, so that end is set by a
constraint and not by the input bound, while its upper end is 1.0000000, which
is `K1MAX` exactly — the constraints allow everything up to the deck's cap.
And `BALANCED V1/VR` is a real number in that one fixture alone; everywhere
else it is the 0.9e21 sentinel, which is what a balanced ratio must be when
there is no open band left to contain it.

This changes what the engine should be doing. It has been treating V1/VR as a
single unknown to converge on, which is why the answer looked arbitrary. The
quantity to compute is the feasible band, and the limiting weight is the weight
that shuts it.

At the same time TEST_4's four `siopta_` runs, each watched at its `balota_`
call, are a plain fixed-point iteration rather than one run per printed end:

    run 1  mode 1   K1 1.000000   K2 1.130010    <- K1MAX and the deck's K2
    run 2  mode 5   K1 0.973103   K2 1.253628
    run 3  mode 5   K1 0.968946   K2 1.207099
    run 4  mode 5   K1 0.968946   K2 1.207099    <- repeats, so converged

The watch fires on entry, so each line is the previous run's result. The first
run starts at `K1MAX` and the deck's K2 under mode 1 and the rest run mode 5.
Which of these runs, if any, is the one that fills the `(V1MIN)` block as
against the `(V1MAX)` block is not shown by this, since on TEST_4 both ends are
the same number. Answering it needs a traced run of EXE TEST_1, whose deck the
harness does not currently digest — it is 16 kB against the 2.5 kB of the decks
under `DLL test`, and the run produces an empty `.OUT`.

### The printed ratio is the accelerate-stop ceiling, computed rather than fitted

Reading the band as a band makes its upper edge computable from the bank we
already have: the ratio at which the accelerate-stop distance reaches the
declared ASDA. Bisecting our own group 17 over the deck's window at TEST_4's
reported weight gives

    ceiling 0.96664   against a printed 0.96894759

which is 0.24% out, and our group 17 is itself 0.63% high at that point, so the
two disagreements are the same disagreement. On DLL TEST_1 the ceiling saturates
at 1.00000 and the report prints 1.0000000. Neither number is fitted; both come
out of the bank.

This wants one correction to how such a check is run. Evaluating TEST_4 against
a group's default block understates its distances by a third — the
accelerate-stop distance comes out 1658 against a traced 2499 — because
`POPT(14)` is 1 there and the condition block has to be selected. With the block
the same evaluation lands at 2295 against 2281. The engine's own solver already
passes the block; it is only the scratch probes that had to be corrected.

What this does not settle is which point on the curve is the answer. The
accelerate-stop equation ties weight and ratio together but does not pin either:
alternating a weight solve against a ratio solve is a trivial fixed point,
because both sides solve the same equation, and it returns whatever it was
started from. So a second constraint chooses the point, and the traced margins
name it — slot 17, which translates to printed code 9, `Vmcg < Vef`, and whose
margin at the converged point is -0.005. The bank carries no such group, and the
`.tod` aero tables carry `FPVMCA` for the airborne minimum control speed but
nothing for the ground one.

Nor is it a fixed speed. Taking each fixture's printed VR times its printed
ratio gives 155.3, 146.4, 119.9 and 109.9 kt, which tracks VR rather than
sitting at a floor. So the missing piece is a Vmcg that varies with the case.
Where it comes from is still open, but the constraint vectors now give its
value on four fixtures — see the slot reading below — which is enough to test a
candidate source against.

### The limitation codes check out end to end against live margins

The slot-to-printed-code table recovered earlier from `scapta_` had only been
checked against the dumped translation block. These margins confirm it
independently, from the physics, on TEST_4:

- slot 13 carries the accelerate-stop distance and maps to printed 6, "ASD all
  engine < ASDA";
- slot 17 is a speed margin of -0.0052 and maps to printed 9, "Vmcg < Vef";
- slots 20 and 21 are literally ∓K1 against 0.84 and 1.000, and map to printed
  22 and 23, "V1/VR > V1/VR min" and "V1/VR < V1/VR max".

Running our own `relativeMargins` over these numbers, slot 13 gives
0.326/2499.9 = 1.3e-4 and slot 17 gives 0.0052/54.39 = 9.5e-5, both under the
0.001 active threshold, while slot 21 gives 0.031 and slot 20 gives 0.15, both
above even the 0.01 close threshold. `LimitationPriorityOrder` lists slot 13 at
index 4 and slot 17 at index 10, so the active list comes out 13 then 17, and
the table turns those into 6 then 9. The report prints

    FIRST LIMITATION CODE  (V1MIN) ->  6.0000000
    SECOND LIMITATION CODE (V1MIN) ->  9.0000000

So the whole chain — margins, relative margins, priority order, translation
table — reproduces the golden codes when it is fed the original's margins. The
selector is not what is wrong in the engine; the margins it is fed are.

### The obstacle band is the seed, and the chain then matches every fixture

TEST_4 was the easy case, because nothing about an obstacle binds there. On the
three decks under `DLL test` the report's first code is 19, obstacle clearance,
and the priority walk cannot produce it: `RankedConstraintCount` is 43 and the
obstacle band starts at 45. Those entries reach the report through
`selectLimitations`'s seed, and the seed had never been pinned down.

Dumping all 96 entries of both vectors at `balota_` shows the band populated
one slot per obstacle in the deck, starting at 45:

| fixture | obstacles in deck | populated slots | relative margins |
| --- | ---: | --- | --- |
| DLL TEST_1 | 1 | 45 | 0.00143 |
| DLL TEST_2 | 2 | 45, 46 | 0.0308, 0.0000026 |
| DLL TEST_3 | 2 | 45, 46 | 0.00086, 1.43 |
| EXE TEST_4 | 4 | 45–48 | 7.35, 7.99, 8.19, 9.28 |

`OBSD(1)` is 4 in TEST_4's deck and four slots are filled, so the band's length
is the obstacle count rather than anything fixed. The tightest slot is the one
the earlier work found reported: 45 on TEST_1, 46 on TEST_2 — and 46 is the
tighter of that fixture's two by four orders of magnitude.

The seed is therefore the tightest populated obstacle, taken when its relative
margin is within the close threshold of 0.01. It is not gated on the active
threshold: TEST_1's obstacle sits at 0.00143, above 0.001, and is still printed
first. TEST_4's nearest obstacle is at 7.35, far outside, and no 19 is printed
there. With that one rule added, the chain reproduces both printed codes on all
four fixtures:

| fixture | seed | active list | our codes | printed |
| --- | ---: | --- | --- | --- |
| DLL TEST_1 | 45 | 45, 15 | 19, 12 | 19, 12 |
| DLL TEST_2 | 46 | 46, 13 | 19, 6 | 19, 6 |
| DLL TEST_3 | 45 | 45, 13, 9 | 19, 6, 30 | 19, 6 |
| EXE TEST_4 | — | 13, 17, 7 | 6, 9, 13 | 6, 9 |

The obstacle limits are worth a note of their own: every obstacle slot on
TEST_2, TEST_3 and TEST_4 has the same limit of -16.8140, while TEST_1's is
-10.7180, and 10.668 m is 35 ft. So the limit is the required clearance and
TEST_1 is being held to a different one from the rest. POPT(9) is that
selector, and `incota_` is the routine that applies it.

### POPT(9) is the TOD screen height, and `incota_` adds 20 ft when it is 15 ft

Every runnable deck stores the screen height in feet in `POPT(9)`: 35 on
TEST_1, 15 on TEST_2, TEST_3 and TEST_4. That is the LIM label `RESCHE`,
"Screen height (TOD)", whose two values are `Std (35 dry / 15 other)` and
`35ft`. Wet and contaminated runways take the 15 ft screen; dry takes 35. The
engine had been reading the same slot as a Mach hint (`value / 100`), which is
why 35 looked like Mach 0.35.

`incota_`, called from `ouprta_` / `takopt_` / `tocata_`, is where that number
becomes the obstacle bound. It calls `gshepe_` ("get screen height") for the
height in metres, subtracts `incota_$Z15FT` (4.572 m), and if the absolute
difference is under 1e-8 it loads `incota_$M20FT` (6.096 m, 20 ft); otherwise
it loads a neighbouring zero. It then adds a base from offset 0x25c of
`obstta_` (GOT 0x2f98) — the same block `scapta_` uses for the obstacle
index — and files the result at 0xac of GOT 0x34c4, one word per obstacle.

The two dumped TABOPT limits are that extra plus the 10.668 m base plus a
0.05 m pad from `ind1ta_$PRECHK`, in single precision:

    0 + 10.668 m + 0.05 m               = 10.718   TEST_1, screen 35 ft
    6.096 m + 10.668 m + 0.05 m         = 16.814   TEST_2/3/4, screen 15 ft

The 20 ft extra is the whole difference between a 15 ft screen and a 35 ft
screen. The base `incota_` adds is `obstta_+0x25c`. A live watch after
`ind5ta_` shows that slot as 10.668 m (35 ft). The 0.05 m is not in that
slot and is not a slope term; it is `PRECHK(44)` added later onto
`calcta_+0xac`. The 20 ft extra still accounts for the gap between the
two fixtures.

TLO spelled a related choice as an enum `*OBSTACLE CLEARANCE (1=NORM 2=15 FT
3=35`. SCAP keeps that as a second slot, not as `POPT(9)`. `POPT(9)` is only
the TOD screen; `incota_` tests it against 15 ft and adds 20 ft when it matches.
`POPT(10)` is the 15/35 ft obstacle-clearance choice, and it is always 35 on
the decks we have.

### `POPT(10)` is the obstacle-clearance enum, and `obstta_+0x25c` is the metres base

`sshepe_` and `gshepe_` hold two screen heights in the block behind GOT 0x3460.
Selector 0 reads and writes offset 0x248 (defaults at 0x48); selector 1 uses
offset 0x244 (defaults at 0x4c). A flag at GOT 0x3214 offset 0x20 bit 0 chooses
the user pair over the defaults. `incota_` calls `gshepe_(1, …)` with
`LITPACK_79 = 1`, so it is the selector-1 slot.

`sidtsa_` fills those two slots from two different sources. After converting
`POPT(9)` at offset +0x20 of the POPT block it calls `sshepe_(1, metres)`, which
is the TOD screen `incota_` later reads. It then calls `gehere_(1, …)` into
`sshepe_(0, …)`, which is `regul_$HEITAB(1)`, not `POPT(10)`.

`POPT(10)` is the next word, at +0x24. `sidtsa_` converts it, then `equasa_`
against 15 and 35, and calls `seobta_(2)` or `seobta_(3)`. `seobta_` stores
that integer in `takopt_$INDOBS` if it is 1, 2 or 3 — TLO's obstacle-clearance
enum, with 15 ft → 2 and 35 ft → 3. Every runnable deck has `POPT(10) = 35`,
so they all file INDOBS = 3.

The 0.05 m previously attributed to `obstta_+0x25c` was a misreading of
`incota_`. After `gshepe_` returns, `incota_` subtracts `Z15FT`, compares the
absolute difference to 1e-8, and **loads a fresh extra**: `M20FT` on a 15 ft
screen, or the neighbouring zero literal `_2il0floatpacket.71` otherwise. That
extra is what sits in `st(0)` when it executes `fadds 0x25c` of `obstta_`
(GOT 0x2f98). The screen-height metres are not added.

A live watch of `obstta_+0x25c` on `ind5ta_` enter/leave retracts the claim
that `0x25c` itself holds 10.718 m. `regul_$MARTAB` is already in metres
when `ind5ta_` runs, the same eight words on TEST_1 and TEST_4:

    MARTAB(1..8) = 0.80, 0.90, 1.0, 10.668, 4.572, 15.24, 9.144, 600

Those four middle slots are 35 ft, 15 ft, 50 ft and 30 ft. `setrre_` fills
the table from the aircraft file through `genlaf_` / `slaire_`, overwrites
`MARTAB(5)` with a 15 ft literal, and converts the height slots through
`cotsun_`. That is why `MARTAB(5)` is 4.572 m and never 10.718 m.

`gemrre_` is a 1-based read of that table into a dest pointer. `ind5ta_`
takes two integers. The **second** chooses the pair: 1 → `gemrre_(4)` into
`0x25c` and `gemrre_(6)` into `0x260`; any other value → indices 5 and 7.
The **first** is `takopt_$INDOBS` when `ckptta_` / `cotota_` call it;
`takopt_` itself sometimes passes a local (TEST_4's first call is
`ind5ta_(1, 1)`). After the two reads it saves `0x260 − 0x25c`, and if the
first argument is 2 or 3 it calls `cotsun_(3, 15 ft or 35 ft)` **with dest
`0x25c`**, then writes `0x260 = saved_delta + new_0x25c`. INDOBS therefore
overwrites the primary height, it does not leave `0x25c` as the MARTAB copy.

Every leave dump on these decks, including TEST_4's `second != 1` calls, is

    obstta_+0x25c = 10.668 m
    obstta_+0x260 = 15.24 m

because INDOBS is 3, so `cotsun_` puts 35 ft back into `0x25c` and the
saved 15 ft delta restores 50 ft in `0x260`. `POPT(10)` therefore *does*
configure the slot `incota_` adds: after `ind5ta_`, that slot is the 15/35 ft
choice, not an unread 10.718 m base.

The 10.718 m figure is filed at `calcta_+0xac` (GOT 0x34c4), not at
`obstta_+0x25c`. On the first `incota_` of TEST_1 the watches are

    enter  obstta_+0x25c = 10.668 m
           calcta_+0xac  = 0
           calcta_+0x1bc = 0  0          # 0x1bc and 0x1c0
           calcta_+0x2a0 = 0.05  0.05  0.05  0.05
    leave  obstta_+0x25c = 10.668 m
           calcta_+0xac  = 10.718 m  10.718 m  0  0
           calcta_+0x1bc = 0  0
           calcta_+0x2a0 = 0.05  0.05  0.05  0.05

`0x25c` never becomes 10.718. After `gshepe_` the extra literal is 0
(GOT−0x34d8) or `M20FT`, then `fadds 0x25c` and `fsts 0xac`. That store
is extra + 10.668 m. A later loop then does, for `i = 1 .. N` with `N`
from GOT 0x3378 offset 0x1c,

    calcta_[(i-1)*4] += calcta_[0x1f0 + i*4]

Constraint 44 lives at offset 0xac; its addend is at 0x2a0 and is 0.05 m
on both TEST_1 and TEST_4. `10.668 + 0.05 = 10.718` in float32, which is
the leave dump.

There is also a slope/geometry term between the `fsts` and that loop:

    sin(obstta_+0x32c) * 0x24(%esp)
    0xac += (obstta_+0x330 − that) * calcta_+0x1c0
    then per obstacle  0xac[i] += (obstta_+0x190[i] − that) * calcta_+0x1bc

On TEST_1 `obstta_+0x32c` is −0.0003 rad and `0x330` is 48.877 m, but
both `0x1bc` and `0x1c0` are 0, so the term adds nothing. It is not the
0.05 m. TEST_4's first `incota_` leaves `0xac` at 10.718 m as well; later
calls, once `gshepe_` is returning 15 ft, leave 16.814 m.

### `ind1ta_$PRECHK` is the 0.05 m pad on the obstacle bound

`ind1ta_` zero-fills the `calcta_+0x1f0` strip from the GOT−0x35f0 zero
literal, then adds a DATA table at GOT−0x35ae0. That address is the
exported static `ind1ta_$PRECHK` (0x6a6640). Slot `i` of `PRECHK` is the
addend `incota_` later applies to constraint `i`. Non-zero entries:

    3, 4, 13, 14, 18, 19, 25     0.10
    5..8, 17, 35..43             0.01
    11, 12, 23, 24, 31..33       5e-6
    15, 16                       5e-5
    22                           0.002
    29                           0.001
    30                           2.0
    34 and 44..94                0.05

Slots 44 and 45 are the first two obstacle words (`0xac`, `0xb0`); the
rest of the 0.05 run is the variable-length obstacle band. Slot 34 is a
different constraint that happens to use the same pad.

Re-check: `python3 scripts/callgraph.py body gshepe_`, `sshepe_`, `seobta_`,
`ind5ta_`, `gemrre_`, `ind1ta_`, `incota_`. Watch `regul_$MARTAB:f:8`,
`takopt_$INDOBS:i`, `obstta_+0x25c`, `calcta_+0xac` and `calcta_+0x2a0`
on `incota_` with `--returns incota_`. `ind1ta_$PRECHK` is 96 REALs at
0x6a6640. The `POPT(9)` / `POPT(10)` offsets in `sidtsa_` are +0x20 and
+0x24 from the POPT base (1-based indices 9 and 10).

### Slots 7, 8 and 17 are the minimum control speeds, and they name Vmca twice

Reading the same vectors as speeds settles what three more slots are, and does
it redundantly enough to be sure. Taking limit as value minus margin and
converting to knots:

| fixture | slot 7 limit | implied Vmca | slot 8 limit | implied Vmca | slot 17 limit |
| --- | ---: | ---: | ---: | ---: | ---: |
| DLL TEST_1 | 114.927 | 109.454 | 120.399 | 109.453 | 107.302 |
| DLL TEST_2 | 112.452 | 107.097 | 117.806 | 107.096 | 105.142 |
| DLL TEST_3 | 114.820 | 109.353 | 120.287 | 109.352 | 107.210 |
| EXE TEST_4 | 113.210 | 107.819 | 118.600 | 107.818 | 105.714 |

Slot 7 divided by 1.05 and slot 8 divided by 1.10 agree to three decimals on
every fixture, which is the regulatory pair the engine already implements as
`minVr = 1.05*Vmca` and `minV2 = 1.10*Vmca`. Both slots translate to printed
code 13, "VR and V2 versus Vmca", so a many-to-one entry in `scapta_`'s table is
confirmed from the physics rather than from the table dump. Slot 17 is Vef
against Vmcg, matching its printed code 9.

Our own `FPVMCA` lookup at TEST_4's conditions returns 108.000 kt against the
107.819 the slots imply, 0.17% high, and the same 0.17% shows in both slots, so
it is one disagreement and not two. The ISA deviation that lookup computes,
34.84 C, is also exactly the 34.84305 the traced `cvmcpe_` is handed, so the
atmosphere underneath agrees with the original to five figures.

Vmcg is the piece with no source in the bank. Every speed group there moves
10 to 15 m/s across twenty tonnes, so they are all take-off speeds rather than
control speeds, and the A320-214 `.tod` carries `FPVMCA` and no ground
equivalent. Other aircraft in `Data` name labels like `KPVMCG1TB1` and
`KPVMCGRWY` in their comments, so the quantity exists in the format, just not in
this aeroplane's file. Vmcg over Vmca comes out 0.98034, 0.98176, 0.98042 and
0.98049 across the four, close to a constant but not one. The same TAP wrapper
that names the clearance choice also names Vmcg as an aircraft-file quantity
with a coefficient and an additive, not as a derived fraction of Vmca.

`cvmcpe_` is the calculator for both speeds. `gvmcpe_` is a four-argument
forwarder onto it. The first argument is an integer mode: `cv2mpe_` passes 4,
`gidtsa_` passes 6 on its first call and stores the result in `toutns_`.
`ame2gl_` maps those modes onto a 1..4 EDAS selector when `codeam_+0x2a8` is 1:

    mode 4 or 8  → ame2gl 2
    mode 6 or 9  → ame2gl 3
    mode 10 or 11 → ame2gl 4

`FPVMCA` is titled "MINIMUM CONTROL SPEED IN THE AIR", which is the mode-4
path our engine already reads. There is no `FPVMCG` on this aeroplane; mode 6
is the ground counterpart and has to come from the other branch of `cvmcpe_`.

That other branch, taken when `codeam_+0x2a8` is not 1, does not use `FPVMCA`.
It builds a base from aircraft-file table 10 (`inneaf_(10, …)` when a local
kind is 6, `insnaf_(10, …)` when it is 7, else zero), converts with
`cotsun_(7, …)`, and then **adds three increments**:

    Vmc = cotsun(table10) + gdvmpe_ + gdvupe_ + gdvnpe_ + gdsppe_

`gdvmpe_` starts at 0 and, if its first argument has bit 0 set, either
substitutes 3.5 when `gatyaf_` / `airfil_$AITYPE` is 2 or calls
`genvaf_(10, 87, 1, dest)`. `cvmcpe_` leaves that bit clear, so from this
caller `gdvmpe_` is always 0 — the `genvaf_` path is not how these fixtures
get Vmcg. `gdvupe_` is 0 unless `codeam_+0x23c` is 1 and `co67pe_` is 2, in
which case it interpolates OCTOBASE table 481 (modes 6 and 9) or 482
(modes 1, 10, 11) through `inneaf_`. `gdvnpe_` is 0 unless its enable bit and
`codeam_+0x70` are set, then `insnaf_` against the runway from `grwiru_`.
`gdsppe_` is 0 unless `getfsp_` says the spoiler type is 2, 3 or 4, then
table 10 item 267.

The increment getters are subroutines that write a dest pointer, not REAL
FUNCTIONs. Each one stores a zero literal into dest first and only
overwrites it if its enable flag is set: `gdvupe_` needs `codeam_+0x23c == 1`
and `co67pe_ == 2`, `gdvnpe_` needs its first-arg bit 0 and `codeam_+0x70`,
`gdsppe_` needs its first-arg bit 0 and spoiler type 2/3/4, `gdvmpe_` needs
its first-arg bit 0. A `--returns` hook on them reports leftover `st(0)`
(often the mode integer 4) and is not the dest.

On TEST_1 the enable bits handed to `gdvmpe_`, `gdvnpe_` and `gdsppe_`
from `cvmcpe_` are clear, so those dests stay 0. `gdvupe_` dest is also 0.
`ARRAYS=cvmcpe_:3:1` (0-based arg 3 is the dest pointer) dumps

    TEST_1  mode 4   56.2985764 m/s    mode 6   55.1906815 m/s
    TEST_4  mode 4   55.4571114 m/s    mode 6   54.3741646 m/s
    both    mode 10  58.1322212 m/s    modes 1, 8, 9, 11   0

`gvmcpe_(4)` and `gvmcpe_(6)` dests match the mode-4/6 values. Converted
with 3600/1852 the TEST_1 dests are 109.436 kt and 107.282 kt; TEST_4
are 107.799 kt and 105.695 kt. The slot-implied figures sit about
0.018 kt above those. The dest is metres per second, not knots. The
first seven `cvmcpe_` calls complete without a nested `ame2gl_`;
`codeam_+0x2a8 == 1` is not the path for those dests. The 0.17% by which
our `FPVMCA` lookup sits above TEST_4's slot Vmca is therefore
interpolation against this dest, not a missing increment, and must not
be closed by hardcoding 56.30. When `codeam_+0x2a8 == 1` the dest of
`cvmcpe_` is `ame2gl_` (EDAS / `.tod`) and the increment slots are not
added onto it.

`perfos_$CHVMCG` is an integer flag `svmcpe_` stores, not the speed in knots.
`gvmcre_` is a different getter used from `limits_`; it writes 0 and falls
into `regul_` for units.

Re-check: `python3 scripts/callgraph.py body cvmcpe_`, `gdvupe_`, `gvmcpe_`.
`gidtsa_` at 0x29733e calls `gvmcpe_` with `GOT-0x69bc = 6`. The `.tod` title
on `FPVMCA` is in `Data/ae214g02.tod`.

### `siopta_` drives the march, and halves the step to refine

`siopta_` calls `balota_` from three sites, and the code around them gives both
the argument order and the continuation rule.

The last three pushes before the call are the addresses of three stack slots,
and counting the pushes back to their pre-call offsets identifies them as the
mode, the step and the tolerance, in that order — which is exactly the
`mode, 3180, tol` the trace shows in the first three argument positions.

The tolerance is chosen just above: 0.050 normally, and 0.025 when an integer
in the state is at least 44 and a flag in the block behind GOT slot 0x3378 is
clear. Both constants are in the binary as 0.02500000 and 0.05000000, and both
appear in the trace.

After the call the run tests the flag `balota_` returns, and if it is not set,
compares the same two record elements that turn up everywhere in this loop:

    if rec[18] > rec[3] then not converged

and on that branch it sets the mode from 5 to 4, forces the tolerance to 0.025,
divides the step by 2.0 and calls `balota_` again. So the refinement is a
halving of the march step.

That path is not exercised by any fixture we have: the traced modes are 1 and
5 only, never 4, and the step stays 3180 in every call. So the march reaches
the answer on these cases without needing to bisect.

The K1 path is not monotone — on TEST_4 it runs 1.0, 0.98149, 0.99039, 1.0,
0.99533, 1.0, 0.96864, 0.97310, 0.94174, 0.96809, 0.94110, 0.95385, 0.96895.
That looked like a search over the three variables together. It is not: see
`refpta_`'s 21 arguments below, where each trial turns out to be a base plus
an offset and the base keeps returning to `K1MAX`.

### Reading a traced return address back to a routine

The tracer logs each call as `name @address`, and those addresses resolve to
routines once the load bias is known.

**The bias is different in every run.** Each trace file carries its own on its
first line,

    # bias-probe smodta_ runtime=0x40d2cc6c

and the bias is that runtime address less the probe symbol's link address. The
traces taken here fall into two groups, 0x40A6B000 for some and 0x40A70000 for
others, differing by 0x5000. Applying one trace's bias to another trace's
addresses produces attributions that are wrong but entirely plausible-looking,
which cost a round of false conclusions here before it was noticed. Always take
the bias from the same file as the address.

The check that a bias is right is exact rather than plausible: a traced return
address must land on the instruction immediately after a `call` to the routine
that was logged. `latata_ @0x40d44b6c` in a 0x40A70000 run resolves to
`casnta_+0x360`, and 0x2d4b6c holds the `addl $0x1c, %esp` following the
`call latata_` at 0x2d4b67. `gk1vta_ @0x40d3381c` in a 0x40A6B000 run resolves
to `siopta_+0x2f8`, right after the call at 0x2c8817. Both check out; neither
would under the other's bias.

One caveat on reading the result. Attribution walks the symbol table for the
nearest preceding symbol, so an address inside an unnamed static routine is
reported against whatever named routine precedes it, with a large offset.
Offsets in the hundreds of bytes are trustworthy; offsets in the thousands mean
either the real owner is not in the table or the bias is from the wrong run.

### V1 is stored as a speed, and the printed ratio is not its quotient

Resolved against their own run's bias, the two `sfv1ta_` calls on TEST_4 come
from `caolsa_+0x139` and from `caclsa_+0xdd`, the latter being the routine
already known for producing the limitation codes through `gelcta_`. Both are
small offsets into routines the static call graph lists as callers of
`sfv1ta_`, so they agree from both directions. `caolsa_` reaches it two
instructions after `cotsun_`, so the value is converted before being stored.

What `sfv1ta_` stores is a speed: 56.60282 m/s, which is 110.027 knots against
TEST_4's reported `MINIMUM V1 (IAS)` of 110.02726. Exact.

That closes the arithmetic gap noted earlier from the other side. The printed
V1/VR is not the quotient of the printed speeds and was never meant to be:
110.02726 / 113.43799 is 0.96994 while the report prints 0.96895, and TEST_3 is
further out still, 0.86756 against a printed 0.85978. V1 and the ratio are
produced separately, so the ratio has to be tracked to its own source rather
than derived from the speeds.

### How `ouprta_` drives the step

`ouprta_` calls `dk1ta_` from three places, and the first is preceded
immediately by `casnta_`, the routine that assembles the constraint set, called
with thirteen arguments. So the sequence per iteration is: build the
constraints, take a ratio-test step in K1, damp it, apply it.

The call site confirms the argument reading. The direction logical is written
`.TRUE.` into the stack slot whose address is handed over as the first
argument two instructions earlier, and element 20 of the margin array is set to
0.0 just before the call, so that one constraint cannot be what the ratio test
picks. Element indices follow from the `-0x4(base,i,4)` addressing: byte offset
0x4c is element 20, 0x44 is element 18, 0x8 is element 3.

The raw step is never applied as it stands. On the plain path it is multiplied
by 0.9. On the two guarded paths it is first compared against a limit built
from the constraint record,

    limit = margin[18] / (rec[3] - rec[18])

taken only when `margin[18]` is negative, and the smaller of the two survives;
one path then damps by 0.9 as before while the other moves a quarter of the way
from the step to the limit and subtracts 0.02. The constants `ouprta_` loads
around this are 0.0, 0.9, 4.0, -0.02, -0.05, -1.0, 1.2, 1e-10, -1e-5 and
-1.0e10.

The index that `dk1ta_` returns is tested against 29 right after the call, and
a match jumps far out of the main path, so constraint 29 is handled specially
rather than stepped against like the others.

### Where the derivatives come from: `casnta_` runs finite differences

The derivatives `dk1ta_` divides by are not analytic. `casnta_` produces them by
perturbing a speed, re-running the whole take-off computation, and differencing
the result.

Its thirteen arguments start with three logicals that each select an output
array to clear, which is what the unrolled zero-fill at the top does, over the
same constraint count `dk1ta_` uses, `block[0x1c]` behind GOT slot 0x3378. The
eighth argument is the constraint record, and the first thing `casnta_` does
with it is form `|rec[3] - rec[18]|` and compare it against 100.0, keeping the
verdict as a logical — the same pair of elements `ouprta_` builds its step
limit from. The thirteenth argument is cleared to zero on entry and is written
`.TRUE.` on failure.

The body is five blocks of the same three steps:

    svripe_(&delta)    perturb
    latata_(...)       re-run the case
    getata_(...)       collect

`svripe_` is a fifteen-instruction setter. `latata_` and `getata_` are called
from nowhere else in the library, which is what one would expect of a private
evaluate-and-collect pair. `latata_` is the re-run: in under three hundred
instructions it calls `ftocta_`, the nine-hundred-instruction take-off
computation, along with `capeta_`, `gvmuta_`, `calvmo_` and the rest of the
performance chain. `getata_` only calls the getter `gefpta_`.

The first block shows the fallback. If the forward perturbation fails,
`casnta_` negates it — the value handed to the second `svripe_` is `-rec[7]`,
so `rec[7]` is the step size — and re-runs; only if that fails too does it set
the failure flag. Six re-runs against five collection points, the extra being
that retry.

So each constraint's sensitivity to the speed is a one-sided difference with a
sign-flipped retry, which is worth knowing before trying to reproduce the
converged ratio: the original's derivatives carry the truncation error of that
difference, and the step is then damped by 0.9 on top.

`gk1vta_(lo, hi, out)` decides whether K1 is a free variable at all, by testing
the pair against a hard window whose ends are the constants 0.8500000 and
0.9999990. That window is not the deck's: every fixture requests [0.840,
1.000], and the bank normalises its V1/VR input over [0.84, 1.0], so the
library's own floor of 0.85 sits above the requested one. TEST_3 converges to
0.85977739, just above that floor rather than on it.

Since the limit only falls as V1/VR rises, whatever sets it has to be a floor
pushing it up from below, and the obvious candidate is V1 not being allowed
below Vmcg — which is the constraint behind printed code 9, exactly TEST_4's
second limitation code. It does not check out arithmetically yet: TEST_3
reports V1 = 120.985 and VR = 139.452, whose quotient is 0.8676 rather than
the reported 0.8598, and TEST_2 is out by a similar margin in the same
direction. Either the printed V1 has a floor applied after the ratio, or the
ratio belongs to a different weight than the printed speeds.

## Pressure altitude: `qnhpat_`

`qnhpat_(pressure, elevation)` returns the pressure altitude and is a plain
implementation of the standard atmosphere. Its callers hand it pressure in
pascals and elevation in metres; the case file holds hectopascals and feet, so
the conversion happens above it. Traced calls:

| case | pressure | elevation | returns |
| ---- | -------- | --------- | ------- |
| TEST_1 | 101900 | 189.2808 | 141.525925 |
| TEST_4 | 96000 | 445.9224 | 898.928711 |

Above the tropopause pressure of 22632.0391 Pa it computes

    (1 - (P / 101325) ** 0.190263107) * 44330.7695 + elevation

and every constant in it comes from the literal pool beside the routine. Both
traced values reproduce exactly. Below the tropopause it keeps that term and
adds `63588.1484 - 6341.61621 * ln(P)`, the two halves cancelling at the
tropopause so the result stays continuous; no traced run reaches that branch,
since a takeoff QNH is nowhere near it.

The routine caches its last argument pair and answer, and returns 9e20 for a
pressure at or below 1e-9. Neither affects a caller passing a real QNH.

This matters to accuracy more than its size suggests. TEST_4's QNH of 960 hPa
adds 453 m to a 446 m field, nearly doubling the altitude the aeroplane
performs at, and it is the largest single difference between that case and the
three that came before it.

Slots holding -1e10 are inactive for the case; 36 to 43 carry placeholder
bounds of 1e7 and 0.01 and never bind. Slot 45 closing at the converged weight
is consistent with the report, which gives `WEIGHT LIMITED OBS` and
`MAXIMUM TAKE-OFF WEIGHT` the same value.

## The stages above the solver

The same `setwai_` attribution separates the run into stages. Trial weights
that go through `capeta_` from `tocata_+0xec` are the main evaluation; those
that come through `latata_` from `casnta_` are a second evaluation of the same
step at a fixed offset — 200 kg for most of the run, 2 kg once close:

    77856.35  78056.35   78001.40  78201.40   78001.11  ...
    78774.50  78974.50   78755.41  78757.41   78755.37

Attributing each trial to a site inside its driver separates the stages, and
corrects an earlier reading of this file: `siopta_` and `balota_` are each
entered exactly three times, so neither is the loop. The iteration is in
`feasta_`, whose body runs from `+0x2f4` to the backward jump at `+0xb1e` and
holds the evaluation at `+0x356`, the sensitivity at `+0x67a` and the step at
`+0x6ce`. It converges 63500 -> 75090.12 -> 77856.35 -> 78001.40 -> 78001.11.
`sticta_` then refines, and `balota_` is a straight run of phases that ends at
78755.37, the reported maximum take-off weight. The searches that follow —
the FSG solve under `fistta_`, the obstacle solve at `siopta_+0xaa9` and the
V2/VS search at `insita_+0xf50` — are reporting, not part of finding it.

## The fixtures were produced by a different build than the library

The `.OUT` files under `DLL test/` were written on Windows — their own footer
prints `C:\SCAP\SCAP-WIN-DLL\Data\` as the data directory. The library being
read here is the Linux `.so`, and the two builds do not agree to the last
digit. Running each case through the untraced Linux library and comparing the
named quantities against the shipped `.OUT`:

| case | field | Windows | Linux | relative |
| ---- | ----- | ------- | ----- | -------- |
| TEST_1 | MAXIMUM TAKE-OFF WEIGHT | 78755.359 | 78755.367 | 1.0e-07 |
| TEST_1 | FIELD LENGTH LIMITED WEIGHT | 84828.906 | 84828.891 | 1.8e-07 |
| TEST_1 | WEIGHT LIMITED BY SSG | 85437.109 | 85437.141 | 3.8e-07 |
| TEST_2 | FIELD LENGTH LIMITED WEIGHT | 81079.781 | 81080.406 | 7.7e-06 |
| TEST_3 | MAXIMUM TAKE-OFF WEIGHT | 76566.539 | 76566.555 | 2.1e-07 |

Most fields sit around 2e-7, one ulp of a `REAL*4`; the worst, TEST_2's field
length limited weight, is 7.7e-06, or 0.6 kg. Nothing about the algorithm
differs — the same routines run in the same order — so this is compiler and
libm drift between the two builds.

Two things follow. Chasing the shipped `.OUT` below about 1e-05 relative is
chasing build noise rather than the algorithm, so that is the floor a port
should be judged against. And several figures that looked like near misses are
exact once compared against the right binary: `WEIGHT LIMITED BY SSG` is
precisely what `srwepe_` leaves in slot 2, and `WEIGHT LIMITED BY FSG` is
precisely the last trial of the `wflita_` solve.

Re-check:

```bash
docker run --rm --platform linux/386 -v "$PWD":/work scap-trace:i386 sh -c \
  'cd /work/oracle/run && /work/oracle/harness32 \
     /work/SCAP_LINUX+WIN/SCAP-LINUX-SO/scap_octopus_linux.so SCAP.IN'
```

## `exnemo_` is the dispatcher, and `getppe_` names the phase

`exnemo_(flag, code)` is the single entry `model_` uses to compute any
performance quantity, and it dispatches two different ways. When bit 0 of the
first argument is set it switches on the second argument over codes 1..0x17,
0x1c, 0x1d, 0x30 and 0x38. When it is clear — which is the case for all 165
calls in a TEST_1 run — it calls `getppe_` for a phase code and switches on
that instead, at `exnemo_+0x135`. Each arm is a two-instruction thunk, so the
table reads straight out of the disassembly:

| code | routine | quantity |
| --- | --- | --- |
| 1 | `ntodmo_` | take-off distance |
| 2 | `ntormo_` | take-off run |
| 3 | `nasdmo_` | accelerate-stop distance |
| 4 | `nfsgmo_` | first segment gradient |
| 5 | `nssgmo_` | second segment gradient |
| 6 | `nctomo_` | continued take-off |
| 7 | `nftomo_` | final take-off |
| 8 | `nacgmo_` | approach climb gradient |
| 9 | `nlcgmo_` | landing climb gradient |
| 10 | `nldmo_` | landing distance |
| 11 | `naldmo_` | approach landing distance |
| 12 | `ntofmo_` | take-off flight path |
| 14 | `nstsmo_` | — |
| 15 | `naelmo_` | — |
| 16 | `ntotmo_` | brake energy, through `ftd1mo_` |
| 17 | `nv2dmo_` | V2 determination |

There is no arm for 13. `intomo_` is called by nine of these routines and by
`exnemo_` itself, so it is a shared helper rather than the maximum take-off
weight solver an earlier entry here took it for.

Re-check:

```bash
python3 scripts/gen_tracer.py --symbols exnemo_ nasdmo_ nctomo_ nfsgmo_ \
    nssgmo_ nftomo_ ntotmo_ intomo_ cwenmo_ --out oracle/trace_gen.c
ARGS=2 oracle/trace_case.sh limits_T1 "DLL test/TEST_1.IN"
```

## `nfsgmo_` read end to end

At 144 instructions this is the smallest of the phase routines and it shows the
shape they all share. It calls `intomo_`, asks `geoppe_` for an option, and
unless `gifsne_` reports the gradient already known it evaluates the bank twice
and takes a correction step:

    perfne_(6,  W, V1/VR, V2/VS, 0, 0, &P[4])
    perfne_(61, W, V1/VR, V2/VS, 0, 0, &t)
    P[8] += (t - P[4]) / P[0]

with `P` the block behind GOT slot `0x352c` and `W` the weight behind slot
`0x2e9c`. Every literal is an integer read from the data segment beside the
call, at `GOT - 0x10948` and `GOT - 0x10954`, with `GOT = 0x6DC120`. It then
computes the limit weight and files it:

    cwenmo_(21, &w, -1)
    srwepe_(1, w)

`srwepe_(slot, weight)` is a small store read back by `grwepe_`, and a whole
TEST_1 run writes only two slots: slot 1 from `nfsgmo_` and slot 2 from
`nssgmo_`. Slot 2 ends the run holding 85437.141, which is exactly the reported
`WEIGHT LIMITED BY SSG`. Slot 1 ends holding 86163.828, which is not the
reported first-segment weight but the upper bracket the `wflita_` solve is
given — consistent with the bracket recorded further up this file.

## Where the report is written from

`runscap_` prints the report. Every line is one Fortran formatted write, and
the items reach the runtime through `for_write_seq_fmt_xmit`, whose third
argument points at the value. Preloading that symbol logs the printed values in
order, and the sequence lines up with the `.OUT` line for line: item 4 is
`MAXIMUM TAKE-OFF WEIGHT`, item 5 the V2/VS ratio, and so on through the 4830
items a run prints.

The pointers are stack addresses inside `runscap_`, which reads them at fixed
offsets from one record — `0xdc` for the maximum take-off weight, `0x1d8` for
the line above it — so the report is a copy made before printing rather than a
direct read of the computing routines' state.

The tool is `oracle/trace_report.c`; its output is identical to an untraced
run, so it is transparent:

```bash
gcc -shared -fPIC -O1 -o oracle/trace_report32.so oracle/trace_report.c -ldl
SCAP_REPORT_FILE=report.log LD_PRELOAD=./oracle/trace_report32.so \
  ./oracle/harness32 .../scap_octopus_linux.so SCAP.IN
```

## One `siopta_` run per reported weight

`takopt_` runs `siopta_(1, pass)` in a loop until a local at `-0xf4(%ebp)`
equals 6, then calls `prdwta_`. Each run ends by filing one weight through
`fistta_` (`siopta_+0x8f3`). Four runs on TEST_2/3/4, three on TEST_1 (its
first pass-1 already lands). Linux `siop4.trace` / the earlier three-case
table:

| run | pass | TEST_1 | TEST_2 | TEST_3 | TEST_4 |
| --- | ---: | ---: | ---: | ---: | ---: |
| 1 | 1 | 78755.367 | 74857.69 | 80418.43 | 64757.012 |
| 2 | 1 | — | 74012.461 | 76566.555 | 49740.324 |
| 3 | 2 | 84828.891 | 81080.406 | 79127.719 | 62356.812 |
| 4 | 2 | 78755.367 | 74012.469 | 76566.555 | 49812.184 |

The **last pass-1** weight is `MAXIMUM TAKE-OFF WEIGHT` on every fixture,
to the last Linux digit (TEST_4 49740.324 vs Windows golden 49739.844).

The first pass-2 is **not** always field length. It is the complementary
structural limit, marching up from that MTOW once the binding constraint
is no longer holding the weight:

| fixture | MTOW codes | last pass-1 | first pass-2 | FLLW | OBS |
| --- | --- | ---: | ---: | ---: | ---: |
| TEST_1 | 19, 12 | 78755 | 84828 | 84828 (pass-2) | 78755 (= MTOW) |
| TEST_2 | 19, 6 | 74012 | 81080 | 81080 (pass-2) | 74012 (= MTOW) |
| TEST_3 | 19, 6 | 76566 | 79127 | 79127 (pass-2) | 76566 (= MTOW) |
| TEST_4 | 6, 9 | 49740 | 62356 | 49740 (= MTOW) | 62356 (pass-2) |

When the printed first code is 19, MTOW is obstacle-limited and OBS copies
it; FLLW is the first pass-2. When it is 6, MTOW is field-limited and FLLW
copies it; OBS is the first pass-2. TEST_4 is the case that breaks the
older reading that pass-2 was FLLW on every deck.

The two pass-2 `balota_` calls on TEST_4 share the same six decoded
arguments `(mode 5, step 3180, tol 0.025, target 999, W 49740.32,
K1 0.9689456)` and still diverge (62356 vs 49812). The K1 that
`maseta_` / `fistta_` later show (0.843 on the OBS filing, 0.968 on
the 49812 filing) is what `balota_` wrote, not a different start.

GOT 0x32c8 is `mxsita_`, a 104-float COMMON at 0x6a7da0. When pass is
2, after `fistta_` returns, `siopta_` jumps to 0x2c90e8: it calls
`miprta_` and, at 0x2c95ce, fills `mxsita_[1..statta_+0x1c]` with the
0.0 literal at GOT−0x317c (`_2il0floatpacket.1`), then `empter_` /
`spromo_`. `tocata_` (from `balota_`) adds `mxsita_[i]` onto the
constraint vector; `casnta_` folds `mxsita_+0x70` into one rate term;
`fistta_` subtracts `mxsita_+0x58`. That fill cannot change the
`balota_` that just ran: `insita_` already zeros `mxsita_` at every
`siopta_` entry with the same 0.0, and the pass-2 fill sits after
`fistta_`. It can only change the next run, so it is a candidate for
why the second pass-2 (RWYSEG 49812.184) is not another copy of OBS,
not for why the first pass-2 left 62356. What `miprta_` writes is
unread.

On TEST_4 the pass-1 `balota_` targets are 47 then 13. Target 13 is
constraint 13 (accelerate-stop / printed code 6); at leave, `TABOPT` slots
13/14 are 2499.57 / 2281.05 against a declared 2500 m ASDA, which is why
that run is both MTOW and FLLW.

Inside a run the value is formed by `balota_`, not by `fistta_`: `siopta_`
hands the same cell to `balota_`, then to `maseta_`, then to `fistta_`.
On TEST_1 the cell reads 78755.367 before the first pass-2 `balota_` and
84828.891 after it. `maseta_` only probes it, re-entering at a +10 kg
offset and leaving the original value in place. On TEST_4 run 2, `fistta_`
enters at 49736.89 and leaves at 49740.32 — that leave is the printed
Linux MTOW.

`fistta_`'s first argument is not the destination. It is the internal
limitation slot: 13 on TEST_4's MTOW/FLLW filing (printed code 6), 0 then
27 on the OBS filing, 13 again on the 49812 filing. TEST_1's field-length
pass-2 used 30; TEST_2's first run used 46. 45 and 46 print 19.

Re-check:

```bash
python3 scripts/gen_tracer.py --symbols siopta_ fistta_ balota_ maseta_ \
    --returns siopta_ fistta_ balota_ \
    --watch-on fistta_ --watch 'siopta_$TABOPT:f:24' \
    --out oracle/trace_gen.c
ARGS=6 ARRAYS="fistta_:0:1,fistta_:1:1" ONLY=siopta_,fistta_,balota_,maseta_ \
    ./oracle/trace_case.sh siop4 "EXE test/TEST_4.IN"
```

## `balota_` marches the weight up in fixed steps

`balota_` is the step that produces both weights above, and it is not a root
solver. It is handed eleven arguments; the first four are readable from the two
call sites at `siopta_+0x689` and `siopta_+0x748`:

    balota_(mode, step, tolerance, target, ...)

`mode` is the literal `siopta_` writes into `0xd8(%esp)` right before the call —
1, 5 and 4 at the three sites. `tolerance` is one of two literals, 0.025 or
0.05, chosen by whether the index in `0x98(%esp)` is below 44; the mode-4 site
also halves the step.

`target` is the integer at `0x98(%esp)`. `siopta_+0x130` initialises it to
999 (`0x3e7`). That is outside the constraint vector, so the march is not
pinned to a slot. On TEST_4 the four `balota_` enters see 47, 13, 999, 999:
the last pass-1 is pinned to constraint 13 (ASDA / printed 6); both pass-2
runs keep the 999 sentinel and climb off that binder. An earlier reading
that the first run was 45 and everything after was 999 was TEST_1's shape,
not the general one.

`feasta_` is handed that same cell as its first argument (the call at
`siopta_+0x3a2`). GOT 0x32cc is `usefta_`; `siopta_` tests its low bit to
choose `fessta_` against `feasta_`. `feasta_+0x8b` starts the weight at
`(abrata_[0] + abrata_[1]) / 2` (the 2.0 at GOT−0x2dac) and clamps to
`statta_[0]` / `statta_[1]`. On this aeroplane that midpoint is 63500 kg,
which is the first trial of the TEST_1 `feasta_` loop already recorded
above. The loop body (tocata_ / casnta_ / dwcata_ at `feasta_+0x6ce` /
ficota_) is still the unported MTOW march.

`takopt_` calls `siopta_` then `prdwta_` in a loop, incrementing
`-0xe4(%ebp)`, until the integer at `-0xf4(%ebp)` equals 6.

`miprta_`, reached after `fistta_` when the pass word is 2, is not only
the `mxsita_` zero-fill. It calls `tocata_`, `casnta_`, `upcota_`,
`refpta_` and `ficota_` — a second constraint assembly, which is why the
second pass-2 `balota_` can bind again at 49812 after the first pass-2
left 62356 with identical arguments.

Traced on TEST_1, the mode-2 run walks upward from the previous answer in exact
`step` increments, evaluating through `tocata_` and taking a sensitivity through
`casnta_` at each stop, then closes in:

    78755.37  ->  81935.37  ->  85115.37        step 3180.00 twice
    84858.12  (ficota_ ->  0)                   feasible
    84821.16  (ficota_ -> -9999916.11)          not feasible
    84828.52  ->  84828.89                      the reported answer

TEST_3 shows the same march from a different start: 63497.78, 66677.74,
69858.12, 73038.12, then a shortened step to 76184.39 and the answer 76566.55.

The step is not a constant of the case. `insita_`, the first thing `siopta_`
calls, computes it at `insita_+0x3a2` as

    step = (W[1] - W[0]) * 0.06

with `W` the block behind GOT slot `0x3124` and 0.06 the literal at
`GOT - 0x33fc`. For this aeroplane the weight range is 37000 to 90000, so the
step is 53000 * 0.06 = 3180 — which is why every fixture shows 3180, since all
four use the same aircraft data. Nothing here distinguishes a range-derived step
from a fixed one by observation alone; the disassembly is what settles it.

`ficota_` is the feasibility test the march stops on. It is a 374-instruction
leaf taking `(a, flag, mode, arr1, arr2, x)`, and it scans `N + 1` entries of
two constraint arrays, `N` coming from offset `0x1c` of the block behind GOT
slot `0x3378`. Its literal pool is only the markers: 1e10 and -1e10, 1e-10 and
-1e-10, and zero. The 1e10 confirms the infeasible marker recorded further up;
the -9999916.11 seen above is a computed margin, not a marker.

## `casnta_$DUW` is the 200 kg weight probe

The 200 kg / 0.001 / 0.001 triple that `latata_` sees is not computed and is
not stored into `rec(7)`. It is three named DATA words next to each other in
`.data`, loaded once at `casnta_+0x27c`:

| symbol | VMA | value | local slot |
| --- | ---: | ---: | --- |
| `casnta_$DUW` | 0x6a6ccc | 200.0 | `0x74(%esp)` |
| `casnta_$DUK1` | 0x6a6cc8 | 0.001 | `0x70(%esp)` |
| `casnta_$DUK2` | 0x6a6cc4 | 0.001 | `(%esp)` at the K2 site |

Nothing else in the library takes their GOT offsets (`GOT−0x35454` /
`−0x35458` / `−0x3545c`). `fistta_$VMUPRE` sits one word below at 0x6a6cc0
(1e-5) and is not a fourth probe size.

The `testl %eax` that follows the load is the first logical argument — whether
to form the weight-rate array — not the `|rec[3]−rec[18]| < 100` close flag.
That close flag is written at `+0xbc` / `+0xc5` into `0x5c(%esp)` and does not
change `DUW`. `methta_[0] == 1` jumps to `+0x135b` (`tepeta_`) and then
rejoins the same probe; it is not a second size either.

When the weight-rate logical is set, `casnta_+0x2d4` compares the live weight
to `statta_[1]` (GOT 0x3378, the AFM-range high clamp already used at
`feasta_+0x8b`). Two stores come out of that compare:

- Weight still below AFM max: `0x74(%esp)` becomes `min(DUW, Wmax−W)`, the
  trial at `0xc(%esp)` is that weight plus the (possibly shrunk) step, and
  `0x6c(%esp)` is the +1.0 at GOT−0x2a5c.
- Weight already at or above AFM max: the trial is `W − DUW` and the sign is
  the −1.0 at GOT−0x2a58.

The finite-difference loop at `+0x45a` then writes
`(perturbed − base) * sign / DUW` into the rate array, which is why a
downward probe still yields a positive rate when the margin grows with
weight. The K1 / K2 blocks do the same with `DUK1` / `DUK2` and do not
touch `DUW`.

That retracts the open item "where the 200 kg offset is set". It also
retracts the reading that `casnta_` itself switches to 2 kg "once close".
There is no 2.0 DATA word in `casnta_`, and the only shrink of `DUW` is the
remaining room to `statta_[1]`. On TEST_1 that room is 90000−78755 = 11245 kg,
so the 78755.41 / 78757.41 pair recorded earlier cannot be this shrink.

Re-check:

```bash
nm -a SCAP_LINUX+WIN/SCAP-LINUX-SO/scap_octopus_linux.so | grep 'casnta_\$DU'
python3 scripts/callgraph.py body casnta_ --out oracle/symbols/casnta.asm
# casnta_+0x27c loads DUW/DUK1/DUK2; +0x2d4 is the statta_[1] shrink
```

## `feasta_` damps `dwcata_` with AFM room and a shrinking horizon, not a 2 kg floor

The 2.0 at GOT−0x2dac is the same half already used at `feasta_+0x8b` for the
AFM-range midpoint. It is not a 2 kg Newton floor. After `dwcata_` writes
the raw step into `0x114(%esp)`, `+0x6da` does three things with it:

1. Cap at remaining room to `statta_[1]`: `min(dW, Wmax−W)` when that room
   is no larger than `dW` (`fcom` / `ja` / `fst %st(4)` at `+0x739`).
2. Cap at `2 * 0xcc * (10 − iter) / 10`. `0xcc` starts as
   `(W − Wmin) / 2` (`+0x24f`, divide by the same 2.0). `iter` is
   `0x2c(%esp)`, zeroed at `+0x177` and bumped at `+0x17af`. The 10 is
   both the immediate `$0xa` and the 10.0 at GOT−0x2dbc; in this binary
   they equal `feasta_$MAXNBI` (0x6a6c98). `sticta_$MAXNBI` is the same
   integer 10. On the TEST_1 opening trial that cap is
   `(63500−37000) * 1 = 26500` kg, so the traced first step
   63500 → 75090.12 (+11590) passes through uncapped.
3. `fstps 0xcc` of that 2.0 is the divisor sitting in ST0, not a new
   step size. The next block (`+0x8f5`) uses it to form
   `(newW − Wmin) / 2` and then overwrites `0xcc` again.

The loop stops at `+0x17c0`: `fcomps feasta_$WEPRE` (100.0 at 0x6a6ca0)
and, if `0xcc` is still at least 100 kg, continues while the outer
counter in `0x30(%esp)` is not `feasta_$NBITMA` (15 at 0x6a6ca8).
`feasta_$SPPRE` is 0.5 at 0x6a6ca4; `feasta_$NBIT1M` is 50 at 0x6a6c9c.
Neither appears in the `dwcata_` cap.

`0xc4(%esp)` starts as the 1e10 sentinel (GOT−0x2db4) and on the
infeasible path becomes `min(c4, W)`. `0xc8(%esp)` starts as 0 and on
the feasible path becomes `max(c8, W)`. Those two are the infeasible-high
/ feasible-low envelope. The `fdivr` of 2.0 into `c8−c4` that sits
between the two caps is not ported: with the initial sentinel pair it
would zero or negate the first Newton step, which the TEST_1 climb does
not do.

The 78755.41 / 78757.41 pair is after this loop. `feasta_` has already
closed (78001.11 on TEST_1); `sticta_` then refines and `balota_` files
78755.37. A +2 kg consecutive `setwai_` there is not this 2.0 literal.

Re-check:

```bash
nm -a SCAP_LINUX+WIN/SCAP-LINUX-SO/scap_octopus_linux.so | grep 'feasta_\$'
python3 scripts/callgraph.py body feasta_ --out oracle/symbols/feasta.asm
# +0x24f initial 0xcc; +0x6da caps; +0x17c0 WEPRE / NBITMA
```

## `sticta_` relaxes the Newton step by 0.95 and stops on a fraction of the AFM range

`siopta_` calls `sticta_` after `feasta_` returns. There is no 2.0 DATA
word in `sticta_`. After `dwcata_` the later sites (`+0xafa`, `+0xdbc`)
do:

    dW *= 0.95          # GOT−0x2ce8
    dW = min(dW, Wmax − W)   # remaining room to statta_[1]
    if dW <= 0.001 * (abrata_[1] − abrata_[0]): stop
    if inner_count >= sticta_$MAXNBI (10): stop
    W_trial = W + dW
    tocata_(...)

GOT 0x3124 is `abrata_`, the same AFM-range block `feasta_+0x8b` trisects.
On this aeroplane that span is 53000 kg, so the fine stop is 53 kg. A
2 kg Newton step would already have stopped; the 78755.41 / 78757.41
`setwai_` pair is not an applied `sticta_` step.

The earlier `dwcata_` at `+0x3de` skips the 0.95. It caps at AFM room,
divides by a local scale that starts as 1.0 (GOT−0x2cd8, `0x58(%esp)`;
one path later doubles it), then stops when `|dW| <= 0.006 * AFM-range`
(GOT−0x2ce0, 318 kg here) and writes `.TRUE.` into `estita_` (GOT 0x33f0).

`sticta_$MAXNBI` at 0x6a6cac is the inner-count ceiling of 10
(`cmpl` against `0x50(%esp)` at `+0xb00`).

Re-check:

```bash
nm -a SCAP_LINUX+WIN/SCAP-LINUX-SO/scap_octopus_linux.so | grep 'sticta_\$'
python3 scripts/callgraph.py body sticta_ --out oracle/symbols/sticta.asm
# +0xafa / +0xdbc: 0.95 then AFM-room then 0.001*abrata_ range
```

## `balota_` damps both `dwcata_` sites by AFM room and 0.001 of range, then 3/4

`balota_` calls `dwcata_` twice (`+0x126a` and `+0x33f7`). Both sites
then do the same first two things `sticta_+0xafa` does, against the same
blocks:

    dW = min(dW, Wmax − W)          # statta_[1] at GOT 0x3378
    fine = 0.001 * (abrata_[1] − abrata_[0])   # GOT−0x30c8; GOT 0x3124

On this aeroplane `fine` is again 53 kg. The jump sense is the close-in
test, not `sticta_`'s loop-stop: the first site `jb`s to `tapota_` when
`fine < dW` (still a coarse step), and falls into the linearized apply
plus `tocota_` once `dW` is already no larger than `fine`. The second
site `ja`s away when `fine > dW` and otherwise scales the surviving step
by 3/4 before the trial `tocata_`:

    dW *= 3.0 / 4.0     # GOT−0x30cc / GOT−0x30d0
    W_trial = W + dW

`methta_` (GOT 0x33b4) splits the first site's continuation. When
`methta_[0] == 2` it takes the 0.95 path (`GOT−0x30f0`, the same value as
`sticta_`'s `GOT−0x2ce8` but a different pool): `W + 0.95 * …` into a
trial for `tocata_`. When it is not 2, `ficota_` is handed

    balota_$WEPRE / 10.0    # 100.0 at 0x6a6b00; 10.0 at GOT−0x3098

so the feasibility tolerance is 10 kg, not 2 kg. The outer counter in
`0xe4(%esp)` is compared `cmpl` against `balota_$MAXNBI` (40 at 0x6a6af8)
and `jle`s to keep iterating.

The 2.0 at GOT−0x309c is still not a 2 kg probe. After `refpta_` it is
stored into `0x154(%esp)` when `0x78(%esp)` is zero, and 1.5
(`GOT−0x30d8`) when that flag is set — a factor, sitting in a scratch
cell that also holds the 1e10 sentinel at `+0x506`. The same 2.0 is a
half-divisor at `+0x2448` (`fdivs` of `0x11c` after `mecata_`). Neither
site writes a +2 kg `setwai_` step.

Re-check:

```bash
nm -a SCAP_LINUX+WIN/SCAP-LINUX-SO/scap_octopus_linux.so | grep 'balota_\$'
python3 scripts/callgraph.py body balota_ --out oracle/symbols/balota.asm
# +0x126a / +0x33f7 dwcata_ then AFM-room then 0.001*abrata_ range
# +0x344a 3/4; +0x1d7c WEPRE/10 into ficota_ unless methta_[0]==2
```

## `dkcota_` is the K step limiter, and unlike `dk1ta_` the fixtures run it

The K1 search was last left with its mechanism read but unreachable:
`dk1ta_`'s ratio test and `ouprta_`'s damping are decoded, and no fixture
takes that path. The path the fixtures do take runs through `balota_`, and
the routine it uses there is `dkcota_`, called once per inner iteration at
`balota_+0x2b76`. It had not been read.

It is small enough to take whole — 82 instructions, no calls, six arguments,
two in and four out:

    dkcota_(x, y, upX, downX, upY, downY)

    if x > 0:  upX = x/4 + 1e-4 ;  downX = x/2 + 1e-4
    else:      upX = x/-2 + 1e-4 ; downX = x/-4 + 1e-4
    # and the same, on the same threshold, for y into upY / downY

Every constant comes from the literal pool beside the routine: the threshold
at `GOT−0x21b4` is 0.0, the offset at `GOT−0x21b8` is 1e-4, and the four
divisors are 4.0, 2.0, −2.0 and −4.0 at `GOT−0x21c4`, `GOT−0x21c8`,
`GOT−0x21bc` and `GOT−0x21c0`. Both outputs are always positive, so what the
sign of the input decides is only which of the two gets the half and which
the quarter.

Written without the branch: the input is a signed amount, and the routine
returns `|x|/2 + 1e-4` as the allowance **against** its sign and `|x|/4 + 1e-4`
as the allowance **with** it. Twice as much room to come back as to keep going,
which is what an oscillating search needs — and the K1 trace on TEST_4 does
oscillate, 1.0, 0.98149, 0.99039, 1.0, 0.99533.

### Where the input comes from, and what the outputs bound

`balota_`'s inner loop, straight off a traced run:

    chseta_ → lik2ta_ → dkcota_ → refpta_ → mokkta_ → tocata_ → … → ficota_ → tocota_

`lik2ta_` is called immediately before with a pair of margins in its second
and third arguments, and `dkcota_`'s second input is their difference:

| call (`r_T4`) | `lik2ta_` arg2 | arg3 | arg3 − arg2 | `dkcota_` y |
| ---- | ---- | ---- | ---- | ---- |
| 471/472 | −0.259276 | −0.2414991 | +0.0177769 | +0.01777694 |
| 662/663 | −0.249915 | −0.2606616 | −0.0107466 | −0.01074663 |
| 1515/1516 | −0.1463718 | −0.1681733 | −0.0218015 | −0.02180149 |
| 1645/1646 | −0.1681733 | −0.2005841 | −0.0324108 | −0.03241077 |
| 1749/1750 | −0.1681733 | −0.1685323 | −0.000359 | −0.0003589264 |
| 1879/1880 | −0.1685323 | −0.1847377 | −0.0162054 | −0.01620538 |

So the amount being halved and quartered is how far a constraint's margin
moved on the previous iteration, not how far K moved. The trust region is
sized by the constraint, not by the variable.

The four outputs then bound `mokkta_`'s third and fourth arguments — the two
K steps — one pair each, and the sign of the step picks which end applies.
Over every `dkcota_`/`mokkta_` pair in the `r_T1`, `r_T3` and `r_T4` traces,
32 step/cap pairs, nothing exceeds its cap and three land exactly on it:

| case | step | cap for that direction | |
| ---- | ---- | ---- | ---- |
| T3 | +0.0001 | 0.0001 | on the cap |
| T4 | −0.004902823 | 0.004902823 | on the cap |
| T4 | +0.0006090685 | 0.0006090685 | on the cap |
| T4 | +0.008575749 | 0.009356865 | under |
| T4 | +0.005473057 | 0.005473315 | under |

The three exact hits are what make this a clamp rather than a coincidence:
`0.0006090685` is `|−0.001018137|/2 + 1e-4` to every digit the trace prints,
and it is the step that was taken.

This is the first piece of the K march that is both read and exercised by the
fixtures. It does not say what proposes the step — that is still open — but it
does say what the step is never allowed to be.

Re-check:

```bash
python3 scripts/callgraph.py body dkcota_ --out oracle/symbols/dkcota.asm
# threshold/offset/divisors at GOT−0x21b4 … −0x21c8 = 0, 1e-4, −2, −4, 4, 2
grep -n 'dkcota_\|lik2ta_\|mokkta_' oracle/run/traces/r_T4.trace
```

## `mokkta_` is the ratio test on K, and it marches the margins linearly

`dkcota_` clamps a step it does not propose. What proposes it is `mokkta_`,
reached only through `refpta_` and from `balota_`'s inner loop. Seven
arguments, and the register loads at the top give them as

    mokkta_(rate1, rate2, step1, step2, margins, acc1, acc2)

`rate1` is indexed `-0x4(%ebp,%ecx,4)` in the first half and `rate2` the same
way through `%ecx` in the second; `margins` is `0x18(%esp)` and is read *and
written* by both halves; `acc1` and `acc2` each take a running total.

Both halves are the same code twice, and each half is itself the same code
twice, once per sign. The literal pool beside the routine settles what the
branch is:

| slot | value | role |
| ---- | ---- | ---- |
| `GOT−0x2220` | 0.0 | the sign threshold on the step |
| `GOT−0x222c` | +1e10 | ratio seed, step < 0 |
| `GOT−0x2230` | +1e-10 | rate gate, step < 0 |
| `GOT−0x2224` | −1e10 | ratio seed, step > 0 |
| `GOT−0x2228` | −1e-10 | rate gate, step > 0 |

So a step of exactly zero does nothing, and otherwise:

    step < 0:  over i where rate[i] > +1e-10, keep min(-margin[i]/rate[i]), from +1e10
    step > 0:  over i where rate[i] < -1e-10, keep max(-margin[i]/rate[i]), from -1e10

with the count `block[0x1c]` behind GOT 0x3378 — the same constraint count
`dwcata_` and `casnta_` use — and the loop running to `N+1`, one past it.

This is `dwcata_`'s ratio test with the sign of travel deciding which half of
the constraint set can bind, which is the piece the weight march did not need
because weight only ever goes up.

Whatever survives is then applied linearly to the whole margin vector:

    margin[i] = margin[i] + step * rate[i]

unrolled four at a time (`+0x138`), with a one-at-a-time tail (`+0x1a3`), and
the step is added into `acc1` (`+0x1c0`) or `acc2` for the second half. So the
margins are not recomputed after a K step — they are extrapolated along the
sensitivities `casnta_` measured, and only the outer `tocata_` refreshes them.

### The clamp, and the 0.0 that stays on the x87 stack

The clamp read as two contradictory tests until the stack was counted
properly. The threshold at `GOT−0x2220` is pushed once at `+0x3d` and is
**never popped between the halves**: it is still in `%st` when the second half
compares `*step2` against it at `+0x35e`. That is the missing push, and with a
depth of three rather than two every comparison lands on a different operand
than it first appeared to. `+0xd2` is not `max(bound, step)`, it is
`max(bound, 0.0)`; `+0xdd` does not test the step, it tests the bound against
zero; and only `+0x102` compares against the step at all.

Corrected, one half is:

    if step == 0: nothing
    positive = step > 0
    gate  = positive ? -1e-10 : +1e-10
    bound = positive ? -1e10  : +1e10
    for i in 1..N:
        if positive ? rate[i] < gate : rate[i] > gate:
            c = -margin[i] / rate[i]
            bound = positive ? max(bound, c) : min(bound, c)
    bound = positive ? min(bound, 0.0) : max(bound, 0.0)
    if bound == 0: nothing
    applied = positive ? max(bound, -step) : min(bound, -step)
    for i in 1..N: margin[i] += applied * rate[i]
    acc += applied

Note the sign: `applied` always **opposes** the step handed in, and its
magnitude is `min(|bound|, |step|)`. So the argument is not a proposed move at
all, it is a residual to be removed, and `mokkta_` removes as much of it as
the constraints allow. That closes the loop with `dkcota_`, which caps the
residual before it arrives.

Verified on `mokkw_T2` and `mokkw_T4`, traced with the margin and rate vectors
dumped on entry and exit: **34 of 34 K steps and 726 of 726 margin values
reproduce**, the margins to within float rounding. The constraint count is not
fixed — it is `block[0x1c]`, read at entry — so it was taken per call from the
apply loop alone, as the last slot whose margin moves, and then used to
predict the step, which keeps the check off its own answer.

That the count really varies *within a single run* is worth proving rather
than inferring from the re-read, because a count taken per call is easy to
mistake for a fitted parameter. Sweeping every fixed count from 1 to 72
against TEST_2 produces a straight contradiction:

| | count 44 | count 45 | count 46 |
| ---- | ---- | ---- | ---- |
| call 3 | wrong | wrong | right |
| call 4 | right | wrong | wrong |

Call 3 needs at least 46 and call 4 needs at most 44, in the same run, so no
single value serves both and the count has to change between them. Call 4 is
shut at 45 because slot 45 holds a margin of +4.577 against a rate of −169.0,
whose ratio is positive and therefore clamps the step to nothing.

TEST_4 never exercises this — any count from 47 up reproduces all thirteen of
its calls, so on that fixture alone a constant would have looked fine.

The one call that first looked like a counter-example is what pins that count.
On `mokk_T2`'s fourth call, slots 44 and 45 hold *positive* margins against
negative rates, so they would win the ratio test and shut the step; the
observed step instead comes from slot 18. Their margins do not move during the
apply either, though their rates are −169 and would have moved them by
0.0025 — so the loop provably never reached them, and the count on that call
is smaller than on the others. The disagreement is evidence for the per-call
count rather than against the rule.

Re-check:

```bash
python3 scripts/gen_tracer.py --symbols dkcota_ lik2ta_ --returns mokkta_ \
    --out oracle/trace_gen.c
ARGS=6 ONLY=mokkta_,dkcota_,lik2ta_ \
  ARRAYS='mokkta_:0:72,mokkta_:1:72,mokkta_:4:72,mokkta_:5:1,mokkta_:6:1' \
  oracle/trace_case.sh mokkw_T4 'EXE test/TEST_4.IN'
# traced .OUT is byte-identical to r_T4.OUT / a4_T4.OUT / cv_TEST_4.OUT
```

Dumping fewer than 49 elements truncates the vectors on TEST_4 and makes the
count look like exactly 48; 72 is enough for every call seen.

Re-check:

```bash
python3 scripts/callgraph.py body mokkta_ --out oracle/symbols/mokkta.asm
# GOT−0x2220 … −0x2230 = 0, −1e10, −1e-10, +1e10, +1e-10
# +0x138 / +0x2c8 / +0x408 / +0x520 are the four copies of margin += step*rate
```

## `refpta_`'s 21 arguments, and why the K1 sequence is not a walk

`refpta_` takes **15 arguments** and is the only caller of `mokkta_`. The
count is worth stating carefully, because an earlier revision here said 21 and
was wrong. `balota_` pushes exactly fifteen times before the call, and the
Windows static library agrees independently: its export is decorated
`REFPTA@60`, and 60 bytes is 15 arguments.

The `addl $0x54, %esp` after the call is what misled me. Eighty-four bytes is
not the argument list — it is the fifteen arguments *plus* the six that
`dkcota_` was called with two instructions earlier and that were never popped.
The compiler cleans up both blocks in one go.

| slot | what it is |
| ---- | ---- |
| 2 | `lik2ta_`'s second margin, the one whose move feeds `dkcota_` |
| 4 | the rate vector for K1 |
| 5 | the rate vector for K2 |
| 9–12 | `dkcota_`'s four caps as (up K1, up K2, down K1, down K2) |
| 13 | the march step, 3180 kg on the outer calls |
| 14–15 | the K1 and K2 accumulators, by reference |

Slots 4, 5, 14 and 15 are not guesswork from the trace — they come off the
`mokkta_` call at `refpta_+0x9e7`. The prologue pushes three registers and
subtracts 0x84, so argument *k* sits at `esp+0x90+4k`, and the seven pushes
before the call resolve to arguments 4, 5, 14 and 15 plus two locals at
`esp+0x10` and `esp+0x14` that hold the residuals `refpta_` works out itself.
That derivation does not depend on the total count, so it survives the
correction.

Reading slot 5 as "the 1.000047 constant" was also a mistake: the tracer
prints what a pointer points at, and 1.000047 is merely the first element of
the K2 rate vector.

**Withdrawn:** the claim that the caps are passed twice, once grouped by
direction and once by variable. What the tracer showed as "slots 16–21" lies
past the end of the argument list, and it reads back exactly
`dkcota_(-0.01851373, 0.01777694, 0.009356864, 0.004728432, 0.004544235,
0.008988471)` — that routine's own six arguments, still on the stack. The
"second grouping" was `dkcota_`'s signature, not anything `refpta_` receives.
Asking a tracer for more arguments than a routine has will always produce
something, and here it produced a pattern convincing enough to write down.

### What the rate vectors say about the constraint set

The two rate vectors are the derivative of every constraint with respect to K1
and to K2, so their shape names rows without needing `casnta_` decoded. Over
the thirteen traced calls on TEST_4, of 72 dumped slots 36 are ever non-zero,
and they fall into clear groups:

| slots | rate wrt K1 | rate wrt K2 | reading |
| ---- | ---- | ---- | ---- |
| 0, 1 | 0 | +1.000047, −1.000047 | a two-sided box on K2 |
| 19, 20 | −1, +1 | 0 | a two-sided box on K1 |
| 2–8, 27, 29, 34, 38, 40–42 | 0 | varies | respond to K2 alone |
| 12, 13 | thousands | thousands | distances, metres per unit K |
| 17, 18 | −4560 … −2357 | +1462 … +3651 | opposite signs, a go/stop trade |

All four box coefficients are constant across every call, which is what a
bound on the variable itself looks like and nothing else does. The 1.000047
that keeps turning up all over this chain is the K2 box's coefficient.

Slots 26, 35, 39 and 48 carry the ±1e10 and ±1e7 markers in their margins on
most calls, so those rows are switched off rather than merely slack.

### `casnta_` builds the rate vectors by finite differences

Decompiled, `casnta_` keeps three named statics that settle where the
sensitivities come from:

| symbol | address | value |
| ---- | ---- | ---- |
| `casnta_$DUK1` | 0x006a6cc8 | 0.001 |
| `casnta_$DUK2` | 0x006a6cc4 | 0.001 |
| `casnta_$DUW` | 0x006a6ccc | 200.0 |

They are perturbation steps. The rate vectors are not analytic derivatives —
every constraint is recomputed at K+0.001 (or W+200 kg) and differenced. The
weight difference is taken forward normally, backward when the weight is at or
above `statta_+0x4`, and the step is clipped so it never crosses that ceiling.

The routine's first three arguments are logicals, each selecting one output
array to clear before it is refilled, over `statta_+0x1c` entries. That is the
constraint count, and it is now confirmed rather than inferred: Ghidra's
`DAT_03e12a3c` is `statta_+0x1c` once the 0x10000 image base is taken off.

### What 1.000047 actually is

That constant turns up everywhere in this chain — `lik2ta_`'s arguments,
`refpta_`'s, the coefficients on the K2 box rows — and it is not a physical
constant at all. It is float32 quantisation in the finite difference.

`casnta_$DUK2` stores as 0.0010000000474974513. For a plain box constraint
the true derivative is exactly ∓1, so the computed rate is the *realised*
step over the *nominal* one. Every K2 in the traces lies in [1.0, 2.0), where
the float32 spacing is constant, so:

| K2 | realised step | ratio |
| ---- | ---- | ---- |
| 1.1300104 | 0.001000046730041504 | 1.000047 |
| 1.1585010 | 0.001000046730041504 | 1.000047 |
| 1.2070988 | 0.001000046730041504 | 1.000047 |
| 1.2536280 | 0.001000046730041504 | 1.000047 |

All seven traced K2 bases give 1.000047 exactly, which is what rows 0 and 1
carry on every call.

Two things follow. A port that computes clean derivatives will disagree with
the original by 4.7e-5 relative on these rows, which feeds straight into the
ratio test; matching the original means reproducing the difference, not
improving on it.

And the K1 box rows carry exactly −1 and +1, where the same arithmetic at
K1 ≈ 0.94 would have given 0.999987 — so those two rows cannot be coming from
the difference. `casnta_` says as much directly:

```
*(float *)(param_11 + 0x4c) = _2il0floatpacket_237;   /* row 19, the -1 */
*(float *)(param_11 + 0x50) = _2il0floatpacket_239;   /* row 20, the +1 */
```

Those are the same two constants the weight difference uses for its sign, so
the K1 box is assigned outright while everything around it is differenced.
Predicting that from float32 spacing and then finding it in the code is about
as good a confirmation as this kind of work offers.

### Which rows `casnta_` singles out

The three output arrays are the three sensitivity vectors, and which one is
which is settled by what each division is by:

| argument | divided by | vector |
| ---- | ---- | ---- |
| 10 | `local_10`, the clipped `DUW` | d/dW |
| 11 | `local_14` = `DUK1` | d/dK1 |
| 12 | `local_84[0]` = `DUK2` | d/dK2 |

Most rows are filled by a loop, but some are written at literal offsets, and
those are the rows with special handling (0-based, as the traces dump them):

| vector | rows touched by name |
| ---- | ---- |
| d/dW | 1, 2, 3, 8, 24 |
| d/dK1 | 1, 2, 3, 8, 12–20, 24, 25, 26, 28, 33, 35 |
| d/dK2 | 1, 2, 3, 8, 11, 12–16, 25 |

Row 8 is written with the fill sentinel in all three, so it is switched off
deliberately rather than left over. Row 11 of d/dK2 is the one handed to
`chesta_`.

### Rows that name themselves

Four groups fall out of the margins without any matching against the report.

**Row 12 is the field-length equality.** Its margin is *exactly* zero on entry
to calls 1, 2, 3 and 5, −0.1 on call 8, and it has the largest sensitivity to
both K at once (4000–5500 per unit, in metres). A row held at zero rather than
merely slack is an equality, and this is the one TEST_4's report says binds:
`FIELD LENGTH LIMITED WEIGHT -> 49740.324`. On calls 9–12, the weight-march
steps at 55722, 58902 and 62082 kg, it sits near −4900 — far from binding,
which is what those weights should look like.

**Rows 41 and 42 are a box of width 999.** Their rates are exactly opposite on
all thirteen calls, and their margins sum to −999.000 every time:

| call | rate 41 | rate 42 | margin 41 | margin 42 | sum |
| ---- | ---- | ---- | ---- | ---- | ---- |
| 1 | +64.8117 | −64.8117 | −924.143 | −74.8573 | −999 |
| 7 | +56.5948 | −56.5948 | −928.872 | −70.1281 | −999 |
| 13 | +56.6940 | −56.6940 | −930.468 | −68.532 | −999 |

A constant total is what a two-sided box looks like; 999 is wide enough that
it is almost certainly a "no real limit" default in the same spirit as the
0.9e21 sentinel, only narrow enough to stay a finite number.

**Rows 30, 31 and 32 are a bank limit, and they can never bind.** All three
hold −0.523593724 on every call, which is 29.9997° — 30° through the library's
own six-figure degrees-to-radians factor, not `π/6`, which would be
−0.5235988. Both rates are zero, so the ratio test skips them outright.

**Rows 38 and 40 are the same row twice**, identical in margin and in both
rates on all thirteen calls. Rows 17 and 18 coincide on the last call but not
on every one, so those two are not duplicates.

Re-check: the `e2f_T4` trace above, reading `mokkta_` argument 5 on entry
against arguments 1 and 2.

On nine of the ten, the accumulator `refpta_` hands `mokkta_` is *the same
number* as the residual — `refpta_` writes the clamped residual into the
accumulator and then lets `mokkta_` eat into it. The first call is the
exception and its accumulator is not read.

### The accumulator is an offset from a held base

Immediately before `balota_` calls `refpta_` it computes

    tol = min(0.003 * (abrata_[1] − abrata_[0]), 800.0)   # GOT−0x30b0, GOT−0x30d4

which is 159 kg on this aeroplane, so the 800 never bites here.

What matters more is what happens to the accumulator afterwards. Pairing each
`mokkta_` with the `tocata_` that follows it, the K the trial is evaluated at
is the accumulator added to a base:

| # | K1 trial | acc1 | K1 base | K2 trial | acc2 | K2 base |
| - | ---- | ---- | ---- | ---- | ---- | ---- |
| 1 | 0.9903944 | +0.008908097 | 0.9814863 | 1.1500850 | −0.008415966 | 1.1585010 |
| 2 | 0.9950972 | −0.004902823 | **1.0000000** | 1.1445160 | +0.005177801 | 1.1393382 |
| 3 | 0.9953296 | −0.004670373 | **1.0000000** | 1.1445190 | +0.005180391 | 1.1393386 |
| 4 | 0.9686441 | −0.03135588 | **1.0000000** | 1.1488280 | +0.01881756 | 1.1300104 |
| 5 | 0.9731028 | +0.004458643 | 0.9686442 | 1.2423090 | +0.09348114 | 1.1488279 |

Three separate calls land on a K1 base of exactly 1.0 — `K1MAX` — while their
trials differ, and call 4's K2 base of 1.1300104 is the deck's K2 to seven
figures. The later calls base on 0.9029287, 0.8724607 and 0.8460372, which are
the K1 values already recorded here for the 3180 kg weight march.

That resolves what the non-monotone K1 run of 1.0, 0.98149, 0.99039, 1.0,
0.99533, 1.0 … actually is. It is **not** a search wandering over K1. Each
outer step re-bases to the K it started from and `mokkta_` offsets from there,
so the printed sequence is a series of fresh offsets against a base that keeps
returning to `K1MAX`, not a path. The earlier reading of it as "a search over
the three variables together" was describing the symptom.

Checked on the K2 side over all thirteen `mokkta_` calls: `K2_trial − acc2`
reproduces the base every time, including call 3, where the base stays at
1.1393 from call 2 rather than following call 2's trial — the base is held
while the inner refinement retries.

### Two call sites, and only one of them is the K march

`refpta_` is reached from two places. On TEST_4, twelve calls return to
`balota_+0x1ad9` and three to `+0x2d1e`, and the two pass *different* argument
lists. At the second site slots 9–12 are a flat 0.1 rather than `dkcota_`'s
caps and slot 8 is a weight (26500, 16775, 9306) instead of a tolerance. So
the table above describes the `balota_` site only — the other one is a different mechanism wearing the same signature.

This is easy to get wrong from a trace, because a parser that skips a call it
cannot fully decode silently carries the previous call's arguments forward.

### The composition, checked end to end

Composing the two ported pieces — cap the residual with `dkcota_`'s bounds,
hand it to `mokkta_`, add what survives to the base — against the K that
`tocata_` is actually evaluated at:

|  | K1 | K2 |
| ---- | ---- | ---- |
| calls from the `balota_` site | 9 / 10 | 9 / 10 |
| calls from the other site | 1 / 3 | 2 / 3 |

At the `balota_` site the only miss is the very first call, the same one whose
accumulator is not seeded from the residual. Everything else reproduces to
seven figures from the traced rates and margins alone, which is as far as this
chain can be checked without modelling the constraint set.

Re-check:

```bash
python3 scripts/gen_tracer.py --symbols refpta_ tocata_ --returns mokkta_ \
    --out oracle/trace_gen.c
ARGS=15 ONLY=refpta_,mokkta_,tocata_ \
  ARRAYS='mokkta_:0:72,mokkta_:1:72,mokkta_:4:72,mokkta_:5:1,mokkta_:6:1' \
  oracle/trace_case.sh e2f_T4 'EXE test/TEST_4.IN'
# needs ARGS_MAX >= 15 in scripts/gen_tracer.py
```

## The field-length weight is a solve over weight and V1 together

Tracing `perfne_` on `DLL test/TEST_2` with a leave hook on its seventh argument
(`--returns perfne_`, `ARRAYS=perfne_:6:1`) gives the original's own answer per
quantity code for a known query. Two of the weights it visits settle it:

| weight | K1 (V1/VR) | ASD (code 17) | margin against ASDA 3220 |
| ---: | ---: | ---: | ---: |
| 74012.47 | 0.984448 | 3185.76 | +34.24 |
| 81079.80 | 0.912540 | 3185.64 | +34.36 |

The accelerate-stop distance is the same at both, seven tonnes apart, because the
V1 differs. So the field-length limited weight is **not** the weight at which a
required distance reaches its declared distance at a fixed V1. It is the heaviest
weight for which *some* V1 keeps every distance inside its declared one, and
81079.8 — the weight the report files — is a point the run actually evaluates.

The feasible V1 interval is bounded from below by the continued cases, which
shorten as V1 rises, and from above by the accelerate-stop, which lengthens. It
therefore closes as weight grows, and the limiting weight is where it collapses
to a single point. Every fixture here prints that collapse:

| fixture | reported V1/VR min | reported V1/VR max | our field error |
| --- | ---: | ---: | ---: |
| DLL TEST_1 | 1.0000000 | 1.0000000 | +0.91% |
| DLL TEST_2 | 0.98444802 | 0.98444802 | −10.28% |
| DLL TEST_3 | 0.85977739 | 0.85977739 | −20.17% |
| EXE TEST_4 | 0.96894759 | 0.96894759 | +3.37% |

Minimum equals maximum on all four, which is what a collapsed window looks like.
`EXE test/TEST_1`, whose window is open at 0.89567 to 1.0, is the fixture whose
weight is capped below its field limit, so its window never closes.

That explains the error pattern exactly. The engine solves one dimension with K1
pinned to `POPT(4)`, the ratio ceiling, which is the V1 at which the
accelerate-stop is longest and therefore the weight that fits is lightest. On
TEST_1 the collapse happens at 1.0, so the pinned solve is accidentally the right
one and lands within 1%. The further the collapse sits from the ceiling the worse
the pinned solve gets, and TEST_3 collapsing at 0.8598 is the worst fixture at
−20%.

Two further cross-checks fall out of the same trace. The converged K1 of
0.984448 is `MINIMUM V1/VR` to every printed digit, and the converged K2 of
1.143245 is `V2/VS RATIO` to every printed digit. The march's own converged ratios
are the reported ones.

### Withdrawn: the runway refinement was not the fault

The section below concluded from an A/B of the refinement level that dropping the
refinement halves the field error on the non-dry fixtures. That measurement was
taken against a false target. It assumed the binding distance equals the declared
distance at the weight the report files, and the trace above shows the
accelerate-stop binds at 74012 rather than at the filed 81080, so the comparison
had nothing to do with the refinement.

Measured against the traced answer at the real converged query — W 74012.47,
K1 0.984448, K2 1.143245 — the current behaviour is right:

| group | original | level 2 (current) | level 4 | no refinement |
| --- | ---: | ---: | ---: | ---: |
| 17 ASD | 3185.75 | **3212.39, +0.84%** | 3004.09, −5.70% | 2834.25, −11.03% |
| 18 all-engine ASD | 2995.37 | **3030.13, +1.16%** | 3038.95, +1.46% | 2856.33, −4.64% |
| 12 TOD | 1990.44 | 2054.52, +3.22% | — | — |
| 14 TOR | 1981.29 | 2044.11, +3.17% | — | — |
| 11 all-engine TOD | 2061.98 | 2111.54, +2.40% | — | — |
| 13 all-engine TOR | 1915.29 | 1963.84, +2.53% | — | — |

Key 19 level 2 is the level the original runs, and removing the refinement costs
11% on the very group it applies to. What the table does show is a residual bias
of 2.4% to 3.2% on the four groups that carry no runway refinement, against
0.84% on the one that does — worth its own look, but far smaller than the
dimensional error above.

## Why the reported weights do not move: the gate, and what holds it shut

`scripts/accuracy.py --gate` answers whether the reverse-engineered bank could
replace the fitted fallback. It cannot, and the reason is not noise.

| fixture | `POPT(14)` | runway | original field | bank field | bank error |
| --- | --- | --- | ---: | ---: | ---: |
| DLL TEST_1 | 0 | dry | 84828.9 | 85603.8 | +0.91% |
| DLL TEST_2 | 1 | wet | 81079.8 | 72742.6 | −10.28% |
| DLL TEST_3 | 5 | contaminated | 79127.7 | 63166.6 | −20.17% |
| EXE TEST_4 | 1 | wet | 49739.8 | 51417.0 | +3.37% |

The bank is nearly right on the dry fixture and collapses as the runway gets
worse, always low, meaning it thinks the required distance is longer than it is.
`preferNeuralWeight` therefore hands every limit back to the fallback, and on
TEST_4 that trades a 3.4% answer for the fallback's 32.2%. That single gate is
why TEST_4's three reported weights have not moved since 31 August.

### It is the accelerate-stop group, and the refinement behind it

Evaluating the distance groups at the weight the *original* filed shows which one
is wrong. On TEST_2 the take-off run and distance have 667 m and 862 m of slack
against their declared distances while the accelerate-stop overshoots ASDA by
528 m; on TEST_3 run and distance sit 125 m short while accelerate-stop
overshoots by 95 m. Only group 17 is out.

Group 17 is also the only distance group that carries the runway refinement.
Dumping the per-block metadata (`SCAP_DUMP_GROUPS`, `block code=` lines) gives:

| group | networks per block | refinement keys |
| --- | ---: | --- |
| 12, 14 (TOD, TOR) | 11 | 15/2, 27/2, 13/2–13/8, 28/1 — **no key 19** |
| 17, 18 (ASD) | 22 | 15/2, 17/1, 18/2–18/4, **19/2, 19/4**, 20/2, 22/1, 27/2, 26/6–26/8, 13/2–13/8, 28/1 |

All 35 groups list 13 blocks keyed by condition codes 1..13, and block selection
works: condition 1 picks block 0, condition 2 block 1, condition 9 block 8.

Key 19, the runway key, has **two levels, 2 and 4**, and `runwayRefinement()`
returns whichever comes first in file order, so level 2 always runs and level 4
never does.

### The level is not the rule either

`SCAP_REFINE=0` answers with the bare block network and `SCAP_REFINE_LEVEL`
picks another level of the runway key, which makes the contribution measurable:

| fixture | level 2 (current) | level 4 | no refinement |
| --- | ---: | ---: | ---: |
| DLL TEST_1 (dry) | +0.91% | +0.91% | +0.91% |
| DLL TEST_2 (wet) | −10.28% | −7.51% | −4.41% |
| DLL TEST_3 (contaminated) | −20.17% | −15.13% | −9.61% |
| EXE TEST_4 (wet) | +3.37% | +9.21% | +15.55% |

Dry is untouched, as it must be. On the two DLL non-dry fixtures the refinement
makes the answer worse and dropping it halves the error. On TEST_4 the opposite
holds. TEST_4 and TEST_2 are both `POPT(14) = 1`, the same condition code, the
same block and the same level, so no static choice of level explains both, and
tuning one to fit would be fitting rather than decoding. TEST_4 also carries an
independent error already recorded here — its 1463 ft elevation and 960 hPa QNH
are the documented `TEST_4/TEST_5` QNH regression — so its apparent preference
for level 2 may be two errors cancelling and is not clean evidence.

What this narrows the open question to: the refinement step itself is not
verified against the original. The traced claim is only that a second `exe1ne_`
runs on every runway but the dry one. Which of key 19's two levels runs, which
network index it is, and what the extra input carries are all still inferred.
That is the next thing to settle from a trace, and it is what stands between the
bank and the gate opening.

## K1 is V1/VR, K2 is V2/Vs, and the march is visible in one trace

Tracing `perfne_` over a whole `DLL test/TEST_1` run and reading its third and
fourth arguments settles what the refinement chain has been refining. The third
argument opens at 0.84 and closes at 1.0, which are `POPT(3)` and `POPT(4)`, the
V1/VR floor and ceiling. The fourth opens at 1.13001, which is `POPT(8)`, the
requested V2/Vs. So **K1 is the V1/VR ratio and K2 is the V2/Vs ratio**, and the
weight is the third variable.

The finite differences `casnta_` was decoded to compute appear in the trace
exactly as read out of the decompiled source, in order and at their nominal
steps. Around the base point at 78755.4 kg:

| call block | weight | K1 | K2 | step taken |
| --- | --- | --- | --- | --- |
| base | 78755.4 | 1.0 | 1.175526 | — |
| next | 78955.4 | 1.0 | 1.175526 | weight +200, `casnta_$DUW` |
| next | 78755.4 | 1.0 | 1.176526 | K2 +0.001, `casnta_$DUK2` |
| next | 78755.4 | 0.999 | 1.175526 | K1 −0.001, `casnta_$DUK1` |

The same quadruple repeats at every base point the run visits — 78450.0,
78774.5, 81935.4, 85115.4, 84821.2, 84828.9 — with the weight always stepped
forward and K1 always stepped backward. Each perturbation re-evaluates a block
of 16 to 26 quantities, which is the constraint set being rebuilt.

That is the machinery already ported as `dkcotaStepBounds`,
`mokktaApplyResidual` and `refptaKTrial`. It had no caller because the variables
it steps had not been identified; they are the take-off weight, V1/VR and V2/Vs.

### The run is several marches, not one

Collapsing the 1569 calls into runs of constant (weight, K1, K2) shows the
phases:

1. A weight-only search with K1 still zero, trisecting 37000..90000 the way
   `cwenmo_` does, ending at 83267.
2. A K2 march at K1 = 1.0, walking 1.13001, 1.136389, 1.161389, 1.175458 and
   settling at 1.175526, each step preceded by the weight/K2/K1 difference
   quadruple.
3. A coupled K1/K2 root-find at fixed weight 78755.4, where K1 runs
   0.84, 0.904638, 0.895413, 0.89444, 0.894334, 0.894323, 0.894321 while K2 runs
   the other way, 1.351715 down to 1.291898. The K1 iterates contract by roughly
   a decade per step, which is a secant or Newton march rather than a bisection.
4. A second K1 march at 84828.9 kg, 1.0 to 0.984102.
5. Further weight searches at the settled ratios.

Phase 3 is the one that produces a V1/VR well below the ceiling. On this fixture
the report still prints 1.0 for both ends of the window, so the 0.894321 root is
consumed by something other than the printed minimum; on `EXE test/TEST_1`, whose
window is open, the printed minimum is 0.89567, which is the same neighbourhood.

## Input variable 8 is the V1/VR ratio

The decompiled `perfne_` settles what its arguments feed. Its loop over the
selected network's input codes writes an argument into the normalised input
slot whenever the code matches, and the codes it tests are literal:

| code tested | argument written |
| --- | --- |
| 7 | `param_2` |
| 8 | `param_3` |
| 9 | `param_4` |
| 11 | `param_5` |
| 12 | `param_5` |

Against the signature already traced, `perfne_(code, weight, V1/VR, V2/Vs, ...)`,
that makes variable 7 the weight, **variable 8 the V1/VR ratio**, variable 9 the
V2/Vs ratio and variables 11 and 12 the obstacle station. The engine had been
filling variable 8 from `POPT(4)`, which is the V1/VR *ceiling*, so every
distance it ever asked the bank for was the one at maximum V1.

### CLIMIT publishes the same three distances at three V1s

The block is laid out as three cases and an all-engine pair:

| slots | case |
| --- | --- |
| 7, 8, 9, 10, 11, 12 | V1 min: speed, two codes, TOR, TOD, ASD |
| 13, 14, 15, 16, 17, 18 | V1 max: the same six |
| 19, 20, 21, 22, 23, 24 | V1 bal: the same six |
| 25, 26 | all-engine TOR, all-engine TOD |
| 35, 36, 37 | the three V1/VR ratios themselves |

Evaluating the bank at TEST_1's reported weight of 74000 and at the three
ratios the golden report prints (0.89567, 1.0, 0.964155) reproduces the
published distances:

| quantity | group | reference | bank | error |
| --- | --- | --- | --- | --- |
| TOR at V1 min | 14 | 2643.29 | 2631.60 | −0.44% |
| TOD at V1 min | 12 | 2933.76 | 3045.29 | +3.80% |
| ASD at V1 min | 17 | 2178.41 | 2179.36 | +0.04% |
| TOR at V1 max | 14 | 2005.49 | 1987.27 | −0.91% |
| TOD at V1 max | 12 | 2287.46 | 2373.66 | +3.77% |
| ASD at V1 max | 17 | 2709.16 | 2711.67 | +0.09% |
| TOR at V1 bal | 14 | 2233.80 | 2220.49 | −0.60% |
| TOD at V1 bal | 12 | 2518.81 | 2622.10 | +4.10% |
| ASD at V1 bal | 17 | 2519.25 | 2522.73 | +0.14% |
| all-engine TOR | 13 | 1995.37 | 2003.77 | +0.42% |
| all-engine TOD | 11 | 2132.27 | 2134.19 | +0.09% |

Eight of the eleven land inside 1%, which identifies the groups outright. The
balanced case names itself in the reference: TOD 2518.81 against ASD 2519.25 is
the definition of a balanced V1, so the V1 bal ratio is the root of
TOD(r) = ASD(r).

### Groups 11 and 13 do not take the ratio

They return the identical number at all three ratios — 2134.189 and 2003.766 to
every printed digit — because variable 8 is not among their input codes. The
all-engine pair is therefore reportable without first solving the V1 window,
which the engine-out distances in slots 10 to 24 all need.

### aadine_ is an affine correction, and normally the identity

`aadine_(code, value)` maps the quantity code to an AAL slot (11→3, 12→1, 13→4,
14→2, 17→6, 18→5, 21→7, 22→8, 23→9, 52→14, 54→15, 57/58→16) and applies
`value = gain * value + offset`, reading the pair from `gpkaal_`/`gpvaal_`.
Both accessors return a constant and only touch their tables when
`alter_$PCACTI` or `alter_$FPACTI` is set, so on a run with no alteration active
the correction is the identity. It is not what the open TOD discrepancy is.

### Still open

- Group 12 is consistently 3.8% to 4.1% high against the published TOD on
  TEST_1, where the neighbouring groups are inside 1%. A fixed proportional
  offset in that one group is not explained by the AAL correction.
- TEST_2 and TEST_3 publish TOR and TOD as the *same* number (2482.36 and
  1693.36), and both sit well above what groups 14 and 12 return at their
  weights — 20% and 12% above. Whatever collapses the pair there is not the
  clearway, since those two fixtures are the ones that have one and TEST_1,
  which does not, is the one whose TOR and TOD differ.
- The V1 window itself. `V1/VR max` is 1.0 on TEST_1, matching `POPT(4)`, but
  `V1/VR min` is 0.89567 where the `.LIM` floor `V1VRMN` is 0.840, so something
  else sets it. On TEST_2 and TEST_3 the window collapses to a point and the
  balanced case is filed as not applicable.

## Where the accuracy gap actually is

Grouping the recorded misses by what they measure (`scripts/error_breakdown.py`)
says something the median on its own hides:

| family | fields | median error |
| ---- | ---- | ---- |
| take-off distances | 24 | 96.92% |
| segment / obstacle geometry | 23 | 17.53% |
| everything else | 179 | 0.82% |

The 179 fields in the last row are close already. The headline of 3.46% is held
up almost entirely by 47 fields that the engine does not compute. They are not
inaccurate, they are absent: on TEST_1 we file 75990 for `CLIMIT(10)`, "TOR
associated with V1 min", where the original files 2643 — a weight written into
a distance slot. `CLIMIT(12)`, the accelerate-stop distance, comes back as
3000, which is the *declared* ASDA echoed rather than a distance solved for.
Meanwhile `CLIMIT(1)`, the maximum take-off weight, is exact.

Projected: with the distances exact the median goes to 0.66%, and with the
segment geometry as well to 0.0073%.

That reframes a month of work on the K refinement. `dkcota_`, `mokkta_` and
`refpta_` are a precision mechanism for V1/VR and V2/Vs — and the fields those
ratios feed are among the ones never computed. The right order was distances
first, refinement second.

## What a TAP student's OCTOPUS wrapper names, and what it does not

João Lemos Viana's 2011 IST dissertation *Takeoff and Landing Performance
Optimization* is the document people mean when they say a student was given the
OCTOPUS sources. TAP handed him Fortran 95, about 230000 lines, which he built
with Compaq Visual Fortran 6 as OCTOPUS 27.0.1. He then wrote a Visual Basic
shell, TLP, that fills an input file, runs that binary as a black box, and
parses the `.OUT` into RTOW charts. He says so himself: the internals were a
long reading job, and the text that came out of it describes TLP, the databases,
and the input and output files, not the solver.

Nothing in it is a finding from `scap_octopus_linux.so`. Two things it names
are worth keeping, because they match quantities the traces already hold and
they give those quantities a name in the TLO deck, which is a different
front-end of the same program.

The TLO input in his Appendix C1 has

    *OBSTACLE CLEARANCE (1=NORM 2=15 FT 3=35

TLO stores one enum; SCAP splits the same idea across two POPT words.
`POPT(9)` is the TOD screen height in feet (`RESCHE`), 35 dry / 15 wet, and
`incota_` adds 20 ft to the obstacle bound when that screen is 15 ft.
`POPT(10)` is the 15/35 ft obstacle-clearance choice: `sidtsa_` maps those
two numbers onto `seobta_(2)` / `seobta_(3)`, which file `takopt_$INDOBS`.
Every fixture we can run has `POPT(10) = 35`, so they all take INDOBS = 3.
`ind5ta_` then writes 10.668 m (35 ft) into `obstta_+0x25c`. `incota_`
files extra + that base at `calcta_+0xac` and then adds
`ind1ta_$PRECHK(44)` = 0.05 m. The dumped limits 10.718 m / 16.814 m
differ by the `POPT(9)` extra and both include that pad. The slope term
in `incota_` is idle on TEST_1 (`calcta_+0x1c0 = 0`).
The TLO name was the hint; the two slots and the extra 20 ft are from the
library.

The same appendix lists

    *COEF. VMCG : 1.000
    *ADD. VMCG  : 0.000

and the matching pair for VMCA, VMU, ASD, TOD, TOR, FSG, SSG, FTO and tyre
speed. That is a scale and an offset applied to a value the aircraft file
already holds, which is why Vmcg over Vmca is close to 0.980 and never exactly
that, and why no speed group in the `.pre` bank stands still with weight.
Airbus' own performance notes, which the dissertation quotes, say Vmcg depends
on engine thrust and pressure altitude. The place left to look is therefore
the aircraft file — OCTOBASE / `.tod` / `.clsd` — not a fitted ratio, and the
coefficient pair is how a caller would move it without changing the table.

Two other names line up with the search we already have, without adding a
mechanism. The TLO deck's takeoff-optimisation block has `*V1/VR CALCULATION
MODE (1=FULL RANGE 2=` and `*OPTIMIZATION TYPE (1=POLYNOMIAL 2=FIRST`, and the
dissertation quotes Airbus that the regulatory take-off weight is found by
iterating V1/VR at a fixed V2/Vs and then V2/Vs at that V1/VR until successive
answers agree. First principle integrates the equations; polynomial smooths the
constraints and may start from the neural `.PRE`; Airbus recommends first
principle for accurate work. Our fixtures behave like the first-principle,
full-range path, which is why `dk1ta_` never runs and why the printed V1/VR
pair is a band that usually shuts.

What the dissertation does not contain is any of `siopta_`, `balota_`,
`casnta_`, `molita_`, `scapta_`, the slot-to-code table, or the body of the
weight march. The sources were not published with it.

## Still open

- What `AFMLIM(2)` is, and which routine computes it.
- Which slot of each distance pair is the engine-out one. The families are
  settled and `siopta_$TABOPT` now supplies the values, which differ within a
  pair — 2499.57 against 2281.05 on TEST_4's accelerate-stop slots — so
  `scapta_`'s table assigns the longer one to the all-engine code. That the
  all-engine distance is the longer of the two is worth a second fixture
  before it is relied on.
- What produces the 2 kg consecutive `setwai_` pairs (TEST_1 78755.41 /
  78757.41). Settled that they are not `casnta_$DUW`, not `feasta_`'s
  2.0 half, not an applied `sticta_` Newton step, and not `balota_`'s
  2.0 literal either: that word is a half-divisor and, with 1.5, a
  factor into `0x154` after `refpta_`. `balota_`'s close-in around
  `dwcata_` uses the 53 kg fine threshold (0.001 of AFM range), a 3/4
  scale, and a 10 kg `ficota_` tolerance (`WEPRE/10`). The pair still
  sits in the `balota_` stretch after `sticta_` returns.
- Which quantity refinement key 19 names. What it selects is pinned from both
  sides, but the name would say whether the runway is the only thing that ever
  turns it on.
- Where code 29 comes from. It is in neither `INPREA` nor `perfne_`'s
  arguments, and it reaches only groups 12, 14, 15, 30, 42 and 43. It is not
  what the last half percent on the refined runways is made of — that claim is
  withdrawn, since groups 17 to 22 take no input the case and the arguments do
  not already account for.
- What sets V1/VR. Reframed: the printed pair is a feasible band and the
  limiting weight is the one that shuts it, so the question is no longer what
  converges a ratio but which constraint bounds the band from each side and how
  the weight march finds the closure. This is still the largest thing between
  the engine and the original's own answers: with the traced ratios the
  accelerate-stop solve
  reproduces the reported maximum take-off weight to a third of a percent on
  every fixture where it binds, and with the engine's own ratios it is out by
  up to 13000 kg. It is not the weight-maximising choice and not `K1MIN`; a
  floor from Vmcg is the standing candidate and does not yet reconcile with
  the printed speeds. The mechanism that moves it is now read, `dk1ta_`'s
  ratio test and `ouprta_`'s damping around it, but that path is not taken by
  any fixture we have. What is now known is the search itself: three variables,
  weight, K1 and K2, probed at `casnta_$DUW` = 200 kg and `DUK1`/`DUK2` =
  0.001, starting from the deck's
  bounds and converging on the reported answers. What decides each step is not.
  The converged value is at least no longer a mystery to read: it is
  `siopta_$TABOPT[21]`, 0.968945622 on TEST_4 against a printed 0.96894759, and
  its margins put it 0.031 clear of `K1MAX` and 0.129 clear of `K1MIN`, so no
  bound is holding it. The limiter on that path is now read and is exercised:
  `dkcota_` sizes a two-sided trust region on each K step from the previous
  move of a constraint margin, `|d|/2 + 1e-4` against the sign and
  `|d|/4 + 1e-4` with it, and 32 traced steps respect it with three exactly on
  it. What proposes the step it clamps is `mokkta_`, and that is now read
  whole and verified against traced margin vectors: a two-sided ratio test
  whose result opposes the residual handed in, then a linear
  `margin += applied * rate` march. `refpta_`'s 21 arguments are identified
  too, and the accumulator turns out to be an offset from a base that resets
  to `K1MAX`, which is what the non-monotone K1 run really was. What is left
  is the one input the engine cannot supply: the two rate vectors are
  `casnta_`'s sensitivities of every constraint to K1 and K2, and nothing in
  `scap_core` models the constraint set they index. That, not the K
  arithmetic, is now what blocks wiring the march in.
- Why constraint 29 is excluded from the K1 step, and what it is. It is the one
  the returned index is tested against, and element 20 of the margin array is
  separately zeroed before each step so that it cannot be selected either.
- Which weight the reported field length limited weight is. Settled as a
  filing rule, not a different distance solve: last `siopta_` pass-1 is
  MTOW; FLLW copies it when that solve prints 6, otherwise FLLW is the
  first pass-2. OBS is the mirror (copy MTOW on code 19, else first
  pass-2). TEST_4 FLLW = MTOW = 49740.324 because ASDA binds; the first
  pass-2 is OBS 62356.812. The ASDA neural weight belongs under MTOW
  (and under FLLW only when field is the binder), which is why filing it
  as field on TEST_2 looked 10% wrong while the quantity was the MTOW.
- What `balota_` does. The outer step, targets (999 = unpinned), and TEST_4
  four-run table are read. Both `dwcata_` sites now have their AFM-room
  cap, 0.001-of-range close-in test, 3/4 scale, `WEPRE/10` `ficota_`
  tolerance and `MAXNBI` = 40. The rest of the 4277-instruction body
  (tocata_ / casnta_ / the method-2 0.95 stack arithmetic / the 3180 kg
  march itself) is not. `feasta_`'s start weight is the AFM-range
  midpoint; its dwcata_ site is read; the casnta_ arrays it needs to
  step are not.
- What separates the two pass-2 runs. On TEST_4 they share mode, step,
  tol, target 999, start weight and start K1. The first is the
  complementary OBS/FLLW weight; the second is the extra `RWYSEG` weight
  (49812 on TEST_4, a copy of MTOW on TEST_1–3). GOT 0x32c8 is `mxsita_`;
  the pass-2 fill writes 0.0 into it after `fistta_`, and `insita_`
  already zeros it at each `siopta_` entry. `miprta_` after that `fistta_`
  is a full `tocata_` / `casnta_` recompute, so it is the remaining
  candidate for why the second run binds again. What it writes into the
  vectors is unread.
- How V2/Vs is converged. `biroot_` drives it against the first segment
  gradient target, which is read, but the engine still adds a fitted offset to
  `POPT(8)` instead.
- What the last half percent on the refined runways is. The refinement cascade
  was the only suspect left, but that rested on the inputs being right, and
  they were not.
- Which runway states map to condition codes 3 and 5. States 2 and 3 abort on
  TEST_4 before a network is reached, so only the pattern either side of them
  is evidence.
- The heuristic gate. `preferNeuralWeight` hands a limit back to the fitted
  fallback whenever the bank disagrees by more than 5% or 500 kg, which is what
  keeps TEST_4 reporting 73358 instead of the bank's own 51578 against a
  reported 49739.8. The gate cannot go until the bank path is right everywhere,
  but it is worth remembering that the three original fixtures are accurate
  partly because of it. Do not ungate it until the bank's weight is filed
  under the same MAIN RESULTS line as the original (MTOW, copying to FLLW
  only when that MTOW prints 6).
- How `biroot_`'s golden-section branch chooses which side to keep, which the
  traced solves cannot show: one has every ordinate equal to the infeasible
  marker, and the other was not observed with its state populated.
- The remaining `calcta_` entries. Its index is not the printed limitation
  code — `scapta_`'s table is — so the two questions are now separate, and only
  the meaning of the entries themselves is left.
- Where Vmcg comes from. The constraint vectors give it on four fixtures
  (107.302, 105.142, 107.210 and 105.714 kt). `cvmcpe_` computes both Vmca
  (mode 4) and Vmcg (mode 6). Increment dests stay 0. Speed dests: TEST_1
  56.2986 / 55.1907 m/s, TEST_4 55.4571 / 54.3742 m/s. Converted with
  3600/1852 that is ~0.018 kt below the slot-implied knots. There is no
  `FPVMCG` in this `.tod`. The remaining 0.018 kt (conversion vs later
  `cotsun_`) is unread.
- Which clearance rule gives TEST_1 an obstacle limit of -10.7180 where the
  other three get -16.8140. Settled: `POPT(9)` / `gshepe_(1)` adds 20 ft
  on a 15 ft screen, `POPT(10)` files INDOBS, `ind5ta_` puts 35 ft
  (10.668 m) in `obstta_+0x25c`, `incota_` files extra + that base at
  `calcta_+0xac`, and `ind1ta_$PRECHK(44)` adds 0.05 m. `MARTAB(5)` is
  15 ft. The slope term at `calcta_+0x1c0` is 0 on TEST_1.
- Which constraint actually binds. The table that turns a constraint into a
  printed code is settled, but the engine still guesses which two constraints
  to feed it rather than ranking them, because the margin vector it would rank
  is not assembled there yet.
- What the arrays at 0x15e0 and 0x1900 in the report record hold. They are the
  two with no exported getter, and `caclsa_` writes several fields into 0x1900
  right beside the limitation codes.

## What perfne_ actually does with the refinement networks

Read straight out of `oracle/ghidra/all/perfne_.c`, no tracing needed. The
tables it indexes resolve through `.symtab`, which the Linux build still
carries in full: 45059 local symbols against 4661 dynamic ones. Its four
`.debug_*` sections are a 190-byte stub and carry nothing, so the local symbol
table is the whole asset. Fortran 1-based indexing shows up in Ghidra as a base
four bytes below the symbol, which is why `&DAT_00db8a5c + i*4` is
`neuron_$NBACTI(i)`:

| Ghidra base | symbol | meaning |
| --- | --- | --- |
| `&DAT_00db8a5c` | `neuron_$NBACTI - 4` | how many refinements a group runs |
| `&DAT_00eaedc0` | inside `neuron_$MAXMAI` | the refinement network ids, `+ group*0x40` |
| `&DAT_00e0505c` | `neuron_$ASSPER - 4` | quantity code to group index |
| `&DAT_00dc5b3c` | `neuron_$NBVMAI - 4` | input count of a group |
| `&DAT_00dc6b3c` | `neuron_$TYPOUT - 4` | output type |
| `&DAT_00dc6c5c` | `neuron_$TRAFUN - 4` | transfer function |
| `&DAT_00dc6d78` | `neuron_$PENMOD - 4` | penalty mode |

The shape of the refinement step, at `perfne_.c:198-303`:

    iVar2 = NBACTI(group);
    *param_7 = neuron__PERBAP;              // seed with the block network
    if (0 < iVar2) { do {
        ...
        exe1ne_(...);                       // run refinement local_9fc
        *param_7 = (fVar5 - neuron__PERBAP) + *param_7;   // add its delta
    } while (local_9fc <= iVar2); }

So the answer is the block network plus the sum of each refinement's difference
against it, every refinement in the list contributes, and **no runway test
guards the loop**. With one refinement the sum collapses to a replacement,
which is why our single-refinement code was indistinguishable until now.

What we had wrong is the refinement's input vector. Lines 222-268 walk the
parent's variable-code list, so the refinement takes the same arity and order
as its parent, but it writes only five codes:

    if      (code == 7)  slot = *param_2;   // weight
    else if (code == 8)  slot = *param_3;   // V1/VR
    else if (code == 9)  slot = *param_4;   // V2/Vs
    else if (code == 11) slot = *param_5;   // obstacle
    else if (code == 12) slot = *param_5;   // obstacle

Every other slot is left alone. The base value goes in one slot past the
parent's inputs (`(nin*2+2)*2` bytes = element `nin+1`), normalised through
`SUPMES`.

**Correction, same session.** The paragraph that stood here said those
untouched slots hold constants `loadne_` read out of the `.pre` file, and that
porting this needed the parser to capture them. That was two different arrays
conflated, and it is wrong in the way that matters: it aimed the next task at
the parser, where there is nothing to find.

The two arrays are distinct. `loadne_.c:2180` fills
`0xdb9980 + group*0x2d0 + axis*0x30`, which is `neuron_$NUVINF+0xe00`, and it
holds the **level values of each key**, read as the third member of the
`key, level-count, levels` triple the group header lists. The buffer `perfne_`
hands to `exe1ne_` is `neuron_$NETINI+0x519a0`, which resolves to `0xf018a0` and
is the literal in the `exe1ne_` call at `perfne_.c:278`. `0xdb9980` is not
`0xf018a0`.

What seeds the untouched slots is `dynine_.c:565-602`, at initialisation:

    fVar1 = INPREA[ NBVMAI(variable) ];        // the case value for that code
    ...
    NETINI[group*0x2d0 + refinement*0x30 + 0x519cc] =
        (fVar1 - SUPMES[refinementNetId*0x30 + 0x6c]) * (NOINMA - NOINMI)
        / (MINMAI[...] - SUPMES[...]) + NOINMI;

So every slot of every refinement's input buffer is seeded with that variable's
value out of `neuron_$INPREA`, normalised through **the refinement network's own
ranges** rather than its parent's, and `perfne_` then overwrites only codes 7,
8, 9, 11 and 12 per query during the march.

`INPREA` is case data, not file data. It spans Ghidra `0x00e054e0..0x00e055a4`,
49 floats, addressed as `&DAT_00e054dc + code*4` under the usual Fortran bias.
Nothing in `loadne_` writes anywhere in that span — the only routine that does
is `dynine_`. So there is no stored-constant record in the `.pre` file, and the
parser has nothing to capture for this.

That means handing refinements the live query, as `evaluateGroup` does, is much
closer to the original than the withdrawn paragraph claimed. Two real
divergences survive, and they are where the next work belongs:

- `dynine_` does not put raw case values into `INPREA` everywhere. It
  substitutes: `2.0` when `local_90 == 2 && local_38 == 1`, and special cases
  for perf indices `0x3a`, `0x3b`, `0xc`, `0xe` and `0x3d`
  (`dynine_.c:246-280`, `526-567`). Which codes get substituted and with what
  is unread.
- The count `perfne_` loops over is `NBACTI(group)` at the **start** of the
  `neuron_$NBACTI` symbol, whereas `loadne_` fills the per-axis counts at
  `NBACTI+0xe0` and sums them into `neuron_$NCOINF`. Those are different
  sub-arrays, so the catalogue length of 21 for group 17 is not necessarily what
  the loop runs, which fits the dry TEST_1 breakage below.

Evidence that the count is not the whole story: dropping the runway test and
summing all 21 catalogued refinements of group 17 breaks the dry TEST_1 check
against the traced `2961.191`, which the bare block network matches to better
than a tenth of a percent. In the original the dry deltas must come to nothing;
with live weather in the inputs, ours do not. The code is back to the one
refinement traced runs support, with the runway test flagged in place as the
stand-in it is.

`loadne_` reads the key section per group in this order, which is exactly the
shape the parser already recovers: one int for the key count, then per axis the
key id, the level count `NBACTI(axis, group)` at `NBACTI+0xe0`, and a record of
that many level values into `NUVINF+0xe00`. Summed over axes it files the total
in `neuron_$NCOINF`. For group 17 that sum is 21, matching
`networksPerBlock() - 1`.

Open, in the order it should be taken: what `dynine_` substitutes into `INPREA`
per variable code, and what `NBACTI(group)` holds as distinct from the per-axis
counts. Neither is a parser question.
