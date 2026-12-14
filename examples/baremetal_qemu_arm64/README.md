<!--
SPDX-FileCopyrightText: 2026 Jarosław Pelczar

SPDX-License-Identifier: BSD-2-Clause
-->

# `baremetal_qemu_arm64`

microview's widget gallery (`examples/gallery.hpp`) as a bare-metal kernel for QEMU's arm64 `virt` board, with no
OS. The UI goes out over the PL011 serial port as ANSI escape sequences. QEMU's `-nographic` console passes those to
your terminal, so you get the full UI there, mouse included.

It is a standalone CMake project with its own toolchain file, not part of the main build.

## Running

Needs:
- `aarch64-linux-gnu-g++` and `qemu-system-aarch64`;
- checkouts of `reloco`, `microfmt` and `structo` next to `microview`, or `-DRELOCO_INCLUDE_DIR=...`,
  `-DMICROFMT_INCLUDE_DIR=...` and `-DSTRUCTO_INCLUDE_DIR=...`.

```sh
./run.sh                                              # builds into ./build, boots GICv3 / Cortex-A53 at EL1
./run.sh -M virt,gic-version=2,virtualization=on -cpu cortex-a57    # other board options
```

Alt+X quits the gallery and powers QEMU off. Ctrl+A then X stops QEMU at any time.

`smoke_test.py` checks the kernel without anyone at the keyboard. It boots the kernel on a pseudo-terminal and checks:
- the gallery draws, and is redrawn at the size the "terminal" reports;
- keystrokes redraw the screen within milliseconds;
- QEMU uses almost no host CPU while the UI is idle;
- Alt+X powers QEMU off.

```sh
./smoke_test.py build/microview_demo.elf [qemu options...]
```

## How it works

The application runs exactly as on Linux: `microview::io_driver` on a `reloco::io` reactor. The difference is the
reactor's platform. It is structo's `bare_metal_platform<board_os>`, and `board_os` (`main.cpp`) describes this board:

| `board_os` | On this board |
|---|---|
| `now()` | The generic counter (`CNTVCT_EL0`), through `structo::arch::arm::generic_counter`; it is also `reloco::instant::now()` (`runtime.hpp`) and the backend's clock. |
| `save_irqs()` / `restore_irqs()` | `DAIF` |
| `wait_for_interrupt()` | `WFI`, called with interrupts masked; a pending interrupt ends it. Before sleeping it unmasks the UART's receive interrupt again. |
| `arm_wakeup(at)` / `disarm_wakeup()` | The EL1 virtual timer (`structo::arch::arm::generic_timer`, PPI 27), one-shot at the reactor's next deadline: view timers, animations, the escape-key timeout. |

Input travels like this:
1. A byte arrives and the PL011 raises its receive interrupt (SPI 1, INTID 33).
2. structo's GIC driver dispatches it to the handler. The interrupt is level-triggered, so the handler masks it
   until the loop next goes idle.
3. The handler calls `structo_uart_backend::rx_interrupt()`, which posts to the reactor.
4. The reactor wakes, and `io_driver` reads the bytes and redraws.

Between events nothing runs: the CPU sleeps until the next byte or deadline.

The GIC is GICv2 or GICv3, whichever the board has (found from the distributor's ID registers), driven in the
Non-secure world through `hw::irqc_ref`.

The kernel starts at EL1, or at EL2 with `virtualization=on`. At EL2, `start.S` lets EL1 use the physical timer,
enables the GICv3 system registers for EL1, and drops to EL1. EL3 (`secure=on`) is not supported: there is no
Secure firmware to hand the interrupts to the Non-secure world.

## Files

- `start.S`: entry, the drop from EL2 to EL1, FPU on, the vector table. The IRQ entry saves the general and all the
  vector registers.
- `main.cpp`: the board, namely the PL011, GIC, counter and timer drivers, `board_os` and the interrupt handlers. It
  then runs the gallery.
- `runtime.hpp`, force-included: panics and reloco's clock.
- `runtime.cpp`:
  - global constructors;
  - `operator new` and reloco's default allocator, on one 16 MiB TLSF heap (`reloco::tlsf_allocator`);
  - the C++ ABI stubs;
  - panic and fault reports;
  - power-off through PSCI.
- `linker.ld`: the kernel at `0x4010'0000` in QEMU's RAM.
- `memcpy`, `memset` and friends come from the FreeBSD routines that structo's bare-metal examples vendor.

Two parts of the gallery need an OS:
- the Terminal page runs its terminal emulator with a local echo, since there is no shell to start;
- the file dialog is left out.

The build defines `MICROVIEW_HAS_POSIX`, `MICROVIEW_HAS_FILE_DIALOG` and `MICROVIEW_HAS_DOCUMENT_FILE` to 0, because
the cross toolchain has the POSIX headers.
