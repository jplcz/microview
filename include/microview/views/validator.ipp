// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#pragma once

#include "validator.hpp"

namespace microview {

MICROVIEW_INLINE bool validator::accepts(string_view candidate) const noexcept {
  (void)candidate;
  return true;
}

MICROVIEW_INLINE result<void> validator::check(string_view text) const noexcept {
  (void)text;
  return {};
}

MICROVIEW_INLINE char validator::next_literal(std::size_t offset) const noexcept {
  (void)offset;
  return 0;
}

MICROVIEW_INLINE bool filter_validator::accepts(string_view candidate) const noexcept {
  for (const char ch : candidate) {
    if (allowed_.find(ch) == string_view::npos) {
      return false;
    }
  }
  return true;
}

MICROVIEW_INLINE bool range_validator::accepts(string_view candidate) const noexcept {
  for (std::size_t i = 0; i < candidate.size(); ++i) {
    const char ch = candidate[i];
    const bool sign = ch == '-' && i == 0 && min_ < 0;
    if (!sign && (ch < '0' || ch > '9')) {
      return false;
    }
  }
  return candidate.size() <= 20;
}

MICROVIEW_INLINE result<void> range_validator::check(string_view text) const noexcept {
  const reloco::optional<std::int64_t> v = parse(text);
  if (!v.has_value() || *v < min_ || *v > max_) {
    return reloco::unexpected(error::invalid_argument);
  }
  return {};
}

MICROVIEW_INLINE reloco::optional<std::int64_t> range_validator::parse(string_view text) noexcept {
  const bool negative = !text.empty() && text[0] == '-';
  const std::size_t first = negative ? std::size_t{1} : std::size_t{0};
  if (text.size() <= first) {
    return {};
  }
  std::uint64_t value = 0;
  const std::uint64_t limit = negative ? std::uint64_t{1} << 63U : (std::uint64_t{1} << 63U) - 1U;
  for (std::size_t i = first; i < text.size(); ++i) {
    const char ch = text[i];
    if (ch < '0' || ch > '9') {
      return {};
    }
    const std::uint64_t digit = static_cast<unsigned char>(ch) & 0x0FU; // '0'..'9' are 0x30..0x39
    if (value > (limit - digit) / 10U) {
      return {};
    }
    value = value * 10U + digit;
  }
  if (negative) {
    // 1 <= value <= 2^63: -(value - 1) - 1 reaches INT64_MIN without overflowing.
    return value == 0 ? 0 : -reloco::checked_cast<std::int64_t>(value - 1U).unwrap_or(0) - 1;
  }
  return reloco::checked_cast<std::int64_t>(value).unwrap_or(0);
}

MICROVIEW_INLINE bool picture_validator::accepts(string_view candidate) const noexcept {
  if (candidate.size() > picture_.size()) {
    return false;
  }
  for (std::size_t i = 0; i < candidate.size(); ++i) {
    if (!fits(picture_[i], candidate[i])) {
      return false;
    }
  }
  return true;
}

MICROVIEW_INLINE result<void> picture_validator::check(string_view text) const noexcept {
  if (text.size() != picture_.size() || !accepts(text)) {
    return reloco::unexpected(error::invalid_argument);
  }
  return {};
}

MICROVIEW_INLINE char picture_validator::next_literal(std::size_t offset) const noexcept {
  if (offset >= picture_.size()) {
    return 0;
  }
  const char p = picture_[offset];
  return p == '#' || p == '@' || p == '?' ? '\0' : p;
}

MICROVIEW_INLINE bool picture_validator::fits(char p, char ch) noexcept {
  const bool letter = (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z');
  switch (p) {
  case '#':
    return ch >= '0' && ch <= '9';
  case '@':
    return letter;
  case '?':
    return true;
  default:
    return ch == p;
  }
}

MICROVIEW_INLINE MICROVIEW_IMPL(filter_validator) MICROVIEW_INLINE MICROVIEW_IMPL(range_validator) MICROVIEW_INLINE
    MICROVIEW_IMPL(picture_validator)

} // namespace microview
