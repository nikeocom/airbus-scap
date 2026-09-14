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

## TEST_4 accuracy across iterations

`EXE test/TEST_4` is the fixture the fitted fallback does not already match, so it is the one the headline can still move on. History only records the three watched weights; the field table below is the current engine against `EXE test/TEST_4.OUT`.

| when | commit | MTOW | FLLW | OBS (V1MAX) | note |
| --- | --- | ---: | ---: | ---: | --- |
| 2026-08-31 | `a712832` | 16.02% | 47.48% | 7.45% | first baseline; DLL text fixtures only |
| 2026-08-31 | `9f3bce9` | 13.81% | 32.20% | 7.45% | XML fixtures added; 195-field scoring |
| 2026-08-31 → 2026-09-11 | `c68a509` … `fc4d3a6` | 13.81% | 32.20% | 7.45% | RE ports and all-engine distances; none of them change the three reported TEST_4 weights |

Current TEST_4 headline (20 numeric fields, 4 limitation codes): median **4.15%**, 4 exact, 4 within 1%, codes **0/4**, worst **32.20%** (FLLW).

| field | ours | reference | miss |
| --- | ---: | ---: | ---: |
| MAXIMUM TAKE-OFF WEIGHT | 57710 | 49740 | 13.81% |
| FIELD LENGTH LIMITED WEIGHT | 73358 | 49740 | 32.20% |
| WEIGHT LIMITED OBS (V1MAX) | 57710 | 62357 | 7.45% |
| WEIGHT LIMITED OBS (V1MIN) | 57710 | 62357 | 7.45% |
| WEIGHT LIMITED BY FSG | 76877 | 75768 | 1.44% |
| WEIGHT LIMITED BY SSG | 75873 | 73598 | 3.00% |
| WEIGHT LIMITED BY TIRE SPEED | 90000 | 83494 | 7.23% |
| FINAL TAKE-OFF LIMITED WEIGHT | 90000 | 79614 | 11.54% |
| V2/VS RATIO | 1.143 | 1.207 | 5.31% |
| V2 (IAS) | 123.05 | 119.94 | 2.53% |
| VR (IAS) | 116.55 | 113.44 | 2.67% |
| MINIMUM V1/VR | 0.9845 | 0.9689 | 1.58% |
| MAXIMUM V1/VR | 0.9845 | 0.9689 | 1.58% |
| MINIMUM V1 (IAS) | 118.80 | 110.03 | 7.38% |
| MAXIMUM V1 (IAS) | 118.80 | 110.03 | 7.38% |
| THE SPEED LIMITED BY VMU | 125.40 | 112.78 | 10.06% |
| FIRST LIMITATION CODE (V1MIN / V1MAX) | 19 | 6 | wrong |
| SECOND LIMITATION CODE (V1MIN / V1MAX) | 6 | 9 | wrong |
| BRAKE ENERGY WEIGHT (V1MIN / V1MAX / V1BAL) | 90000 | 90000 | exact |
| WEIGHT LIMITED OBS (V1BAL) | n/a | n/a | exact |
