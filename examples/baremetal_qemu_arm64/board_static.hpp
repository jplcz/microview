// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#pragma once

/** @file board_static.hpp
 * @brief `rt::board_static`: a static object that code changes (Rust's `static X: SyncUnsafeCell<T>`).
 */

#include <reloco/lifetime.hpp>
#include <reloco/send_sync.hpp>
#include <reloco/unsafe_cell.hpp>

#include <type_traits>
#include <utility>

namespace rt {

/** @brief A `const` static whose value changes. The board has one CPU: `get()` races only with interrupt handlers. */
template <typename T> class board_static {
public:
  template <typename... Args>
  constexpr explicit board_static(std::in_place_t, Args &&...args) noexcept
      : value_(std::in_place, std::forward<Args>(args)...) {}

  RELOCO_UNSAFE("no interrupt handler and no caller up the stack is in the middle of changing the value")
  T &get() const noexcept RELOCO_LIFETIMEBOUND {
    RELOCO_UNSAFE("the caller keeps to the terms above") { return value_.get(); }
  }

private:
  reloco::unsafe_cell<T> value_;
};

} // namespace rt

template <typename T>
struct RELOCO_UNSAFE("get() is unsafe: its callers keep it from racing with interrupt handlers")
    reloco::is_sync<rt::board_static<T>> : std::true_type {};
