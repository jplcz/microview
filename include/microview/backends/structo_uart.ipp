// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#pragma once

#include "structo_uart.hpp"

namespace microview {

MICROVIEW_INLINE structo_uart_backend::~structo_uart_backend() {
  *notify_.borrow_mut() = {};
  close();
}

MICROVIEW_INLINE bool structo_uart_backend::notify_input(input_notify notify) const noexcept {
  const auto slot = notify_.borrow_mut();
  *slot = options_.rx_interrupt ? std::move(notify) : input_notify{};
  return static_cast<bool>(*slot);
}

MICROVIEW_INLINE result<void> structo_uart_backend::open() const noexcept {
  if (!uart_) {
    return reloco::unexpected(error::invalid_argument);
  }
  return ansi_backend::open();
}

MICROVIEW_INLINE std::uint64_t structo_uart_backend::now_ms() const noexcept {
  const reloco::optional<structo::hw::clock_reader &> clock = options_.clock;
  if (!clock) {
    return backend::now_ms();
  }
  const result<reloco::instant> t = clock->now();
  return t ? t->duration_since(reloco::instant()).as_millis() + 1U : 0U; // 0 means "no clock"
}

MICROVIEW_INLINE result<std::size_t> structo_uart_backend::read_some(reloco::span<char> buf,
                                                                     int timeout_ms) const noexcept {
  const std::uint64_t start = now_ms();
  std::uint64_t polls = 0;
  for (;;) {
    std::size_t n = 0;
    while (n < buf.size()) {
      const result<bool> ready = uart_.rx_ready();
      if (!ready) {
        return reloco::unexpected(ready.error());
      }
      if (!*ready) {
        break;
      }
      const result<std::uint8_t> b = uart_.try_get_byte();
      if (!b) {
        return reloco::unexpected(b.error());
      }
      buf[n++] = static_cast<char>(*b);
    }
    if (n > 0 || timeout_ms == 0) {
      return n;
    }
    if (timeout_ms > 0) {
      const std::uint64_t limit = reloco::checked_cast<std::uint64_t>(timeout_ms).unwrap_or(0U);
      const bool over = options_.clock ? now_ms() - start >= limit
                                       : ++polls >= reloco::saturating_product(limit, options_.polls_per_ms);
      if (over) {
        return std::size_t{0};
      }
    }
    if (const auto idle = idle_.borrow_mut(); *idle) {
      (*idle)();
    }
  }
}

} // namespace microview
