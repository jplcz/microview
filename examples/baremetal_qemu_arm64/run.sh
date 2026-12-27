#!/bin/sh
# SPDX-FileCopyrightText: 2026 Jarosław Pelczar
#
# SPDX-License-Identifier: BSD-2-Clause
#
# Builds the bare-metal demo (into ./build) and boots it in QEMU with the UI in this terminal. Alt+X quits the demo
# and powers QEMU off; Ctrl+A then X stops QEMU at any time.
#
#   ./run.sh                                     # GICv3, Cortex-A53, started at EL1
#   ./run.sh -M virt,gic-version=2,virtualization=on -cpu cortex-a57    # any other board options

set -eu
here=$(cd "$(dirname "$0")" && pwd)
build="$here/build"
cmake -S "$here" -B "$build" -DCMAKE_TOOLCHAIN_FILE="$here/toolchain-aarch64.cmake" >/dev/null
cmake --build "$build" >/dev/null
[ "$#" -gt 0 ] || set -- -M virt,gic-version=3 -cpu cortex-a53
exec qemu-system-aarch64 "$@" -m 128 -nic none -nographic -no-reboot -kernel "$build/microview_demo.elf"
