// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

// What a hosted C++ runtime would provide: global constructors, the heap (`operator new` and reloco's default
// allocator, both on one TLSF heap in .bss), the few C++ ABI symbols the compiler refers to, and the reports of a
// panic or an unexpected exception.

#include <reloco/allocator.hpp>
#include <reloco/default_allocator.hpp>
#include <reloco/tlsf_allocator.hpp>

#include <cstddef>
#include <cstdint>
#include <new>

namespace {

constexpr std::uintptr_t uart_dr = 0x0900'0000;
constexpr std::uintptr_t uart_fr = 0x0900'0018;
constexpr std::uint32_t fr_txff = 1u << 5;

void put(char c) noexcept {
  while ((*reinterpret_cast<volatile std::uint32_t *>(uart_fr) & fr_txff) != 0) {
  }
  *reinterpret_cast<volatile std::uint32_t *>(uart_dr) = static_cast<unsigned char>(c);
}

} // namespace

namespace rt {

void print(const char *text) noexcept {
  for (; *text != '\0'; ++text) {
    if (*text == '\n')
      put('\r');
    put(*text);
  }
}

void print_hex(unsigned long long value) noexcept {
  put('0');
  put('x');
  for (int shift = 60; shift >= 0; shift -= 4)
    put("0123456789abcdef"[(value >> shift) & 0xF]);
}

/** The PSCI conduit: SMC when QEMU started us at EL2 (it then emulates EL3 firmware), HVC when at EL1. */
bool psci_smc = false;

[[noreturn]] void power_off() noexcept {
  register std::uint64_t fn asm("x0") = 0x8400'0008; // PSCI SYSTEM_OFF
  if (psci_smc)
    asm volatile("smc #0" : "+r"(fn)::"memory");
  else
    asm volatile("hvc #0" : "+r"(fn)::"memory");
  for (;;)
    asm volatile("wfi");
}

} // namespace rt

// ---- the heap ----------------------------------------------------------------------------------------------------

namespace {

constexpr std::size_t heap_size = 16 * 1024 * 1024;
alignas(std::max_align_t) std::byte heap_memory[heap_size];

reloco::tlsf_allocator &heap() noexcept {
  static reloco::tlsf_allocator alloc{reloco::tlsf_allocator_context()};
  static bool ready = false;
  if (!ready) {
    ready = true;
    if (!alloc.context()->add_pool(reloco::span<std::byte>(heap_memory, heap_size)))
      baremetal_panic("add_pool", __FILE__, __LINE__, "cannot set up the heap");
  }
  return alloc;
}

void *heap_alloc(std::size_t size, std::size_t align) noexcept {
  auto block = heap().ref().allocate(size == 0 ? 1 : size, align);
  if (!block)
    baremetal_panic("operator new", __FILE__, __LINE__, "out of memory");
  return block->ptr;
}

void heap_free(void *ptr) noexcept {
  if (ptr != nullptr)
    heap().ref().deallocate(ptr, heap().context()->usable_size(ptr));
}

} // namespace

reloco::allocator_ref reloco::reloco_global_alloc::default_allocator() noexcept { return heap().ref(); }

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
extern init_fn __init_array_start[];
extern init_fn __init_array_end[];

void run_init_array() {
  for (init_fn *fn = __init_array_start; fn != __init_array_end; ++fn)
    (*fn)();
}

// The kernel never exits through its destructors: registering them is all there is.
int atexit(void (*)()) { return 0; }

[[noreturn]] void __cxa_pure_virtual() {
  baremetal_panic("__cxa_pure_virtual", __FILE__, __LINE__, "pure virtual call");
}

[[noreturn]] void abort() { baremetal_panic("abort", __FILE__, __LINE__, "abort()"); }

[[noreturn]] void baremetal_panic(const char *expression, const char *file, int line, const char *message) noexcept {
  asm volatile("msr daifset, #3" ::: "memory");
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

void boot_at_el3() {
  rt::print("\nThis demo runs in the Non-secure world: start QEMU without secure=on.\n");
  for (;;)
    asm volatile("wfi");
}

} // extern "C"
