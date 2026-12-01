#!/usr/bin/env python3
#-------------------------------------------------------------------------------------------------
# File:        genjt.py
#
# Description: Generate probes that need a jump table (-a): the first psect calls N targets in the
#              second psect with so much filler code between them that the 16-bit range of bsr is
#              exceeded. Usage: genjt.py <directory> <far calls> [<filler words>]
# Owner:       afoe / cla
# Version:     0.20
#
# This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
#
# Edition History
#---------+-----+--------------------------------------------------------------------------+------
# Date    | Ver.| Description                                                              | By
#---------+-----+--------------------------------------------------------------------------+------
# 26-09-05| 0.10| Initial version                                                          | afoe
# 26-12-01| 0.20| Configurable through tools/target_env.sh, English                        | cla
#---------+-----+--------------------------------------------------------------------------+------
import sys
import os

d = sys.argv[1]
n = int(sys.argv[2])
fill = int(sys.argv[3]) if len(sys.argv) > 3 else 20000
os.makedirs(d, exist_ok=True)

with open(os.path.join(d, "ja.a"), "w") as f:
    f.write("* %d far calls, %d filler words after them\n" % (n, fill))
    f.write("         psect   ja,$0101,$8000,1,100,start\n")
    f.write("start    moveq   #1,d0\n")
    for i in range(n):
        f.write("         bsr     far%d\n" % i)
    f.write("         rts\n")
    f.write("* filler code -- moves the targets out of range\n")
    for _ in range(fill):
        f.write("         nop\n")
    f.write("         ends\n")

with open(os.path.join(d, "jb.a"), "w") as f:
    f.write("         psect   jb,0,0,0,0,0\n")
    for i in range(n):
        f.write("far%d:    moveq   #%d,d0\n" % (i, i % 100))
        f.write("         rts\n")
    f.write("         ends\n")

print("%s: ja.a (%d calls, %d filler words) + jb.a" % (d, n, fill))
