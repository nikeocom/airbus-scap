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

Replaying that formula in single precision reproduces all five trials to the
last digit printed by the trace. There is no bisection safeguard, so the upper
endpoint never moves and the bracket width does not shrink — convergence has
to be judged on the step, and it is: after trial 5 the next point lands
0.375 kg away, which is inside `PRECIX`, and the solver returns that
interpolated weight without ever evaluating it. That value, 84828.88, is what
the run reports as `FIELD LENGTH LIMITED WEIGHT` (84828.891).

This is implemented in `WeightLimitSolver` and pinned by the
`replaysBirootFieldLengthIteration` test.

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

## Still open

`Y0` is 1798 for both TEST_1 and TEST_2 even though their runways, elevations
and atmospheres differ, and it does not move when TORA, TODA, ASDA, the
obstacle distance or the slope are changed. It is not a float constant
anywhere in the library image or the aircraft data files. `ouprta_` sets it
with `setybr_` from the negated field at offset 0x74 of a structure, so the
next step is to identify that structure rather than to guess at the number.
