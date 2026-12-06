#!/usr/bin/env python3
#--------------------------------------------------------------------------------------------------
# File:         gen_q9makefile_block.py
# Description:  Write the library block of q9makefile (stamps, the cat lines of qclib.l and one
#               rule per member) from the member order of the Makefile (ROFS), so that make and
#               qmake build the same library. Member kinds: src/<name>.a (assembler),
#               src/<name>.c as <name>_c.r and ../common/<name>.c as common_<name>.r (both with
#               the register convention, the only mode of qir68k).
# Owner:        afoe / cla
# Version:      0.13
#
# This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
#
# Edition History
#---------+-----+--------------------------------------------------------------------------+------
# Date    | Ver.| Description                                                              | By
#---------+-----+--------------------------------------------------------------------------+------
# 26-12-02| 0.10| Initial version (replaces the earlier one-off script)                    | cla
# 26-12-06| 0.11| ../common members with -regabi, no adapter members any more             | ada
# 26-12-06| 0.12| src/*.c members with -regabi as well (frame functions removed)           | ada
# 26-12-06| 0.13| No -regabi any more: the register convention is the only mode of qir68k | cla
#---------+-----+--------------------------------------------------------------------------+------
# Usage:
#   gen_q9makefile_block.py            rewrite the block in q9makefile
#   gen_q9makefile_block.py --check    exit 1 if the block is not up to date
#--------------------------------------------------------------------------------------------------
import glob
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
LIB = os.path.dirname(HERE)
CHUNK = 14
B = "$(BUILD_DIR)"


#--------------------------------------------------------------------------------------------------
# Function:     members
# Description:  Library members in Makefile order.
# Parameter:    none
# Return:       list of member file names (for example extra_abs.r)
#--------------------------------------------------------------------------------------------------
def members():
    text = open(os.path.join(LIB, "Makefile")).read()
    m = re.search(r"^ROFS = (.*?)\n\n", text, re.S | re.M)
    body = m.group(1).replace("\\\n", " ")
    out = []
    for tok in body.split():
        if tok.startswith("$(wildcard"):
            asm = sorted(glob.glob(os.path.join(LIB, "src", "extra_*.a")))
            out += [os.path.basename(a)[:-2] + ".r" for a in asm]
        elif tok.startswith("build/"):
            out.append(tok[len("build/"):])
    return out


#--------------------------------------------------------------------------------------------------
# Function:     c_rule
# Description:  Rule for a member compiled from C.
# Parameter:    name    member name; source  C source path; stem  name of the intermediate files;
#               extra   further backend options; defs  further qcpp options
# Return:       rule text
#--------------------------------------------------------------------------------------------------
def c_rule(name, source, stem, extra="", defs=""):
    return (f'{B}/{name}: {source} q9makefile $(QCPP) $(QCIR) $(QCCB) $(QR68)\n'
            f'\tmkdir -p "{B}" && "$(QCPP)" -I"$(QCPP_INCLUDE)"{defs} "{source}" "{B}/{stem}.i"\n'
            f'\t"$(QCIR)" "@{B}/{stem}.i" > "{B}/{stem}.ir" 2> "{B}/{stem}.err"\n'
            f'\ttail -1 "{B}/{stem}.ir" | grep -q \'^OK$\' || {{ head -5 "{B}/{stem}.err"; exit 1; }}\n'
            f'\t"$(QCCB)" "{B}/{stem}.ir" "{B}/{stem}.s68" -native -remotedata -part{extra}\n'
            f'\t"$(QR68)" "{B}/{stem}.s68" -o="{B}/{name}"\n')


#--------------------------------------------------------------------------------------------------
# Function:     rule
# Description:  Rule for one member.
# Parameter:    name    member name
# Return:       rule text
#--------------------------------------------------------------------------------------------------
def rule(name):
    if name.startswith("common_"):
        stem = name[:-2]
        return c_rule(name, f"../common/{name[len('common_'):-2]}.c", stem, "", " -DQCLIB_ASM_ATOI_ABS")
    if name.endswith("_c.r"):
        stem = name[:-4]
        return c_rule(name, f"src/{stem}.c", stem)
    stem = name[:-2]
    return (f'{B}/{name}: src/{stem}.a q9makefile $(QR68)\n'
            f'\tmkdir -p "{B}" && "$(QR68)" "src/{stem}.a" -o="{B}/{name}"\n')


#--------------------------------------------------------------------------------------------------
# Function:     block
# Description:  The whole library block.
# Parameter:    names   members in order
# Return:       block text
#--------------------------------------------------------------------------------------------------
def block(names):
    chunks = [names[i:i + CHUNK] for i in range(0, len(names), CHUNK)]
    letters = "abcdefghijklmnopqrstuvwxyz"
    lines = []
    for i, c in enumerate(chunks):
        st = f"{B}/rof-{letters[i]}.stamp"
        lines.append(f"{st}: " + " ".join(f"{B}/{n}" for n in c) + "\n")
        lines.append(f'\tmkdir -p "{B}" && touch "{st}"\n')
    stamps = " ".join(f"{B}/rof-{letters[i]}.stamp" for i in range(len(chunks)))
    lines.append(f"{B}/qclib.l: {stamps} q9makefile\n")
    lines.append(f'\tmkdir -p "{B}" && rm -f "{B}/qclib.l"\n')
    for i, c in enumerate(chunks):
        redir = ">" if i == 0 else ">>"
        lines.append("\tcat " + " ".join(f'"{B}/{n}"' for n in c) + f' {redir} "{B}/qclib.l"\n')
    lines.append(f'\ttest -s "{B}/qclib.l"\n')
    for n in names:
        lines.append(rule(n))
    return "".join(lines)


#--------------------------------------------------------------------------------------------------
# Function:     main
# Description:  Rewrite or check the block between the first stamp rule and the q9_start rule.
# Parameter:    command line
# Return:       exit code
#--------------------------------------------------------------------------------------------------
def main():
    path = os.path.join(LIB, "q9makefile")
    text = open(path).read()
    start = text.index(f"{B}/rof-a.stamp:")
    end = text.index(f"{B}/q9_start.r:")
    new = block(members())
    if "--check" in sys.argv[1:]:
        if text[start:end] != new:
            print("gen_q9makefile_block: the library block of q9makefile is not up to date")
            return 1
        print("ok    q9makefile library block up to date")
        return 0
    open(path, "w").write(text[:start] + new + text[end:])
    print("written: q9makefile library block")
    return 0


if __name__ == "__main__":
    sys.exit(main())
