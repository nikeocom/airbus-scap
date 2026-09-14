# SCAP RE command examples

## Prepare disassembly (once per library update)

```bash
LIB="SCAP_LINUX+WIN/SCAP-LINUX-SO/scap_octopus_linux.so"
objdump -d --no-show-raw-insn "$LIB" > oracle/symbols/full_disasm.txt
objdump -R "$LIB" | grep JUMP_SLOT > oracle/symbols/jump_slots.txt
objdump -t "$LIB" > oracle/symbols/all_symbols.txt
```

## Call graph

```bash
python3 scripts/callgraph.py stats --top 30
python3 scripts/callgraph.py callers biroot_
python3 scripts/callgraph.py tree takopt_ --depth 3
python3 scripts/callgraph.py path feasta_ dwcata_
```

## Trace biroot_ / FSG solve

```bash
python3 scripts/gen_tracer.py --symbols wflita_ setwai_ \
    --returns wflita_ \
    --watch-on wflita_ \
    --watch 'biroot_$Y0:f' 'biroot_$XLOW:f' 'biroot_$XUP:f' \
    --out oracle/trace_gen.c

ARGS=1 ONLY=wflita_ STACK=24 \
    ./oracle/trace_case.sh TEST_1 "DLL test/TEST_1.IN"

python3 scripts/trace.py from oracle/run/traces/TEST_1.trace wflita_
```

## Trace dwcata_ feasibility step

```bash
python3 scripts/gen_tracer.py --symbols dwcata_ setwai_ casnta_ \
    --returns dwcata_ \
    --out oracle/trace_gen.c

ARGS=4 ARRAYS="dwcata_:0:45,dwcata_:1:45" \
    ONLY=dwcata_ \
    ./oracle/trace_case.sh dwc "DLL test/TEST_1.IN"
```

## Trace molita_ limitation ranking

```bash
python3 scripts/gen_tracer.py --symbols molita_ \
    --returns molita_ \
    --watch-on molita_ \
    --watch 'molita_$ACTCON:i:10' 'molita_$CLOCON:i:10' \
    --out oracle/trace_gen.c

ARGS=4 ARRAYS="molita_:1:45,molita_:3:4" \
    ./oracle/trace_case.sh moli "DLL test/TEST_1.IN"
```

## Read constants next to a routine

```python
# Example: thresholds beside molita_ (GOT-relative displacements)
import struct
GOT = 0x6DC120
for disp in (-0x17a8, -0x17a4, -0x17a0, -0x179c):
    # read float at GOT+disp from .so file (see FINDINGS.md)
    pass
```

## Verify a ported rule offline

```python
# dwcata_ replay
margins = [...]  # from trace arg0
rates = [...]    # from trace arg1
dW, code = 1e10, 0
for i, (a, b) in enumerate(zip(margins, rates), start=1):
    if b <= 0:
        continue
    t = -a / b
    if t < dW:
        dW, code = t, i
if dW > 1e9:
    dW = 1e10
```

## Accuracy after an iteration

```bash
cmake --build build --target scap_cli
python3 scripts/accuracy.py --record "port incota_ PRECHK pad"
# history + SVG + README chart; skip on findings-only commits

python3 scripts/accuracy.py --chart   # redraw from history, no engine run
python3 scripts/accuracy.py --save    # promote this score as the diff baseline
```

## Native + WASM build

```bash
cmake --build build --target scap_tests && ./build/tests/scap_tests

source ~/Dev/emsdk/emsdk_env.sh
emcmake cmake -S . -B build-wasm
cmake --build build-wasm --target scap_app
python3 -m http.server 8080 -d web
```

## FINDINGS.md entry template

```markdown
## Short title

One-sentence claim.

Evidence: `routine+0xNNN` / trace `oracle/run/traces/CASE.trace` line …

Re-check:
\`\`\`bash
ONLY=routine_ ./oracle/trace_case.sh x "DLL test/TEST_1.IN"
\`\`\`
```
