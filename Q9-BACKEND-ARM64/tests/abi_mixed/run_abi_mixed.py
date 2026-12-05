#!/usr/bin/env python3
"""
File:        run_abi_mixed.py

Description: Mixed QCC/clang ABI test on Q9 ARM64 (QEMU, Cortex-A72). Compiles abi_cases.c and
             abi_idref.c twice, with QCC (functions q_*) and with clang (functions c_*), links both
             with the clang driver abi_driver.c into one module "abimix", boots the Q9 ARM64
             kernel under QEMU with DriveWire RFM and runs every case as its own command, so a
             crash in one case does not hide the others.

             QCC code reaches the module through its assembler output (qcc -S), which clang
             assembles; the module is then linked and packaged exactly like the clang commands
             of the kernel build (ld.lld, shared_program.ld, shared_module.build_shared).

             The test is the acceptance test for LP64/AAPCS64 in QCC: until that work is done,
             many cases are expected to fail. Exit status 0 only when every case passes.

             Usage: run_abi_mixed.py [--keep] [case ...]
             Environment: Q9_FORGE_ROOT (workspace, default: parent of the Q9-QCC checkout),
                          Q9_TOOLS_ROOT (Q9-Tools checkout),
                          Q9_QEMU_EXTRA (extra QEMU options, e.g. "-d int -D qemu.log").
Owner:       afoe / cla
Version:     0.10

This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.

Edition History
---------+-----+--------------------------------------------------------------------------+------
Date     | Ver.| Description                                                              | By
---------+-----+--------------------------------------------------------------------------+------
26-12-05 | 0.10| Initial version                                                          | ada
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

HERE = Path(__file__).resolve().parent
REPO_QCC = HERE.parents[2]
# Q9-Forge workspace with Q9-OS, Q9-Tools and DriveWire; Q9_FORGE_ROOT overrides it for worktrees.
WORKSPACE = Path(os.environ.get("Q9_FORGE_ROOT", REPO_QCC.parent))
Q9OS_ARM = WORKSPACE / "Q9-OS/kernel/kernel_arm64"
TOOLS_ROOT = Path(os.environ.get("Q9_TOOLS_ROOT", WORKSPACE / "Q9-Tools"))
PORT = TOOLS_ROOT / "ports/arm64"
DW_SERVER = WORKSPACE / "DriveWire/swift/.build/release/drivewire-server"
QCC = REPO_QCC / "Q9-QCC/build/qcc"
QEMU = shutil.which("qemu-system-aarch64") or "/opt/homebrew/bin/qemu-system-aarch64"
LLVM_BIN = "/opt/homebrew/opt/llvm/bin"
MODULE_NAME = "abimix"

# Seconds to wait for the shell prompt after boot and after each command.
BOOT_TIMEOUT = 30
COMMAND_TIMEOUT = 15

# Stack size of the test module in bytes.
STACK_SIZE = 65536

# Bytes of log shown when a case gives no result line.
LOG_TAIL = 400

# Flags of the kernel build for command modules (tools_build_modules.py), without
# -mgeneral-regs-only for the test sources, which use floating point. No vectorizing: vector
# constants are loaded with 128-bit LDR relocations, which the kernel packager does not accept.
BASE_FLAGS = ["--target=aarch64-none-elf", "-mcpu=cortex-a72", "-std=c11", "-O2", "-g",
              "-ffreestanding", "-fno-builtin", "-fno-stack-protector", "-fpie",
              "-fvisibility=hidden", "-fno-jump-tables", "-mstrict-align",
              "-fno-vectorize", "-fno-slp-vectorize",
              "-Wall", "-Wextra", "-Werror", "-ffixed-x28"]
RUNTIME_FLAGS = BASE_FLAGS + ["-mgeneral-regs-only"]
PORT_FLAGS = ["-D__Q9_ARM64__=1", "-I" + str(PORT / "include"), "-I" + str(Q9OS_ARM)]


def run(cmd, **kw):
    """Runs a command and stops the test with its output when it fails."""
    res = subprocess.run([str(c) for c in cmd], capture_output=True, text=True, **kw)
    if res.returncode != 0:
        raise SystemExit(f"command failed: {' '.join(str(c) for c in cmd)}\n{res.stdout}{res.stderr}")
    return res


def qcc_object(src: Path, obj: Path, clang: str) -> bool:
    """Compiles src with QCC to assembler and assembles it with clang. False if QCC refuses it."""
    asm = obj.with_suffix(".s")
    res = subprocess.run(
        [str(QCC), "--target", "Q9-ARM64", "-mcpu=cortex-a72", "-DABI_SIDE_QCC", "-I" + str(HERE),
         "-S", "-o", str(asm), str(src)],
        cwd=str(REPO_QCC / "Q9-QCC"), capture_output=True, text=True)
    if res.returncode != 0:
        print(f"  [NOTE] QCC cannot compile {src.name}: {(res.stdout + res.stderr).strip()}")
        return False
    run([clang, "--target=aarch64-none-elf", "-c", asm, "-o", obj])
    return True


def build_module(work: Path, clang: str) -> Path:
    """Builds the abimix module from QCC and clang objects and returns its path."""
    ld = shutil.which("ld.lld") or "ld.lld"
    objs = []

    def cc(src, obj, flags):
        run([clang, *flags, "-c", src, "-o", obj])
        objs.append(obj)

    cc(Q9OS_ARM / "programs/start.S", work / "start.o", RUNTIME_FLAGS)
    cc(HERE / "abi_driver.c", work / "driver.o", BASE_FLAGS + PORT_FLAGS + ["-I" + str(HERE)])
    cc(HERE / "abi_cases.c", work / "cases_clang.o", BASE_FLAGS + ["-I" + str(HERE)])
    cc(HERE / "abi_idref.c", work / "idref_clang.o", BASE_FLAGS + ["-I" + str(HERE)])

    if not qcc_object(HERE / "abi_cases.c", work / "cases_qcc.o", clang):
        raise SystemExit("QCC must compile abi_cases.c; the test cannot run without it")
    objs.append(work / "cases_qcc.o")
    if qcc_object(HERE / "abi_idref.c", work / "idref_qcc.o", clang):
        objs.append(work / "idref_qcc.o")
    else:
        cc(HERE / "abi_idref_stub.c", work / "idref_stub.o", BASE_FLAGS + ["-I" + str(HERE)])

    cc(PORT / "start.c", work / "crt.o", RUNTIME_FLAGS + PORT_FLAGS + [f'-DQ9A_TOOL_NAME="{MODULE_NAME}"'])
    cc(PORT / "runtime.c", work / "runtime.o", RUNTIME_FLAGS + PORT_FLAGS)
    name_asm = work / "name.S"
    name_asm.write_text('.section .rodata.module_name, "a"\n.global q9a_module_name\n'
                        f'q9a_module_name:\n.asciz "{MODULE_NAME}"\n')
    cc(name_asm, work / "name.o", RUNTIME_FLAGS)

    elf = work / f"{MODULE_NAME}.elf"
    run([ld, "-m", "aarch64elf", "-static", "--emit-relocs", "--no-relax",
         "-T", Q9OS_ARM / "programs/shared_program.ld", "-o", elf, *objs])

    sys.path.insert(0, str(Q9OS_ARM))
    from shared_module import build_shared  # noqa: E402  (kernel packager)
    nm = shutil.which("llvm-nm") or "llvm-nm"
    rows = run([nm, "-n", elf]).stdout.splitlines()
    symbols = {r.split()[2]: int(r.split()[0], 16) for r in rows if len(r.split()) == 3}
    module = work / f"{MODULE_NAME}.mod"
    module.write_bytes(build_shared(elf.read_bytes(), symbols["q9a_module_name"], stack_size=STACK_SIZE))
    return module


class Q9Machine:
    """QEMU with the Q9 ARM64 kernel and a DriveWire RFM share; runs shell commands."""

    def __init__(self, kbuild: Path, share: Path, work: Path):
        with socket.socket() as s:
            s.bind(("127.0.0.1", 0))
            port = s.getsockname()[1]
        self.dw_log = (work / "dw.log").open("wb")
        self.dw = subprocess.Popen([str(DW_SERVER), "--tcp-port", str(port), "--rfm-root", str(share)],
                                   stdout=self.dw_log, stderr=subprocess.STDOUT)
        for _ in range(100):
            try:
                with socket.create_connection(("127.0.0.1", port), timeout=0.1):
                    break
            except OSError:
                time.sleep(0.05)
        self.qemu = subprocess.Popen(
            [QEMU, "-machine", "virt,gic-version=2", "-accel", "tcg", "-cpu", "cortex-a72",
             "-smp", "1", "-m", "128M", "-kernel", str(kbuild / "q9boot.elf"),
             "-display", "none", "-monitor", "none", "-serial", "stdio",
             "-global", "virtio-mmio.force-legacy=false",
             "-device", "virtio-serial-device",
             "-chardev", f"socket,id=dw,host=127.0.0.1,port={port}",
             "-device", "virtconsole,chardev=dw",
             *os.environ.get("Q9_QEMU_EXTRA", "").split()],
            stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        self.log = bytearray()
        self.sel = selectors.DefaultSelector()
        self.sel.register(self.qemu.stdout, selectors.EVENT_READ)
        self.expect(b"q9> ", 0, BOOT_TIMEOUT)

    def expect(self, marker, start, timeout):
        end = time.monotonic() + timeout
        while marker not in self.log[start:]:
            if time.monotonic() > end:
                raise TimeoutError(bytes(self.log[-LOG_TAIL:]).decode("latin1", errors="replace"))
            for key, _ in self.sel.select(0.1):
                data = os.read(key.fd, 4096)
                if not data:
                    raise RuntimeError("QEMU exited: " + bytes(self.log[-LOG_TAIL:]).decode("latin1", errors="replace"))
                self.log.extend(data)

    def command(self, cmd):
        pos = len(self.log)
        self.qemu.stdin.write(cmd.encode() + b"\r")
        self.qemu.stdin.flush()
        self.expect(b"q9> ", pos, COMMAND_TIMEOUT)
        return bytes(self.log[pos:self.log.index(b"q9> ", pos)]).decode("latin1", errors="replace")

    def close(self):
        self.qemu.terminate()
        try:
            self.qemu.wait(timeout=3)
        except subprocess.TimeoutExpired:
            self.qemu.kill()
            self.qemu.wait()
        self.dw.terminate()
        self.dw.wait()
        self.dw_log.close()


def lines_of(text):
    return [line.strip() for line in text.replace("\r", "\n").split("\n") if line.strip()]


def main():
    args = sys.argv[1:]
    keep = "--keep" in args
    wanted = [a for a in args if a != "--keep"]
    os.environ["PATH"] = LLVM_BIN + ":/opt/homebrew/bin:" + os.environ.get("PATH", "")
    clang = shutil.which("clang") or "clang"
    for req in (QCC, Q9OS_ARM / "build.sh", DW_SERVER, Path(QEMU), PORT / "runtime.c"):
        if not Path(req).is_file():
            raise SystemExit(f"missing prerequisite: {req}")

    work = Path(tempfile.mkdtemp(prefix="q9_abi_mixed_"))
    try:
        kbuild = work / "kbuild"
        kbuild.mkdir()
        run(["sh", Q9OS_ARM / "build.sh", kbuild], env={**os.environ, "Q9_TOOLS_ROOT": str(TOOLS_ROOT)})
        share = work / "rfm"
        (share / "DD/CMDS").mkdir(parents=True)
        run(["python3", Q9OS_ARM / "system_image.py", kbuild, share])

        module = build_module(work, clang)
        target = share / "DD/CMDS" / MODULE_NAME
        shutil.copyfile(module, target)
        target.chmod(0o755)

        machine = Q9Machine(kbuild, share, work)
        results = {}
        try:
            listing = lines_of(machine.command(f"{MODULE_NAME} -l"))
            names = [line.split()[1] for line in listing if line.startswith("CASE ")]
            if not names:
                raise SystemExit("abimix -l gave no cases:\n" + "\n".join(listing))
            if wanted:
                names = [n for n in names if n in wanted]
            for name in names:
                try:
                    out = lines_of(machine.command(f"{MODULE_NAME} {name}"))
                except (TimeoutError, RuntimeError) as err:
                    results[name] = f"FAIL {name} no prompt after the case: {str(err)[-LOG_TAIL:]!r}"
                    break
                line = next((x for x in out if x.split()[:2] in (["PASS", name], ["FAIL", name])), None)
                results[name] = line or f"FAIL {name} no result line: {' | '.join(out)[-LOG_TAIL:]}"
        finally:
            machine.close()

        passed = 0
        for name in names:
            line = results.get(name, f"FAIL {name} not run")
            print("  " + line)
            passed += line.startswith("PASS")
        print(f"ABI mixed QCC/clang: {passed} of {len(names)} cases pass")
        return 0 if passed == len(names) else 1
    finally:
        if keep:
            print(f"work directory kept: {work}")
        else:
            shutil.rmtree(work, ignore_errors=True)


if __name__ == "__main__":
    sys.exit(main())
