#!/usr/bin/env python3
#-------------------------------------------------------------------------------------------------
# File:        rofhunks.py
#
# Description: Show all differences between the code sections of two ROF files, word by word and
#              realigned with difflib, so that an instruction of different length does not turn
#              everything after it into noise; also compares globals and references.
#              Usage: rofhunks.py <ref.r> <own.r> [max]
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
import difflib
import struct
import sys


def parse(path):
    """Split a ROF file into sizes, globals, code, data and references."""
    d = open(path, "rb").read()
    (stat, idat, cods) = struct.unpack(">iii", d[20:32])
    p = 56
    p = d.index(b"\0", p) + 1
    (ng,) = struct.unpack(">I", d[p:p + 4])
    p += 4
    globs = []
    for _ in range(ng):
        e = d.index(b"\0", p)
        name = d[p:e].decode("latin-1")
        p = e + 1
        (t,) = struct.unpack(">H", d[p:p + 2])
        p += 2
        (a,) = struct.unpack(">I", d[p:p + 4])
        p += 4
        globs.append((name, t, a))
    code = d[p:p + cods]
    p += cods
    idata = d[p:p + idat]
    p += idat
    (nx,) = struct.unpack(">I", d[p:p + 4])
    p += 4
    ext = []
    for _ in range(nx):
        e = d.index(b"\0", p)
        name = d[p:e].decode("latin-1")
        p = e + 1
        (nr,) = struct.unpack(">I", d[p:p + 4])
        p += 4
        for _ in range(nr):
            (t, o) = struct.unpack(">HI", d[p:p + 6])
            p += 6
            ext.append((name, t, o))
    (nl,) = struct.unpack(">I", d[p:p + 4])
    p += 4
    loc = []
    for _ in range(nl):
        (t, o) = struct.unpack(">HI", d[p:p + 6])
        p += 6
        loc.append((t, o))
    return dict(stat=stat, idat=idat, cods=cods, globs=globs, code=code,
                idata=idata, ext=ext, loc=loc)


def main():
    """Print the realigned code differences and the differing symbol sets."""
    a = parse(sys.argv[1])
    b = parse(sys.argv[2])
    limit = int(sys.argv[3]) if len(sys.argv) > 3 else 12

    for k in ("cods", "idat", "stat"):
        if a[k] != b[k]:
            print("%-6s reference %d, qr68k %d" % (k, a[k], b[k]))

    wa = [a["code"][i:i + 2].hex() for i in range(0, len(a["code"]), 2)]
    wb = [b["code"][i:i + 2].hex() for i in range(0, len(b["code"]), 2)]
    sm = difflib.SequenceMatcher(None, wa, wb, autojunk=False)
    n = 0
    for tag, i1, i2, j1, j2 in sm.get_opcodes():
        if tag == "equal":
            continue
        n += 1
        if n > limit:
            print("  ... further differences suppressed")
            break
        print("  %-7s ref @0x%04x: %-28s own @0x%04x: %s" %
              (tag, i1 * 2, " ".join(wa[i1:i2])[:28], j1 * 2,
               " ".join(wb[j1:j2])[:28]))
    if n == 0:
        print("  code equal (%d bytes)" % len(a["code"]))

    for name, key in (("globals", "globs"), ("external references", "ext"),
                      ("local references", "loc")):
        if len(a[key]) != len(b[key]):
            print("  %s: reference %d, qr68k %d" % (name, len(a[key]), len(b[key])))
        sa, sb = set(a[key]), set(b[key])
        if sa != sb:
            only_a = sorted(sa - sb)[:4]
            only_b = sorted(sb - sa)[:4]
            print("  %s only in reference: %s" % (name, only_a))
            print("  %s only in qr68k    : %s" % (name, only_b))


main()
