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

#include "board_static.hpp"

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

#include <atomic>
#include <cstdint>

namespace rt {
extern std::atomic<bool> psci_smc;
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
  RELOCO_UNSAFE("a register of the board's PL011, which is always mapped (the MMU is off)") {
    return *reinterpret_cast<volatile std::uint32_t *>(uart_base + offset);
  }
}

using device_space = structo::io_space_ref<structo::device_io_space>;

RELOCO_UNSAFE("the PL011's registers: always mapped, and only volatile accesses reach them")
const rt::board_static<structo::mmio_space_backend> uart_window{std::in_place, reinterpret_cast<void *>(uart_base),
                                                                std::size_t{0x1000}};
RELOCO_UNSAFE("the window is made just above, and is not changed again")
const rt::board_static<arm::pl011_uart> pl011{std::in_place, device_space(uart_window.get())};

RELOCO_UNSAFE("the GIC's registers: always mapped, and only volatile accesses reach them")
const rt::board_static<structo::mmio_space_backend> gic_window{std::in_place, reinterpret_cast<void *>(gic_base),
                                                               std::size_t{0x100'0000}};
RELOCO_UNSAFE("the window is made just above, and is not changed again")
const rt::board_static<arm::gicv2<>> gic_v2{std::in_place, device_space(gic_window.get()), 0u, gicc_offset};
RELOCO_UNSAFE("the window is made just above, and is not changed again")
const rt::board_static<arm::gicv3<arm64::gicv3_cpu_interface>> gic_v3{std::in_place, device_space(gic_window.get()), 0u,
                                                                      gicr_offset, arm64::gicv3_cpu_interface()};
const rt::board_static<reloco::array<gic::line, 1024>> gic_lines{std::in_place};
const rt::board_static<reloco::array<arm::gicv3_cpu, 1>> gic_cpus{std::in_place};
std::atomic<int> gic_version{0};

const rt::board_static<arm::generic_counter<arm64::virtual_counter>> counter{std::in_place};
const rt::board_static<arm::generic_timer<arm64::el1_virtual_timer>> wakeup_timer{std::in_place};

// ---- interrupts --------------------------------------------------------------------------------------------------

std::atomic<const microview::structo_uart_backend *> console{nullptr};

void on_wakeup(const irq_source &) noexcept {
  RELOCO_UNSAFE("an interrupt handler: the loop changes the timer only with interrupts masked") {
    (void)wakeup_timer.get().handle_interrupt();
  }
}

/** The receive interrupt: masked until the loop has read the FIFO and goes idle again (it is level-triggered). */
void on_uart(const irq_source &) noexcept {
  uart_reg(uart_imsc) = 0;
  uart_reg(uart_icr) = uart_rxim | uart_rtim;
  RELOCO_UNSAFE("kmain's static backend, which is never destroyed") {
    if (const auto *const to = console.load(std::memory_order_acquire); to != nullptr)
      to->rx_interrupt();
  }
}

[[noreturn]] void halt(const char *why) noexcept {
  rt::print(why);
  rt::print("\n");
  rt::power_off();
}

int detect_gic_version() noexcept {
  const auto pidr2 = [](std::uint32_t offset) {
    RELOCO_UNSAFE("a register of the board's GIC, which is always mapped (the MMU is off)") {
      return *reinterpret_cast<volatile std::uint32_t *>(gic_base + offset);
    }
  };
  const std::uint32_t v2rev = gic::gicd::arch_rev(pidr2(gic::gicd::pidr2_v2));
  if (v2rev == 1 || v2rev == 2)
    return 2;
  const std::uint32_t v3rev = gic::gicd::arch_rev(pidr2(gic::gicd::pidr2_v3));
  return (v3rev == 3 || v3rev == 4) ? 3 : 0;
}

/** The GIC this board has, in the Non-secure world, as an `irqc_ref`. */
irqc_ref init_gic() noexcept {
  const int version = detect_gic_version();
  gic_version.store(version, std::memory_order_relaxed);
  gic::config cfg;
  cfg.security = gic::world::non_secure;
  RELOCO_UNSAFE("called once, by kmain, before interrupts are enabled: nothing else reaches the drivers yet") {
    const reloco::span<gic::line> lines(gic_lines.get());
    if (version == 2) {
      auto &v2 = gic_v2.get();
      const auto info = v2.probe();
      if (!info || info->lines > lines.size() || !v2.try_init(cfg, lines.subspan(0, info->lines)))
        halt("GICv2 init failed");
      return irqc_ref(v2);
    }
    auto &v3 = gic_v3.get();
    if (version != 3)
      halt("no GIC found");
    const auto info = v3.probe();
    if (!info || info->line_slots() > lines.size() ||
        !v3.try_init(cfg, {lines.subspan(0, info->line_slots()), reloco::span<arm::gicv3_cpu>(gic_cpus.get())}))
      halt("GICv3 init failed");
    return irqc_ref(v3);
  }
}

constexpr std::uint64_t nanos_per_sec = 1'000'000'000;

/** The generic counter, to read. */
const arm::generic_counter<arm64::virtual_counter> &ticks() noexcept {
  RELOCO_UNSAFE("only kmain changes it, before interrupts and the loop start; reading it is a system register read") {
    return counter.get();
  }
}

} // namespace

/** @brief `reloco::instant::now()`: the generic counter (runtime.hpp makes it reloco's clock). */
reloco::duration reloco::instant_clock_traits<board_clock_tag>::now() noexcept {
  const std::uint64_t c = ticks().now();
  const std::uint64_t hz = ticks().frequency_hz();
  return reloco::duration::from_secs(c / hz) + reloco::duration::from_nanos((c % hz) * nanos_per_sec / hz);
}

/** @brief The board as `bare_metal_platform` wants it. */
struct board_os {
  using irq_flags = std::uint64_t;

  static reloco::instant now() noexcept { return reloco::instant::now(); }
  static irq_flags save_irqs() noexcept {
    irq_flags f = 0;
    RELOCO_UNSAFE("reads DAIF and masks IRQs, which EL1 may do") {
      asm volatile("mrs %0, daif; msr daifset, #2" : "=r"(f)::"memory");
    }
    return f;
  }
  static void restore_irqs(irq_flags f) noexcept {
    RELOCO_UNSAFE("f is what save_irqs read") { asm volatile("msr daif, %0; isb" ::"r"(f) : "memory"); }
  }
  /** Masked. The receive interrupt is unmasked again first (its handler masked it): input that came meanwhile, or
   * comes now, keeps the interrupt pending, and a pending interrupt ends WFI. */
  static void wait_for_interrupt() noexcept {
    uart_reg(uart_imsc) = uart_rxim | uart_rtim;
    RELOCO_UNSAFE("WFI only sleeps") { asm volatile("dsb sy; wfi" ::: "memory"); }
  }
  static void arm_wakeup(reloco::instant at) noexcept {
    const reloco::duration d = at.duration_since(reloco::instant());
    const std::uint64_t hz = ticks().frequency_hz();
    RELOCO_UNSAFE("bare_metal_platform calls this with interrupts masked, so no handler is using the timer") {
      (void)wakeup_timer.get().start_at(d.as_secs() * hz + std::uint64_t{d.subsec_nanos()} * hz / nanos_per_sec);
    }
  }
  static void disarm_wakeup() noexcept {
    RELOCO_UNSAFE("bare_metal_platform calls this with interrupts masked, so no handler is using the timer") {
      (void)wakeup_timer.get().cancel();
    }
  }
};

namespace {
using reactor = reloco::io::basic_reactor<structo::io::bare_metal_platform<board_os>>;
} // namespace

extern "C" RELOCO_UNSAFE_ATTR("start.S's IRQ vector calls it by this name") void irq_entry() {
  RELOCO_UNSAFE("interrupts are enabled only after init_gic; the loop does not call the driver once they are, and "
                "they do not nest") {
    if (gic_version.load(std::memory_order_relaxed) == 2)
      (void)gic_v2.get().dispatch();
    else
      (void)gic_v3.get().dispatch();
  }
}

extern "C" RELOCO_UNSAFE_ATTR("start.S calls it by this name, once") void kmain(unsigned long boot_el) {
  rt::psci_smc.store(boot_el == 2, std::memory_order_relaxed);
  RELOCO_UNSAFE("runs once, on the only CPU: until interrupts are enabled nothing else reaches the board's statics, "
                "and after that only through the handlers above, which leave alone what the loop uses") {
    auto &uart = pl011.get();
    uart.set_clock_hz(uart_clock_hz);
    structo::hw::uart_config line;
    line.baud_rate = 115200;
    if (!uart.configure(line))
      halt("PL011 configure failed");

    if (!counter.get().try_init())
      halt("no generic counter frequency");
    static const rt::board_static<structo::hw::clock_reader> clock_reader{std::in_place,
                                                                          structo::hw::clock_ref(counter.get())};

    const irqc_ref pic = init_gic();
    const irq_config level{irq_trigger::level, irq_polarity::active_high};
    auto timer_src = pic.map_intr(irq_map_data::from_gsi(arm::default_ppi(arm::generic_timer_kind::el1_virtual)));
    auto uart_src = pic.map_intr(irq_map_data::from_gsi(uart_intid));
    auto &timer = wakeup_timer.get();
    if (!timer_src || !uart_src || !timer.try_init() ||
        !pic.setup_intr(*timer_src, timer.interrupt_config(), on_wakeup) || !pic.setup_intr(*uart_src, level, on_uart))
      halt("interrupt setup failed");
    asm volatile("msr daifclr, #2; isb" ::: "memory");

    microview::structo_uart_options options;
    options.clock = clock_reader.get();
    options.rx_interrupt = true;
    static const rt::board_static<microview::structo_uart_backend> serial{std::in_place, structo::hw::uart_ref(uart),
                                                                          options};
    console.store(&serial.get(), std::memory_order_release);

    static const rt::board_static<gallery::gallery_app> app{std::in_place, serial.get()};
    static const rt::board_static<reactor> loop{std::in_place};
    if (!loop.get().open())
      halt("cannot open the reactor");
    static const rt::board_static<microview::io_driver<reactor>> ui{std::in_place, app.get(), loop.get()};
    const bool ok = ui.get().start() && loop.get().run(); // until the application quits

    asm volatile("msr daifset, #2" ::: "memory");
    rt::print(ok ? "\x1b[0m\nmicroview: bye\n" : "\x1b[0m\nmicroview: the application failed\n");
  }
  rt::power_off();
}
