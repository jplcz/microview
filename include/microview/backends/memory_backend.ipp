// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#pragma once

#include "memory_backend.hpp"

namespace microview {

MICROVIEW_INLINE memory_backend::~memory_backend() = default;

MICROVIEW_INLINE result<void> memory_backend::open() const noexcept {
  open_.set(true);
  return {};
}

MICROVIEW_INLINE result<void> memory_backend::present(const screen_buffer &frame,
                                                      reloco::optional<const link_table &> /*links*/) const noexcept {
  presents_.set(presents_.get() + 1);
  return frame_.borrow_mut()->assign(frame);
}

MICROVIEW_INLINE void memory_backend::show_cursor(point p) const noexcept {
  cursor_.set(p);
  cursor_visible_.set(true);
}

MICROVIEW_INLINE result<bool> memory_backend::poll_event(event &out, int timeout_ms) const noexcept {
  const bool got = queue_.borrow_mut()->pop(out);
  if (!got && timeout_ms < 0) {
    return reloco::unexpected(error::try_again);
  }
  return got;
}

MICROVIEW_INLINE void memory_backend::set_clipboard(string_view text) const noexcept {
  clipboard_sets_.set(clipboard_sets_.get() + 1);
  (void)text;
}

} // namespace microview
