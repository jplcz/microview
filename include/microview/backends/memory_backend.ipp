// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#pragma once

#include "memory_backend.hpp"

namespace microview {

MICROVIEW_INLINE memory_backend::~memory_backend() = default;

MICROVIEW_INLINE result<void> memory_backend::open() noexcept {
  open_ = true;
  return {};
}

MICROVIEW_INLINE result<void> memory_backend::present(const screen_buffer &frame,
                                                      reloco::optional<const link_table &> /*links*/) noexcept {
  ++presents_;
  return frame_.assign(frame);
}

MICROVIEW_INLINE void memory_backend::show_cursor(point p) noexcept {
  cursor_ = p;
  cursor_visible_ = true;
}

MICROVIEW_INLINE result<bool> memory_backend::poll_event(event &out, int timeout_ms) noexcept {
  const bool got = queue_.pop(out);
  if (!got && timeout_ms < 0) {
    return reloco::unexpected(error::try_again);
  }
  return got;
}

MICROVIEW_INLINE void memory_backend::set_clipboard(string_view text) noexcept {
  clipboard_sets_++;
  (void)text;
}

} // namespace microview
