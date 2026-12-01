#!/usr/bin/env python3
#-------------------------------------------------------------------------------------------------
# File:        modcmp.py
#
# Description: Compare two 68k modules and name the first difference: unlike cmp it reports the
#              header field the difference lies in. Usage: modcmp.py <reference> <own>
# Owner:       afoe / cla
# Version:     0.20
#
# This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
#
# Edition History
#---------+-----+--------------------------------------------------------------------------+------
# Date    | Ver.| Description                                                              | By
#---------+-----+--------------------------------------------------------------------------+------
# 26-09-04| 0.10| Initial version                                                          | afoe
# 26-12-01| 0.20| Configurable through tools/target_env.sh, English                        | cla
#---------+-----+--------------------------------------------------------------------------+------
import sys

# Header fields of a 68k module: offset, size, name
FIELDS = [
    (0x00, 2, "sync"), (0x02, 2, "sysrev"), (0x04, 4, "size"),
    (0x08, 4, "owner"), (0x0C, 4, "name"), (0x10, 2, "access"),
    (0x12, 2, "tylan"), (0x14, 2, "attrev"), (0x16, 2, "edition"),
    (0x18, 4, "usage"), (0x1C, 4, "symbol"), (0x20, 2, "ident"),
    (0x22, 6, "reserved"), (0x28, 4, "hdext"), (0x2C, 2, "hdextsize"),
    (0x2E, 2, "parity"), (0x30, 4, "exec"), (0x34, 4, "except"),
    (0x38, 4, "data"), (0x3C, 4, "stack"), (0x40, 4, "idata"),
    (0x44, 4, "irefs"),
]


def field(off):
    """Name of the header field that contains an offset, or None."""
    for at, n, name in FIELDS:
        if at <= off < at + n:
            return name
    return None


def value(d, at, n):
    """Big-endian value of n bytes."""
    v = 0
    for i in range(n):
        v = (v << 8) | d[at + i]
    return v


def main():
    """Print differing header fields and the first differing byte."""
    a = open(sys.argv[1], "rb").read()
    b = open(sys.argv[2], "rb").read()
    print("reference %d bytes, ql68k %d bytes" % (len(a), len(b)))

    for at, n, name in FIELDS:
        if at + n <= min(len(a), len(b)) and a[at:at + n] != b[at:at + n]:
            print("  %-10s @%04x: ref=%0*x  own=%0*x"
                  % (name, at, n * 2, value(a, at, n), n * 2, value(b, at, n)))

    for i in range(min(len(a), len(b))):
        if a[i] != b[i]:
            f = field(i)
            where = " (%s)" % f if f else ""
            print("  first difference at %#06x%s: ref=%02x own=%02x"
                  % (i, where, a[i], b[i]))
            lo = max(0, i - 8)
            print("    ref: %s" % a[lo:i + 12].hex(" "))
            print("    own: %s" % b[lo:i + 12].hex(" "))
            break
    else:
        if len(a) != len(b):
            print("  same beginning, different length")


main()
