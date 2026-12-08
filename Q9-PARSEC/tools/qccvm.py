#!/usr/bin/env python3
#-------------------------------------------------------------------------------------------------
# File:        qccvm.py
#
# Description: Interpret Q9 stack IR for compiler and optimizer tests.
# Owner:       Q9-Forge
# Version:     0.16
#
# This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
#
# Edition History
#---------+-----+--------------------------------------------------------------------------+------
# Date    | Ver.| Description                                                              | By
#---------+-----+--------------------------------------------------------------------------+------
# 26-11-27| 0.10| Document entry points and translate initial comments                       | codex
# 26-11-29| 0.11| Translate remaining diagnostics to English                               | cla
# 26-12-05| 0.12| short and signed char sign-extended, unsigned short and char zero-       | cla
#         |     | extended: tags C/H, LOADCS/LOADLHU/LOADGCS/LOADGHU, NARROWCS/NARROWHU    |
#         |     | (KNOWN_BUGS 15)                                                          |
# 26-12-05| 0.13| float as a 4-byte type: tag f rounds to single precision, LOADF/STOREF,  | cla
#         |     | LOADGF/STOREGF, GINITF, FROUND                                           |
# 26-12-08| 0.14| unsigned long long: QUDIV, QUMOD, QUSHR, QCMPU*, U2Q(UNDER), UQ2D, D2UQ     | ada
# 26-12-08| 0.15| GINITADDR with a function target and a byte offset; GINITADDRAT          | ada
# 26-12-08| 0.16| ILP32 long long/double arguments by value (signature): boxed for callee  | ada
#---------+-----+--------------------------------------------------------------------------+------
import re
import struct
import sys


class SemanticReject(Exception):
    """The frontend rejected input after parsing it.

    The SEMERR marker means that preceding IR must not be executed.
    """


# The frontend expresses pointer-dependent sizes and offsets as "k+nP".
# k is the fixed byte count and n is the number of pointers. Each consumer
# substitutes its own pointer size, allowing the same IR on different targets.
PTR_SIZE = 8

_PTR_TOKEN = re.compile(r"^(-?\d+)\+(\d+)P$")


#-------------------------------------------------------------------------------------------------
# Function:    resolve_ptr_expr
# Description: Resolve pointer-size terms in a token.
# Parameter:   tok: input token
# Return:      str: resolved or original token
#-------------------------------------------------------------------------------------------------
def resolve_ptr_expr(tok):
    """Resolve pointer-size expressions when reading IR; leave other tokens unchanged."""
    m = _PTR_TOKEN.match(tok)
    if not m:
        return tok
    return str(int(m.group(1)) + PTR_SIZE * int(m.group(2)))


#-------------------------------------------------------------------------------------------------
# Function:    parse_ir
# Description: Parse instructions and reject invalid semantic output.
# Parameter:   text: input IR text
# Return:      list: parsed instructions
#-------------------------------------------------------------------------------------------------
def parse_ir(text):
    prog = []
    for raw in text.splitlines():
        line = raw.strip()
        if not line or line.startswith(";") or line.startswith("#"):
            continue
        # SEMERR marks invalid IR; do not execute the preceding instructions.
        # OK and FAIL are terminal markers rather than instructions.
        if line == "SEMERR":
            raise SemanticReject()
        if line in ("OK", "FAIL"):
            continue
        parts = [resolve_ptr_expr(t) for t in line.split()]
        prog.append((parts[0], parts[1:]))
    return prog


#-------------------------------------------------------------------------------------------------
# Function:    cdiv
# Description: Divide integers with truncation toward zero.
# Parameter:   a, b: integer operands
# Return:      int: quotient
#-------------------------------------------------------------------------------------------------
def cdiv(a, b):
    # C division truncates toward zero instead of flooring.
    q = abs(a) // abs(b)
    return q if (a < 0) == (b < 0) else -q


#-------------------------------------------------------------------------------------------------
# Function:    cmod
# Description: Compute the C-style remainder.
# Parameter:   a, b: integer operands
# Return:      int: remainder, or a when b is zero
#-------------------------------------------------------------------------------------------------
def cmod(a, b):
    return a if b == 0 else a - cdiv(a, b) * b


#-------------------------------------------------------------------------------------------------
# Function:    u32
# Description: Mask an integer to 32 bits.
# Parameter:   a: input integer
# Return:      int: masked value
#-------------------------------------------------------------------------------------------------
def u32(a):
    return a & 0xffffffff


#-------------------------------------------------------------------------------------------------
# Function:    u64
# Description: Mask an integer to 64 bits.
# Parameter:   a: input integer
# Return:      int: masked value
#-------------------------------------------------------------------------------------------------
def u64(a):
    # Mask eight-byte operands for the 64-bit bitwise operations.
    return a & 0xffffffffffffffff


#-------------------------------------------------------------------------------------------------
# Function:    s64
# Description: Interpret the low 64 bits as a signed integer.
# Parameter:   a: input integer
# Return:      int: signed value
#-------------------------------------------------------------------------------------------------
def s64(a):
    # Interpret the two unsigned IR halves as one signed 64-bit value.
    v = a & 0xffffffffffffffff
    return v - 0x10000000000000000 if v & 0x8000000000000000 else v


class Pointer:
    """Target-independent byte address within a VM memory block."""
    __slots__ = ("block", "offset")

    #-------------------------------------------------------------------------------------------------
    # Function:    __init__
    # Description: Initialize the value object.
    # Parameter:   self and constructor arguments: object state
    # Return:      None: no return value
    #-------------------------------------------------------------------------------------------------
    def __init__(self, block, offset=0):
        self.block = block
        self.offset = offset

    #-------------------------------------------------------------------------------------------------
    # Function:    shifted
    # Description: Create a pointer displaced by a number of elements.
    # Parameter:   self, count, size: pointer, element count, and size
    # Return:      Pointer: displaced pointer
    #-------------------------------------------------------------------------------------------------
    def shifted(self, count, size):
        return Pointer(self.block, self.offset + count * size)


class FnRef:
    """Function pointer value holding the target function name.

    A distinct type lets CALLIND reject incorrectly typed operands. Loads and
    stores preserve the value across variables, arrays, and structure fields.
    """
    __slots__ = ("name",)

    #-------------------------------------------------------------------------------------------------
    # Function:    __init__
    # Description: Initialize the value object.
    # Parameter:   self and constructor arguments: object state
    # Return:      None: no return value
    #-------------------------------------------------------------------------------------------------
    def __init__(self, name):
        self.name = name


#-------------------------------------------------------------------------------------------------
# Function:    type_size
# Description: Return the cell size for a type tag.
# Parameter:   tag: IR type tag
# Return:      int: size in bytes
#-------------------------------------------------------------------------------------------------
def type_size(tag):
    # Short values occupy two bytes; long long and double use eight-byte blocks.
    return 1 if tag in ("c", "C", "b") else 2 if tag in ("h", "H") else 8 if tag in ("p", "d", "q") else 4  # f: 4


#-------------------------------------------------------------------------------------------------
# Function:    mask_for
# Description: Mask byte and word values while preserving floating values.
# Parameter:   tag, value: IR type tag and value
# Return:      number: masked or unchanged value
#-------------------------------------------------------------------------------------------------
def sext8(value):
    return ((value & 0xff) ^ 0x80) - 0x80


def sext16(value):
    return ((value & 0xffff) ^ 0x8000) - 0x8000


def mask_for(tag, value):
    # Zero-extend byte and word loads and stores consistently.
    if tag == "f":
        return to_float(value)
    if isinstance(value, float):
        # Memory is modeled as typed cells, not individual bytes. A bytewise
        # structure copy therefore reaches a double as a whole cell. Preserve
        # it unchanged instead of applying an integer mask to a float.
        return value
    # c/b and H zero-extend, C (signed char) and h (short) sign-extend (KNOWN_BUGS 15).
    if tag in ("c", "b"):
        return value & 0xff
    if tag == "C":
        return sext8(value)
    if tag == "h":
        return sext16(value)
    if tag == "H":
        return value & 0xffff
    return value


def to_float(value):
    # float storage (tag f): round the double value to single precision.
    return struct.unpack("<f", struct.pack("<f", float(value)))[0]


#-------------------------------------------------------------------------------------------------
# Function:    pointer
# Description: Validate a pointer operand.
# Parameter:   value, what: operand and diagnostic context
# Return:      Pointer: validated operand
#-------------------------------------------------------------------------------------------------
def pointer(value, what="pointer operation"):
    if not isinstance(value, Pointer):
        raise RuntimeError("qccvm: %s requires a pointer" % what)
    return value


#-------------------------------------------------------------------------------------------------
# Function:    pointer_index
# Description: Locate a typed cell for a pointer dereference.
# Parameter:   value, tag: pointer and IR type tag
# Return:      tuple: memory block and cell index
#-------------------------------------------------------------------------------------------------
def pointer_index(value, tag):
    p = pointer(value, "dereference")
    size = type_size(tag)
    if p.offset % size:
        if tag in ("d", "q"):
            # Typed cells cannot represent a double or long long at a byte
            # offset that is not a multiple of eight. Some target layouts do
            # allow this; the VM therefore rejects the access instead of
            # reporting an incorrect result. See the double68k test.
            raise RuntimeError(
                "qccvm: %s field at offset %d (not a multiple of 8) -- "
                "this VM cannot represent mixed structs with double/long long; "
                "the layout is correct on the target, see double68k.sh"
                % ("double" if tag == "d" else "long-long", p.offset))
        raise RuntimeError("qccvm: unaligned pointer")
    index = p.offset // size
    if index < 0 or index >= len(p.block):
        raise RuntimeError("qccvm: pointer outside object")
    return p.block, index


#-------------------------------------------------------------------------------------------------
# Function:    pointer_equal
# Description: Compare two pointer values.
# Parameter:   a, b: operands
# Return:      bool: whether the pointers are equal
#-------------------------------------------------------------------------------------------------
def pointer_equal(a, b):
    if a == 0 or b == 0:
        return a == 0 and b == 0
    a = pointer(a, "comparison"); b = pointer(b, "comparison")
    return a.block is b.block and a.offset == b.offset


#-------------------------------------------------------------------------------------------------
# Function:    run
# Description: Execute parsed IR from the main function.
# Parameter:   prog: parsed instructions
# Return:      int: program status
#-------------------------------------------------------------------------------------------------
def run(prog):
    func_start = {}
    func_meta = {}
    label_at = {}
    globals_ = {}

    def init_address(target, addend):
        # Address constant of an initializer: a global (Pointer keeps byte offsets) or a
        # function.
        if target in globals_:
            return Pointer(globals_[target], addend)
        return FnRef(target)

    # ILP32 passes long long and double by value since 2026-12-08 (KNOWN_BUGS 32): such a call
    # carries a type signature "R:A1A2..." in which an 8-byte class (d, f, q) occurs, and the
    # callee reads the parameter through its slot ("LOADP n; LOADIND q"), so the VM hands it a
    # one-cell block with the value. LP64 IR carries a signature on every function (main has
    # "i:"), there the slot holds the value itself.
    def sig_of(words):
        for w in words:
            if ":" in w:
                return w
        return None
    def sig_wide(sig):
        return any(c in "dfq" for c in sig.replace(":", ""))
    lp64 = any(sig is not None and not sig_wide(sig)
               for sig in (sig_of(args) for op, args in prog if op == "FUNC"))
    def box_wide(callargs, sig):
        if sig is None or lp64:
            return callargs
        classes = sig.split(":", 1)[1]
        return [Pointer([a]) if k < len(classes) and classes[k] in "dfq" else a
                for k, a in enumerate(callargs)]

    for i, (op, args) in enumerate(prog):
        if op == "GLOBAL":
            globals_[args[0]] = [int(args[1]) if len(args) >= 2 else 0]
        elif op == "GARRAY":
            globals_[args[0]] = [0] * int(args[2])
        elif op == "GINIT":
            globals_[args[0]][int(args[1])] = int(args[2])
        elif op == "GINITAT":
            # Global structure fields use byte offsets and typed cells. Resolve the
            # index the same way as indirect loads and stores.
            gsize = type_size(args[2])
            gidx = int(args[1]) // gsize
            globals_[args[0]][gidx] = mask_for(args[2], int(args[3]))
        elif op == "GINITD":
            # A global double is encoded as two 32-bit halves, high half first.
            ghi = int(args[2]) & 0xffffffff
            glo = int(args[3]) & 0xffffffff
            globals_[args[0]][int(args[1])] = struct.unpack(">d", struct.pack(">II", ghi, glo))[0]
        elif op == "GINITF":
            # A global float: one 32-bit bit pattern.
            globals_[args[0]][int(args[1])] = struct.unpack(">f", struct.pack(">I", int(args[2]) & 0xffffffff))[0]
        elif op == "GINITQ":
            # A global long long uses two integer halves, high half first; s64
            # restores the signed value.
            qhi = int(args[2]) & 0xffffffff
            qlo = int(args[3]) & 0xffffffff
            globals_[args[0]][int(args[1])] = s64((qhi << 32) | qlo)
        elif op == "GINITADDR":
            # A global address initializer becomes a pointer to another VM block or a
            # function; an optional fourth operand is a byte offset into the target.
            globals_[args[0]][int(args[1])] = init_address(args[2], int(args[3]) if len(args) >= 4 else 0)
        elif op == "GINITADDRAT":
            # Pointer field of a global structure at a byte offset (cells as for GINITAT).
            globals_[args[0]][int(args[1]) // type_size("p")] = init_address(args[2], int(args[3]) if len(args) >= 4 else 0)
        elif op == "FUNC":
            func_start[args[0]] = i + 1
            # Record the named parameter count and variadic flag for calls.
            func_meta[args[0]] = (int(args[1]), len(args) >= 4 and int(args[3]) != 0)
        elif op == "LABEL":
            label_at[args[0]] = i
    if "main" not in func_start:
        sys.stderr.write("qccvm: no function 'main'\n")
        return 1

    opstack = []
    # Each frame holds return address, locals, arrays, and extra arguments.
    # Keep variadic arguments separate so later local slots cannot collide.
    frames = [(-1, {}, {}, [])]
    ip = func_start["main"]
    steps = 0
    while True:
        steps += 1
        if steps > 20000000:
            sys.stderr.write("qccvm: step limit (endless loop?)\n")
            return 2
        op, args = prog[ip]
        if op == "PUSH":
            opstack.append(int(args[0])); ip += 1
        elif op == "LOADL":
            opstack.append(frames[-1][1].setdefault(int(args[0]), [0])[0]); ip += 1
        elif op == "STOREL":
            frames[-1][1].setdefault(int(args[0]), [0])[0] = opstack.pop(); ip += 1
        elif op == "LOADC":
            opstack.append(frames[-1][1].setdefault(int(args[0]), [0])[0] & 0xff); ip += 1
        elif op == "LOADCS":
            opstack.append(sext8(frames[-1][1].setdefault(int(args[0]), [0])[0])); ip += 1
        elif op in ("STOREC", "STORECS"):
            frames[-1][1].setdefault(int(args[0]), [0])[0] = opstack.pop() & 0xff; ip += 1
        elif op == "LOADLH":
            opstack.append(sext16(frames[-1][1].setdefault(int(args[0]), [0])[0])); ip += 1
        elif op == "LOADLHU":
            opstack.append(frames[-1][1].setdefault(int(args[0]), [0])[0] & 0xffff); ip += 1
        elif op in ("STORELH", "STORELHU"):
            frames[-1][1].setdefault(int(args[0]), [0])[0] = opstack.pop() & 0xffff; ip += 1
        elif op == "LOADP":
            opstack.append(frames[-1][1].setdefault(int(args[0]), [0])[0]); ip += 1
        elif op == "STOREP":
            frames[-1][1].setdefault(int(args[0]), [0])[0] = opstack.pop(); ip += 1
        elif op == "LOADG":
            opstack.append(globals_[args[0]][0]); ip += 1
        elif op == "STOREG":
            globals_[args[0]][0] = opstack.pop(); ip += 1
        elif op == "LOADGC":
            opstack.append(globals_[args[0]][0] & 0xff); ip += 1
        elif op == "LOADGCS":
            opstack.append(sext8(globals_[args[0]][0])); ip += 1
        elif op in ("STOREGC", "STOREGCS"):
            globals_[args[0]][0] = opstack.pop() & 0xff; ip += 1
        elif op == "LOADGH":
            opstack.append(sext16(globals_[args[0]][0])); ip += 1
        elif op == "LOADGHU":
            opstack.append(globals_[args[0]][0] & 0xffff); ip += 1
        elif op in ("STOREGH", "STOREGHU"):
            globals_[args[0]][0] = opstack.pop() & 0xffff; ip += 1
        elif op == "LOADGP":
            opstack.append(globals_[args[0]][0]); ip += 1
        elif op == "STOREGP":
            globals_[args[0]][0] = opstack.pop(); ip += 1
        # Floating values occupy blocks independent of target slot width.
        # Python uses 64-bit floats; comparisons with wider target arithmetic
        # should use values exactly representable by both implementations.
        elif op == "PUSHD":
            hi = int(args[0]) & 0xffffffff
            lo = int(args[1]) & 0xffffffff
            opstack.append(struct.unpack(">d", struct.pack(">II", hi, lo))[0])
            ip += 1
        elif op == "LOADD":
            opstack.append(frames[-1][2][int(args[0])][0]); ip += 1
        elif op == "STORED":
            frames[-1][2][int(args[0])][0] = float(opstack.pop()); ip += 1
        elif op == "LOADGD":
            opstack.append(globals_[args[0]][0]); ip += 1
        elif op == "LOADF":
            opstack.append(float(frames[-1][2][int(args[0])][0])); ip += 1
        elif op == "STOREF":
            frames[-1][2][int(args[0])][0] = to_float(opstack.pop()); ip += 1
        elif op == "LOADGF":
            opstack.append(float(globals_[args[0]][0])); ip += 1
        elif op == "STOREGF":
            globals_[args[0]][0] = to_float(opstack.pop()); ip += 1
        elif op == "FROUND":
            opstack.append(to_float(opstack.pop())); ip += 1
        elif op == "STOREGD":
            globals_[args[0]][0] = float(opstack.pop()); ip += 1
        elif op == "DADD":
            b = opstack.pop(); a = opstack.pop(); opstack.append(a + b); ip += 1
        elif op == "DSUB":
            b = opstack.pop(); a = opstack.pop(); opstack.append(a - b); ip += 1
        elif op == "DMUL":
            b = opstack.pop(); a = opstack.pop(); opstack.append(a * b); ip += 1
        elif op == "DDIV":
            b = opstack.pop(); a = opstack.pop()
            if b == 0.0:
                sys.stderr.write("qccvm: Division durch null (double)\n")
                return 2
            opstack.append(a / b); ip += 1
        elif op == "DNEG":
            opstack.append(-opstack.pop()); ip += 1
        elif op in ("DCMPEQ", "DCMPNE", "DCMPLT", "DCMPLE", "DCMPGT", "DCMPGE"):
            b = opstack.pop(); a = opstack.pop()
            r = {"DCMPEQ": a == b, "DCMPNE": a != b, "DCMPLT": a < b,
                 "DCMPLE": a <= b, "DCMPGT": a > b, "DCMPGE": a >= b}[op]
            opstack.append(1 if r else 0); ip += 1
        elif op == "I2D":
            opstack.append(float(opstack.pop())); ip += 1
        elif op == "I2DUNDER":
            # Convert the value below the top of the stack for mixed expressions.
            opstack[-2] = float(opstack[-2]); ip += 1
        elif op == "D2I":
            # C conversion truncates toward zero.
            opstack.append(int(opstack.pop())); ip += 1
        elif op == "DDUP":
            opstack.append(opstack[-1]); ip += 1
        elif op == "DDROP":
            opstack.pop(); ip += 1
        # Long long values use blocks like doubles, but Python represents them
        # as integers. Double stack operations can be reused for both.
        elif op == "PUSHQ":
            hi = int(args[0]) & 0xffffffff
            lo = int(args[1]) & 0xffffffff
            opstack.append(s64((hi << 32) | lo))
            ip += 1
        elif op == "LOADQ":
            opstack.append(frames[-1][2][int(args[0])][0]); ip += 1
        elif op == "STOREQ":
            frames[-1][2][int(args[0])][0] = int(opstack.pop()); ip += 1
        elif op == "LOADGQ":
            opstack.append(globals_[args[0]][0]); ip += 1
        elif op == "STOREGQ":
            globals_[args[0]][0] = int(opstack.pop()); ip += 1
        elif op == "QADD":
            b = opstack.pop(); a = opstack.pop(); opstack.append(a + b); ip += 1
        elif op == "QSUB":
            b = opstack.pop(); a = opstack.pop(); opstack.append(a - b); ip += 1
        elif op == "QMUL":
            b = opstack.pop(); a = opstack.pop(); opstack.append(a * b); ip += 1
        elif op == "QDIV":
            # The integer helpers truncate division toward zero at either width.
            b = opstack.pop(); a = opstack.pop()
            if b == 0:
                sys.stderr.write("qccvm: Division durch null (long long)\n")
                return 2
            opstack.append(cdiv(a, b)); ip += 1
        elif op == "QMOD":
            b = opstack.pop(); a = opstack.pop()
            if b == 0:
                sys.stderr.write("qccvm: Division durch null (long long)\n")
                return 2
            opstack.append(cmod(a, b)); ip += 1
        elif op == "QNEG":
            opstack.append(-opstack.pop()); ip += 1
        elif op == "QNOT":
            # Keep the signed result of Python bit operations: masking it to an
            # unsigned value would make a later arithmetic right shift incorrect.
            opstack.append(~opstack.pop()); ip += 1
        elif op == "QAND":
            b = opstack.pop(); a = opstack.pop(); opstack.append(a & b); ip += 1
        elif op == "QXOR":
            b = opstack.pop(); a = opstack.pop(); opstack.append(a ^ b); ip += 1
        elif op == "QOR":
            b = opstack.pop(); a = opstack.pop(); opstack.append(a | b); ip += 1
        elif op == "QSHL":
            # Truncate the shift to 64 bits and preserve its signed interpretation.
            b = opstack.pop(); a = opstack.pop(); opstack.append(s64(a << b)); ip += 1
        elif op == "QSHR":
            # Python right shifts negative integers arithmetically.
            b = opstack.pop(); a = opstack.pop(); opstack.append(a >> b); ip += 1
        elif op == "QUSHR":
            # unsigned long long: shift the 64-bit pattern in zeros.
            b = opstack.pop(); a = opstack.pop()
            opstack.append(s64((a & 0xffffffffffffffff) >> b)); ip += 1
        elif op in ("QUDIV", "QUMOD"):
            # unsigned long long: divide the 64-bit patterns.
            b = opstack.pop() & 0xffffffffffffffff; a = opstack.pop() & 0xffffffffffffffff
            if b == 0:
                sys.stderr.write("qccvm: Division durch null (long long)\n")
                return 2
            opstack.append(s64(a // b if op == "QUDIV" else a % b)); ip += 1
        elif op in ("QCMPULT", "QCMPULE", "QCMPUGT", "QCMPUGE"):
            b = opstack.pop() & 0xffffffffffffffff; a = opstack.pop() & 0xffffffffffffffff
            r = {"QCMPULT": a < b, "QCMPULE": a <= b, "QCMPUGT": a > b, "QCMPUGE": a >= b}[op]
            opstack.append(1 if r else 0); ip += 1
        elif op == "U2Q":
            # Zero extension of an unsigned int.
            opstack.append(opstack.pop() & 0xffffffff); ip += 1
        elif op == "U2QUNDER":
            opstack[-2] = opstack[-2] & 0xffffffff; ip += 1
        elif op == "UQ2D":
            opstack.append(float(opstack.pop() & 0xffffffffffffffff)); ip += 1
        elif op == "D2UQ":
            opstack.append(s64(int(opstack.pop()))); ip += 1
        elif op in ("QCMPEQ", "QCMPNE", "QCMPLT", "QCMPLE", "QCMPGT", "QCMPGE"):
            b = opstack.pop(); a = opstack.pop()
            r = {"QCMPEQ": a == b, "QCMPNE": a != b, "QCMPLT": a < b,
                 "QCMPLE": a <= b, "QCMPGT": a > b, "QCMPGE": a >= b}[op]
            opstack.append(1 if r else 0); ip += 1
        elif op == "I2Q" or op == "I2QUNDER" or op == "Q2I":
            # Long long and ordinary integers both use Python integers; no conversion
            # or stack access is required for these integer conversion instructions.
            ip += 1
        elif op == "D2Q":
            # Convert double to integer by truncating toward zero.
            opstack.append(int(opstack.pop())); ip += 1
        elif op == "Q2D":
            opstack.append(float(opstack.pop())); ip += 1
        elif op == "LARRAY":
            frames[-1][2][int(args[0]) if args[0].isdigit() else args[0]] = [0] * int(args[2]); ip += 1
        elif op == "PUSHADDR":
            if args[0] == "P":
                opstack.append(frames[-1][1][int(args[1])][0])
            else:
                block = frames[-1][2][int(args[1])] if args[0] == "L" else globals_[args[1]]
                opstack.append(Pointer(block))
            ip += 1
        elif op == "ADDRL":
            opstack.append(Pointer(frames[-1][1].setdefault(int(args[0]), [0]))); ip += 1
        elif op == "ADDRG":
            opstack.append(Pointer(globals_[args[0]])); ip += 1
        elif op == "LOADIDX":
            index = opstack.pop()
            values = frames[-1][2][int(args[1])] if args[0] == "L" else frames[-1][1][int(args[1])] if args[0] == "P" else globals_[args[1]]
            if index < 0 or index >= len(values):
                sys.stderr.write("qccvm: array index %d out of range (length %d)\n" % (index, len(values))); return 4
            value = values[index]
            opstack.append(mask_for(args[2], value)); ip += 1
        elif op in ("STOREIDX", "STOREIDXKEEP"):
            value = opstack.pop(); index = opstack.pop()
            values = frames[-1][2][int(args[1])] if args[0] == "L" else frames[-1][1][int(args[1])] if args[0] == "P" else globals_[args[1]]
            if index < 0 or index >= len(values):
                sys.stderr.write("qccvm: array index %d out of range (length %d)\n" % (index, len(values))); return 4
            value = mask_for(args[2], value)
            values[index] = value
            if op == "STOREIDXKEEP": opstack.append(value)
            ip += 1
        elif op == "PTRINDEX":
            p = pointer(opstack.pop(), "indexing"); index = opstack.pop()
            opstack.append(p.shifted(index, type_size(args[0]))); ip += 1
        elif op == "LOADIND":
            block, index = pointer_index(opstack.pop(), args[0]); value = block[index]
            opstack.append(mask_for(args[0], value)); ip += 1
        elif op in ("STOREIND", "STOREINDKEEP"):
            value = opstack.pop(); block, index = pointer_index(opstack.pop(), args[0])
            value = mask_for(args[0], value)
            block[index] = value
            if op == "STOREINDKEEP": opstack.append(value)
            ip += 1
        elif op == "BFLOAD":
            # Bitfield offsets count from the most significant bit. The block uses
            # byte cells, so assemble the needed bytes without requiring word alignment.
            bitoff = int(args[0]); width = int(args[1]); signed = int(args[2])
            unit_bytes = 1 if bitoff + width <= 8 else 2 if bitoff + width <= 16 else 4
            block, index = pointer_index(opstack.pop(), "c")
            if index < 0 or index + unit_bytes > len(block):
                raise RuntimeError("qccvm: BFLOAD outside the object")
            raw = 0
            for i in range(unit_bytes):
                raw = (raw << 8) | (block[index + i] & 0xff)
            shift = unit_bytes * 8 - bitoff - width
            val = (raw >> shift) & ((1 << width) - 1)
            if signed and (val & (1 << (width - 1))):
                val -= 1 << width
            opstack.append(val); ip += 1
        elif op in ("BFSTORE", "BFSTOREKEEP"):
            bitoff = int(args[0]); width = int(args[1]); signed = int(args[2])
            unit_bytes = 1 if bitoff + width <= 8 else 2 if bitoff + width <= 16 else 4
            value = opstack.pop(); block, index = pointer_index(opstack.pop(), "c")
            if index < 0 or index + unit_bytes > len(block):
                raise RuntimeError("qccvm: BFSTORE outside the object")
            raw = 0
            for i in range(unit_bytes):
                raw = (raw << 8) | (block[index + i] & 0xff)
            shift = unit_bytes * 8 - bitoff - width
            unit_mask = (1 << (unit_bytes * 8)) - 1
            mask = ((1 << width) - 1) << shift
            raw = (raw & (~mask & unit_mask)) | ((value & ((1 << width) - 1)) << shift)
            for i in range(unit_bytes):
                block[index + i] = (raw >> ((unit_bytes - 1 - i) * 8)) & 0xff
            if op == "BFSTOREKEEP":
                result = value & ((1 << width) - 1)
                if signed and (result & (1 << (width - 1))):
                    result -= 1 << width
                opstack.append(result)
            ip += 1
        elif op == "PADD":
            count = opstack.pop(); p = pointer(opstack.pop(), "addition")
            opstack.append(p.shifted(count, type_size(args[0]))); ip += 1
        elif op == "IPADD":
            p = pointer(opstack.pop(), "addition"); count = opstack.pop()
            opstack.append(p.shifted(count, type_size(args[0]))); ip += 1
        elif op == "IPADDN":
            # Like IPADD, but scale by a runtime byte size for structure arrays.
            p = pointer(opstack.pop(), "addition"); count = opstack.pop()
            opstack.append(p.shifted(count, int(args[0]))); ip += 1
        elif op == "PSUB":
            count = opstack.pop(); p = pointer(opstack.pop(), "subtraction")
            opstack.append(p.shifted(-count, type_size(args[0]))); ip += 1
        elif op == "PDIFF":
            b = pointer(opstack.pop(), "subtraction"); a = pointer(opstack.pop(), "subtraction")
            if a.block is not b.block: raise RuntimeError("qccvm: subtraction of unrelated pointers")
            opstack.append(cdiv(a.offset - b.offset, type_size(args[0]))); ip += 1
        elif op == "ADD":
            b = opstack.pop(); a = opstack.pop(); opstack.append(a + b); ip += 1
        elif op == "SUB":
            b = opstack.pop(); a = opstack.pop(); opstack.append(a - b); ip += 1
        elif op == "MUL":
            b = opstack.pop(); a = opstack.pop(); opstack.append(a * b); ip += 1
        elif op == "DIV":
            b = opstack.pop(); a = opstack.pop(); opstack.append(cdiv(a, b)); ip += 1
        elif op == "UDIV":
            b = u32(opstack.pop()); a = u32(opstack.pop()); opstack.append(0 if b == 0 else a // b); ip += 1
        elif op == "MOD":
            b = opstack.pop(); a = opstack.pop(); opstack.append(cmod(a, b)); ip += 1
        elif op == "UMOD":
            b = u32(opstack.pop()); a = u32(opstack.pop()); opstack.append(a if b == 0 else a % b); ip += 1
        elif op == "NEG":
            opstack.append(-opstack.pop()); ip += 1
        elif op == "NOT":
            opstack.append(0 if opstack.pop() else 1); ip += 1
        elif op == "NOTBIT":
            opstack.append(u32(~opstack.pop())); ip += 1
        elif op == "BAND":
            b = opstack.pop(); a = opstack.pop(); opstack.append(u32(a & b)); ip += 1
        elif op == "BXOR":
            b = opstack.pop(); a = opstack.pop(); opstack.append(u32(a ^ b)); ip += 1
        elif op == "BOR":
            b = opstack.pop(); a = opstack.pop(); opstack.append(u32(a | b)); ip += 1
        elif op == "SHL":
            b = opstack.pop(); a = opstack.pop(); opstack.append(u32(a << b)); ip += 1
        elif op == "SHR":
            b = opstack.pop(); a = opstack.pop(); opstack.append(a >> b); ip += 1
        elif op == "USHR":
            b = opstack.pop(); a = opstack.pop(); opstack.append(u32(a) >> b); ip += 1
        elif op == "NARROWC":
            opstack.append(opstack.pop() & 0xff); ip += 1
        elif op == "NARROWCS":
            opstack.append(sext8(opstack.pop())); ip += 1
        elif op == "NARROWH":
            opstack.append(sext16(opstack.pop())); ip += 1
        elif op == "NARROWHU":
            opstack.append(opstack.pop() & 0xffff); ip += 1
        elif op == "DUP":
            opstack.append(opstack[-1]); ip += 1
        elif op == "DUPP":
            opstack.append(opstack[-1]); ip += 1
        elif op == "DSWAP":
            # A double occupies one VM stack entry, so this behaves like SWAP.
            a = opstack.pop(); b = opstack.pop(); opstack.append(a); opstack.append(b); ip += 1
        elif op == "SWAP":
            b = opstack.pop(); a = opstack.pop(); opstack.append(b); opstack.append(a); ip += 1
        elif op == "CMPLT":
            b = opstack.pop(); a = opstack.pop(); opstack.append(1 if a < b else 0); ip += 1
        elif op == "CMPGT":
            b = opstack.pop(); a = opstack.pop(); opstack.append(1 if a > b else 0); ip += 1
        elif op == "CMPLE":
            b = opstack.pop(); a = opstack.pop(); opstack.append(1 if a <= b else 0); ip += 1
        elif op == "CMPGE":
            b = opstack.pop(); a = opstack.pop(); opstack.append(1 if a >= b else 0); ip += 1
        elif op == "CMPEQ":
            b = opstack.pop(); a = opstack.pop(); opstack.append(1 if a == b else 0); ip += 1
        elif op == "CMPNE":
            b = opstack.pop(); a = opstack.pop(); opstack.append(1 if a != b else 0); ip += 1
        elif op == "CMPULT":
            b = u32(opstack.pop()); a = u32(opstack.pop()); opstack.append(1 if a < b else 0); ip += 1
        elif op == "CMPUGT":
            b = u32(opstack.pop()); a = u32(opstack.pop()); opstack.append(1 if a > b else 0); ip += 1
        elif op == "CMPULE":
            b = u32(opstack.pop()); a = u32(opstack.pop()); opstack.append(1 if a <= b else 0); ip += 1
        elif op == "CMPUGE":
            b = u32(opstack.pop()); a = u32(opstack.pop()); opstack.append(1 if a >= b else 0); ip += 1
        elif op.startswith("PCMP"):
            b = opstack.pop(); a = opstack.pop()
            if op == "PCMPEQ": result = pointer_equal(a, b)
            elif op == "PCMPNE": result = not pointer_equal(a, b)
            else:
                a = pointer(a, "comparison"); b = pointer(b, "comparison")
                if a.block is not b.block: raise RuntimeError("qccvm: comparison of unrelated pointers")
                result = a.offset < b.offset if op == "PCMPLT" else a.offset <= b.offset if op == "PCMPLE" else a.offset > b.offset if op == "PCMPGT" else a.offset >= b.offset
            opstack.append(1 if result else 0); ip += 1
        elif op == "GLOBAL" or op == "GARRAY" or op == "GINIT" or op == "GINITD" or op == "GINITF" or op == "GINITQ" or op == "GINITAT" or op == "GINITADDR" or op == "GINITADDRAT" or op == "LABEL" or op == "FUNC" or op == "ENDFUNC":
            ip += 1
        elif op == "JMP":
            ip = label_at[args[0]]
        elif op == "JZ":
            ip = label_at[args[0]] if opstack.pop() == 0 else ip + 1
        elif op == "JNZ":
            ip = label_at[args[0]] if opstack.pop() != 0 else ip + 1
        elif op == "VAREVERSE":
            # Calls in this VM assign arguments by index. Reordering the stack here
            # would break that mapping, so this target-specific instruction is a no-op.
            ip += 1
        elif op == "VASTART":
            # The variadic cursor indexes the frame's separate extra-argument list.
            # It starts at zero and cannot collide with named parameters or locals.
            apSlot = int(args[0])
            frames[-1][1].setdefault(apSlot, [0])[0] = 0
            ip += 1
        elif op == "VAARG":
            # Read the next extra argument and advance the cursor. Double values use
            # the same boxed representation as ordinary double parameters.
            apSlot = int(args[0]); tag = args[1]
            idx = frames[-1][1].setdefault(apSlot, [0])[0]
            extra = frames[-1][3]
            if idx < 0 or idx >= len(extra):
                sys.stderr.write("qccvm: va_arg reads past the end of the variadic arguments\n")
                return 4
            raw = extra[idx]
            if tag in ("d", "q"):
                # Long long arguments use the same boxed indirection as doubles.
                block, index = pointer_index(raw, tag)
                value = block[index]
            else:
                value = mask_for(tag, raw)
            opstack.append(value)
            frames[-1][1][apSlot][0] = idx + 1
            ip += 1
        elif op == "CALL" or op == "CALLP":
            name = args[0]; n = int(args[1])
            callargs = box_wide([opstack.pop() for _ in range(n)][::-1], sig_of(args[2:]))
            # Named arguments occupy local slots. Store remaining arguments separately
            # to prevent collisions with slots allocated to the function's locals.
            meta = func_meta.get(name)
            if meta and meta[1]:
                fixedN = meta[0]
                newlocals = {k: [callargs[k]] for k in range(fixedN)}
                extra = callargs[fixedN:]
            else:
                newlocals = {k: [callargs[k]] for k in range(n)}
                extra = []
            frames.append((ip + 1, newlocals, {}, extra))
            ip = func_start[name]
        elif op == "PUSHFN":
            opstack.append(FnRef(args[0])); ip += 1
        elif op == "CALLIND" or op == "CALLINDP":
            # The function pointer precedes the arguments on the operand stack. Pop
            # the arguments first, then the pointer.
            n = int(args[0])
            callargs = box_wide([opstack.pop() for _ in range(n)][::-1], sig_of(args[1:]))
            fnref = opstack.pop()
            if not isinstance(fnref, FnRef):
                print("qccvm: CALLIND through a value that is not a function pointer",
                      file=sys.stderr)
                return 1
            if fnref.name not in func_start:
                print("qccvm: CALLIND to unknown function '%s'" % fnref.name,
                      file=sys.stderr)
                return 1
            # Keep named and variadic arguments separate for indirect calls too.
            meta = func_meta.get(fnref.name)
            if meta and meta[1]:
                fixedN = meta[0]
                newlocals = {k: [callargs[k]] for k in range(fixedN)}
                extra = callargs[fixedN:]
            else:
                newlocals = {k: [callargs[k]] for k in range(n)}
                extra = []
            frames.append((ip + 1, newlocals, {}, extra))
            ip = func_start[fnref.name]
        elif op == "RET" or op == "RETP":
            retval = opstack.pop()
            ret_ip, _, _, _ = frames.pop()
            if not frames:
                return 0                # return from main ends execution
            opstack.append(retval)
            ip = ret_ip
        elif op == "DROP":
            opstack.pop(); ip += 1
        elif op == "PRINT":
            print(opstack.pop()); ip += 1
        elif op == "PRINTU":
            print(opstack.pop() & 0xffffffff); ip += 1
        elif op == "PRINTC":
            sys.stdout.write(chr(opstack.pop() & 0xff)); ip += 1
        else:
            sys.stderr.write("qccvm: unknown opcode %r\n" % op)
            return 3


#-------------------------------------------------------------------------------------------------
# Function:    main
# Description: Read IR and execute the program.
# Parameter:   none: no arguments
# Return:      int: process status
#-------------------------------------------------------------------------------------------------
def main():
    if len(sys.argv) > 1:
        with open(sys.argv[1]) as f:
            text = f.read()
    else:
        text = sys.stdin.read()
    try:
        prog = parse_ir(text)
    except SemanticReject:
        sys.stderr.write("qccvm: input was rejected semantically (SEMERR) -- "
                         "the IR is not executed\n")
        return 1
    if not any(op == "FUNC" for op, _ in prog):
        sys.stderr.write("qccvm: no IR (parse failed?)\n")
        return 1
    return run(prog)


if __name__ == "__main__":
    sys.exit(main())
