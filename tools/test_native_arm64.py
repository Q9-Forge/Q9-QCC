#!/usr/bin/env python3
"""
File:        test_native_arm64.py

Description: Native compile test on Q9 ARM64 (QEMU, Cortex-A72): builds the Q9-OS ARM64 kernel,
             installs the C compiler of this repository into /dd with tools/install_arm64_image.sh,
             boots the kernel under QEMU with DriveWire RFM and, inside Q9, runs
                 qcc -o /dd/CMDS/nativehello /dd/nativehello.c
             and the produced program. The source includes stdio.h and calls puts from main.
             Passes when the guest prints the expected line.

             Usage: test_native_arm64.py [--keep]
             Environment: Q9_FORGE_ROOT (workspace with Q9-OS, Q9-Tools and DriveWire, default:
                          parent of the Q9-QCC checkout),
                          Q9_QEMU_EXTRA (extra QEMU options, e.g. "-d int -D qemu.log"),
                          Q9_COMPILE_TIMEOUT (seconds for the guest compile, default 900).
             Exit status: 0 pass, 1 fail, 2 setup error.
Owner:       afoe / cla
Version:     0.10

This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.

Edition History
---------+-----+--------------------------------------------------------------------------+------
Date     | Ver.| Description                                                              | By
---------+-----+--------------------------------------------------------------------------+------
26-12-05 | 0.10| Initial version (in-guest compile of the 2026-12-05 report)              | cla
---------+-----+--------------------------------------------------------------------------+------
"""
import os
import selectors
import shutil
import socket
import subprocess
import sys
import tempfile
import time
from pathlib import Path

REPO_QCC = Path(__file__).resolve().parents[1]
WORKSPACE = Path(os.environ.get("Q9_FORGE_ROOT", REPO_QCC.parent))
Q9OS_ARM = WORKSPACE / "Q9-OS/kernel/kernel_arm64"
DW_SERVER = WORKSPACE / "DriveWire/swift/.build/release/drivewire-server"
QEMU = shutil.which("qemu-system-aarch64") or "/opt/homebrew/bin/qemu-system-aarch64"
LLVM_BIN = "/opt/homebrew/opt/llvm/bin"

# Seconds to wait for the shell prompt after boot and after a short command.
BOOT_TIMEOUT = 60
COMMAND_TIMEOUT = 30
COMPILE_TIMEOUT = int(os.environ.get("Q9_COMPILE_TIMEOUT", "900"))
PROMPT = b"q9> "
HELLO_SOURCE = '#include <stdio.h>\n\nint main(void)\n{\n    puts("hello from native qcc");\n    return 0;\n}\n'
HELLO_EXPECT = "hello from native qcc"


class Guest:
    """Serial console of the QEMU guest: send a command, collect the output up to the prompt."""

    def __init__(self, proc):
        self.proc = proc
        self.log = bytearray()
        self.sel = selectors.DefaultSelector()
        self.sel.register(proc.stdout, selectors.EVENT_READ)

    def expect(self, marker, start, timeout):
        end = time.monotonic() + timeout
        while marker not in self.log[start:]:
            if time.monotonic() > end:
                raise TimeoutError(f"timeout waiting for {marker!r}")
            for key, _ in self.sel.select(0.1):
                data = os.read(key.fd, 4096)
                if not data:
                    raise RuntimeError("QEMU exited early")
                self.log.extend(data)

    def run(self, cmd, timeout=COMMAND_TIMEOUT):
        pos = len(self.log)
        self.proc.stdin.write(cmd.encode() + b"\r")
        self.proc.stdin.flush()
        self.expect(PROMPT, pos + len(cmd), timeout)
        end = self.log.index(PROMPT, pos + len(cmd))
        out = bytes(self.log[pos:end]).decode("latin1", errors="replace").replace("\r", "")
        print(f"--- {cmd}\n{out.strip()}")
        return out


def setup(work):
    """Build the kernel, stage the RFM root and install the compiler; return (kbuild, share)."""
    env = {**os.environ, "PATH": f"{LLVM_BIN}:/opt/homebrew/bin:" + os.environ.get("PATH", "")}
    kbuild = work / "kbuild"
    kbuild.mkdir()
    subprocess.run(["sh", str(Q9OS_ARM / "build.sh"), str(kbuild)], check=True, env=env,
                   stdout=subprocess.DEVNULL)
    share = work / "rfm"
    (share / "DD/CMDS").mkdir(parents=True)
    subprocess.run(["python3", str(Q9OS_ARM / "system_image.py"), str(kbuild), str(share)], check=True,
                   stdout=subprocess.DEVNULL)
    r = subprocess.run(["bash", str(REPO_QCC / "tools/install_arm64_image.sh"), str(share / "DD")], env=env,
                       capture_output=True, text=True)
    print(r.stdout.strip())
    if r.returncode != 0:
        print(r.stderr.strip())
        raise SystemExit("install_arm64_image.sh failed")
    (share / "DD/nativehello.c").write_text(HELLO_SOURCE)
    return kbuild, share


def free_port():
    with socket.socket() as s:
        s.bind(("127.0.0.1", 0))
        return s.getsockname()[1]


def main():
    keep = "--keep" in sys.argv[1:]
    for req in (Q9OS_ARM / "build.sh", DW_SERVER, Path(QEMU), REPO_QCC / "Q9-QCC/build/qcc"):
        if not req.is_file():
            print(f"missing prerequisite: {req}")
            return 2
    work = Path(tempfile.mkdtemp(prefix="q9_native_arm64_"))
    ok = False
    try:
        kbuild, share = setup(work)
        port = free_port()
        dw = subprocess.Popen([str(DW_SERVER), "--tcp-port", str(port), "--rfm-root", str(share)],
                              stdout=(work / "dw.log").open("wb"), stderr=subprocess.STDOUT)
        try:
            for _ in range(100):
                try:
                    with socket.create_connection(("127.0.0.1", port), timeout=0.1):
                        break
                except OSError:
                    time.sleep(0.05)
            time.sleep(0.1)
            qemu = subprocess.Popen(
                [QEMU, "-machine", "virt,gic-version=2", "-accel", "tcg", "-cpu", "cortex-a72", "-smp", "1",
                 "-m", "128M", "-kernel", str(kbuild / "q9boot.elf"), "-display", "none", "-monitor", "none",
                 "-serial", "stdio", "-global", "virtio-mmio.force-legacy=false",
                 "-device", "virtio-serial-device", "-chardev", f"socket,id=dw,host=127.0.0.1,port={port}",
                 "-device", "virtconsole,chardev=dw"] + os.environ.get("Q9_QEMU_EXTRA", "").split(),
                stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
            guest = Guest(qemu)
            try:
                guest.expect(PROMPT, 0, BOOT_TIMEOUT)
                guest.run("qcc --version")
                t0 = time.monotonic()
                guest.run("qcc -o /dd/CMDS/nativehello /dd/nativehello.c", COMPILE_TIMEOUT)
                print(f"(guest compile: {time.monotonic() - t0:.0f} s)")
                out = guest.run("nativehello")
                ok = HELLO_EXPECT in out
            finally:
                (work / "guest.log").write_bytes(bytes(guest.log))
                qemu.kill()
                qemu.wait()
        finally:
            dw.kill()
            dw.wait()
    finally:
        if keep or not ok:
            print(f"work directory kept: {work}")
        else:
            shutil.rmtree(work, ignore_errors=True)
    print("NATIVE ARM64 COMPILE: " + ("PASS" if ok else "FAIL"))
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
