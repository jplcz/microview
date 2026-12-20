// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#pragma once

/**
 * @file item_value.hpp
 * @brief `item_value`, what a model's cell holds for a role, as Rust's
 * `enum Value<'a> { None, Text(Cow<'a, str>), Int(i64), UInt(u64), Bool(bool), Char(char), Float(f64), Other(Box<dyn
 * Any>) }`.
 *
 * Text is borrowed from the model when the model keeps it (no copy, no allocation), or owned when it was made for
 * the call. A value borrows the model it came from (`item_model::data` is lifetimebound): read it before the model
 * changes. Values of other types go into a `reloco::any`, which, as Rust's `dyn Any`, holds only values that borrow
 * nothing ('static).
 */

#include "../config.hpp"

#include <reloco/any.hpp>
#include <reloco/lifetime.hpp>
#include <reloco/optional.hpp>
#include <reloco/string.hpp>
#include <reloco/variant.hpp>

#include <cstdint>
#include <type_traits>
#include <utility>
#include <variant>

namespace microview {

/** @brief A cell's value for one role; see the file comment. The default value is none. */
class RELOCO_POINTER item_value {
public:
  constexpr item_value() noexcept = default;

  /** @brief Text the value borrows (Rust's `Cow::Borrowed`): it must outlive the value. */
  item_value(string_view text RELOCO_LIFETIMEBOUND) noexcept : v_(text) {}
  /** @brief Text the value owns (Rust's `Cow::Owned`). */
  item_value(reloco::string text) noexcept : v_(std::move(text)) {}
  item_value(bool b) noexcept : v_(b) {}
  item_value(char32_t c) noexcept : v_(c) {}
  /** @brief A whole number: signed ones are held as `std::int64_t`, unsigned ones as `std::uint64_t`. */
  template <typename T, std::enable_if_t<std::is_integral_v<T> && !std::is_same_v<T, bool> &&
                                             !std::is_same_v<T, char> && !std::is_same_v<T, char32_t>,
                                         int> = 0>
  item_value(T n) noexcept {
    if constexpr (std::is_signed_v<T>) {
      v_ = static_cast<std::int64_t>(n);
    } else {
      v_ = static_cast<std::uint64_t>(n);
    }
  }
#ifdef RELOCO_ENABLE_FLOAT
  item_value(double d) noexcept : v_(d) {}
  item_value(float f) noexcept : v_(static_cast<double>(f)) {}
#endif
  /** @brief A value of another type (Rust's `Box<dyn Any>`), which borrows nothing. */
  explicit item_value(reloco::any other) noexcept : v_(std::move(other)) {}

  item_value(const item_value &) = delete;
  item_value &operator=(const item_value &) = delete;
  item_value(item_value &&) noexcept = default;
  item_value &operator=(item_value &&) noexcept = default;
  ~item_value() = default;

  /** @brief Whether it holds no value. */
  [[nodiscard]] bool is_none() const noexcept { return v_.is<std::monostate>(); }
  [[nodiscard]] explicit operator bool() const noexcept { return !is_none(); }

  /** @brief Its text, borrowed or owned; none when it is not text. */
  [[nodiscard]] reloco::optional<string_view> text() const & noexcept RELOCO_LIFETIMEBOUND {
    if (const reloco::optional<const string_view &> s = v_.as<string_view>()) {
      return *s;
    }
    if (const reloco::optional<const reloco::string &> s = v_.as<reloco::string>()) {
      return s->view();
    }
    return reloco::nullopt;
  }
  reloco::optional<string_view> text() const && = delete;

  /**
   * @brief Its text when it is lent (Rust's `Cow::Borrowed`): that view outlives the value, as long as what it was
   * lent from. None for owned text or another kind.
   */
  [[nodiscard]] reloco::optional<string_view> lent_text() const noexcept {
    const reloco::optional<const string_view &> s = v_.as<string_view>();
    return s ? reloco::optional<string_view>(*s) : reloco::nullopt;
  }

  /** @brief Its number as a `std::int64_t`, when it is a whole number that fits. */
  [[nodiscard]] reloco::optional<std::int64_t> integer() const noexcept {
    if (const reloco::optional<const std::int64_t &> n = v_.as<std::int64_t>()) {
      return *n;
    }
    if (const reloco::optional<const std::uint64_t &> n = v_.as<std::uint64_t>()) {
      return *n <= static_cast<std::uint64_t>(INT64_MAX) ? reloco::optional<std::int64_t>(static_cast<std::int64_t>(*n))
                                                         : reloco::nullopt;
    }
    return reloco::nullopt;
  }
  /** @brief Its number as a `std::uint64_t`, when it is a whole number that fits. */
  [[nodiscard]] reloco::optional<std::uint64_t> unsigned_integer() const noexcept {
    if (const reloco::optional<const std::uint64_t &> n = v_.as<std::uint64_t>()) {
      return *n;
    }
    if (const reloco::optional<const std::int64_t &> n = v_.as<std::int64_t>()) {
      return *n >= 0 ? reloco::optional<std::uint64_t>(static_cast<std::uint64_t>(*n)) : reloco::nullopt;
    }
    return reloco::nullopt;
  }
  /** @brief Whether it is a whole number held signed (`std::int64_t`). */
  [[nodiscard]] bool is_signed() const noexcept { return v_.is<std::int64_t>(); }
  /** @brief Whether it is a whole number held unsigned (`std::uint64_t`). */
  [[nodiscard]] bool is_unsigned() const noexcept { return v_.is<std::uint64_t>(); }

  [[nodiscard]] reloco::optional<bool> boolean() const noexcept {
    const reloco::optional<const bool &> b = v_.as<bool>();
    return b ? reloco::optional<bool>(*b) : reloco::nullopt;
  }
  [[nodiscard]] reloco::optional<char32_t> character() const noexcept {
    const reloco::optional<const char32_t &> c = v_.as<char32_t>();
    return c ? reloco::optional<char32_t>(*c) : reloco::nullopt;
  }
#ifdef RELOCO_ENABLE_FLOAT
  [[nodiscard]] reloco::optional<double> real() const noexcept {
    const reloco::optional<const double &> d = v_.as<double>();
    return d ? reloco::optional<double>(*d) : reloco::nullopt;
  }
#endif
  /** @brief The value of another type; none when it is one of the kinds above. */
  [[nodiscard]] reloco::optional<const reloco::any &> other() const & noexcept RELOCO_LIFETIMEBOUND {
    return v_.as<reloco::any>();
  }
  reloco::optional<const reloco::any &> other() const && = delete;

private:
  reloco::variant<std::monostate, string_view, reloco::string, std::int64_t, std::uint64_t, bool, char32_t,
#ifdef RELOCO_ENABLE_FLOAT
                  double,
#endif
                  reloco::any>
      v_{};
};

} // namespace microview
