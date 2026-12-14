// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#pragma once

/** @file runtime.hpp
 * @brief Force-included into every C++ file (`-include`), ahead of every reloco header:
 * - `baremetal_panic` as reloco's `RELOCO_KERNEL_PANIC`, so that assertion failures in reloco, structo and microview
 *   end there;
 * - the board's clock as reloco's `instant::now()` (`RELOCO_INSTANT_CLOCK_TAG`): the generic counter, main.cpp;
 * - the raw console the runtime reports with.
 */

namespace reloco {
class duration;
template <typename Tag> struct instant_clock_traits;
} // namespace reloco

/** @brief `reloco::instant::now()` on this board: the time since boot from the generic counter. */
struct board_clock_tag {};
template <> struct reloco::instant_clock_traits<board_clock_tag> {
  static reloco::duration now() noexcept;
};
#define RELOCO_INSTANT_CLOCK_TAG ::board_clock_tag

extern "C"
    [[noreturn]] void baremetal_panic(const char *expression, const char *file, int line, const char *message) noexcept;
#define RELOCO_KERNEL_PANIC(expr, file, line, msg) ::baremetal_panic((expr), (file), (line), (msg))

namespace rt {
/** @brief Writes @p text to the PL011 directly, polling (for panics and faults, before or without the driver). */
void print(const char *text) noexcept;
void print_hex(unsigned long long value) noexcept;
/** @brief Powers QEMU off (PSCI `SYSTEM_OFF`, through HVC or SMC as the board's firmware takes it). */
[[noreturn]] void power_off() noexcept;
} // namespace rt
