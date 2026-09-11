#!/usr/bin/env python3
"""Resolve addresses and DAT_ names from Ghidra output back to ELF symbols.

Ghidra loads the .so at an image base 0x10000 above the file's own virtual
addresses, and its symbol chooser prefers whichever symbol starts lowest, so a
huge Fortran runtime block like for__lub_table swallows everything inside it.
This picks the smallest containing symbol instead, which is the COMMON block
you actually want.

    python3 scripts/ghidra_addr.py DAT_03e12a3c 0x3e12a24
    python3 scripts/ghidra_addr.py --value _2il0floatpacket_235
"""
import re
import struct
import subprocess
import sys
from pathlib import Path

SO = Path("SCAP_LINUX+WIN/SCAP-LINUX-SO/scap_octopus_linux.so")
GHIDRA_IMAGE_BASE = 0x10000
# Anything this large is a runtime arena, not a COMMON block worth naming.
ARENA = 50000


def symbols():
    out = subprocess.run(["nm", "-S", str(SO)], capture_output=True, text=True).stdout
    syms = []
    for line in out.splitlines():
        parts = line.split()
        if len(parts) == 4:
            try:
                syms.append((int(parts[0], 16), int(parts[1], 16), parts[2], parts[3]))
            except ValueError:
                pass
    return syms


def named():
    out = subprocess.run(["nm", str(SO)], capture_output=True, text=True).stdout
    table = {}
    for line in out.splitlines():
        parts = line.split()
        if len(parts) == 3:
            try:
                table[parts[2]] = int(parts[0], 16)
            except ValueError:
                pass
    return table


def loads():
    data = SO.read_bytes()
    e_phoff = struct.unpack_from("<I", data, 28)[0]
    entsize, count = struct.unpack_from("<HH", data, 42)
    out = []
    for i in range(count):
        off = e_phoff + i * entsize
        kind, foff, vaddr, _, _, fsz, _, _ = struct.unpack_from("<IIIIIIII", data, off)
        if kind == 1:
            out.append((vaddr, foff, fsz))
    return data, out


def read(data, segs, vaddr, size=4):
    for base, foff, fsz in segs:
        if base <= vaddr < base + fsz:
            return data[foff + vaddr - base: foff + vaddr - base + size]
    return None


def resolve(syms, addr):
    hits = [s for s in syms if s[0] <= addr < s[0] + s[1] and s[1] < ARENA]
    if not hits:
        return None
    base, size, kind, name = min(hits, key=lambda s: s[1])
    return name if addr == base else f"{name}+0x{addr - base:x}"


def main():
    args = [a for a in sys.argv[1:] if a != "--value"]
    syms, table = symbols(), named()
    data, segs = loads()
    for arg in args:
        m = re.search(r"([0-9a-fA-F]{6,8})$", arg)
        if arg in table:
            addr = table[arg]
        elif m:
            addr = int(m.group(1), 16) - GHIDRA_IMAGE_BASE
        else:
            print(f"  {arg}: not a Ghidra address or known symbol")
            continue
        where = resolve(syms, addr) or "no small symbol"
        raw = read(data, segs, addr)
        if raw:
            fv = struct.unpack("<f", raw)[0]
            iv = struct.unpack("<i", raw)[0]
            print(f"  {arg:<24} 0x{addr:08x}  {where:<22} float {fv!r}  int {iv}")
        else:
            print(f"  {arg:<24} 0x{addr:08x}  {where:<22} (.bss, set at run time)")


if __name__ == "__main__":
    main()
