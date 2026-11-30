#!/usr/bin/env python3
#-------------------------------------------------------------------------------------------------
# File:        bootstrap_survey.py
#
# Description: Bootstrap survey: lists which top-level units of a preprocessed C file the QCC
#              frontend already accepts (stage 1) and whether the whole file translates without
#              complaints (stage 2).
# Owner:       afoe / cla
# Version:     0.20
#
# This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
#
# Edition History
#---------+-----+--------------------------------------------------------------------------+------
# Date    | Ver.| Description                                                              | By
#---------+-----+--------------------------------------------------------------------------+------
# 26-08-11| 0.10| Initial version                                                          | afoe
# 26-11-29| 0.20| File and function headers, all texts in English                          | cla
#---------+-----+--------------------------------------------------------------------------+------
"""Bootstrap survey: which parts of a C file does QCC already translate?

Purpose: make the progress towards self-hosting verifiable. The tool splits
the input into top-level units (functions, declarations), pushes them
cumulatively through the QCC frontend and lists the ones that fail --
instead of stopping at the first error. This gives the COMPLETE gap list in
one run.

Usage:
    python3 tools/bootstrap_survey.py build/qcir <preprocessed-file.c>

The input must be free of preprocessor directives (qcir has no
preprocessor):
    sed 's|^[[:space:]]*#[[:space:]]*include.*||' file.c > tmp.c
    cc -E -P -x c tmp.c > preprocessed.c

Note on interpretation: what is measured is whether the FRONTEND accepts the
unit. Semantic errors (type checking) and translatability by the backend are
separate, later stages -- parsing is not translating.

Measured states (2026-08-11):
    data/qcc_p.c              742 units, 5 fail
    qcc_backend_c.cpp          43 units, 2 fail
"""
import subprocess, sys

QCC, SRC = sys.argv[1], sys.argv[2]
text = open(SRC, encoding="utf-8", errors="replace").read()

#-------------------------------------------------------------------------------------------------
# Function:    split_units
# Description: Split the source text into top-level units (functions and declarations); string
#              and character literals are skipped, a typedef with a body is split only at its
#              ';'.
# Parameter:   text                                  source text
# Return:      list                                  units as strings
#-------------------------------------------------------------------------------------------------
def split_units(text):
    units, depth, buf, instr, inchr = [], 0, [], False, False
    i = 0
    while i < len(text):
        c = text[i]; buf.append(c)
        if instr:
            if c == '\\': buf.append(text[i+1]); i += 2; continue
            if c == '"': instr = False
        elif inchr:
            if c == '\\': buf.append(text[i+1]); i += 2; continue
            if c == "'": inchr = False
        else:
            if c == '"': instr = True
            elif c == "'": inchr = True
            elif c == '{': depth += 1
            elif c == '}':
                depth -= 1
                if depth == 0:
                    # typedef struct {...} Name;  -> split only at the ';'
                    if "".join(buf).lstrip().startswith("typedef"):
                        pass
                    else:
                        units.append("".join(buf)); buf = []
            elif c == ';' and depth == 0:
                units.append("".join(buf)); buf = []
        i += 1
    if "".join(buf).strip(): units.append("".join(buf))
    return units

#-------------------------------------------------------------------------------------------------
# Function:    parses
# Description: Check whether the grammar accepts the source; only the parse result counts, not
#              semantic errors.
# Parameter:   src                                   source text
# Return:      bool                                  True if the frontend does not report FAIL
#-------------------------------------------------------------------------------------------------
def parses(src):
    """Does the GRAMMAR accept the unit?

    Deliberately ONLY the parse result (stdout "FAIL"), NOT the exit status.
    Reason: the units are checked cumulatively, so a prefix quite regularly
    still contains unresolved forward references. Semantic errors
    ("qcc: unknown function") are therefore to be expected in a prefix and
    are not a finding -- whoever counts them here gets a cascade of false
    reports from the first forward reference on. The semantic state is
    instead measured ONCE at the end on the complete file, see below.

    The final word is compared LINE BY LINE and exactly, not as a substring:
    markers can contain each other (the semantic marker was first called
    SEMFAIL and was wrongly read as a parse error by a "FAIL"-in-stdout
    search -- 346 instead of 5 reports).
    """
    with open("/tmp/qcc_bootstrap_probe.c","w") as f: f.write(src)
    try:
        r = subprocess.run([QCC,"@/tmp/qcc_bootstrap_probe.c"],capture_output=True,text=True,timeout=180)
        return "FAIL" not in r.stdout.split()
    except subprocess.TimeoutExpired:
        return False


#-------------------------------------------------------------------------------------------------
# Function:    semantics
# Description: Translate the whole file once and collect the final word and the distinct qcc
#              messages.
# Parameter:   path                                  preprocessed source file
# Return:      tuple                                 (exit status, final word, list of messages)
#-------------------------------------------------------------------------------------------------
def semantics(path):
    """Second, independent stage: does the WHOLE file translate without complaints?

    Only here are all definitions visible, only here is the exit status
    meaningful. Since 2026-08-11 the generated parser returns 1 instead of 0
    on a semantic error (before: a message on stderr, but "OK" and exit
    status 0 -- such cases silently counted as fine).
    """
    try:
        r = subprocess.run([QCC, "@" + path], capture_output=True, text=True, timeout=600)
    except subprocess.TimeoutExpired:
        return None, "<timeout>", []
    # Determine the final word exactly (markers can contain each other as
    # substrings, so compare line by line -- see parses()).
    marker = "<none>"
    for line in r.stdout.splitlines():
        if line in ("OK", "SEMERR", "FAIL"):
            marker = line
    msgs, seen = [], set()
    for line in r.stderr.splitlines():
        if line.startswith("qcc:") and line not in seen:
            seen.add(line); msgs.append(line)
    return r.returncode, marker, msgs

units = split_units(text)
accepted, failed = [], []
for idx, u in enumerate(units):
    if not u.strip():
        accepted.append(u); continue
    if parses("".join(accepted) + u):
        accepted.append(u)
    else:
        failed.append((idx, u))

print("  STAGE 1 -- grammar (cumulative, unit by unit)")
print(f"    units in total:     {len(units)}")
print(f"    accepted:           {len(units)-len(failed)}")
print(f"    FAILING:            {len(failed)}")
if failed:
    print()
    for idx, u in failed:
        head = u.strip().split("\n")[0][:88]
        print(f"      #{idx+1:<4} {head}")
with open("/tmp/qcc_bootstrap_failed.txt","w") as f:
    for idx,u in failed: f.write(f"===== unit {idx+1} =====\n{u}\n")

print()
print("  STAGE 2 -- semantics (the WHOLE file in one run)")
rc, marker, msgs = semantics(SRC)
if marker == "OK":
    print("    translated without complaints (OK, exit status 0)")
elif marker == "FAIL":
    print("    PARSE error on the whole file (FAIL) -- so the semantics cannot be")
    print("    measured yet. Close the gaps from stage 1 first.")
elif marker == "SEMERR":
    print(f"    grammar ok, but {len(msgs)} different complaint(s) (SEMERR):")
    for m in msgs[:25]:
        print(f"      {m}")
    if len(msgs) > 25:
        print(f"      ... and {len(msgs)-25} more")
else:
    print(f"    unexpected: no final word, exit status {rc}")
print()
print("  Stage 1 measures whether the grammar accepts the text; stage 2 whether it")
print("  is also meaningful. Only stage 2 = 0 means translatable.")
