#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 Jarosław Pelczar
#
# SPDX-License-Identifier: BSD-2-Clause
"""Boots the bare-metal demo in QEMU on a pseudo-terminal and checks it end to end, with no person at the keyboard:

1. the gallery draws, and asks the terminal for its size; the test answers 30 rows by 100 columns;
2. the screen is redrawn at that size;
3. keystrokes reach it and change the screen, within milliseconds: the UART's receive interrupt wakes the
   reactor (without it, input would only be read when some timer next wakes the loop, a fifth of a second later);
4. idle, QEMU uses little host CPU: the kernel sleeps in WFI instead of polling;
5. Alt+X quits, and the kernel powers QEMU off.

    ./smoke_test.py path/to/microview_demo.elf [qemu options...]

Exits 0 when every check passes.
"""

import os
import pty
import select
import subprocess
import sys
import time

elf = sys.argv[1]
extra = sys.argv[2:] or ["-M", "virt,gic-version=3", "-cpu", "cortex-a53"]
# No network card: the demo has no use for one, and the default one needs a boot ROM from a separate package.
cmd = ["qemu-system-aarch64", *extra, "-m", "128", "-nic", "none", "-nographic", "-no-reboot", "-kernel", elf]

master, slave = pty.openpty()
qemu = subprocess.Popen(cmd, stdin=slave, stdout=slave, stderr=slave, close_fds=True)
os.close(slave)
out = bytearray()
failures = 0


def read_for(seconds):
    end = time.monotonic() + seconds
    while time.monotonic() < end:
        ready, _, _ = select.select([master], [], [], max(0.0, end - time.monotonic()))
        if ready:
            try:
                chunk = os.read(master, 65536)
            except OSError:
                return
            if not chunk:
                return
            out.extend(chunk)


def wait_for(needle, seconds):
    end = time.monotonic() + seconds
    while needle not in out and time.monotonic() < end:
        read_for(0.05)
    return needle in out


def check(ok, what):
    global failures
    print(("  pass  " if ok else "  FAIL  ") + what)
    failures += 0 if ok else 1


def cpu_seconds(pid):
    with open(f"/proc/{pid}/stat") as f:
        fields = f.read().rsplit(")", 1)[1].split()
    return (int(fields[11]) + int(fields[12])) / os.sysconf("SC_CLK_TCK")  # utime + stime


print(" ".join(cmd))
check(wait_for(b"microview gallery", 10), "the gallery draws")
check(b"\x1b[6n" in out, "it asks the terminal for its size")
mark = len(out)
os.write(master, b"\x1b[30;100R")  # the cursor report: 30 rows, 100 columns
check(wait_for(b"\x1b[30;", 5) and len(out) > mark, "it redraws at 30 x 100")

read_for(1.0)
mark = len(out)
os.write(master, b"\t\t\x1b[C")  # Tab, Tab, Right: focus moves, a tab changes
read_for(1.0)
check(len(out) - mark > 100, f"keystrokes redraw the screen ({len(out) - mark} bytes)")

latencies = []
for key in [b"\t", b"\x1b[C", b"\t", b"\x1b[D", b"\t", b"\x1b[C", b"\t"]:
    read_for(0.3)
    sent = time.monotonic()
    os.write(master, key)
    ready, _, _ = select.select([master], [], [], 2.0)
    latencies.append((time.monotonic() - sent) * 1000 if ready else 2000.0)
latency = sorted(latencies)[len(latencies) // 2]
check(latency < 50, f"a keystroke redraws in {latency:.1f} ms (median of {len(latencies)})")

read_for(1.0)
before = cpu_seconds(qemu.pid)
read_for(3.0)
used = cpu_seconds(qemu.pid) - before
check(used < 0.6, f"idle for 3 s: QEMU used {used:.2f} s of CPU")

os.write(master, b"\x1bx")  # Alt+X
check(wait_for(b"microview: bye", 5), "Alt+X quits")
try:
    code = qemu.wait(timeout=5)
except subprocess.TimeoutExpired:
    qemu.kill()
    code = None
check(code == 0, f"the kernel powers QEMU off (exit status {code})")

if failures:
    print(f"the first output: {bytes(out[:400])!r}")
sys.exit(1 if failures else 0)
