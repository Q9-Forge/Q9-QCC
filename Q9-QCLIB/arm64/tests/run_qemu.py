#!/usr/bin/env python3
#-------------------------------------------------------------------------------------------------
# File:        run_qemu.py
#
# Description: Public-interface regression of the ARM64 library against the HOST libc: each test
#              source is built natively on the host (cc -fno-builtin) as the oracle and with
#              qcc --target Q9-ARM64 against this library, run inside Q9-OS ARM64 under QEMU
#              (Cortex-A72, DriveWire RFM), and the output lines of both runs must be identical
#              (for example the "CASE" lines of ../68k/tests/c99.c).
#              Usage:       python3 tests/run_qemu.py tests/snprintf.c [more.c ...]
#              Environment: Q9_FORGE_ROOT  workspace with Q9-OS and DriveWire (default: the
#                                          parent of this repository)
#              Exit code:   0 all identical, 1 a difference or run error, 2 setup error,
#                           77 skipped (a prerequisite is missing).
# Owner:       afoe / cla
# Version:     0.10
#
# This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
#
# Edition History
#---------+-----+--------------------------------------------------------------------------+------
# Date    | Ver.| Description                                                              | By
#---------+-----+--------------------------------------------------------------------------+------
# 26-12-07| 0.10| Initial version (boot sequence as in Q9-BACKEND-ARM64/tests)             | ada
#---------+-----+--------------------------------------------------------------------------+------
import os
import selectors
import shutil
import socket
import subprocess
import sys
import tempfile
import time
from pathlib import Path

HERE = Path(__file__).resolve().parent
REPO = HERE.parents[2]
FORGE = Path(os.environ.get("Q9_FORGE_ROOT", str(REPO.parent)))
KERNEL = FORGE / "Q9-OS/kernel/kernel_arm64"
DW_SERVER = FORGE / "DriveWire/swift/.build/release/drivewire-server"
QCC = REPO / "Q9-QCC/build/qcc"
QEMU = shutil.which("qemu-system-aarch64") or "/opt/homebrew/bin/qemu-system-aarch64"
PROMPT = b"q9> "
RUN_TIMEOUT = 60            # seconds for one test program inside the guest


def out_lines(text):
    """Non-empty lines of a program output, line ends normalized."""
    return [line.rstrip() for line in text.replace("\r", "\n").split("\n") if line.strip()]


def main():
    sources = [Path(a).resolve() for a in sys.argv[1:]]
    if not sources:
        print("usage: run_qemu.py test.c [more.c ...]")
        return 2
    for req in (QCC, KERNEL / "build.sh", DW_SERVER, Path(QEMU)):
        if not req.exists():
            print(f"SKIP: missing prerequisite {req}")
            return 77
    if shutil.which("cc") is None:
        print("SKIP: no host C compiler (cc) for the oracle")
        return 77

    tmp = Path(tempfile.mkdtemp(prefix="qclib-arm64-"))
    try:
        # 1. Host oracle and target build of every source
        expected = {}
        share = tmp / "rfm"
        cmds = share / "DD/CMDS"
        cmds.mkdir(parents=True)
        for i, src in enumerate(sources):
            host = tmp / f"host{i}"
            if subprocess.run(["cc", "-w", "-O1", "-fno-builtin", "-o", str(host), str(src)]).returncode != 0:
                print(f"ERROR: host cc failed for {src}")
                return 2
            run = subprocess.run([str(host)], capture_output=True, text=True)
            if run.returncode != 0:
                print(f"ERROR: host run failed for {src}")
                return 2
            expected[src] = out_lines(run.stdout)
            mod = cmds / f"qclib_t{i}"
            if subprocess.run([str(QCC), "--target", "Q9-ARM64", "-mcpu=cortex-a72", "-o", str(mod), str(src)],
                              cwd=str(REPO / "Q9-QCC"), stdout=subprocess.DEVNULL).returncode != 0:
                print(f"ERROR: qcc failed for {src}")
                return 1
            mod.chmod(0o755)

        # 2. Kernel and RFM root (Q9-OS stays untouched: the build goes to tmp)
        kbuild = tmp / "kbuild"
        kbuild.mkdir()
        env = {**os.environ, "PATH": "/opt/homebrew/opt/llvm/bin:/opt/homebrew/bin:" + os.environ.get("PATH", "")}
        subprocess.run(["sh", str(KERNEL / "build.sh"), str(kbuild)], check=True, env=env,
                       stdout=subprocess.DEVNULL)
        subprocess.run(["python3", str(KERNEL / "system_image.py"), str(kbuild), str(share)], check=True,
                       stdout=subprocess.DEVNULL)

        # 3. DriveWire server and QEMU
        with socket.socket() as s:
            s.bind(("127.0.0.1", 0))
            port = s.getsockname()[1]
        dw_log = (tmp / "dw.log").open("wb")
        dw = subprocess.Popen([str(DW_SERVER), "--tcp-port", str(port), "--rfm-root", str(share)],
                              stdout=dw_log, stderr=subprocess.STDOUT)
        failed = 0
        try:
            for _ in range(100):
                try:
                    with socket.create_connection(("127.0.0.1", port), timeout=0.1):
                        break
                except OSError:
                    time.sleep(0.05)
            qemu = subprocess.Popen(
                [QEMU, "-machine", "virt,gic-version=2", "-accel", "tcg", "-cpu", "cortex-a72",
                 "-smp", "1", "-m", "128M", "-kernel", str(kbuild / "q9boot.elf"),
                 "-display", "none", "-monitor", "none", "-serial", "stdio",
                 "-global", "virtio-mmio.force-legacy=false", "-device", "virtio-serial-device",
                 "-chardev", f"socket,id=dw,host=127.0.0.1,port={port}",
                 "-device", "virtconsole,chardev=dw"],
                stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
            log = bytearray()
            sel = selectors.DefaultSelector()
            sel.register(qemu.stdout, selectors.EVENT_READ)

            def expect(marker, start, timeout):
                end = time.monotonic() + timeout
                while marker not in log[start:]:
                    if time.monotonic() > end:
                        raise TimeoutError(f"timeout waiting for {marker!r}; tail={bytes(log[-800:])!r}")
                    for key, _ in sel.select(0.1):
                        data = os.read(key.fd, 4096)
                        if not data:
                            raise RuntimeError("QEMU exited early")
                        log.extend(data)

            try:
                expect(PROMPT, 0, 30)
                for i, src in enumerate(sources):
                    pos = len(log)
                    qemu.stdin.write(f"qclib_t{i}\r".encode())
                    qemu.stdin.flush()
                    expect(PROMPT, pos, RUN_TIMEOUT)
                    text = bytes(log[pos:log.index(PROMPT, pos)]).decode("latin1", errors="replace")
                    got = out_lines(text)[1:]   # the first line is the echoed command
                    print(f"== {src.name}")
                    for line in got:
                        print("    " + line)
                    if got == expected[src]:
                        print("  *** IDENTICAL to the host run ***")
                    else:
                        failed += 1
                        print("  *** DIFFERS from the host run; host:")
                        for line in expected[src]:
                            print("    " + line)
            finally:
                qemu.terminate()
                try:
                    qemu.wait(timeout=3)
                except subprocess.TimeoutExpired:
                    qemu.kill()
                    qemu.wait()
        finally:
            dw.terminate()
            dw.wait()
            dw_log.close()
        return 1 if failed else 0
    finally:
        shutil.rmtree(tmp, ignore_errors=True)


if __name__ == "__main__":
    sys.exit(main())
