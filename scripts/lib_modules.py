#!/usr/bin/env python3
"""Map routines and COMMON blocks to the object files they came from.

The Windows static library keeps one COFF member per original source file, so
its symbol tables recover the module structure that the stripped-of-context
disassembly cannot. Usage:

    python3 scripts/lib_modules.py                 # summary per module
    python3 scripts/lib_modules.py balota_ mokkta_ # which module owns these
"""
import struct
import sys
from pathlib import Path

LIB = Path("SCAP_LINUX+WIN/SCAP-WIN-LIB/scap_octopus.lib")
IMAGE_SYM_CLASS_EXTERNAL = 2


def members(data):
    """Yield (name, body) for each archive member, resolving long names."""
    assert data[:8] == b"!<arch>\n", "not an ar archive"
    off, longnames, out = 8, b"", []
    while off + 60 <= len(data):
        hdr = data[off:off + 60]
        raw = hdr[0:16].decode("latin1").rstrip()
        try:
            size = int(hdr[48:58].decode("latin1").strip())
        except ValueError:
            break
        body = data[off + 60:off + 60 + size]
        if raw.startswith("//"):
            longnames = body
        out.append((raw, body))
        off += 60 + size + (size & 1)
    resolved = []
    for raw, body in out:
        if raw.startswith("/") and raw[1:].isdigit():
            i = int(raw[1:])
            end = longnames.find(b"\x00", i)
            if end == -1:
                end = longnames.find(b"\n", i)
            resolved.append((longnames[i:end].decode("latin1"), body))
    return resolved


def coff_symbols(body):
    """Yield (name, section, storage_class) for a COFF object's symbol table."""
    if len(body) < 20:
        return
    _, _, _, sym_ptr, sym_count, _, _ = struct.unpack_from("<HHIIIHH", body, 0)
    if not sym_ptr or sym_ptr + sym_count * 18 > len(body):
        return
    strtab = body[sym_ptr + sym_count * 18:]
    i = 0
    while i < sym_count:
        base = sym_ptr + i * 18
        raw = body[base:base + 8]
        if raw[:4] == b"\0\0\0\0":
            off = struct.unpack_from("<I", raw, 4)[0]
            end = strtab.find(b"\0", off)
            name = strtab[off:end].decode("latin1")
        else:
            name = raw.rstrip(b"\0").decode("latin1")
        _, section, _, storage, aux = struct.unpack_from("<IhHBB", body, base + 8)
        yield name, section, storage
        i += 1 + aux


def build():
    data = LIB.read_bytes()
    owner, modules = {}, {}
    for name, body in members(data):
        if not name.endswith(".obj"):
            continue
        mod = name.rsplit("/", 1)[-1][:-4]
        defined = []
        for sym, section, storage in coff_symbols(body):
            # section > 0 means defined here rather than merely referenced
            if storage == IMAGE_SYM_CLASS_EXTERNAL and section > 0:
                clean = sym.lstrip("_")
                defined.append(clean)
                owner.setdefault(clean, mod)
        modules[mod] = sorted(set(defined))
    return owner, modules


def main():
    owner, modules = build()
    args = [a.rstrip("_") for a in sys.argv[1:]]
    if args:
        for a in args:
            hit = owner.get(a) or owner.get(a + "_")
            print(f"  {a + '_':<12} -> {hit or 'not found'}")
        return
    print(f"{len(modules)} modules, {len(owner)} defined symbols\n")
    print(f"{'module':<12} {'symbols':>8}   first few")
    for mod in sorted(modules, key=lambda m: -len(modules[m])):
        syms = modules[mod]
        if not syms:
            continue
        print(f"{mod:<12} {len(syms):>8}   {', '.join(syms[:6])}")


if __name__ == "__main__":
    main()
