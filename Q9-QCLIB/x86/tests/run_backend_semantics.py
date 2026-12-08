#!/usr/bin/env python3
#-------------------------------------------------------------------------------------------------
# File:        run_backend_semantics.py
#
# Description: Build a test program with QCC/QRX86/QLX86, boot it under QEMU in a small multiboot
#              frame and check the result register. Without option: code generator test, --clib:
#              C library integration, --syscalls: service wrappers against a mock. Checks
#              generated code only, not a target system. --int64: long long and unsigned long long
#              (int64.c).
# Owner:       afoe / cla
# Version:     0.23
#
# This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
#
# Edition History
#---------+-----+--------------------------------------------------------------------------+------
# Date    | Ver.| Description                                                              | By
#---------+-----+--------------------------------------------------------------------------+------
# 26-11-26| 0.10| Initial version                                                          | afoe
# 26-11-30| 0.20| Migration: English, neutral wording, headers                             | cla
# 26-12-02| 0.21| Library path Q9-QCLIB/x86 (moved from Q9-BACKEND-x86/q9-qclib)           | cla
# 26-12-07| 0.22| --clib and --syscalls do not assemble external_pair.sx86                 | ada
# 26-12-08| 0.23| --int64: 64-bit integers (int64.c)                                       | ada
#---------+-----+--------------------------------------------------------------------------+------
"""Run QIRX86/QRX86/QLX86 output under QEMU (code generation check only)."""
from pathlib import Path
import re
import struct
import sys
import subprocess
import tempfile
import time

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[2]
SYS = "--syscalls" in sys.argv
INT64 = "--int64" in sys.argv
CLIB = "--clib" in sys.argv or SYS
SOURCE = HERE / ("native_blocks.c" if SYS else "int64.c" if INT64 else "clib_integration.c" if CLIB else "backend_semantics.c")

def run(*args, cwd=None):
    subprocess.run([str(a) for a in args], cwd=cwd, check=True)

with tempfile.TemporaryDirectory(prefix="q9-x86-semantics-") as directory:
    work = Path(directory)
    run(ROOT / "Q9-QCC/build/qcc", "--target", "Q9-x86", "-S", "--tmpdir", work / "tmp",
        "-o", work / "check.sx86", SOURCE, cwd=ROOT / "Q9-QCC")
    # external_pair.sx86 serves only the code generator test; the library runs do not link it.
    pairs = [("check", work / "check.sx86")]
    if not CLIB and not INT64:
        pairs.append(("external", HERE / "external_pair.sx86"))
    for name, source in pairs:
        run(ROOT / "Q9-BACKEND-x86/q9-qrx86/build/qrx86", source, work / (name + ".r"))
    obj = (work / "check.r").read_bytes()
    at = obj.index(b"\0", 56) + 1
    count = struct.unpack_from(">I", obj, at)[0]
    at += 4
    entry = None
    for _ in range(count):
        end = obj.index(b"\0", at)
        name = obj[at:end]
        kind, value = struct.unpack_from(">HI", obj, end + 1)
        at = end + 7
        if name == b"main":
            assert kind == 4
            entry = value
    assert entry is not None
    if SYS:
        for name in ("path_native", "syscalls_native", "process_native", "time_native", "fd_native"):
            obj += (ROOT / "Q9-QCLIB/x86/build" / (name + ".r")).read_bytes()
    # --int64 links the program alone: it needs neither the library nor external_pair.
    extra = (ROOT / "Q9-QCLIB/x86/build/qclib.r").read_bytes() if CLIB else b"" if INT64 else (work / "external.r").read_bytes()
    (work / "all.r").write_bytes(obj + extra)
    run(ROOT / "Q9-BACKEND-x86/q9-qlx86/build/qlx86", "--emit-prototype", work / "all.r",
        "-O=" + str(work / "all.qmod"))
    linked = (work / "all.qmod").read_bytes()
    # Append zeroed process storage to code and initialized data. QIRX86's
    # call/pop references stay valid at this load address. The module
    # container and loader relocation are not exercised here.
    bss = struct.unpack_from(">I", linked, 16)[0]
    if not CLIB and not INT64:
        assert bss == 0
    (work / "code.bin").write_bytes(linked[56:] + bytes(bss))
    boot = f""".section .multiboot,"a"
.align 4
.long 0x1badb002,3,-(0x1badb002+3)
.section .text
.globl _start
_start:
 cli
 mov $0x200000,%esp
 call qcc_main
 mov %eax,%ebx
halt_result:
 hlt
 jmp halt_result
qcc_code:
.incbin "{work / 'code.bin'}"
.set qcc_main,qcc_code+{entry}
"""
    (work / "boot.S").write_text(boot)
    (work / "link.ld").write_text("ENTRY(_start)\nSECTIONS { . = 0x100000; .multiboot : { *(.multiboot) } .text : { *(.text*) } }\n")
    run("clang", "-target", "i386-unknown-elf", "-c", work / "boot.S", "-o", work / "boot.o")
    run("ld.lld", "-m", "elf_i386", "-T", work / "link.ld", work / "boot.o", "-o", work / "check.elf")
    qemu = subprocess.Popen(["qemu-system-i386", "-kernel", str(work / "check.elf"),
                            "-display", "none", "-no-reboot", "-no-shutdown", "-monitor", "stdio",
                            "-serial", "none", "-nic", "none"], stdin=subprocess.PIPE,
                            stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
    try:
        time.sleep(2)
        output, _ = qemu.communicate("info registers\nquit\n", timeout=10)
    finally:
        if qemu.poll() is None:
            qemu.kill()
            qemu.wait()
    registers = re.search(r"EAX=([0-9a-f]+) EBX=([0-9a-f]+).*?ESP=([0-9a-f]+).*?EIP=([0-9a-f]+).*?HLT=1", output, re.I | re.S)
    assert registers, output
    eax, ebx, esp, eip = (int(x, 16) for x in registers.groups())
    # _start follows the 12-byte multiboot header; halt follows CLI (1),
    # MOV ESP (5), CALL (5), MOV EBX,EAX (2). EIP after HLT is +14.
    assert (eax, ebx, esp, eip) == (0, 0, 0x200000, 0x10001a), registers.group(0)
    print("PASS: " + ("service block builders with mock trap" if SYS else "64-bit integers" if INT64 else "CLib integration" if CLIB else "backend semantics") + " through QCC/QRX86/QLX86 under QEMU")
