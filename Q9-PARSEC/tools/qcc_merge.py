#!/usr/bin/env python3
#-------------------------------------------------------------------------------------------------
# File:        qcc_merge.py
#
# Description: Multi-file "linker" for QCCVM. QCCVM has no object-file or linker model; this tool
#              merges several IR files (each a separately compiled QCC source) into ONE program
#              and explicitly checks what a real linker would enforce as well. Without these
#              checks the plain Python dicts in qccvm.run() would silently overwrite name
#              collisions and mask multi-file bugs instead of exposing them.
#              Usage: python3 tools/qcc_merge.py file1.ir file2.ir [...] > merged.ir
#                     python3 tools/qccvm.py merged.ir
# Owner:       afoe / cla
# Version:     0.30
#
# This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
#
# Edition History
#---------+-----+--------------------------------------------------------------------------+------
# Date    | Ver.| Description                                                              | By
#---------+-----+--------------------------------------------------------------------------+------
# 26-07-25| 0.10| Initial version: duplicate symbols, main, static visibility, signatures  | afoe
# 26-11-29| 0.20| Header layout as in all files, comments and messages in English          | cla
# 26-12-01| 0.30| An extern variable declaration also matches an array definition          | ada
#---------+-----+--------------------------------------------------------------------------+------
import sys

from qccvm import parse_ir


#-------------------------------------------------------------------------------------------------
# Function:    load
# Description: Read and parse all IR files.
# Parameter:   paths                                 list of file names
# Return:      list                                  (path, parsed program) pairs
#-------------------------------------------------------------------------------------------------
def load(paths):
    files = []
    for path in paths:
        with open(path) as f:
            files.append((path, parse_ir(f.read())))
    return files


#-------------------------------------------------------------------------------------------------
# Function:    defs_and_decls
# Description: Collect definitions and declarations: defs[name] = (kind, static, path, extra),
#              decls = list of (kind, name, path, extra) with kind 'FUNC'/'GLOBAL', and the
#              files that define main. A duplicate definition simulates a linker's "duplicate
#              symbol".
# Parameter:   files                                 result of load()
# Return:      tuple                                 (defs, decls, mains), (None, None, None) on error
#-------------------------------------------------------------------------------------------------
def defs_and_decls(files):
    defs = {}
    decls = []
    mains = []
    for path, prog in files:
        for op, args in prog:
            if op == "FUNC":
                name = args[0]
                nargs = int(args[1])
                static = int(args[2]) if len(args) >= 3 else 0
                if name in defs:
                    okind, ostatic, opath = defs[name][0], defs[name][1], defs[name][2]
                    sys.stderr.write(
                        "qcc_merge: duplicate definition of '%s' (%s AND %s) -- "
                        "simulates 'duplicate symbol' of a real linker\n"
                        % (name, opath, path))
                    return None, None, None
                defs[name] = ("FUNC", static, path, nargs)
                if name == "main":
                    mains.append(path)
            elif op == "GLOBAL" or op == "GARRAY":
                name = args[0]
                static = 0
                if op == "GLOBAL" and len(args) >= 4:
                    static = int(args[3])
                elif op == "GARRAY" and len(args) >= 4:
                    static = int(args[3])
                if name in defs:
                    opath = defs[name][2]
                    sys.stderr.write(
                        "qcc_merge: duplicate definition of '%s' (%s AND %s) -- "
                        "simulates 'duplicate symbol' of a real linker\n"
                        % (name, opath, path))
                    return None, None, None
                defs[name] = (op, static, path, None)
            elif op == "FUNCDECL":
                decls.append(("FUNC", args[0], path, int(args[1])))
            elif op == "GLOBALDECL":
                decls.append(("GLOBAL", args[0], path, args[1]))
    return defs, decls, mains


#-------------------------------------------------------------------------------------------------
# Function:    check
# Description: Check exactly one main, that every declaration has a visible definition of the
#              same kind, and -- as a bonus a real linker cannot provide, because it knows only
#              names -- that declared and defined parameter counts agree.
# Parameter:   defs, decls, mains                    result of defs_and_decls()
# Return:      bool                                  True if all checks pass
#-------------------------------------------------------------------------------------------------
def check(defs, decls, mains):
    ok = True
    if len(mains) == 0:
        sys.stderr.write("qcc_merge: no file defines 'main'\n")
        ok = False
    elif len(mains) > 1:
        sys.stderr.write("qcc_merge: 'main' defined in several files: %s\n" % ", ".join(mains))
        ok = False
    for kind, name, path, extra in decls:
        if name not in defs:
            sys.stderr.write(
                "qcc_merge: '%s' (declared in %s) is defined in NO file\n"
                % (name, path))
            ok = False
            continue
        dkind, dstatic, dpath, dextra = defs[name]
        # GLOBALDECL does not say whether the variable is an array
        # ("extern int t[];" and "extern int x;" give the same line), so a
        # variable declaration matches both GLOBAL and GARRAY -- as with a
        # real linker, which only knows the symbol.
        if kind == "GLOBAL" and dkind == "GARRAY":
            dkind = "GLOBAL"
        if dkind != kind:
            sys.stderr.write(
                "qcc_merge: '%s' is declared in %s as %s but defined in %s as %s\n"
                % (name, path, kind, dpath, dkind))
            ok = False
            continue
        if dstatic:
            sys.stderr.write(
                "qcc_merge: '%s' is defined static in %s -- not visible to %s\n"
                % (name, dpath, path))
            ok = False
            continue
        # Bonus signature check (catches the classic "outdated hand-written
        # prototype" bug).
        if kind == "FUNC" and dextra is not None and dextra != extra:
            sys.stderr.write(
                "qcc_merge: '%s' declares %d parameters in %s but defines %d in %s\n"
                % (name, extra, path, dextra, dpath))
            ok = False
    return ok


#-------------------------------------------------------------------------------------------------
# Function:    main
# Description: Merge the IR files given on the command line and write the result to stdout.
# Parameter:   none (sys.argv)
# Return:      int                                   0 on success, 1 on a link error, 2 on usage error
#-------------------------------------------------------------------------------------------------
def main():
    paths = sys.argv[1:]
    if not paths:
        sys.stderr.write("usage: qcc_merge.py file1.ir file2.ir [...]\n")
        return 2
    files = load(paths)
    defs, decls, mains = defs_and_decls(files)
    if defs is None:
        return 1
    if not check(defs, decls, mains):
        return 1
    for path, prog in files:
        for op, args in prog:
            if op in ("FUNCDECL", "GLOBALDECL"):
                continue  # already checked against the definition, redundant in the merged IR
            print(" ".join([op] + list(args)))
    return 0


if __name__ == "__main__":
    sys.exit(main())
