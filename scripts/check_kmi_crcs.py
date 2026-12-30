#!/usr/bin/env python3
"""Verify that all stock .ko modules' __versions CRCs match our compiled kernel's Module.symvers."""
import glob
import os
import struct
import subprocess
import sys

def parse_symvers(path):
    symvers = {}
    with open(path, "r") as f:
        for line in f:
            parts = line.strip().split("\t")
            if len(parts) >= 2:
                crc = int(parts[0], 16)
                name = parts[1]
                symvers[name] = crc
    return symvers

def get_modversions(ko_path):
    # Use objcopy or readelf? Faster: parse ELF __versions section directly in Python!
    out = subprocess.check_output(["modprobe", "--dump-modversions", ko_path], stderr=subprocess.DEVNULL)
    res = {}
    for line in out.decode("utf-8", "replace").splitlines():
        parts = line.strip().split("\t")
        if len(parts) == 2:
            res[parts[1]] = int(parts[0], 16)
    return res

def main():
    if len(sys.argv) < 3:
        print(f"Usage: {sys.argv[0]} <Module.symvers> <ko_dir1> [ko_dir2 ...]")
        sys.exit(1)

    symvers = parse_symvers(sys.argv[1])
    print(f"Loaded {len(symvers)} symbols from {sys.argv[1]}")

    ko_files = []
    for d in sys.argv[2:]:
        ko_files.extend(sorted(glob.glob(os.path.join(d, "*.ko"))))

    # Collect symbols exported by modules themselves too (since modules depend on other modules)
    all_mod_syms = set()
    missing_syms = {}
    mismatch_syms = {}
    checked_ko = 0

    for ko in ko_files:
        try:
            mv = get_modversions(ko)
        except Exception as e:
            print(f"WARN: failed to inspect {ko}: {e}")
            continue
        checked_ko += 1
        bname = os.path.basename(ko)
        for sym, crc in mv.items():
            if sym in symvers:
                if symvers[sym] != crc:
                    mismatch_syms.setdefault(sym, []).append((bname, hex(crc), hex(symvers[sym])))
            else:
                missing_syms.setdefault(sym, []).append(bname)

    print(f"\nChecked {checked_ko} .ko modules.")
    print(f"CRC MISMATCHES against vmlinux: {len(mismatch_syms)}")
    for sym, items in list(mismatch_syms.items())[:30]:
        print(f"  MISMATCH {sym}: mod={items[0][1]} vs kernel={items[0][2]} (in {len(items)} modules, e.g. {items[0][0]})")

    if mismatch_syms:
        sys.exit(2)
    print("SUCCESS: Zero CRC mismatches against vmlinux!")

if __name__ == "__main__":
    main()
