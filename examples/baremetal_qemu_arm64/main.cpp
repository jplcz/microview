// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

/** @file main.cpp
 * @brief microview's widget gallery as a bare-metal kernel for QEMU's arm64 virt board.
 *
 * The UI goes over the PL011 serial port (`structo_uart_backend`: ANSI escape sequences, so QEMU's `-nographic`
 * console shows it in the host terminal, mouse included). It runs as on any OS, from a `reloco::io` reactor through
 * microview's `io_driver`, on structo's `bare_metal_platform`, whose `board_os` traits are this board:
 * - time is the generic counter (`CNTVCT_EL0`);
 * - the loop sleeps in WFI with interrupts masked, the pending interrupt ends the sleep;
 * - a timer deadline (view timers, animations, the escape timeout) arms the EL1 virtual timer (PPI 27) one-shot;
 * - the UART's receive interrupt (SPI 1, INTID 33) tells the backend (`rx_interrupt`), which wakes the reactor.
 * Between events nothing runs: the CPU sleeps until the next keystroke or deadline. Interrupts go through structo's
 * GIC driver, GICv2 or GICv3 as the board has. Alt+X quits, and the kernel powers QEMU off.
 */

#include "examples/gallery.hpp"

#include <microview/backends/structo_uart.hpp>
#include <microview/io.hpp>

#include <structo/arch/arm/generic_timer.hpp>
#include <structo/arch/arm/gicv2.hpp>
#include <structo/arch/arm/gicv3.hpp>
#include <structo/arch/arm/uart_pl011.hpp>
#include <structo/arch/arm64/generic_timer_regs.hpp>
#include <structo/arch/arm64/gicv3_cpu_interface.hpp>
#include <structo/hw/clock_ref.hpp>
#include <structo/hw/irqc_ref.hpp>
#include <structo/hw/timer_ref.hpp>
#include <structo/hw/uart_ref.hpp>
#include <structo/io/bare_metal_platform.hpp>
#include <structo/mmio_space.hpp>

#include <reloco/io/reactor.hpp>

#include <cstdint>

namespace rt {
extern bool psci_smc;
}

namespace {

namespace arm = structo::arch::arm;
namespace arm64 = structo::arch::arm64;
namespace gic = structo::arch::arm::gic;
using structo::hw::irq_config;
using structo::hw::irq_map_data;
using structo::hw::irq_polarity;
using structo::hw::irq_source;
using structo::hw::irq_trigger;
using structo::hw::irqc_ref;

// ---- the board: QEMU virt ----------------------------------------------------------------------------------------

constexpr std::uintptr_t uart_base = 0x0900'0000;
constexpr std::uint32_t uart_clock_hz = 24'000'000;
constexpr std::uint32_t uart_intid = 33; // SPI 1
constexpr std::uintptr_t gic_base = 0x0800'0000;
constexpr std::uint64_t gicc_offset = 0x1'0000; // GICv2 CPU interface
constexpr std::uint64_t gicr_offset = 0xA'0000; // GICv3 redistributors

// PL011 interrupt registers the driver (polled-only) leaves alone.
constexpr std::uint32_t uart_imsc = 0x038;
constexpr std::uint32_t uart_icr = 0x044;
constexpr std::uint32_t uart_rxim = 1u << 4; // receive (FIFO at its trigger level)
constexpr std::uint32_t uart_rtim = 1u << 6; // receive timeout (data below the trigger level)

volatile std::uint32_t &uart_reg(std::uint32_t offset) noexcept {
  return *reinterpret_cast<volatile std::uint32_t *>(uart_base + offset);
}

structo::mmio_space_backend uart_window(reinterpret_cast<void *>(uart_base), 0x1000);
arm::pl011_uart pl011{structo::io_space_ref<structo::device_io_space>(uart_window)};

structo::mmio_space_backend gic_window(reinterpret_cast<void *>(gic_base), 0x100'0000);
structo::io_space_ref<structo::device_io_space> gic_regs(gic_window);
arm::gicv2<> gic_v2(gic_regs, 0, gicc_offset);
arm::gicv3<arm64::gicv3_cpu_interface> gic_v3(gic_regs, 0, gicr_offset, arm64::gicv3_cpu_interface());
reloco::array<gic::line, 1024> gic_lines;
reloco::array<arm::gicv3_cpu, 1> gic_cpus{};
int gic_version = 0;

arm::generic_counter<arm64::virtual_counter> counter;
arm::generic_timer<arm64::el1_virtual_timer> wakeup_timer;

// ---- interrupts --------------------------------------------------------------------------------------------------

microview::structo_uart_backend *console = nullptr;

void on_wakeup(irq_source &) noexcept { (void)wakeup_timer.handle_interrupt(); }

/** The receive interrupt: masked until the loop has read the FIFO and goes idle again (it is level-triggered). */
void on_uart(irq_source &) noexcept {
  uart_reg(uart_imsc) = 0;
  uart_reg(uart_icr) = uart_rxim | uart_rtim;
  if (console != nullptr)
    console->rx_interrupt();
}

void halt(const char *why) noexcept {
  rt::print(why);
  rt::print("\n");
  rt::power_off();
}

int detect_gic_version() noexcept {
  const auto pidr2 = [](std::uint32_t offset) {
    return *reinterpret_cast<volatile std::uint32_t *>(gic_base + offset);
  };
  const std::uint32_t v2rev = gic::gicd::arch_rev(pidr2(gic::gicd::pidr2_v2));
  if (v2rev == 1 || v2rev == 2)
    return 2;
  const std::uint32_t v3rev = gic::gicd::arch_rev(pidr2(gic::gicd::pidr2_v3));
  return (v3rev == 3 || v3rev == 4) ? 3 : 0;
}

/** The GIC this board has, in the Non-secure world, as an `irqc_ref`. */
irqc_ref init_gic() noexcept {
  gic_version = detect_gic_version();
  gic::config cfg;
  cfg.security = gic::world::non_secure;
  const reloco::span<gic::line> lines(gic_lines.data(), gic_lines.size());
  if (gic_version == 2) {
    const auto info = gic_v2.probe();
    if (!info || info->lines > lines.size() || !gic_v2.try_init(cfg, lines.subspan(0, info->lines)))
      halt("GICv2 init failed");
    return irqc_ref(gic_v2);
  }
  if (gic_version == 3) {
    const auto info = gic_v3.probe();
    if (!info || info->line_slots() > lines.size() ||
        !gic_v3.try_init(cfg, {lines.subspan(0, info->line_slots()),
                               reloco::span<arm::gicv3_cpu>(gic_cpus.data(), gic_cpus.size())}))
      halt("GICv3 init failed");
    return irqc_ref(gic_v3);
  }
  halt("no GIC found");
  return irqc_ref(gic_v3);
}

constexpr std::uint64_t nanos_per_sec = 1'000'000'000;

} // namespace

/** @brief `reloco::instant::now()`: the generic counter (runtime.hpp makes it reloco's clock). */
reloco::duration reloco::instant_clock_traits<board_clock_tag>::now() noexcept {
  const std::uint64_t c = counter.now();
  const std::uint64_t hz = counter.frequency_hz();
  return reloco::duration::from_secs(c / hz) + reloco::duration::from_nanos((c % hz) * nanos_per_sec / hz);
}

/** @brief The board as `bare_metal_platform` wants it. */
struct board_os {
  using irq_flags = std::uint64_t;

  static reloco::instant now() noexcept { return reloco::instant::now(); }
  static irq_flags save_irqs() noexcept {
    irq_flags f;
    asm volatile("mrs %0, daif; msr daifset, #2" : "=r"(f)::"memory");
    return f;
  }
  static void restore_irqs(irq_flags f) noexcept { asm volatile("msr daif, %0; isb" ::"r"(f) : "memory"); }
  /** Masked. The receive interrupt is unmasked again first (its handler masked it): input that came meanwhile, or
   * comes now, keeps the interrupt pending, and a pending interrupt ends WFI. */
  static void wait_for_interrupt() noexcept {
    uart_reg(uart_imsc) = uart_rxim | uart_rtim;
    asm volatile("dsb sy; wfi" ::: "memory");
  }
  static void arm_wakeup(reloco::instant at) noexcept {
    const reloco::duration d = at.duration_since(reloco::instant());
    const std::uint64_t hz = counter.frequency_hz();
    (void)wakeup_timer.start_at(d.as_secs() * hz + std::uint64_t{d.subsec_nanos()} * hz / nanos_per_sec);
  }
  static void disarm_wakeup() noexcept { (void)wakeup_timer.cancel(); }
};

namespace {
using reactor = reloco::io::basic_reactor<structo::io::bare_metal_platform<board_os>>;
} // namespace

extern "C" void irq_entry() {
  if (gic_version == 2)
    (void)gic_v2.dispatch();
  else
    (void)gic_v3.dispatch();
}

extern "C" void kmain(unsigned long boot_el) {
  rt::psci_smc = boot_el == 2;
  pl011.set_clock_hz(uart_clock_hz);
  structo::hw::uart_config line;
  line.baud_rate = 115200;
  if (!pl011.configure(line))
    halt("PL011 configure failed");

  if (!counter.try_init())
    halt("no generic counter frequency");
  structo::hw::clock_ref clock(counter);
  static structo::hw::clock_reader clock_reader(clock);

  irqc_ref pic = init_gic();
  const irq_config level{irq_trigger::level, irq_polarity::active_high};
  auto timer_src = pic.map_intr(irq_map_data::from_gsi(arm::default_ppi(arm::generic_timer_kind::el1_virtual)));
  auto uart_src = pic.map_intr(irq_map_data::from_gsi(uart_intid));
  if (!timer_src || !uart_src || !wakeup_timer.try_init() ||
      !pic.setup_intr(*timer_src, wakeup_timer.interrupt_config(), on_wakeup) ||
      !pic.setup_intr(*uart_src, level, on_uart))
    halt("interrupt setup failed");
  asm volatile("msr daifclr, #2; isb" ::: "memory");

  microview::structo_uart_options options;
  options.clock = &clock_reader;
  options.rx_interrupt = true;
  static microview::structo_uart_backend serial(structo::hw::uart_ref(pl011), options);
  console = &serial;

  static gallery::gallery_app app(serial);
  static reactor loop;
  if (!loop.open())
    halt("cannot open the reactor");
  static microview::io_driver<reactor> ui(app, loop);
  const bool ok = ui.start() && loop.run(); // until the application quits

  asm volatile("msr daifset, #2" ::: "memory");
  rt::print(ok ? "\x1b[0m\nmicroview: bye\n" : "\x1b[0m\nmicroview: the application failed\n");
  rt::power_off();
}
