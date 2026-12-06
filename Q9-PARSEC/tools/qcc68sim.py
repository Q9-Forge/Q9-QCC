#!/usr/bin/env python3
#-------------------------------------------------------------------------------------------------
# File:        qcc68sim.py
#
# Description: Test simulator for the 68000 assembly produced by the QCC backend. Not part of the
#              delivered tool chain: it checks the fixed backend templates against
#              tools/qccvm.py.
# Owner:       afoe / cla
# Version:     0.30
#
# This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
#
# Edition History
#---------+-----+--------------------------------------------------------------------------+------
# Date    | Ver.| Description                                                              | By
#---------+-----+--------------------------------------------------------------------------+------
# 26-07-23| 0.10| Initial version                                                          | afoe
# 26-07-25| 0.11| -largedata tables, generic address registers                             | afoe
# 26-11-29| 0.20| Header layout as in all files, function headers, comments and messages   | cla
#         |     | in English                                                               |
# 26-12-06| 0.30| movem.l with a register list (entry and return of the register           | cla
#         |     | convention, the only mode of qir68k since PLAN_REGISTER_ABI step 8); a1  |
#---------+-----+--------------------------------------------------------------------------+------
import re
import sys

MAX_STEPS = 2_000_000
MASK = 0xFFFFFFFF


#-------------------------------------------------------------------------------------------------
# Function:    register_list
# Description: Expand a movem register list such as "d1-d7/a0-a4" into its registers in memory
#              order (data registers first, each group ascending), as movem stores them.
# Parameter:   text                                  register list
# Return:      list                                  ("d" or "a", number) pairs
#-------------------------------------------------------------------------------------------------
def register_list(text):
    regs = []
    for part in text.split("/"):
        match = re.match(r"([da])([0-7])(?:-([da])([0-7]))?$", part)
        if not match or (match.group(3) and match.group(3) != match.group(1)):
            raise SimError("unknown register list: " + text)
        first = int(match.group(2))
        last = int(match.group(4)) if match.group(4) else first
        regs += [(match.group(1), n) for n in range(first, last + 1)]
    return sorted(regs)


#-------------------------------------------------------------------------------------------------
# Class:       SimError
# Description: Error raised for any condition the simulator cannot model or that indicates broken
#              generated code.
#-------------------------------------------------------------------------------------------------
class SimError(Exception):
    pass


#-------------------------------------------------------------------------------------------------
# Function:    u32
# Description: Reduce a value to an unsigned 32-bit integer.
# Parameter:   value                                 integer
# Return:      int                                   value & 0xFFFFFFFF
#-------------------------------------------------------------------------------------------------
def u32(value):
    return value & MASK


#-------------------------------------------------------------------------------------------------
# Function:    s32
# Description: Interpret a value as a signed 32-bit integer.
# Parameter:   value                                 integer
# Return:      int                                   value in -2^31..2^31-1
#-------------------------------------------------------------------------------------------------
def s32(value):
    value &= MASK
    return value - 0x100000000 if value & 0x80000000 else value


#-------------------------------------------------------------------------------------------------
# Function:    load
# Description: Read a generated .s68 file: instructions, labels and the data series (dc.l/dc.b,
#              symbol references, label differences) of the globals.
# Parameter:   path                                  assembly file
# Return:      tuple                                 (instructions, labels, global initial values)
#-------------------------------------------------------------------------------------------------
def load(path):
    instructions, labels, global_initials = [], {}, {}
    current_global, current_offset = None, 0
    with open(path) as source:
        for raw in source:
            line = raw.split(";", 1)[0].strip()
            if not line:
                continue
            match = re.match(r"^(\w+):\s*(.*)$", line)
            if match:
                labels[match.group(1)] = len(instructions)
                line = match.group(2).strip()
                # EVERY label can start a dc.l/dc.b data series (generalized to all labels
                # on 2026-07-25, needed for "tc_functab:" of the -largedata call
                # indirection). Harmless for real function labels: the following real
                # instruction (e.g. "link a6,#0") does not match "dc.l"/"dc.b" and takes
                # the instruction path below.
                current_global, current_offset = match.group(1), 0
            if current_global and (line.startswith("dc.l") or line.startswith("dc.b")):
                # several comma-separated values per line (compact zero fill of large
                # arrays, e.g. "dc.l 0,0,0,0,0,0,0,0").
                step = 1 if line.startswith("dc.b") else 4
                for tok in line.split(None, 1)[1].split(","):
                    tok = tok.strip()
                    try:
                        value = int(tok, 0)
                    except ValueError:
                        # "labelA-labelB" (link-time offset relative to the table base, see
                        # tc_functab/tc_gadata in qcc_backend_c.cpp; the target loader does not
                        # relocate a plain "dc.l label").
                        diff = re.match(r"^(\w+)-(\w+)$", tok)
                        if diff:
                            value = ("diff", diff.group(1), diff.group(2))
                        else:
                            # symbol reference instead of a number (-largedata indirection
                            # table: "tc_ga_X: dc.l tc_g_X") -- the address of tc_g_X is known
                            # only once global_addresses is computed in run(), so only mark it.
                            value = ("symbol", tok)
                    global_initials[(current_global, current_offset)] = value
                    if current_offset == 0:
                        global_initials[current_global] = value
                    current_offset += step
                line = ""
            if line:
                instructions.append(re.sub(r"\s+", " ", line))
    return instructions, labels, global_initials


#-------------------------------------------------------------------------------------------------
# Function:    run
# Description: Execute the program from tc_start and return its printed output. Models d0-d7,
#              a0/a2/a3/a4, a6/a7 and a cell-based memory; putint/putuint/putchar are platform
#              hooks.
# Parameter:   instructions                          list from load()
#              labels                                label -> instruction index
#              global_initials                       initial values of the globals
# Return:      str                                   program output
#-------------------------------------------------------------------------------------------------
def run(instructions, labels, global_initials=None):
    if "tc_start" not in labels:
        raise SimError("label tc_start missing")
    memory = {}
    # tc_extcall_tmp: fixed scratch field of CALLEXT/CALLEXTP (see qcc_backend_c.cpp),
    # deliberately WITHOUT the "tc_g_" prefix, hence added explicitly. ALL labels (also
    # function names such as tc_main) get a fictitious address, so that "dc.l tc_main"
    # in the function table can be resolved AND "jsr (aN)" (a jump through an address
    # loaded at run time) finds a label again by reverse lookup.
    global_addresses = {name: 0x200000 + i * 0x10000 for i, name in enumerate(labels)}
    address_to_label = {addr: name for name, addr in global_addresses.items()}
    #---------------------------------------------------------------------------------------------
    # Function:    resolve
    # Description: Resolve deferred symbol references and label differences of the data series
    #              once global addresses are known.
    # Parameter:   value                                 raw data value
    # Return:      int                                   resolved value
    #---------------------------------------------------------------------------------------------
    def resolve(value):
        # symbol reference of the -largedata indirection table (see load()) -- resolvable
        # only here, because global_addresses was not known before.
        if isinstance(value, tuple) and value[0] == "symbol":
            return global_addresses[value[1]]
        # "labelA-labelB" link-time offset (see load()): the fictitious addresses are
        # arbitrary, but the DIFFERENCE is arithmetically correct, so (a4+diff) rebuilds
        # the real target address through "adda.l a4/a3,reg" as emitCall()/
        # emitLeaGlobal() do.
        if isinstance(value, tuple) and value[0] == "diff":
            return u32(global_addresses[value[1]] - global_addresses[value[2]])
        return u32(value)
    for key, value in (global_initials or {}).items():
        if isinstance(key, tuple):
            name, offset = key; memory[global_addresses[name] + offset] = resolve(value)
        elif key in global_addresses:
            memory[global_addresses[key]] = resolve(value)
    d = [0] * 8
    a6 = 0
    a7 = 0x100000
    # address registers a0/a2/a3/a4 as a generic dict: a2 for the -largedata call
    # indirection, a4 as base of the function table (see emitCall() in qcc_backend_c.cpp),
    # a3 as base of the -largedata DATA indirection table tc_gadata (see emitLeaGlobal()).
    areg = {0: None, 1: None, 2: None, 3: None, 4: None}
    output = []
    flags = {"z": False, "n": False, "v": False, "c": False, "x": False}

    #---------------------------------------------------------------------------------------------
    # Function:    push
    # Description: Push a long word onto the simulated stack.
    # Parameter:   value                                 value to push
    # Return:      None
    #---------------------------------------------------------------------------------------------
    def push(value):
        nonlocal a7
        a7 -= 4
        memory[a7] = value if value is None else u32(value)

    #---------------------------------------------------------------------------------------------
    # Function:    pop
    # Description: Pop a long word from the simulated stack.
    # Parameter:   none
    # Return:      int                                   popped value
    #---------------------------------------------------------------------------------------------
    def pop():
        nonlocal a7
        if a7 not in memory:
            raise SimError("stack underflow")
        value = memory.pop(a7)
        a7 += 4
        return value

    #---------------------------------------------------------------------------------------------
    # Function:    read_operand
    # Description: Read the value of an assembler operand (immediate, register, d(aN), label,
    #              (aN)).
    # Parameter:   text                                  operand text
    # Return:      int                                   operand value
    #---------------------------------------------------------------------------------------------
    def read_operand(text):
        text = text.strip()
        match = re.match(r"#(-?\d+)$", text)
        if match: return int(match.group(1))
        match = re.match(r"d([0-7])$", text)
        if match: return d[int(match.group(1))]
        if text == "a6": return a6
        if text == "a7": return a7
        match = re.match(r"a([0-9])$", text)
        if match and int(match.group(1)) in areg:
            reg = int(match.group(1))
            if areg[reg] is None: raise SimError("a%d points to no address" % reg)
            return areg[reg]
        if text == "(a7)":
            if a7 not in memory: raise SimError("stack underflow")
            return memory[a7]
        match = re.match(r"(-?\d+)\(a7\)$", text)
        if match:
            return memory.get(a7 + int(match.group(1)), 0)
        match = re.match(r"(-?\d+)\(a6\)$", text)
        if match:
            return memory.get(a6 + int(match.group(1)), 0)
        match = re.match(r"(\w+)\(pc\)$", text)
        if match and match.group(1) in global_addresses:
            return memory.get(global_addresses[match.group(1)], 0)
        match = re.match(r"\(a([0-9])\)$", text)
        if match and int(match.group(1)) in areg:
            reg = int(match.group(1))
            if areg[reg] is None: raise SimError("a%d points to no address" % reg)
            return memory.get(areg[reg], 0)
        match = re.match(r"(-?\d+)\(a([0-9])\)$", text)
        if match and int(match.group(2)) in areg:
            reg = int(match.group(2))
            if areg[reg] is None: raise SimError("a%d points to no address" % reg)
            return memory.get(areg[reg] + int(match.group(1)), 0)
        raise SimError("unknown operand: " + text)

    #---------------------------------------------------------------------------------------------
    # Function:    read_byte_operand
    # Description: Read a byte operand; falls back to the low byte of a full cell three bytes
    #              below (big-endian parameter slot).
    # Parameter:   text                                  operand text
    # Return:      int                                   byte value
    #---------------------------------------------------------------------------------------------
    def read_byte_operand(text):
        # move.b N(a6)/N(a7): this simulator models the stack as ONE dict entry per push
        # (full 32-bit value at the lowest address of the cell), not byte-exact. A char
        # argument read through a parameter slot with "move.b OFFSET(a6),d0" (OFFSET =
        # cell base of the caller's push + 3; big-endian: the real value byte is the LAST
        # byte of the cell pushed with "move.l #value,-(a7)") therefore never hits a
        # written dict key exactly. Fallback: if a full cell exists 3 bytes BEFORE the
        # requested address (the normal case for a parameter access), its low byte is
        # returned -- exactly what real 68k hardware would read at that address. Local
        # char variables are unaffected (STOREC/LOADC use the same direct address).
        match = re.match(r"(-?\d+)\((a[67])\)$", text)
        if match:
            base = a6 if match.group(2) == "a6" else a7
            addr = base + int(match.group(1))
            if addr in memory:
                return memory[addr] & 0xff
            if (addr - 3) in memory:
                return memory[addr - 3] & 0xff
            return 0
        return read_operand(text) & 0xff

    #---------------------------------------------------------------------------------------------
    # Function:    write_operand
    # Description: Write a value to an assembler operand.
    # Parameter:   text                                  operand text
    #              value                                 value to store
    # Return:      None
    #---------------------------------------------------------------------------------------------
    def write_operand(text, value):
        nonlocal a6, a7
        value = u32(value)
        text = text.strip()
        match = re.match(r"d([0-7])$", text)
        if match:
            d[int(match.group(1))] = value
            return
        if text == "a6": a6 = value; return
        if text == "a7": a7 = value; return
        match = re.match(r"a([0-9])$", text)
        if match and int(match.group(1)) in areg:
            areg[int(match.group(1))] = value
            return
        if text == "(a7)":
            if a7 not in memory: raise SimError("stack underflow")
            memory[a7] = value
            return
        match = re.match(r"(-?\d+)\(a7\)$", text)
        if match:
            memory[a7 + int(match.group(1))] = value
            return
        match = re.match(r"(-?\d+)\(a6\)$", text)
        if match:
            memory[a6 + int(match.group(1))] = value
            return
        match = re.match(r"(\w+)\(pc\)$", text)
        if match and match.group(1) in global_addresses:
            memory[global_addresses[match.group(1)]] = value
            return
        match = re.match(r"\(a([0-9])\)$", text)
        if match and int(match.group(1)) in areg:
            reg = int(match.group(1))
            if areg[reg] is None: raise SimError("a%d points to no address" % reg)
            memory[areg[reg]] = value
            return
        match = re.match(r"(-?\d+)\(a([0-9])\)$", text)
        if match and int(match.group(2)) in areg:
            reg = int(match.group(2))
            if areg[reg] is None: raise SimError("a%d points to no address" % reg)
            memory[areg[reg] + int(match.group(1))] = value
            return
        raise SimError("unknown destination: " + text)

    # tc_start is called as by a host/system runtime.
    push(None)
    pc = labels["tc_start"]
    steps = 0
    while True:
        steps += 1
        if steps > MAX_STEPS:
            raise SimError("step limit (endless loop?)")
        if pc < 0 or pc >= len(instructions):
            raise SimError("PC outside the program")
        ins = instructions[pc]
        pc += 1

        match = re.match(r"bsr (\w+)$", ins)
        if match:
            target = match.group(1)
            # The M4a output contains PIC stubs; the test simulator replaces them with
            # the intended runtime semantics.
            if target == "tc_putint":
                output.append(str(s32(d[0])) + "\n")
                continue
            if target == "tc_putuint":
                output.append(str(u32(d[0])) + "\n")
                continue
            if target == "tc_putchar":
                output.append(chr(d[0] & 0xff))
                continue
            if target not in labels:
                raise SimError("unknown subroutine: " + target)
            push(pc)
            pc = labels[target]
            continue
        match = re.match(r"jsr (\w+)$", ins)
        if match:
            # CALLEXT/CALLEXTP (see qcc_backend_c.cpp) call external functions with
            # "jsr <name>" (no "tc_" prefix as for internal calls). For this test
            # simulator it is the same as "bsr" (push+jump) -- the target MUST be a label
            # in the same .s68 (e.g. a test mock replacing a library function); real
            # external symbol resolution happens only when linking against the library.
            target = match.group(1)
            if target not in labels:
                raise SimError("unknown external subroutine (no local test mock): " + target)
            push(pc)
            pc = labels[target]
            continue
        match = re.match(r"jsr \(a([0-9])\)$", ins)
        if match:
            # register-indirect call (-largedata call indirection, see emitCall() in
            # qcc_backend_c.cpp): the register holds a fictitious address loaded from the
            # function table with "move.l N(a4),aN" -- mapped back to a label by reverse
            # lookup (address_to_label) and then handled like a normal "bsr" (including
            # the putint/putuint/putchar shortcut).
            reg = int(match.group(1))
            if areg.get(reg) is None:
                raise SimError("a%d points to no address (indirect jsr)" % reg)
            target = address_to_label.get(areg[reg])
            if target is None:
                raise SimError("jsr (a%d): address belongs to no known label" % reg)
            if target == "tc_putint":
                output.append(str(s32(d[0])) + "\n")
                continue
            if target == "tc_putuint":
                output.append(str(u32(d[0])) + "\n")
                continue
            if target == "tc_putchar":
                output.append(chr(d[0] & 0xff))
                continue
            if target not in labels:
                raise SimError("unknown subroutine (indirect jsr): " + target)
            push(pc)
            pc = labels[target]
            continue
        match = re.match(r"bra (\w+)$", ins)
        if match:
            pc = labels[match.group(1)]
            continue
        match = re.match(r"b(eq|ne|lt|gt|le|ge|pl|mi|cc|cs|hi|ls) (\w+)$", ins)
        if match:
            kind, target = match.groups()
            take = {"eq": flags["z"], "ne": not flags["z"],
                    "lt": flags["n"] != flags["v"], "ge": flags["n"] == flags["v"],
                    "gt": not flags["z"] and flags["n"] == flags["v"],
                    "le": flags["z"] or flags["n"] != flags["v"],
                    "pl": not flags["n"], "mi": flags["n"],
                    "cc": not flags["c"], "cs": flags["c"],
                    "hi": not flags["c"] and not flags["z"],
                    "ls": flags["c"] or flags["z"]}[kind]
            if take: pc = labels[target]
            continue
        if ins == "rts":
            ret = pop()
            if ret is None:
                return "".join(output)
            pc = ret
            continue
        match = re.match(r"link a6,#(-?\d+)$", ins)
        if match:
            push(a6)
            a6 = a7
            a7 += int(match.group(1))
            continue
        if ins == "unlk a6":
            a7 = a6
            a6 = pop()
            continue
        # movem.l: the register entry saves d1-d7/a0-a4 below the frame and the return restores
        # them frame-relative (emitRegAbiEntry()/emitRegAbiReturn() in qcc_backend_c.cpp). The
        # lowest register lies at the lowest address; an unset address register is kept as None.
        match = re.match(r"movem\.l ([da0-7/-]+),-\(a7\)$", ins)
        if match:
            regs = register_list(match.group(1))
            a7 -= 4 * len(regs)
            for i, (kind, n) in enumerate(regs):
                if kind == "d":
                    memory[a7 + 4 * i] = d[n]
                elif n in (6, 7):
                    memory[a7 + 4 * i] = a6 if n == 6 else a7
                else:
                    memory[a7 + 4 * i] = areg.get(n)
            continue
        match = re.match(r"movem\.l (-?\d+)\(a6\),([da0-7/-]+)$", ins)
        if match:
            base = a6 + int(match.group(1))
            for i, (kind, n) in enumerate(register_list(match.group(2))):
                value = memory.get(base + 4 * i, 0)
                if kind == "d":
                    d[n] = u32(value or 0)
                elif n in (6, 7):
                    raise SimError("movem.l restores a6/a7: " + ins)
                else:
                    areg[n] = value
            continue
        match = re.match(r"move\.l #(-?\d+),-\(a7\)$", ins)
        if match:
            push(int(match.group(1)))
            continue
        match = re.match(r"move\.l (.+),-\(a7\)$", ins)
        if match:
            push(read_operand(match.group(1)))
            continue
        match = re.match(r"move\.b (.+),(d[0-7])$", ins)
        if match:
            write_operand(match.group(2), read_byte_operand(match.group(1)))
            continue
        match = re.match(r"move\.l \(a7\)\+,(.+)$", ins)
        if match:
            write_operand(match.group(1), pop())
            continue
        match = re.match(r"move\.b (d[0-7]),(.+)$", ins)
        if match:
            write_operand(match.group(2), read_operand(match.group(1)) & 0xff)
            continue
        # move.b MEMORY,MEMORY (2026-08-11): the backend generates this exactly once, in
        # the prologue of a function with a char parameter -- it copies the real value
        # byte from cell base+3 to the cell base, so that ALL access paths (LOADC, STOREC
        # and ADDRL+LOADIND) use the same address. In the cell model of this simulator
        # the write sets the whole cell to the byte value, which is correct here: the
        # caller stored the char as a full long word with "move.l #value,-(a7)".
        match = re.match(r"move\.b (-?\d+\((?:a[67])\)),(-?\d+\((?:a[67])\))$", ins)
        if match:
            write_operand(match.group(2), read_byte_operand(match.group(1)))
            continue
        match = re.match(r"move\.l (.+),(d[0-7])$", ins)
        if match:
            write_operand(match.group(2), read_operand(match.group(1)))
            continue
        # -peephole replaces a push/pop pair by a direct memory transfer and produces
        # forms such as "move.l #0,-8(a6)" or "move.l -4(a6),-8(a6)"; read_operand/
        # write_operand support d(aN), only the instruction pattern was missing.
        match = re.match(r"move\.l (.+),(-?\d+\(a[0-9]\))$", ins)
        if match:
            write_operand(match.group(2), read_operand(match.group(1)))
            continue
        match = re.match(r"movea?\.l (.+),a([0-9])$", ins)
        if match and int(match.group(2)) in areg:
            areg[int(match.group(2))] = read_operand(match.group(1))
            continue
        match = re.match(r"move\.l (d[0-7]),\(a0\)$", ins)
        if match:
            write_operand("(a0)", read_operand(match.group(1)))
            continue
        match = re.match(r"move\.l (d[0-7]),\(a7\)$", ins)
        if match:
            write_operand("(a7)", read_operand(match.group(1)))
            continue
        match = re.match(r"add\.l \(a7\)\+,(d[0-7])$", ins)
        if match:
            write_operand(match.group(1), read_operand(match.group(1)) + pop())
            continue
        match = re.match(r"add\.l (d[0-7]),(d[0-7])$", ins)
        if match:
            src, dst = match.groups()
            write_operand(dst, read_operand(dst) + read_operand(src))
            continue
        match = re.match(r"adda?\.l (d[0-7]),a0$", ins)
        if match:
            delta = s32(read_operand(match.group(1)))
            areg[0] += delta
            continue
        # -largedata table base: tc_functab/tc_gadata contain link-time OFFSETS instead of
        # absolute addresses -- the real target address is formed by "adda.l
        # aBase,aDst" (address register as source AND destination).
        match = re.match(r"adda?\.l a([0-9]),a([0-9])$", ins)
        if match:
            src, dst = int(match.group(1)), int(match.group(2))
            if areg.get(src) is None: raise SimError("a%d points to no address" % src)
            if dst not in areg: areg[dst] = 0
            areg[dst] = u32((areg[dst] or 0) + areg[src])
            continue
        match = re.match(r"lsl\.l #(\d+),(d[0-7])$", ins)
        if match:
            count, dst = match.groups()
            count = int(count)
            old = read_operand(dst)
            carry = bool(old & (1 << (32 - count)))
            flags["c"] = flags["x"] = carry
            write_operand(dst, u32(old << count))
            continue
        match = re.match(r"asr\.l #(\d+),(d[0-7])$", ins)
        if match:
            count, dst = int(match.group(1)), match.group(2)
            write_operand(dst, s32(read_operand(dst)) >> count)
            continue
        match = re.match(r"sub\.l (d[0-7]),(d[0-7])$", ins)
        if match:
            write_operand(match.group(2), read_operand(match.group(2)) - read_operand(match.group(1)))
            continue
        if ins == "neg.l (a7)":
            if a7 not in memory: raise SimError("stack underflow at NEG")
            memory[a7] = u32(-s32(memory[a7]))
            continue
        if ins == "not.l (a7)":
            if a7 not in memory: raise SimError("stack underflow at NOTBIT")
            memory[a7] = u32(~memory[a7])
            continue
        match = re.match(r"neg\.l (d[0-7])$", ins)
        if match:
            write_operand(match.group(1), -s32(read_operand(match.group(1))))
            continue
        match = re.match(r"cmp\.l (d[0-7]),(d[0-7])$", ins)
        if match:
            src, dst = match.groups()
            result = s32(read_operand(dst)) - s32(read_operand(src))
            flags["z"] = result == 0
            flags["n"] = result < 0
            flags["v"] = False
            flags["c"] = read_operand(dst) < read_operand(src)
            continue
        match = re.match(r"tst\.l (d[0-7])$", ins)
        if match:
            value = s32(read_operand(match.group(1)))
            flags["z"], flags["n"], flags["v"] = value == 0, value < 0, False
            continue
        match = re.match(r"seq (d[0-7])$", ins)
        if match:
            write_operand(match.group(1), 0xff if flags["z"] else 0)
            continue
        match = re.match(r"moveq #(-?\d+),(d[0-7])$", ins)
        if match:
            write_operand(match.group(2), int(match.group(1)))
            continue
        match = re.match(r"andi\.l #(\d+),(d[0-7])$", ins)
        if match:
            write_operand(match.group(2), read_operand(match.group(2)) & int(match.group(1)))
            continue
        match = re.match(r"eori\.l #1,(d[0-7])$", ins)
        if match:
            write_operand(match.group(1), read_operand(match.group(1)) ^ 1)
            continue
        match = re.match(r"addq\.l #1,(d[0-7])$", ins)
        if match:
            write_operand(match.group(1), read_operand(match.group(1)) + 1)
            continue
        match = re.match(r"ls[lr]\.l #1,(d[0-7])$", ins)
        if match:
            op, reg = ins.split()[0].split("."), match.group(1)
            old = read_operand(reg)
            if op[0] == "lsr":
                flags["c"] = flags["x"] = bool(old & 1)
                write_operand(reg, old >> 1)
            else:
                flags["c"] = flags["x"] = bool(old & 0x80000000)
                write_operand(reg, old << 1)
            continue
        match = re.match(r"roxl\.l #1,(d[0-7])$", ins)
        if match:
            reg, old = match.group(1), read_operand(match.group(1))
            extend = flags["x"]
            flags["c"] = flags["x"] = bool(old & 0x80000000)
            write_operand(reg, (old << 1) | int(extend))
            continue
        match = re.match(r"dbra (d[0-7]),(\w+)$", ins)
        if match:
            reg, target = match.groups()
            value = (read_operand(reg) - 1) & 0xffff
            write_operand(reg, (read_operand(reg) & 0xffff0000) | value)
            if value != 0xffff:
                pc = labels[target]
            continue
        match = re.match(r"lea (\d+)\(a7\),a7$", ins)
        if match:
            a7 += int(match.group(1))
            continue
        match = re.match(r"lea (-?\d+)\(a6\),a0$", ins)
        if match:
            areg[0] = a6 + int(match.group(1))
            continue
        match = re.match(r"lea (\w+)\(pc\),a([0-9])$", ins)
        if match and match.group(1) in global_addresses and int(match.group(2)) in areg:
            areg[int(match.group(2))] = global_addresses[match.group(1)]
            continue
        # multi-file a3/a4 refresh in EVERY function (see the function body emission in
        # qcc_backend_c.cpp): a function loads ITS OWN address (distance 0, always safe)
        # with "lea <ownName>(pc),aN", then adds a link-time CONSTANT difference with
        # "adda.l #(target-ownName),aN" -- that difference has no PC-relative distance
        # limit (a plain arithmetic immediate).
        match = re.match(r"adda?\.l #\((\w+)-(\w+)\),a([0-9])$", ins)
        if match:
            target, base, reg = match.group(1), match.group(2), int(match.group(3))
            if target not in global_addresses or base not in global_addresses:
                raise SimError("adda.l #(label-label): unknown label in " + ins)
            if reg not in areg or areg[reg] is None:
                raise SimError("adda.l #(label-label),a%d: register not set before" % reg)
            diff = u32(global_addresses[target] - global_addresses[base])
            areg[reg] = u32(areg[reg] + diff)
            continue
        match = re.match(r"addq\.l #4,a7$", ins)
        if match:
            a7 += 4
            continue
        raise SimError("instruction not supported: " + ins)


#-------------------------------------------------------------------------------------------------
# Function:    main
# Description: Simulate the .s68 file given on the command line and print its output.
# Parameter:   none
# Return:      int                                   exit status
#-------------------------------------------------------------------------------------------------
def main():
    if len(sys.argv) != 2:
        print("usage: qcc68sim.py <program.s68>", file=sys.stderr)
        return 2
    try:
        sys.stdout.write(run(*load(sys.argv[1])))
    except (OSError, SimError) as error:
        print("qcc68sim: " + str(error), file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
