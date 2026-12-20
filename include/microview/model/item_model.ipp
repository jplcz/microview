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
                                                   const model_index & /*last*/) noexcept {}
MICROVIEW_INLINE void model_listener::header_changed(orientation /*o*/, std::size_t /*first*/,
                                                     std::size_t /*last*/) noexcept {}
MICROVIEW_INLINE void model_listener::rows_inserting(const model_index & /*parent*/, std::size_t /*first*/,
                                                     std::size_t /*last*/) noexcept {}
MICROVIEW_INLINE void model_listener::rows_inserted(const model_index & /*parent*/, std::size_t /*first*/,
                                                    std::size_t /*last*/) noexcept {}
MICROVIEW_INLINE void model_listener::rows_removing(const model_index & /*parent*/, std::size_t /*first*/,
                                                    std::size_t /*last*/) noexcept {}
MICROVIEW_INLINE void model_listener::rows_removed(const model_index & /*parent*/, std::size_t /*first*/,
                                                   std::size_t /*last*/) noexcept {}
MICROVIEW_INLINE void model_listener::columns_inserting(const model_index & /*parent*/, std::size_t /*first*/,
                                                        std::size_t /*last*/) noexcept {}
MICROVIEW_INLINE void model_listener::columns_inserted(const model_index & /*parent*/, std::size_t /*first*/,
                                                       std::size_t /*last*/) noexcept {}
MICROVIEW_INLINE void model_listener::columns_removing(const model_index & /*parent*/, std::size_t /*first*/,
                                                       std::size_t /*last*/) noexcept {}
MICROVIEW_INLINE void model_listener::columns_removed(const model_index & /*parent*/, std::size_t /*first*/,
                                                      std::size_t /*last*/) noexcept {}
MICROVIEW_INLINE void model_listener::model_resetting() noexcept {}
MICROVIEW_INLINE void model_listener::model_reset() noexcept {}
MICROVIEW_INLINE void model_listener::model_gone() noexcept {}

// ---- item_model -------------------------------------------------------------------------------------------------

MICROVIEW_INLINE item_model::~item_model() {
  while (const reloco::optional<model_listener &> l = listeners_.front()) {
    listeners_.remove(*l);
    l->model_ = nullptr;
    l->model_gone();
  }
}

MICROVIEW_INLINE bool item_model::has_children(const model_index &parent) const noexcept {
  return row_count(parent) > 0;
}

MICROVIEW_INLINE result<void> item_model::set_data(const model_index & /*index*/, reloco::any /*value*/,
                                                   item_role /*role*/) noexcept {
  return reloco::unexpected(error::unsupported_operation);
}

MICROVIEW_INLINE result<reloco::any> item_model::header_data(std::size_t section, orientation /*o*/,
                                                             item_role role) const noexcept {
  if (role != item_role::display) {
    return reloco::any{};
  }
  return make_value(std::uint64_t{section} + 1U);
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
  if (const result<reloco::any> held = data(index, item_role::key); held) {
    std::uint64_t named = 0;
    bool found = false;
    if (const reloco::optional<const std::uint64_t &> u = held->downcast_ref<std::uint64_t>()) {
      named = *u;
      found = true;
    } else if (const reloco::optional<const std::int64_t &> s = held->downcast_ref<std::int64_t>()) {
      // the bits are kept as they are; a key is a name, not a number.
      named = static_cast<std::uint64_t>(*s);
      found = true;
    }
    if (found) {
      return item_key{named};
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
      if (node.row() + 1 < row_count(up)) {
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

MICROVIEW_INLINE result<void> item_model::sort(std::size_t /*column*/, bool /*ascending*/) noexcept {
  return reloco::unexpected(error::unsupported_operation);
}

MICROVIEW_INLINE bool item_model::can_fetch_more(const model_index & /*parent*/) const noexcept { return false; }

MICROVIEW_INLINE result<void> item_model::fetch_more(const model_index & /*parent*/) noexcept { return {}; }

MICROVIEW_INLINE void item_model::rows_shown(std::size_t /*first*/, std::size_t /*end*/) noexcept {}

MICROVIEW_INLINE bool item_model::write_text(const model_index &index, const reloco::sink &out,
                                             item_role role) const noexcept {
  const result<reloco::any> value = data(index, role);
  return value && write_value(*value, out);
}

MICROVIEW_INLINE void item_model::listen(model_listener &l) noexcept {
  if (listeners_.contains(l)) {
    return;
  }
  listeners_.push_front(l); // off the list of the model it followed
  RELOCO_UNSAFE("~item_model takes every listener off, clearing model_, and a listener leaves as it goes: model_ is "
                "null or live") {
    l.model_ = this;
  }
}

MICROVIEW_INLINE void item_model::unlisten(model_listener &l) noexcept {
  if (!listeners_.contains(l)) {
    return;
  }
  listeners_.remove(l);
  l.model_ = nullptr;
}

MICROVIEW_INLINE void item_model::begin(change c, const model_index &parent, std::size_t first,
                                        std::size_t last) noexcept {
  RELOCO_ASSERT(pending_ == change::none, "item_model: a change began before the last one ended");
  pending_ = c;
  pending_parent_ = parent;
  pending_first_ = first;
  pending_last_ = last;
}

MICROVIEW_INLINE void item_model::end(change c) noexcept {
  RELOCO_ASSERT(pending_ == c, "item_model: a change ended that had not begun");
  pending_ = change::none;
}

MICROVIEW_INLINE void item_model::begin_insert_rows(const model_index &parent, std::size_t first,
                                                    std::size_t last) noexcept {
  begin(change::insert_rows, parent, first, last);
  notify([&parent, first, last](model_listener &l) noexcept { l.rows_inserting(parent, first, last); });
}

MICROVIEW_INLINE void item_model::end_insert_rows() noexcept {
  end(change::insert_rows);
  notify([this](model_listener &l) noexcept { l.rows_inserted(pending_parent_, pending_first_, pending_last_); });
}

MICROVIEW_INLINE void item_model::begin_remove_rows(const model_index &parent, std::size_t first,
                                                    std::size_t last) noexcept {
  begin(change::remove_rows, parent, first, last);
  notify([&parent, first, last](model_listener &l) noexcept { l.rows_removing(parent, first, last); });
}

MICROVIEW_INLINE void item_model::end_remove_rows() noexcept {
  end(change::remove_rows);
  notify([this](model_listener &l) noexcept { l.rows_removed(pending_parent_, pending_first_, pending_last_); });
}

MICROVIEW_INLINE void item_model::begin_insert_columns(const model_index &parent, std::size_t first,
                                                       std::size_t last) noexcept {
  begin(change::insert_columns, parent, first, last);
  notify([&parent, first, last](model_listener &l) noexcept { l.columns_inserting(parent, first, last); });
}

MICROVIEW_INLINE void item_model::end_insert_columns() noexcept {
  end(change::insert_columns);
  notify([this](model_listener &l) noexcept { l.columns_inserted(pending_parent_, pending_first_, pending_last_); });
}

MICROVIEW_INLINE void item_model::begin_remove_columns(const model_index &parent, std::size_t first,
                                                       std::size_t last) noexcept {
  begin(change::remove_columns, parent, first, last);
  notify([&parent, first, last](model_listener &l) noexcept { l.columns_removing(parent, first, last); });
}

MICROVIEW_INLINE void item_model::end_remove_columns() noexcept {
  end(change::remove_columns);
  notify([this](model_listener &l) noexcept { l.columns_removed(pending_parent_, pending_first_, pending_last_); });
}

MICROVIEW_INLINE void item_model::begin_reset() noexcept {
  begin(change::reset, {}, 0, 0);
  notify([](model_listener &l) noexcept { l.model_resetting(); });
}

MICROVIEW_INLINE void item_model::end_reset() noexcept {
  end(change::reset);
  notify([](model_listener &l) noexcept { l.model_reset(); });
}

MICROVIEW_INLINE void item_model::emit_data_changed(const model_index &first, const model_index &last) noexcept {
  notify([&first, &last](model_listener &l) noexcept { l.data_changed(first, last); });
}

MICROVIEW_INLINE void item_model::emit_header_changed(orientation o, std::size_t first, std::size_t last) noexcept {
  notify([o, first, last](model_listener &l) noexcept { l.header_changed(o, first, last); });
}

// ---- write_value ------------------------------------------------------------------------------------------------

namespace detail::model_text {

// Writes @p value with microfmt when @p held holds a T.
template <typename T> [[nodiscard]] bool write_as(const reloco::any &held, const reloco::sink &out) noexcept {
  if (const reloco::optional<const T &> v = held.downcast_ref<T>()) {
    microfmt::format_to(out, "{}", *v);
    return true;
  }
  return false;
}

} // namespace detail::model_text

MICROVIEW_INLINE bool write_value(const reloco::any &value, const reloco::sink &out) noexcept {
  using detail::model_text::write_as;
  if (!value.has_value()) {
    return false;
  }
  if (const reloco::optional<const string_view &> s = value.downcast_ref<string_view>()) {
    out.write(*s);
    return true;
  }
  if (const reloco::optional<const reloco::string &> s = value.downcast_ref<reloco::string>()) {
    out.write(s->view());
    return true;
  }
  if (const reloco::optional<const bool &> b = value.downcast_ref<bool>()) {
    out.write(*b ? string_view("true") : string_view("false"));
    return true;
  }
  if (const reloco::optional<const char32_t &> c = value.downcast_ref<char32_t>()) {
    const reloco::utf8_encoded enc = reloco::encode_utf8(*c);
    out.write(enc.view());
    return true;
  }
  return write_as<int>(value, out) || write_as<unsigned>(value, out) || write_as<long>(value, out) ||
         write_as<unsigned long>(value, out) || write_as<long long>(value, out) ||
         write_as<unsigned long long>(value, out) || write_as<short>(value, out) || write_as<unsigned short>(value, out)
#ifdef RELOCO_ENABLE_FLOAT
         || write_as<double>(value, out) || write_as<float>(value, out)
#endif
      ;
}

// ---- compare_values ---------------------------------------------------------------------------------------------

namespace detail::model_values {

enum class kind : std::uint8_t { none, boolean, number, text, other };

// An integer as a sign and a magnitude (so every integer type compares by value), or with RELOCO_ENABLE_FLOAT a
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

template <typename T> [[nodiscard]] bool take_integer(const reloco::any &v, number &n) noexcept {
  const reloco::optional<const T &> p = v.downcast_ref<T>();
  if (!p) {
    return false;
  }
  if constexpr (std::is_signed_v<T>) {
    const long long x = *p;
    n.negative = x < 0;
    // |x| of a negative x, written so it cannot overflow.
    n.magnitude = x < 0 ? static_cast<std::uint64_t>(-(x + 1)) + 1U : static_cast<std::uint64_t>(x);
  } else {
    n.magnitude = std::uint64_t{*p};
  }
  return true;
}

[[nodiscard]] inline classified classify(const reloco::any &v) noexcept {
  classified c;
  if (!v.has_value()) {
    return c;
  }
  if (const reloco::optional<const bool &> b = v.downcast_ref<bool>()) {
    c.what = kind::boolean;
    c.flag = *b;
    return c;
  }
  if (const reloco::optional<const string_view &> s = v.downcast_ref<string_view>()) {
    c.what = kind::text;
    c.text = *s;
    return c;
  }
  if (const reloco::optional<const reloco::string &> s = v.downcast_ref<reloco::string>()) {
    c.what = kind::text;
    c.text = s->view();
    return c;
  }
  if (const reloco::optional<const char32_t &> ch = v.downcast_ref<char32_t>()) {
    c.what = kind::number;
    c.num.magnitude = std::uint64_t{*ch};
    return c;
  }
  if (take_integer<int>(v, c.num) || take_integer<unsigned>(v, c.num) || take_integer<long>(v, c.num) ||
      take_integer<unsigned long>(v, c.num) || take_integer<long long>(v, c.num) ||
      take_integer<unsigned long long>(v, c.num) || take_integer<short>(v, c.num) ||
      take_integer<unsigned short>(v, c.num)) {
    c.what = kind::number;
    return c;
  }
#ifdef RELOCO_ENABLE_FLOAT
  if (const reloco::optional<const double &> d = v.downcast_ref<double>()) {
    c.what = kind::number;
    c.num.floating = true;
    c.num.real = *d;
    return c;
  }
  if (const reloco::optional<const float &> f = v.downcast_ref<float>()) {
    c.what = kind::number;
    c.num.floating = true;
    c.num.real = static_cast<double>(*f);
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

MICROVIEW_INLINE reloco::ordering compare_values(const reloco::any &a, const reloco::any &b) noexcept {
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

MICROVIEW_INLINE reloco::optional<std::int64_t> value_as_integer(const reloco::any &value) noexcept {
  const detail::model_values::classified c = detail::model_values::classify(value);
#ifdef RELOCO_ENABLE_FLOAT
  if (c.num.floating) {
    return reloco::nullopt;
  }
#endif
  if (c.what != detail::model_values::kind::number) {
    return reloco::nullopt;
  }
  if (c.num.magnitude == 0) {
    return reloco::optional<std::int64_t>(0);
  }
  // Negative: -(magnitude - 1) - 1, so the most negative one does not overflow on the way.
  const result<std::int64_t> m = reloco::checked_cast<std::int64_t>(c.num.magnitude - (c.num.negative ? 1U : 0U));
  if (!m) {
    return reloco::nullopt;
  }
  return reloco::optional<std::int64_t>(c.num.negative ? -*m - 1 : *m);
}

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

// @p text as a T.
template <typename T>
[[nodiscard]] result<reloco::any> integer_as(string_view text,
                                             reloco::allocator_ref alloc RELOCO_LIFETIMEBOUND) noexcept {
  const result<number> n = parse_integer(text);
  if (!n) {
    return reloco::unexpected(n.error());
  }
  constexpr auto most = static_cast<std::uint64_t>(std::numeric_limits<T>::max());
  if constexpr (std::is_signed_v<T>) {
    if (n->negative ? n->magnitude > most + 1U : n->magnitude > most) {
      return reloco::unexpected(error::out_of_range);
    }
    // Negative: -(magnitude - 1) - 1, so the most negative T does not overflow on the way.
    return reloco::any::try_allocate(alloc, n->negative ? static_cast<T>(-static_cast<T>(n->magnitude - 1U) - 1)
                                                        : static_cast<T>(n->magnitude));
  } else {
    if (n->negative || n->magnitude > most) {
      return reloco::unexpected(error::out_of_range);
    }
    return reloco::any::try_allocate(alloc, static_cast<T>(n->magnitude));
  }
}

} // namespace detail::model_values

MICROVIEW_INLINE result<reloco::any> value_from_text(const reloco::any &like, string_view text,
                                                     reloco::allocator_ref alloc) noexcept {
  using namespace detail::model_values;
  if (like.downcast_ref<int>().has_value()) {
    return integer_as<int>(text, alloc);
  }
  if (like.downcast_ref<unsigned>().has_value()) {
    return integer_as<unsigned>(text, alloc);
  }
  if (like.downcast_ref<long>().has_value()) {
    return integer_as<long>(text, alloc);
  }
  if (like.downcast_ref<unsigned long>().has_value()) {
    return integer_as<unsigned long>(text, alloc);
  }
  if (like.downcast_ref<long long>().has_value()) {
    return integer_as<long long>(text, alloc);
  }
  if (like.downcast_ref<unsigned long long>().has_value()) {
    return integer_as<unsigned long long>(text, alloc);
  }
  if (like.downcast_ref<short>().has_value()) {
    return integer_as<short>(text, alloc);
  }
  if (like.downcast_ref<unsigned short>().has_value()) {
    return integer_as<unsigned short>(text, alloc);
  }
  if (like.downcast_ref<bool>().has_value()) {
    const string_view t = trimmed(text);
    const bool yes = t == "true" || t == "1" || t == "yes";
    if (!yes && t != "false" && t != "0" && t != "no") {
      return reloco::unexpected(error::invalid_argument);
    }
    return reloco::any::try_allocate(alloc, yes);
  }
  if (like.downcast_ref<reloco::string>().has_value()) {
    result<reloco::string> s = reloco::string::try_allocate(alloc, text);
    if (!s) {
      return reloco::unexpected(s.error());
    }
    return reloco::any::try_allocate(alloc, std::move(*s));
  }
  return reloco::any::try_allocate(alloc, text);
}

MICROVIEW_INLINE result<void> toggle_checked(item_model &model, const model_index &index) noexcept {
  if (!model.flags(index).contains(item_flag::checkable)) {
    return reloco::unexpected(error::unsupported_operation);
  }
  const result<reloco::any> now = model.data(index, item_role::checked);
  const reloco::optional<const bool &> on = now ? now->downcast_ref<bool>() : reloco::nullopt;
  result<reloco::any> flipped = model.make_value(!(on && *on));
  if (!flipped) {
    return reloco::unexpected(flipped.error());
  }
  return model.set_data(index, std::move(*flipped), item_role::checked);
}

} // namespace microview
