// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

// What a hosted C++ runtime would provide: global constructors, the heap (`operator new` and reloco's default
// allocator, both on one TLSF heap in .bss), the few C++ ABI symbols the compiler refers to, and the reports of a
// panic or an unexpected exception.

#include "board_static.hpp"

#include <reloco/allocator.hpp>
#include <reloco/array.hpp>
#include <reloco/default_allocator.hpp>
#include <reloco/tlsf_allocator.hpp>

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <new>

namespace {

constexpr std::uintptr_t uart_dr = 0x0900'0000;
constexpr std::uintptr_t uart_fr = 0x0900'0018;
constexpr std::uint32_t fr_txff = 1u << 5;

void put(char c) noexcept {
  RELOCO_UNSAFE("registers of the board's PL011, which are always mapped (the MMU is off)") {
    while ((*reinterpret_cast<volatile std::uint32_t *>(uart_fr) & fr_txff) != 0) {
    }
    *reinterpret_cast<volatile std::uint32_t *>(uart_dr) = static_cast<unsigned char>(c);
  }
}

} // namespace

namespace rt {

void print(const char *text) noexcept {
  RELOCO_UNSAFE("text is NUL-terminated, as the declaration asks") {
    for (; *text != '\0'; ++text) {
      if (*text == '\n')
        put('\r');
      put(*text);
    }
  }
}

void print_hex(unsigned long long value) noexcept {
  put('0');
  put('x');
  for (int shift = 60; shift >= 0; shift -= 4) {
    const unsigned digit = static_cast<unsigned>((value >> shift) & 0xF);
    put(static_cast<char>(digit < 10 ? '0' + digit : 'a' + (digit - 10)));
  }
}

/** The PSCI conduit: SMC when QEMU started us at EL2 (it then emulates EL3 firmware), HVC when at EL1. */
std::atomic<bool> psci_smc{false};

[[noreturn]] void power_off() noexcept {
  const bool smc = psci_smc.load(std::memory_order_relaxed);
  register std::uint64_t fn asm("x0") = 0x8400'0008; // PSCI SYSTEM_OFF
  RELOCO_UNSAFE("PSCI's SYSTEM_OFF takes no argument and does not return; WFI only sleeps") {
    if (smc)
      asm volatile("smc #0" : "+r"(fn)::"memory");
    else
      asm volatile("hvc #0" : "+r"(fn)::"memory");
    for (;;)
      asm volatile("wfi");
  }
}

} // namespace rt

// ---- the heap ----------------------------------------------------------------------------------------------------

namespace {

constexpr std::size_t heap_size = 16 * 1024 * 1024;

struct heap_memory {
  alignas(std::max_align_t) reloco::array<std::byte, heap_size> bytes;
};
const rt::board_static<heap_memory> heap_pool{std::in_place};

/** The heap; interrupt handlers do not allocate. */
reloco::tlsf_allocator &heap() noexcept {
  static const rt::board_static<reloco::tlsf_allocator> alloc{std::in_place, reloco::tlsf_allocator_context()};
  static std::atomic<bool> ready{false};
  RELOCO_UNSAFE("one CPU, and interrupt handlers do not allocate; the pool is handed over once") {
    if (!ready.load(std::memory_order_relaxed)) {
      ready.store(true, std::memory_order_relaxed);
      if (!alloc.get().context()->add_pool(heap_pool.get().bytes))
        baremetal_panic("add_pool", __FILE__, __LINE__, "cannot set up the heap");
    }
    return alloc.get();
  }
}

void *heap_alloc(std::size_t size, std::size_t align) noexcept {
  RELOCO_UNSAFE("one CPU, and interrupt handlers do not allocate; the caller owns the block it gets") {
    const auto block = heap().ref().allocate(size == 0 ? 1 : size, align);
    if (!block)
      baremetal_panic("operator new", __FILE__, __LINE__, "out of memory");
    return block->ptr;
  }
}

RELOCO_FREES(0) void heap_free(void *ptr) noexcept {
  RELOCO_UNSAFE("operator delete's contract: ptr is null or an unfreed block of heap_alloc's") {
    if (ptr != nullptr)
      heap().ref().deallocate(ptr, heap().context()->usable_size(ptr));
  }
}

} // namespace

reloco::allocator_ref reloco::reloco_global_alloc::default_allocator() noexcept {
  RELOCO_UNSAFE("one CPU, and interrupt handlers do not allocate") { return heap().ref(); }
}

void *operator new(std::size_t size) { return heap_alloc(size, alignof(std::max_align_t)); }
void *operator new[](std::size_t size) { return heap_alloc(size, alignof(std::max_align_t)); }
void *operator new(std::size_t size, const std::nothrow_t &) noexcept {
  return heap_alloc(size, alignof(std::max_align_t));
}
void *operator new[](std::size_t size, const std::nothrow_t &) noexcept {
  return heap_alloc(size, alignof(std::max_align_t));
}
void *operator new(std::size_t size, std::align_val_t align) {
  return heap_alloc(size, static_cast<std::size_t>(align));
}
void operator delete(void *ptr) noexcept { heap_free(ptr); }
void operator delete[](void *ptr) noexcept { heap_free(ptr); }
void operator delete(void *ptr, std::size_t) noexcept { heap_free(ptr); }
void operator delete[](void *ptr, std::size_t) noexcept { heap_free(ptr); }
void operator delete(void *ptr, std::align_val_t) noexcept { heap_free(ptr); }
void operator delete(void *ptr, std::size_t, std::align_val_t) noexcept { heap_free(ptr); }

// ---- C runtime and C++ ABI ---------------------------------------------------------------------------------------

extern "C" {

using init_fn = void (*)();
RELOCO_UNSAFE("bounds linker.ld defines: only their addresses are used") extern init_fn __init_array_start[];
RELOCO_UNSAFE("bounds linker.ld defines: only their addresses are used") extern init_fn __init_array_end[];

RELOCO_UNSAFE_ATTR("start.S calls it by this name, once, before kmain") void run_init_array() {
  RELOCO_UNSAFE("the linker puts the constructors, and nothing else, between the two symbols") {
    for (init_fn *fn = __init_array_start; fn != __init_array_end; ++fn)
      (*fn)();
  }
}

// The kernel never exits through its destructors: registering them is all there is.
RELOCO_UNSAFE_ATTR("the C library's, which this kernel links without") int atexit(void (*)()) { return 0; }

RELOCO_UNSAFE_ATTR("the C++ ABI's, which this kernel links without")
[[noreturn]] void __cxa_pure_virtual() {
  RELOCO_UNSAFE("string literals") { baremetal_panic("__cxa_pure_virtual", __FILE__, __LINE__, "pure virtual call"); }
}

RELOCO_UNSAFE_ATTR("the C library's, which this kernel links without") void abort() {
  RELOCO_UNSAFE("string literals") { baremetal_panic("abort", __FILE__, __LINE__, "abort()"); }
}

RELOCO_UNSAFE_ATTR("the kernel's panic, which C and assembly may call too")
[[noreturn]] void baremetal_panic(const char *expression, const char *file, int line, const char *message) noexcept {
  RELOCO_UNSAFE("masks interrupts, which EL1 may do") { asm volatile("msr daifset, #3" ::: "memory"); }
  rt::print("\r\n\x1b[0m\x1b[?1000l\x1b[?1006l\nPANIC: ");
  rt::print(message != nullptr ? message : "");
  rt::print(" (");
  rt::print(expression != nullptr ? expression : "");
  rt::print(") at ");
  rt::print(file != nullptr ? file : "?");
  rt::print(":");
  rt::print_hex(static_cast<unsigned long long>(line));
  rt::print("\n");
  rt::power_off();
}

/** An exception start.S does not expect: which vector, where, why. */
RELOCO_UNSAFE_ATTR("start.S calls it by this name")
[[noreturn]] void cpu_fault(unsigned long vector, unsigned long elr, unsigned long esr, unsigned long far) {
  rt::print("\r\n\x1b[0m\nunexpected exception, vector ");
  rt::print_hex(vector);
  rt::print(" at ");
  rt::print_hex(elr);
  rt::print(" ESR ");
  rt::print_hex(esr);
  rt::print(" FAR ");
  rt::print_hex(far);
  rt::print("\n");
  rt::power_off();
}

RELOCO_UNSAFE_ATTR("start.S calls it by this name") void boot_at_el3() {
  rt::print("\nThis demo runs in the Non-secure world: start QEMU without secure=on.\n");
  RELOCO_UNSAFE("WFI only sleeps") {
    for (;;)
      asm volatile("wfi");
  }
}

} // extern "C"
