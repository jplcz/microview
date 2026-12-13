// SPDX-FileCopyrightText: 2026 Jarosław Pelczar <jarek@jpelczar.com>
//
// SPDX-License-Identifier: BSD-2-Clause

#pragma once

/** @file config.hpp
 * @brief Version, the `MICROVIEW_API` and `MICROVIEW_INLINE` switches and the reloco vocabulary microview uses
 * everywhere.
 *
 * microview is header-only by default, like reloco and microfmt. Overrides, virtual destructors and long functions
 * live in `*.ipp` files that are included at the end of their header when `MICROVIEW_SHARED_PROVIDE_DEFINITIONS` is
 * 1. `MICROVIEW_API` marks what a shared library exports: a whole class (its members, vtable and type info; never
 * its members one by one) or a free function's declaration. `MICROVIEW_INLINE` marks each definition in an `.ipp`.
 * - `MICROVIEW_SHARED` not defined (default): `MICROVIEW_API` is empty and `MICROVIEW_INLINE` is `inline`;
 * - `MICROVIEW_SHARED` defined: declarations only, the definitions come from one translation unit built with
 *   `MICROVIEW_SHARED_BUILD` that includes `<microview/microview_compile.hpp>`. A class's vtable is emitted with its
 *   first out-of-line virtual function, in that translation unit only.
 */

#include <reloco/error.hpp>
#include <reloco/expected.hpp>
#include <reloco/inplace_function.hpp>
#include <reloco/string_view.hpp>

#include <cstddef>
#include <cstdint>

#define MICROVIEW_VERSION_MAJOR 0
#define MICROVIEW_VERSION_MINOR 1
#define MICROVIEW_VERSION_PATCH 0

#if !defined(MICROVIEW_SHARED)
#define MICROVIEW_API
#define MICROVIEW_INLINE inline
#define MICROVIEW_SHARED_PROVIDE_DEFINITIONS 1
#elif defined(MICROVIEW_SHARED_BUILD)
#if defined(_WIN32)
#define MICROVIEW_API __declspec(dllexport)
#else
#define MICROVIEW_API __attribute__((visibility("default")))
#endif
#define MICROVIEW_INLINE
#define MICROVIEW_SHARED_PROVIDE_DEFINITIONS 1
#else
#if defined(_WIN32)
#define MICROVIEW_API __declspec(dllimport)
#else
#define MICROVIEW_API __attribute__((visibility("default")))
#endif
#define MICROVIEW_INLINE
#define MICROVIEW_SHARED_PROVIDE_DEFINITIONS 0
#endif

/** @brief 1 where the POSIX terminal backend (termios, `poll`) is available. */
#if !defined(MICROVIEW_HAS_POSIX)
#if defined(__unix__) || defined(__APPLE__) || defined(__HAIKU__)
#define MICROVIEW_HAS_POSIX 1
#else
#define MICROVIEW_HAS_POSIX 0
#endif
#endif

/**
 * @brief How many bytes a callback microview keeps (`microview::function`) may capture: four pointers by default,
 * enough for `[this, &a, &b]`. A larger capture is a compile-time error; define this before including microview to
 * change it (with the shared library, its build decides).
 */
#ifndef MICROVIEW_FUNCTION_CAPACITY
#define MICROVIEW_FUNCTION_CAPACITY (4 * sizeof(void *))
#endif

namespace microview {

using reloco::error;
using reloco::string_view;
template <typename T> using result = reloco::result<T>;

/** @brief A callback microview keeps: a `reloco::inplace_function` of `MICROVIEW_FUNCTION_CAPACITY` bytes. */
template <typename Signature> using function = reloco::inplace_function<Signature, MICROVIEW_FUNCTION_CAPACITY>;

} // namespace microview
