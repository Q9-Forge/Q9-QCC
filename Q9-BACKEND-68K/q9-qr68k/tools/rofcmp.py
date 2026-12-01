#!/usr/bin/env python3
#-------------------------------------------------------------------------------------------------
# File:        rofcmp.py
#
# Description: Compare pairs of ROF files byte for byte, without the six timestamp bytes of the
#              header (offset 12..17), and report the first difference with context.
#              Usage: rofcmp.py name:reference.r:own.r ...
# Owner:       afoe / cla
# Version:     0.20
#
# This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
#
# Edition History
#---------+-----+--------------------------------------------------------------------------+------
# Date    | Ver.| Description                                                              | By
#---------+-----+--------------------------------------------------------------------------+------
# 26-09-03| 0.10| Initial version                                                          | afoe
# 26-12-01| 0.20| Configurable through tools/target_env.sh, English                        | cla
#---------+-----+--------------------------------------------------------------------------+------
import sys

STAMP = slice(12, 18)


def load(p):
    """Read a ROF file and clear its timestamp bytes."""
    d = bytearray(open(p, "rb").read())
    d[STAMP] = b"\0" * 6
    return bytes(d)


ok = 0
bad = 0
for pair in sys.argv[1:]:
    name, ref, mine = pair.split(":")
    try:
        a = load(ref)
        b = load(mine)
    except OSError as e:
        print("  %-8s MISSING: %s" % (name, e))
        bad += 1
        continue
    if a == b:
        print("  %-8s equal (%d bytes)" % (name, len(a)))
        ok += 1
        continue
    bad += 1
    print("  %-8s DIFFERENT (reference %d bytes, qr68k %d bytes)" % (name, len(a), len(b)))
    for i in range(min(len(a), len(b))):
        if a[i] != b[i]:
            lo = max(0, i - 6)
            print("           first at offset %d: reference=%02x qr68k=%02x" % (i, a[i], b[i]))
            print("           ref : %s" % a[lo:i + 10].hex(" "))
            print("           own : %s" % b[lo:i + 10].hex(" "))
            break
    else:
        print("           only the length differs")

print()
print("  %d equal, %d different" % (ok, bad))
sys.exit(1 if bad else 0)
