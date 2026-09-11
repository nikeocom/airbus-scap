# revers-airbus

C++ port of Airbus SCAP/OCTOPUS takeoff performance, reverse-engineered from `scap_octopus_linux.so`. Match internals, not fitted `.OUT` numbers. Verified mechanisms live in [`oracle/FINDINGS.md`](oracle/FINDINGS.md).

## Engine accuracy

<!-- accuracy-chart:start -->
![Engine accuracy across iterations](oracle/accuracy.svg)

Latest: median **3.46%**, 36 exact of 195 fields, limitation codes **17/31**. TEST_4 MTOW miss **13.8%**, FLLW **32.2%**.

| when | commit | median | exact | codes | TEST_4 MTOW | TEST_4 FLLW | note |
| --- | --- | ---: | ---: | ---: | ---: | ---: | --- |
| 2026-08-31 | `a712832` | 0.0039% | 31/79 | 12/16 | 16.0% | 47.5% | first baseline; DLL text fixtures only (79 fields) |
| 2026-08-31 | `9f3bce9` | 3.47% | 36/195 | 17/31 | 13.8% | 32.2% | XML fixtures added; 195-field scoring |
| 2026-09-08 | `c68a509` | 3.47% | 36/195 | 17/31 | 13.8% | 32.2% | RE ports since August not wired into reported weights |
| 2026-09-09 | `0692ba4` | 3.47% | 36/195 | 17/31 | 13.8% | 32.2% | wire feasta/casnta/dwcata field march and siopta_ weight filing; gate still holds the reported lines |
| 2026-09-11 | `fc4d3a6` | 3.46% | 36/195 | 17/31 | 13.8% | 32.2% | all-engine TOR/TOD from precalc groups 13 and 11 |

Redraw after an engine-facing port with `python3 scripts/accuracy.py --record "why this iteration"`.
<!-- accuracy-chart:end -->
