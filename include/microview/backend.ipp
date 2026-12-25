// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#pragma once

#include "backend.hpp"

namespace microview {

MICROVIEW_INLINE bool backend::notify_input(input_notify notify) const noexcept {
  (void)notify;
  return false;
}

MICROVIEW_INLINE bool backend::read_clipboard(const reloco::sink &out) const noexcept {
  (void)out;
  return false;
}

MICROVIEW_INLINE std::uint64_t backend::now_ms() const noexcept { return system_now_ms(); }

MICROVIEW_INLINE std::uint64_t backend::system_now_ms() noexcept {
#if RELOCO_DETAIL_INSTANT_HAS_NOW
  return reloco::instant::now().duration_since(reloco::instant()).as_millis();
#else
  return 0;
#endif
}

MICROVIEW_INLINE backend::~backend() = default;

} // namespace microview
