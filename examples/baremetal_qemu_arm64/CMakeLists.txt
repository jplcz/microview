# SPDX-FileCopyrightText: 2026 Jarosław Pelczar
#
# SPDX-License-Identifier: BSD-2-Clause
#
# microview on bare metal: the widget gallery as a freestanding kernel for QEMU's arm64 virt board, over the PL011
# serial port, sleeping in WFI until the UART's receive interrupt or the generic timer's tick (through structo's
# GICv2/GICv3 and generic timer drivers). A standalone CMake project, not part of the main build: it needs a cross
# compiler and its own linker script.
#
#   cmake -S . -B build -DCMAKE_TOOLCHAIN_FILE=toolchain-aarch64.cmake && cmake --build build
#   ./run.sh                     # boots it in QEMU, the UI in this terminal
#
# See README.md.

cmake_minimum_required(VERSION 3.20)
project(microview_baremetal_qemu_arm64 LANGUAGES C CXX ASM)

if(NOT CMAKE_SYSTEM_PROCESSOR STREQUAL "aarch64")
    message(FATAL_ERROR "Configure with -DCMAKE_TOOLCHAIN_FILE=toolchain-aarch64.cmake")
endif()

# Sibling checkouts of reloco, microfmt and structo next to microview, as in development; override any of them.
get_filename_component(projects_dir "${CMAKE_CURRENT_SOURCE_DIR}/../../.." ABSOLUTE)
set(MICROVIEW_INCLUDE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../../include" CACHE PATH "microview's include/ directory")
set(RELOCO_INCLUDE_DIR "${projects_dir}/reloco/include" CACHE PATH "jplcz_reloco's include/ directory")
set(MICROFMT_INCLUDE_DIR "${projects_dir}/microfmt/include" CACHE PATH "jplcz_microfmt's include/ directory")
set(STRUCTO_INCLUDE_DIR "${projects_dir}/structo/include" CACHE PATH "jplcz_structo's include/ directory")
foreach(dir MICROVIEW_INCLUDE_DIR RELOCO_INCLUDE_DIR MICROFMT_INCLUDE_DIR STRUCTO_INCLUDE_DIR)
    if(NOT EXISTS "${${dir}}")
        message(FATAL_ERROR "${dir} (${${dir}}) does not exist: pass -D${dir}=/path/to/include")
    endif()
endforeach()
# memcpy and friends: the FreeBSD routines structo's bare-metal examples vendor.
set(LIBC_DIR "${projects_dir}/structo/examples/baremetal_x86/thirdparty/freebsd_libc" CACHE PATH
    "Directory with FreeBSD's memcpy.c, memmove.c, memset.c, memcmp.c, memchr.c, strlen.c")

# The MMU stays off: every access is Device memory, which faults when unaligned. Atomics inline (no libgcc
# helpers). The FPU is enabled by start.S, and the interrupt entry saves the vector registers.
set(arch_flags -mstrict-align -mno-outline-atomics)

add_executable(microview_demo
    start.S
    main.cpp
    runtime.cpp
    ${LIBC_DIR}/memchr.c
    ${LIBC_DIR}/memcmp.c
    ${LIBC_DIR}/memcpy.c
    ${LIBC_DIR}/memmove.c
    ${LIBC_DIR}/memset.c
    ${LIBC_DIR}/strlen.c
)
set_target_properties(microview_demo PROPERTIES SUFFIX ".elf" LINK_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/linker.ld")
target_include_directories(microview_demo PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/../.." # examples/gallery.hpp
    "${MICROVIEW_INCLUDE_DIR}" "${STRUCTO_INCLUDE_DIR}" "${MICROFMT_INCLUDE_DIR}" "${RELOCO_INCLUDE_DIR}")
# RELOCO_KERNEL: assertion failures go to baremetal_panic (runtime.hpp, force-included). The default allocator is
# runtime.cpp's TLSF heap. No POSIX and no file system: the gallery leaves out its terminal and file dialog pages
# (the cross toolchain has the headers, so the features are switched off by hand).
target_compile_definitions(microview_demo PRIVATE
    RELOCO_KERNEL=1
    RELOCO_DEFAULT_ALLOCATOR_CUSTOM=1
    MICROFMT_DISABLE_ASSERT_STDIO=1
    MICROVIEW_HAS_POSIX=0
    MICROVIEW_HAS_FILE_DIALOG=0
    MICROVIEW_HAS_DOCUMENT_FILE=0
)
target_compile_options(microview_demo PRIVATE
    ${arch_flags}
    -O2
    -g
    -fno-pic
    -fno-stack-protector
    -ffunction-sections
    -fdata-sections
    $<$<COMPILE_LANGUAGE:CXX>:-std=c++17>
    $<$<COMPILE_LANGUAGE:CXX>:-include${CMAKE_CURRENT_SOURCE_DIR}/runtime.hpp>
    $<$<COMPILE_LANGUAGE:CXX>:-fno-exceptions>
    $<$<COMPILE_LANGUAGE:CXX>:-fno-rtti>
    $<$<COMPILE_LANGUAGE:CXX>:-fno-threadsafe-statics>
    # Global destructors register with atexit (a no-op here), not __cxa_atexit and __dso_handle.
    $<$<COMPILE_LANGUAGE:CXX>:-fno-use-cxa-atexit>
    $<$<COMPILE_LANGUAGE:CXX>:-Wall>
    $<$<COMPILE_LANGUAGE:CXX>:-Wextra>
    # The vendored FreeBSD routines: built as they are, and not recognized as calls to themselves.
    $<$<COMPILE_LANGUAGE:C>:-std=gnu11>
    $<$<COMPILE_LANGUAGE:C>:-fno-builtin>
    $<$<COMPILE_LANGUAGE:C>:-w>
)
# libgcc for what the compiler calls on its own (128-bit arithmetic in number formatting).
target_link_options(microview_demo PRIVATE ${arch_flags} -nostdlib -static -Wl,--gc-sections -Wl,--build-id=none
    -Wl,--no-warn-rwx-segments -Wl,-T,${CMAKE_CURRENT_SOURCE_DIR}/linker.ld)
target_link_libraries(microview_demo PRIVATE gcc)
