#!/usr/bin/env python3
#-------------------------------------------------------------------------------------------------
# File:        insncmp.py
#
# Description: Compare the code sections of two ROF files source line by source line. The
#              anchor is the listing of the reference assembler (option -l), which gives the
#              code offset of every source line; the report names the wrongly encoded line
#              instead of only an offset. Usage: insncmp.py <listing> <ref.r> <own.r> [source.a]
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
import re
import struct
import sys

LST = re.compile(r"^(\d{5}) ([0-9a-fA-F]{4})[ =]")


def code_of(path):
    """Return the code section of a ROF file."""
    d = open(path, "rb").read()
    if d[0:4] != b"\xde\xad\xfa\xce":
        raise SystemExit("%s: not a ROF file" % path)
    (idat, cods) = struct.unpack(">ii", d[24:32])
    p = 56
    p = d.index(b"\0", p) + 1
    (ng,) = struct.unpack(">I", d[p:p + 4])
    p += 4
    for _ in range(ng):
        p = d.index(b"\0", p) + 1 + 6
    return d[p:p + cods]


def main():
    """Compare both code sections piece by piece along the listing offsets."""
    listing, ref, mine = sys.argv[1], sys.argv[2], sys.argv[3]
    src = open(sys.argv[4], encoding="latin-1").read().splitlines() if len(sys.argv) > 4 else []

    spots = []          # (line number, offset)
    for line in open(listing, encoding="latin-1"):
        m = LST.match(line)
        if m:
            spots.append((int(m.group(1)), int(m.group(2), 16)))

    a = code_of(ref)
    b = code_of(mine)
    if not spots:
        raise SystemExit("listing has no offsets -- was the reference assembler run with -l?")

    bad = 0
    for i, (lineno, off) in enumerate(spots):
        end = spots[i + 1][1] if i + 1 < len(spots) else len(a)
        if end < off:
            end = off
        ra = a[off:end]
        rb = b[off:end] if off <= len(b) else b""
        if ra != rb:
            bad += 1
            text = src[lineno - 1].rstrip() if lineno - 1 < len(src) else ""
            print("  line %-5d offset %-6d %s" % (lineno, off, text))
            print("      ref: %s" % ra.hex(" "))
            print("      own: %s" % rb.hex(" "))
            if bad >= 25:
                print("  ... further differences suppressed")
                break

    if len(a) != len(b):
        print("  code length: reference %d, qr68k %d" % (len(a), len(b)))
        bad += 1
    if bad == 0:
        print("  code equal line by line (%d bytes, %d lines)" % (len(a), len(spots)))
    return 1 if bad else 0


sys.exit(main())
