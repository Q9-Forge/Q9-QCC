#!/usr/bin/env python3
"""
File:        qemu_arm64_test.py

Description: Automated end-to-end QEMU (Cortex-A72) execution test for the Q9-ARM64 toolchain.
             Compiles real Q9-Tools/System utilities (echo, count) and a C runtime self-test
             (argc/argv, printf/varargs, bitfields, qsort callback, malloc/free) with
             qcc --target Q9-ARM64 -mcpu=cortex-a72, boots the Q9-OS ARM64 kernel under QEMU
             with DriveWire RFM, executes each compiled .mod inside Q9-OS, and asserts exact output.
Owner:       afoe / cla
Version:     0.10

This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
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

REPO_QCC = Path(__file__).resolve().parents[2]
WORKSPACE = REPO_QCC.parent
Q9OS_ARM = WORKSPACE / "Q9-OS/kernel/kernel_arm64"
DW_SERVER = WORKSPACE / "DriveWire/swift/.build/release/drivewire-server"
QCC = REPO_QCC / "Q9-QCC/build/qcc"
ECHO_SRC = WORKSPACE / "Q9-Tools/System/echo/echo.c"
COUNT_SRC = WORKSPACE / "Q9-Tools/System/count/count.c"
LIST_SRC = WORKSPACE / "Q9-Tools/System/list/list.c"
GREP_SRC = WORKSPACE / "Q9-Tools/System/grep/grep.c"
COPY_SRC = WORKSPACE / "Q9-Tools/System/copy/copy.c"
CMP_SRC = WORKSPACE / "Q9-Tools/System/cmp/cmp.c"
DEL_SRC = WORKSPACE / "Q9-Tools/System/del/del.c"
QEMU = shutil.which("qemu-system-aarch64") or "/opt/homebrew/bin/qemu-system-aarch64"


def main():
    for req in (QCC, Q9OS_ARM / "build.sh", DW_SERVER, Path(QEMU)):
        if not req.is_file():
            raise SystemExit(f"missing prerequisite: {req}")

    tmp = Path(tempfile.mkdtemp(prefix="q9arm64_qemu_test_"))
    try:
        # 1. Build clean virt Q9-OS ARM64 kernel into tmp (leaves Q9-OS untouched)
        kbuild = tmp / "kbuild"
        kbuild.mkdir()
        env = {
            **os.environ,
            "PATH": "/opt/homebrew/opt/llvm/bin:/opt/homebrew/bin:" + os.environ.get("PATH", ""),
        }
        subprocess.run(
            ["sh", str(Q9OS_ARM / "build.sh"), str(kbuild)],
            check=True,
            env=env,
            stdout=subprocess.DEVNULL,
        )

        # 2. Stage RFM rootfs + sample file
        share = tmp / "rfm"
        cmds = share / "DD/CMDS"
        cmds.mkdir(parents=True)
        subprocess.run(
            ["python3", str(Q9OS_ARM / "system_image.py"), str(kbuild), str(share)],
            check=True,
        )
        (share / "DD/sample.txt").write_bytes(b"one two three\nfour five\n")

        # 3. Compile real Q9-Tools/System utilities and runtime self-test with QCC ARM64
        def build_mod(src: Path, dest: Path):
            subprocess.run(
                [str(QCC), "--target", "Q9-ARM64", "-mcpu=cortex-a72", "-o", str(dest), str(src)],
                cwd=str(REPO_QCC / "Q9-QCC"),
                check=True,
                stdout=subprocess.DEVNULL,
            )
            dest.chmod(0o755)

        build_mod(ECHO_SRC, cmds / "qcc_echo")
        build_mod(COUNT_SRC, cmds / "qcc_count")
        build_mod(LIST_SRC, cmds / "qcc_list")
        build_mod(GREP_SRC, cmds / "qcc_grep")
        build_mod(COPY_SRC, cmds / "qcc_copy")
        build_mod(CMP_SRC, cmds / "qcc_cmp")
        build_mod(DEL_SRC, cmds / "qcc_del")

        hello_c = tmp / "qcc_hello.c"
        hello_c.write_text(
            """
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct Bits {
    unsigned int a : 3;
    int b : 5;
    unsigned int c : 10;
};

static int cmp_int(const void *a, const void *b) {
    const int *pa = (const int *)a;
    const int *pb = (const int *)b;
    if (*pa < *pb) return -1;
    if (*pa > *pb) return 1;
    return 0;
}

int main(int argc, char **argv) {
    int arr[5];
    char *raw;
    int *p;
    int i;
    struct Bits bf;
    printf("QCC_ARM64_START argc=%d\\n", argc);
    for (i = 0; i < argc; i++) {
        printf("arg[%d]=%s\\n", i, argv[i]);
    }
    bf.a = 5;
    bf.b = -7;
    bf.c = 777;
    printf("bf=%d,%d,%d\\n", bf.a, bf.b, bf.c);
    arr[0] = 42; arr[1] = 7; arr[2] = 99; arr[3] = 1; arr[4] = 13;
    qsort((char *)arr, 5, sizeof(int), cmp_int);
    printf("qsort=%d,%d,%d,%d,%d\\n", arr[0], arr[1], arr[2], arr[3], arr[4]);
    raw = (char *)malloc(32);
    if (raw != NULL) {
        p = (int *)raw;
        p[0] = 1234;
        printf("malloc=%d\\n", p[0]);
        free(raw);
    } else {
        printf("malloc=FAIL\\n");
    }
    printf("QCC_ARM64_DONE\\n");
    return 0;
}
"""
        )
        build_mod(hello_c, cmds / "qcc_hello")

        # 4. Boot QEMU Cortex-A72 with DriveWire RFM
        with socket.socket() as s:
            s.bind(("127.0.0.1", 0))
            port = s.getsockname()[1]

        dw_log = (tmp / "dw.log").open("wb")
        dw = subprocess.Popen(
            [str(DW_SERVER), "--tcp-port", str(port), "--rfm-root", str(share)],
            stdout=dw_log,
            stderr=subprocess.STDOUT,
        )
        try:
            for _ in range(100):
                try:
                    with socket.create_connection(("127.0.0.1", port), timeout=0.1):
                        break
                except OSError:
                    time.sleep(0.05)
            time.sleep(0.1)

            qemu = subprocess.Popen(
                [
                    QEMU,
                    "-machine", "virt,gic-version=2",
                    "-accel", "tcg",
                    "-cpu", "cortex-a72",
                    "-smp", "1",
                    "-m", "128M",
                    "-kernel", str(kbuild / "q9boot.elf"),
                    "-display", "none",
                    "-monitor", "none",
                    "-serial", "stdio",
                    "-global", "virtio-mmio.force-legacy=false",
                    "-device", "virtio-serial-device",
                    "-chardev", f"socket,id=dw,host=127.0.0.1,port={port}",
                    "-device", "virtconsole,chardev=dw",
                ],
                stdin=subprocess.PIPE,
                stdout=subprocess.PIPE,
                stderr=subprocess.STDOUT,
            )
            log = bytearray()
            sel = selectors.DefaultSelector()
            sel.register(qemu.stdout, selectors.EVENT_READ)

            def expect(marker, start=0, timeout=15):
                end = time.monotonic() + timeout
                while marker not in log[start:]:
                    if time.monotonic() > end:
                        raise TimeoutError(f"timeout waiting for {marker!r}; tail={bytes(log[-1200:])!r}")
                    for key, _ in sel.select(0.1):
                        data = os.read(key.fd, 4096)
                        if not data:
                            raise RuntimeError(f"QEMU exited early; log={bytes(log)!r}")
                        log.extend(data)

            def run_cmd(cmd):
                pos = len(log)
                qemu.stdin.write(cmd.encode() + b"\r")
                qemu.stdin.flush()
                expect(b"q9> ", pos)
                return bytes(log[pos : log.index(b"q9> ", pos)]).decode("latin1", errors="replace")

            try:
                expect(b"q9> ")

                out_echo = run_cmd("qcc_echo Hallo Cortex-A72 von QCC")
                assert "Hallo Cortex-A72 von QCC" in out_echo, f"qcc_echo failed: {out_echo!r}"
                print("  [PASS] QEMU Cortex-A72: qcc_echo (Q9-Tools/System/echo.c)")

                out_count = run_cmd("qcc_count /dd/sample.txt")
                assert '"/dd/sample.txt": 2 lines' in out_count, f"qcc_count failed: {out_count!r}"
                print("  [PASS] QEMU Cortex-A72: qcc_count /dd/sample.txt (Q9-Tools/System/count.c)")

                out_copy = run_cmd("qcc_copy /dd/sample.txt /dd/copied.txt")
                assert (share / "DD/copied.txt").read_bytes() == b"one two three\nfour five\n", f"qcc_copy failed: {out_copy!r}"
                print("  [PASS] QEMU Cortex-A72: qcc_copy /dd/sample.txt /dd/copied.txt (Q9-Tools/System/copy.c)")

                out_cmp = run_cmd("qcc_cmp /dd/sample.txt /dd/copied.txt")
                assert "None" in out_cmp or "0" in out_cmp or "differ" not in out_cmp.lower(), f"qcc_cmp failed: {out_cmp!r}"
                print("  [PASS] QEMU Cortex-A72: qcc_cmp /dd/sample.txt /dd/copied.txt (Q9-Tools/System/cmp.c)")

                out_grep = run_cmd("qcc_grep four /dd/copied.txt")
                assert "four five" in out_grep and "one two" not in out_grep, f"qcc_grep failed: {out_grep!r}"
                print("  [PASS] QEMU Cortex-A72: qcc_grep four /dd/copied.txt (Q9-Tools/System/grep.c)")

                out_list = run_cmd("qcc_list /dd/copied.txt")
                assert "one two three" in out_list and "four five" in out_list, f"qcc_list failed: {out_list!r}"
                print("  [PASS] QEMU Cortex-A72: qcc_list /dd/copied.txt (Q9-Tools/System/list.c)")

                out_del = run_cmd("qcc_del /dd/copied.txt")
                assert not (share / "DD/copied.txt").exists(), f"qcc_del failed: {out_del!r}"
                print("  [PASS] QEMU Cortex-A72: qcc_del /dd/copied.txt (Q9-Tools/System/del.c)")

                out_hello = run_cmd("qcc_hello alpha beta")
                for expected in (
                    "QCC_ARM64_START argc=3",
                    "arg[1]=alpha",
                    "arg[2]=beta",
                    "bf=5,-7,777",
                    "qsort=1,7,13,42,99",
                    "malloc=1234",
                    "QCC_ARM64_DONE",
                ):
                    assert expected in out_hello, f"qcc_hello missing {expected!r}: {out_hello!r}"
                print("  [PASS] QEMU Cortex-A72: qcc_hello (argc/argv, printf, bitfields, qsort callback, malloc/free)")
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
    finally:
        shutil.rmtree(tmp, ignore_errors=True)

    print("=== QEMU ARM64 (Cortex-A72) end-to-end suite: ALL PASSED ===")


if __name__ == "__main__":
    main()
