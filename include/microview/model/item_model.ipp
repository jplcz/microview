// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#pragma once

#include "item_model.hpp"

#include <microfmt/microfmt.hpp>
#include <reloco/hash.hpp>
#include <reloco/int_ops.hpp>
#include <reloco/string.hpp>
#include <reloco/utf.hpp>

#include <cstdint>
#include <limits>
#include <type_traits>

#ifdef RELOCO_ENABLE_FLOAT
#include <microfmt/formatters/floating.hpp>
#endif

namespace microview {

// ---- model_listener ---------------------------------------------------------------------------------------------

MICROVIEW_INLINE model_listener::~model_listener() = default; // link_ takes it off its model's listeners

MICROVIEW_INLINE void model_listener::data_changed(const model_index & /*first*/,
                                                   const model_index & /*last*/) const noexcept {}
MICROVIEW_INLINE void model_listener::header_changed(orientation /*o*/, std::size_t /*first*/,
                                                     std::size_t /*last*/) const noexcept {}
MICROVIEW_INLINE void model_listener::rows_inserting(const model_index & /*parent*/, std::size_t /*first*/,
                                                     std::size_t /*last*/) const noexcept {}
MICROVIEW_INLINE void model_listener::rows_inserted(const model_index & /*parent*/, std::size_t /*first*/,
                                                    std::size_t /*last*/) const noexcept {}
MICROVIEW_INLINE void model_listener::rows_removing(const model_index & /*parent*/, std::size_t /*first*/,
                                                    std::size_t /*last*/) const noexcept {}
MICROVIEW_INLINE void model_listener::rows_removed(const model_index & /*parent*/, std::size_t /*first*/,
                                                   std::size_t /*last*/) const noexcept {}
MICROVIEW_INLINE void model_listener::columns_inserting(const model_index & /*parent*/, std::size_t /*first*/,
                                                        std::size_t /*last*/) const noexcept {}
MICROVIEW_INLINE void model_listener::columns_inserted(const model_index & /*parent*/, std::size_t /*first*/,
                                                       std::size_t /*last*/) const noexcept {}
MICROVIEW_INLINE void model_listener::columns_removing(const model_index & /*parent*/, std::size_t /*first*/,
                                                       std::size_t /*last*/) const noexcept {}
MICROVIEW_INLINE void model_listener::columns_removed(const model_index & /*parent*/, std::size_t /*first*/,
                                                      std::size_t /*last*/) const noexcept {}
MICROVIEW_INLINE void model_listener::model_resetting() const noexcept {}
MICROVIEW_INLINE void model_listener::model_reset() const noexcept {}
MICROVIEW_INLINE void model_listener::model_gone() const noexcept {}

// ---- item_model -------------------------------------------------------------------------------------------------

MICROVIEW_INLINE item_model::~item_model() {
  while (const reloco::optional<const model_listener &> l = listeners_.front()) {
    listeners_.remove(*l);
    l->model_.set(nullptr);
    l->model_gone();
  }
}

MICROVIEW_INLINE bool item_model::has_children(const model_index &parent) const noexcept {
  return row_count(parent) > 0;
}

MICROVIEW_INLINE result<void> item_model::set_data(const model_index & /*index*/, item_value /*value*/,
                                                   item_role /*role*/) const noexcept {
  return reloco::unexpected(error::unsupported_operation);
}

MICROVIEW_INLINE result<item_value> item_model::header_data(std::size_t section, orientation /*o*/,
                                                            item_role role) const noexcept {
  if (role != item_role::display) {
    return item_value{};
  }
  return item_value(std::uint64_t{section} + 1U);
}

MICROVIEW_INLINE item_flags item_model::flags(const model_index &index) const noexcept {
  if (!index.valid()) {
    return item_flags::none();
  }
  return item_flag::enabled | item_flag::selectable;
}

MICROVIEW_INLINE item_key item_model::key(const model_index &index) const noexcept {
  if (!index.valid()) {
    return {};
  }
  if (const result<item_ref> held = data(index, item_role::key); held) {
    if ((*held)->is_unsigned()) {
      return item_key{(*held)->unsigned_integer().value()};
    }
    if ((*held)->is_signed()) {
      // the bits are kept as they are; a key is a name, not a number.
      return item_key{static_cast<std::uint64_t>((*held)->integer().value())};
    }
  }
  if (index.internal_id() != 0) {
    return {std::uint64_t{index.internal_id()}};
  }
  reloco::fnv1a_hasher h;
  for (model_index at = index; at.valid(); at = parent(at)) {
    h.write_u64(std::uint64_t{at.row()});
  }
  return {h.finish()};
}

MICROVIEW_INLINE model_index item_model::find(item_key k, const model_index &root) const noexcept {
  // Depth first, in row order, walking down with index() and back up with parent(): no stack.
  model_index node = row_count(root) > 0 ? index(0, 0, root) : model_index{};
  while (node.valid()) {
    if (key(node) == k) {
      return node;
    }
    if (has_children(node) && row_count(node) > 0) {
      if (const model_index child = index(0, 0, node); child.valid()) {
        node = child;
        continue;
      }
    }
    for (;;) { // the next row, here or further up
      const model_index up = parent(node);
      if (reloco::saturating_sum(node.row(), 1U) < row_count(up)) {
        if (const model_index next = index(node.row() + 1, 0, up); next.valid()) {
          node = next;
          break;
        }
      }
      if (up == root || !up.valid()) {
        return {};
      }
      node = up;
    }
  }
  return {};
}

MICROVIEW_INLINE result<void> item_model::sort(std::size_t /*column*/, bool /*ascending*/) const noexcept {
  return reloco::unexpected(error::unsupported_operation);
}

MICROVIEW_INLINE bool item_model::can_fetch_more(const model_index & /*parent*/) const noexcept { return false; }

MICROVIEW_INLINE result<void> item_model::fetch_more(const model_index & /*parent*/) const noexcept { return {}; }

MICROVIEW_INLINE void item_model::rows_shown(std::size_t /*first*/, std::size_t /*end*/) const noexcept {}

MICROVIEW_INLINE bool item_model::write_text(const model_index &index, const reloco::sink &out,
                                             item_role role) const noexcept {
  const result<item_ref> value = data(index, role);
  return value && write_value(**value, out);
}

MICROVIEW_INLINE void item_model::listen(const model_listener &l) const noexcept {
  if (listeners_.contains(l)) {
    return;
  }
  listeners_.push_front(l); // off the list of the model it followed
  RELOCO_UNSAFE("~item_model takes every listener off, clearing model_, and a listener leaves as it goes: model_ is "
                "null or live") {
    l.model_.set(reloco::value_ptr<const item_model>(this));
  }
}

MICROVIEW_INLINE void item_model::unlisten(const model_listener &l) const noexcept {
  if (!listeners_.contains(l)) {
    return;
  }
  listeners_.remove(l);
  l.model_.set(nullptr);
}

MICROVIEW_INLINE void item_model::begin(change c, const model_index &parent, std::size_t first,
                                        std::size_t last) const noexcept {
  RELOCO_ASSERT(pending_.get() == change::none, "item_model: a change began before the last one ended");
  pending_.set(c);
  pending_parent_.set(parent);
  pending_first_.set(first);
  pending_last_.set(last);
}

MICROVIEW_INLINE void item_model::end(change c) const noexcept {
  RELOCO_ASSERT(pending_.get() == c, "item_model: a change ended that had not begun");
  pending_.set(change::none);
}

MICROVIEW_INLINE void item_model::begin_insert_rows(const model_index &parent, std::size_t first,
                                                    std::size_t last) const noexcept {
  begin(change::insert_rows, parent, first, last);
  notify([&parent, first, last](const model_listener &l) noexcept { l.rows_inserting(parent, first, last); });
}

MICROVIEW_INLINE void item_model::end_insert_rows() const noexcept {
  end(change::insert_rows);
  notify([this](const model_listener &l) noexcept { l.rows_inserted(pending_parent_.get(), pending_first_.get(), pending_last_.get()); });
}

MICROVIEW_INLINE void item_model::begin_remove_rows(const model_index &parent, std::size_t first,
                                                    std::size_t last) const noexcept {
  begin(change::remove_rows, parent, first, last);
  notify([&parent, first, last](const model_listener &l) noexcept { l.rows_removing(parent, first, last); });
}

MICROVIEW_INLINE void item_model::end_remove_rows() const noexcept {
  end(change::remove_rows);
  notify([this](const model_listener &l) noexcept { l.rows_removed(pending_parent_.get(), pending_first_.get(), pending_last_.get()); });
}

MICROVIEW_INLINE void item_model::begin_insert_columns(const model_index &parent, std::size_t first,
                                                       std::size_t last) const noexcept {
  begin(change::insert_columns, parent, first, last);
  notify([&parent, first, last](const model_listener &l) noexcept { l.columns_inserting(parent, first, last); });
}

MICROVIEW_INLINE void item_model::end_insert_columns() const noexcept {
  end(change::insert_columns);
  notify([this](const model_listener &l) noexcept { l.columns_inserted(pending_parent_.get(), pending_first_.get(), pending_last_.get()); });
}

MICROVIEW_INLINE void item_model::begin_remove_columns(const model_index &parent, std::size_t first,
                                                       std::size_t last) const noexcept {
  begin(change::remove_columns, parent, first, last);
  notify([&parent, first, last](const model_listener &l) noexcept { l.columns_removing(parent, first, last); });
}

MICROVIEW_INLINE void item_model::end_remove_columns() const noexcept {
  end(change::remove_columns);
  notify([this](const model_listener &l) noexcept { l.columns_removed(pending_parent_.get(), pending_first_.get(), pending_last_.get()); });
}

MICROVIEW_INLINE void item_model::begin_reset() const noexcept {
  begin(change::reset, {}, 0, 0);
  notify([](const model_listener &l) noexcept { l.model_resetting(); });
}

MICROVIEW_INLINE void item_model::end_reset() const noexcept {
  end(change::reset);
  notify([](const model_listener &l) noexcept { l.model_reset(); });
}

MICROVIEW_INLINE void item_model::emit_data_changed(const model_index &first, const model_index &last) const noexcept {
  notify([&first, &last](const model_listener &l) noexcept { l.data_changed(first, last); });
}

MICROVIEW_INLINE void item_model::emit_header_changed(orientation o, std::size_t first, std::size_t last) const noexcept {
  notify([o, first, last](const model_listener &l) noexcept { l.header_changed(o, first, last); });
}

// ---- write_value ------------------------------------------------------------------------------------------------

MICROVIEW_INLINE bool write_value(const item_value &value, const reloco::sink &out) noexcept {
  if (const reloco::optional<string_view> t = value.text()) {
    out.write(*t);
    return true;
  }
  if (const reloco::optional<bool> b = value.boolean()) {
    out.write(*b ? string_view("true") : string_view("false"));
    return true;
  }
  if (const reloco::optional<char32_t> c = value.character()) {
    const reloco::utf8_encoded enc = reloco::encode_utf8(*c);
    out.write(enc.view());
    return true;
  }
  if (value.is_signed()) {
    microfmt::format_to(out, "{}", value.integer().value());
    return true;
  }
  if (value.is_unsigned()) {
    microfmt::format_to(out, "{}", value.unsigned_integer().value());
    return true;
  }
#ifdef RELOCO_ENABLE_FLOAT
  if (const reloco::optional<double> d = value.real()) {
    microfmt::format_to(out, "{}", *d);
    return true;
  }
#endif
  return false;
}

// ---- compare_values ---------------------------------------------------------------------------------------------

namespace detail::model_values {

enum class kind : std::uint8_t { none, boolean, number, text, other };

// A whole number as a sign and a magnitude (so signed and unsigned compare by value), or with RELOCO_ENABLE_FLOAT a
// floating-point value.
struct number {
  bool negative = false;
  std::uint64_t magnitude = 0;
#ifdef RELOCO_ENABLE_FLOAT
  bool floating = false;
  double real = 0.0;
#endif
};

// What a value is, for ordering, with its contents.
struct RELOCO_POINTER classified {
  kind what = kind::none;
  bool flag = false;
  number num{};
  string_view text{};
};

[[nodiscard]] inline classified classify(const item_value &v RELOCO_LIFETIMEBOUND) noexcept {
  classified c;
  if (v.is_none()) {
    return c;
  }
  if (const reloco::optional<bool> b = v.boolean()) {
    c.what = kind::boolean;
    c.flag = *b;
    return c;
  }
  if (const reloco::optional<string_view> t = v.text()) {
    c.what = kind::text;
    c.text = *t;
    return c;
  }
  if (const reloco::optional<char32_t> ch = v.character()) {
    c.what = kind::number;
    c.num.magnitude = std::uint64_t{*ch};
    return c;
  }
  if (v.is_unsigned()) {
    c.what = kind::number;
    c.num.magnitude = v.unsigned_integer().value();
    return c;
  }
  if (v.is_signed()) {
    const std::int64_t x = v.integer().value();
    c.what = kind::number;
    c.num.negative = x < 0;
    // |x| of a negative x, written so it cannot overflow.
    c.num.magnitude = x < 0 ? static_cast<std::uint64_t>(-(x + 1)) + 1U : static_cast<std::uint64_t>(x);
    return c;
  }
#ifdef RELOCO_ENABLE_FLOAT
  if (const reloco::optional<double> d = v.real()) {
    c.what = kind::number;
    c.num.floating = true;
    c.num.real = *d;
    return c;
  }
#endif
  c.what = kind::other;
  return c;
}

template <typename T> [[nodiscard]] constexpr reloco::ordering order(const T &a, const T &b) noexcept {
  return a < b ? reloco::ordering::less : (b < a ? reloco::ordering::greater : reloco::ordering::equal);
}

[[nodiscard]] inline reloco::ordering order_numbers(const number &a, const number &b) noexcept {
#ifdef RELOCO_ENABLE_FLOAT
  if (a.floating || b.floating) {
    const auto real = [](const number &n) noexcept {
      if (n.floating) {
        return n.real;
      }
      const auto m = static_cast<double>(n.magnitude);
      return n.negative ? -m : m;
    };
    return order(real(a), real(b));
  }
#endif
  if (a.negative != b.negative) {
    return a.negative ? reloco::ordering::less : reloco::ordering::greater;
  }
  return a.negative ? order(b.magnitude, a.magnitude) : order(a.magnitude, b.magnitude);
}

[[nodiscard]] inline reloco::ordering order_text(string_view a, string_view b) noexcept {
  const std::size_t n = a.size() < b.size() ? a.size() : b.size();
  for (std::size_t i = 0; i < n; ++i) { // ASCII case aside first
    if (const reloco::ordering o = order(ascii_folded(a[i]), ascii_folded(b[i])); o != reloco::ordering::equal) {
      return o;
    }
  }
  if (a.size() != b.size()) {
    return order(a.size(), b.size());
  }
  for (std::size_t i = 0; i < n; ++i) { // then with it: "Apple" before "apple"
    if (const reloco::ordering o = order(a[i], b[i]); o != reloco::ordering::equal) {
      return o;
    }
  }
  return reloco::ordering::equal;
}

} // namespace detail::model_values

MICROVIEW_INLINE reloco::ordering compare_values(const item_value &a, const item_value &b) noexcept {
  using namespace detail::model_values;
  const classified x = classify(a);
  const classified y = classify(b);
  if (x.what != y.what) {
    return order(x.what, y.what);
  }
  if (x.what == kind::boolean) {
    return order(x.flag, y.flag);
  }
  if (x.what == kind::number) {
    return order_numbers(x.num, y.num);
  }
  if (x.what == kind::text) {
    return order_text(x.text, y.text);
  }
  return reloco::ordering::equal;
}

// ---- values from text -------------------------------------------------------------------------------------------

namespace detail::model_values {

// @p text without leading and trailing spaces.
[[nodiscard]] constexpr string_view trimmed(string_view text RELOCO_LIFETIMEBOUND) noexcept {
  while (!text.empty() && text[0] == ' ') {
    text = text.substr(1);
  }
  while (!text.empty() && text[text.size() - 1] == ' ') {
    text = text.substr(0, text.size() - 1);
  }
  return text;
}

// A whole number, as a sign and a magnitude.
[[nodiscard]] inline result<number> parse_integer(string_view text) noexcept {
  number n;
  text = trimmed(text);
  if (!text.empty() && (text[0] == '-' || text[0] == '+')) {
    n.negative = text[0] == '-';
    text = text.substr(1);
  }
  if (text.empty()) {
    return reloco::unexpected(error::invalid_argument);
  }
  for (const char c : text) {
    if (c < '0' || c > '9') {
      return reloco::unexpected(error::invalid_argument);
    }
    const std::uint64_t digit = reloco::checked_cast<std::uint64_t>(c - '0').unwrap_or(0U); // a digit: 0 to 9
    if (n.magnitude > (UINT64_MAX - digit) / 10U) {
      return reloco::unexpected(error::out_of_range);
    }
    n.magnitude = n.magnitude * 10U + digit;
  }
  n.negative = n.negative && n.magnitude != 0;
  return n;
}

} // namespace detail::model_values

MICROVIEW_INLINE result<item_value> value_from_text(const item_value &like, string_view text) noexcept {
  using namespace detail::model_values;
  if (like.is_signed() || like.is_unsigned()) {
    const result<number> n = parse_integer(text);
    if (!n) {
      return reloco::unexpected(n.error());
    }
    if (like.is_unsigned()) {
      if (n->negative) {
        return reloco::unexpected(error::out_of_range);
      }
      return item_value(n->magnitude);
    }
    constexpr auto most = static_cast<std::uint64_t>(INT64_MAX);
    if (n->negative ? n->magnitude > most + 1U : n->magnitude > most) {
      return reloco::unexpected(error::out_of_range);
    }
    // Negative: -(magnitude - 1) - 1, so the most negative one does not overflow on the way.
    return item_value(n->negative ? -static_cast<std::int64_t>(n->magnitude - 1U) - 1
                                  : static_cast<std::int64_t>(n->magnitude));
  }
  if (like.boolean().has_value()) {
    const string_view t = trimmed(text);
    const bool yes = t == "true" || t == "1" || t == "yes";
    if (!yes && t != "false" && t != "0" && t != "no") {
      return reloco::unexpected(error::invalid_argument);
    }
    return item_value(yes);
  }
  return item_value(text);
}

MICROVIEW_INLINE result<void> toggle_checked(const item_model &model, const model_index &index) noexcept {
  if (!model.flags(index).contains(item_flag::checkable)) {
    return reloco::unexpected(error::unsupported_operation);
  }
  bool on = false;
  {
    // The value borrows the model: it ends before the model is written.
    const result<item_ref> now = model.data(index, item_role::checked);
    on = now && (*now)->boolean().value_or(false);
  }
  return model.set_data(index, item_value(!on), item_role::checked);
}

} // namespace microview
