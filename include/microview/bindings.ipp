// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#pragma once

#include "bindings.hpp"
#include "views/controls.hpp"
#include "views/list.hpp"
#include "views/masked_input.hpp"
#include "views/progress.hpp"
#include "views/widgets.hpp"

#include <reloco/array.hpp>
#include <reloco/int_ops.hpp>

namespace microview {

namespace detail::binding {

using key_buffer = reloco::array<char, 128>;

// The key of the segment of @p pointer at @p at (a '/'), decoded (~0, ~1) into @p buf if it must be; @p at moves past.
[[nodiscard]] inline bool next_key(string_view pointer RELOCO_LIFETIME_CAPTURE_BY(key), std::size_t &at,
                                   key_buffer &buf, string_view &key) noexcept {
  if (at >= pointer.size() || pointer[at] != '/') {
    return false;
  }
  const std::size_t start = at + 1;
  std::size_t end = pointer.find('/', start);
  end = end == string_view::npos ? pointer.size() : end;
  const string_view raw = pointer.substr(start, end - start);
  at = end;
  if (raw.find('~') == string_view::npos) {
    key = raw;
    return true;
  }
  std::size_t n = 0;
  for (std::size_t i = 0; i < raw.size(); ++i) {
    char c = raw[i];
    if (c == '~') {
      if (i + 1 == raw.size() || (raw[i + 1] != '0' && raw[i + 1] != '1')) {
        return false;
      }
      c = raw[++i] == '0' ? '~' : '/';
    }
    if (n == buf.size()) {
      return false;
    }
    buf[n++] = c;
  }
  key = string_view(reloco::span<const char>(buf).first(n));
  return true;
}

// An array index: digits, no leading zero.
[[nodiscard]] inline bool index_of(string_view key, std::size_t &out) noexcept {
  if (key.empty() || key.size() > 9 || (key.size() > 1 && key[0] == '0')) {
    return false;
  }
  out = 0;
  for (const char c : key) {
    if (c < '0' || c > '9') {
      return false;
    }
    out = (out * 10) + to_size(c - '0');
  }
  return true;
}

// Whether a change at one pointer may change the value at the other: one is the other, or inside it.
[[nodiscard]] inline bool overlaps(string_view a, string_view b) noexcept {
  const string_view shorter = a.size() < b.size() ? a : b;
  const string_view longer = a.size() < b.size() ? b : a;
  return longer.substr(0, shorter.size()) == shorter &&
         (longer.size() == shorter.size() || longer[shorter.size()] == '/');
}

[[nodiscard]] inline result<std::int64_t> integer_of(const reloco::json &j) noexcept {
  return j.is_number_integer() ? j.get<std::int64_t>() : reloco::unexpected(error::invalid_argument);
}

[[nodiscard]] inline result<reloco::json> text_value(string_view s,
                                                     reloco::allocator_ref alloc RELOCO_LIFETIMEBOUND) noexcept {
  return reloco::json::try_string(s, alloc);
}

[[nodiscard]] inline result<reloco::json> index_value(std::size_t i) noexcept {
  const result<std::int64_t> n = reloco::checked_cast<std::int64_t>(i);
  if (!n) {
    return reloco::unexpected(n.error());
  }
  return reloco::json(*n);
}

// ---- the kinds microview binds ----

inline result<reloco::json> read_input(const view &v, reloco::allocator_ref alloc RELOCO_LIFETIMEBOUND) noexcept {
  return text_value(*object_cast<input_line>(v).value().text(), alloc);
}
inline bool write_input(const view &v, const reloco::json &j) noexcept {
  const result<string_view> s = j.is_string() ? j.get<string_view>() : reloco::unexpected(error::invalid_argument);
  if (!s) {
    return false;
  }
  const input_line &line = object_cast<input_line>(v).value();
  if (*line.text() == *s) { // the text's borrow ends with the condition, before set_text writes it
    return true;
  }
  return static_cast<bool>(line.set_text(*s));
}

inline result<reloco::json> read_masked(const view &v, reloco::allocator_ref alloc RELOCO_LIFETIMEBOUND) noexcept {
  return text_value(object_cast<masked_input>(v).value().text(), alloc);
}
inline bool write_masked(const view &v, const reloco::json &j) noexcept {
  const result<string_view> s = j.is_string() ? j.get<string_view>() : reloco::unexpected(error::invalid_argument);
  if (s && object_cast<masked_input>(v).value().text() != *s) {
    object_cast<masked_input>(v).value().set_text(*s);
  }
  return static_cast<bool>(s);
}

inline result<reloco::json> read_check(const view &v, reloco::allocator_ref /*alloc*/) noexcept {
  return reloco::json(object_cast<check_box>(v).value().checked());
}
inline bool write_check(const view &v, const reloco::json &j) noexcept {
  const result<bool> b = j.is_boolean() ? j.get<bool>() : reloco::unexpected(error::invalid_argument);
  if (b) {
    object_cast<check_box>(v).value().set_checked(*b);
  }
  return static_cast<bool>(b);
}

inline result<reloco::json> read_radio(const view &v, reloco::allocator_ref /*alloc*/) noexcept {
  return index_value(object_cast<radio_buttons>(v).value().value());
}
inline bool write_radio(const view &v, const reloco::json &j) noexcept {
  const result<std::int64_t> n = integer_of(j);
  auto &r = object_cast<radio_buttons>(v).value();
  if (!n || *n < 0 || to_size(*n) >= r.items().size()) {
    return false;
  }
  r.set_value(to_size(*n));
  return true;
}

inline result<reloco::json> read_list(const view &v, reloco::allocator_ref /*alloc*/) noexcept {
  return index_value(object_cast<list_box>(v).value().current());
}
inline bool write_list(const view &v, const reloco::json &j) noexcept {
  const result<std::int64_t> n = integer_of(j);
  if (!n || *n < 0) {
    return false;
  }
  object_cast<list_box>(v).value().set_current(to_size(*n));
  return true;
}

inline result<reloco::json> read_spin(const view &v, reloco::allocator_ref /*alloc*/) noexcept {
  return reloco::json(object_cast<spin_box>(v).value().value());
}
inline bool write_spin(const view &v, const reloco::json &j) noexcept {
  const result<std::int64_t> n = integer_of(j);
  if (n) {
    object_cast<spin_box>(v).value().set_value(*n);
  }
  return static_cast<bool>(n);
}

inline result<reloco::json> shows_only(const view & /*v*/, reloco::allocator_ref /*alloc*/) noexcept {
  return reloco::unexpected(error::unsupported_operation);
}
inline bool write_progress(const view &v, const reloco::json &j) noexcept {
  const result<std::int64_t> n = integer_of(j);
  if (n) {
    object_cast<progress_bar>(v).value().set_value(*n);
  }
  return static_cast<bool>(n);
}
template <typename T> bool write_text(const view &v, const reloco::json &j) noexcept {
  const result<string_view> s = j.is_string() ? j.get<string_view>() : reloco::unexpected(error::invalid_argument);
  if (s) {
    object_cast<T>(v).value().set_text(*s); // a view of the document's string: refresh() after changing it in place
  }
  return static_cast<bool>(s);
}

// More derived classes first: the first a view is wins.
inline constexpr reloco::array<binding_kind, 9> builtin{{
    {reloco::type_id::of<masked_input>(), read_masked, write_masked},
    {reloco::type_id::of<input_line>(), read_input, write_input},
    {reloco::type_id::of<check_box>(), read_check, write_check},
    {reloco::type_id::of<radio_buttons>(), read_radio, write_radio},
    {reloco::type_id::of<list_box>(), read_list, write_list},
    {reloco::type_id::of<spin_box>(), read_spin, write_spin},
    {reloco::type_id::of<progress_bar>(), shows_only, write_progress},
    {reloco::type_id::of<static_text>(), shows_only, write_text<static_text>},
    {reloco::type_id::of<label>(), shows_only, write_text<label>},
}};

} // namespace detail::binding

MICROVIEW_INLINE reloco::span<const binding_kind> builtin_binding_kinds() noexcept {
  return detail::binding::builtin.as_span();
}

MICROVIEW_INLINE reloco::optional<const reloco::json &> find_pointer(const reloco::json &doc,
                                                                     string_view pointer) noexcept {
  reloco::optional<const reloco::json &> node = doc;
  detail::binding::key_buffer buf{};
  for (std::size_t at = 0; at < pointer.size();) {
    string_view key;
    if (!detail::binding::next_key(pointer, at, buf, key)) {
      return reloco::nullopt;
    }
    std::size_t i = 0;
    const result<const reloco::json &> next = node->is_object() ? node->try_at(key)
                                              : node->is_array() && detail::binding::index_of(key, i)
                                                  ? node->try_at(i)
                                                  : reloco::unexpected(error::not_found);
    if (!next) {
      return reloco::nullopt;
    }
    node = next.value();
  }
  return node;
}

MICROVIEW_INLINE data_bindings::data_bindings(const application &app, reloco::allocator_ref alloc) noexcept
    : data_(std::in_place, reloco::json::object(alloc)), bound_(std::in_place, alloc) {
  app.add_watcher(*this);
}

MICROVIEW_INLINE data_bindings::~data_bindings() = default; // the watcher takes itself off

MICROVIEW_INLINE result<reloco::cell_ref<const reloco::json &>> data_bindings::get(string_view pointer) const noexcept {
  return data_.borrow().try_map([pointer](const reloco::json &doc) noexcept -> result<const reloco::json &> {
    const reloco::optional<const reloco::json &> found = find_pointer(doc, pointer);
    if (!found) {
      return reloco::unexpected(error::not_found);
    }
    return *found;
  });
}

MICROVIEW_INLINE result<void> data_bindings::set_data(const reloco::json &doc) const noexcept {
  result<reloco::json> copy = doc.try_clone(allocator());
  if (!copy) {
    return reloco::unexpected(copy.error());
  }
  {
    const auto held = data_.borrow_mut();
    *held = std::move(*copy);
  }
  refresh();
  return {};
}

MICROVIEW_INLINE result<void> data_bindings::set(string_view pointer, const reloco::json &value) const noexcept {
  if (!pointer.empty() && pointer[0] != '/') {
    return reloco::unexpected(error::invalid_argument);
  }
  result<reloco::json> copy = value.try_clone(allocator());
  if (!copy) {
    return reloco::unexpected(copy.error());
  }
  // The document is borrowed while the value goes in, and given back before any view is shown it.
  const result<void> stored = store(pointer, std::move(*copy));
  if (!stored) {
    return stored;
  }
  for (std::size_t i = 0; i < size(); ++i) { // by index, borrowing each time: showing may reach a watcher
    bool hit = false;
    {
      const auto bound = bound_.borrow();
      hit = detail::binding::overlaps((*bound)[i].pointer.view(), pointer);
    }
    if (hit) {
      show(i);
    }
  }
  return {};
}

MICROVIEW_INLINE result<void> data_bindings::store(string_view pointer, reloco::json value) const noexcept {
  const auto doc = data_.borrow_mut();
  if (pointer.empty()) {
    *doc = std::move(value);
    return {};
  }
  // Down the pointer, making the objects that are not there; the last key gets the value.
  reloco::optional<reloco::json &> node = *doc;
  detail::binding::key_buffer buf{};
  for (std::size_t at = 0; at < pointer.size();) {
    string_view key;
    if (!detail::binding::next_key(pointer, at, buf, key)) {
      return reloco::unexpected(error::invalid_argument);
    }
    const bool last = at >= pointer.size();
    if (node->is_null()) {
      *node = reloco::json::object(node->get_allocator()); // a null made here has the document's allocator
    }
    std::size_t i = 0;
    if (node->is_object()) {
      if (last) { // the value goes in, and the walk ends with it (Rust: a move in a loop must leave it)
        if (const result<reloco::json &> set = node->try_set(key, std::move(value)); !set) {
          return reloco::unexpected(set.error());
        }
        break;
      }
      result<reloco::json &> next = node->try_at(key);
      if (!next) {
        next = node->try_set(key, reloco::json(nullptr));
      }
      if (!next) {
        return reloco::unexpected(next.error());
      }
      node = next.value();
    } else if (node->is_array() && detail::binding::index_of(key, i)) {
      const result<reloco::json &> next = node->try_at(i);
      if (!next) {
        return reloco::unexpected(error::out_of_bounds);
      }
      if (last) {
        *next = std::move(value);
        break;
      }
      node = next.value();
    } else {
      return reloco::unexpected(error::invalid_argument);
    }
  }
  return {};
}

MICROVIEW_INLINE reloco::optional<const binding_kind &> data_bindings::kind_of(const view &v) const noexcept {
  for (const binding_kind &k : kinds_.get()) {
    if (v.is_a(k.type)) {
      return k;
    }
  }
  for (const binding_kind &k : detail::binding::builtin) {
    if (v.is_a(k.type)) {
      return k;
    }
  }
  return reloco::nullopt;
}

MICROVIEW_INLINE result<void> data_bindings::bind(const view &v, string_view pointer) const noexcept {
  if (!pointer.empty() && pointer[0] != '/') {
    return reloco::unexpected(error::invalid_argument);
  }
  const reloco::optional<const binding_kind &> kind = kind_of(v);
  if (!kind) {
    return reloco::unexpected(error::unsupported_operation);
  }
  unbind(v);
  binding b{&v, reloco::string(allocator()), kind};
  if (const result<void> r = b.pointer.try_assign(pointer); !r) {
    return r;
  }
  std::size_t added = 0;
  {
    const auto bound = bound_.borrow_mut();
    if (!bound->try_push_back(std::move(b))) {
      return reloco::unexpected(error::allocation_failed);
    }
    added = bound->size() - 1;
  }
  if (get(pointer)) {
    show(added);
    return {};
  }
  return take(added, false);
}

MICROVIEW_INLINE result<void> data_bindings::bind_all(const view_set &set) const noexcept {
  result<void> out{};
  set.for_each_binding([this, &out](const view &v, string_view pointer) noexcept {
    if (const result<void> r = bind(v, pointer); !r && out) {
      out = r; // the first failure; the others are bound still
    }
  });
  return out;
}

MICROVIEW_INLINE void data_bindings::unbind(const view &v) const noexcept {
  const auto bound = bound_.borrow_mut();
  bound->retain([&v](const binding &b) noexcept { return b.v.get() != &v; });
}

MICROVIEW_INLINE reloco::cell_ref<string_view> data_bindings::pointer_of(const view &v) const noexcept {
  return bound_.borrow().map([&v](const reloco::vector<binding> &bound) noexcept {
    for (const binding &b : bound) {
      if (b.v.get() == &v) {
        return b.pointer.view();
      }
    }
    return string_view{};
  });
}

MICROVIEW_INLINE void data_bindings::refresh() const noexcept {
  for (std::size_t i = 0; i < size(); ++i) { // by index: showing may reach a watcher
    show(i);
  }
}

MICROVIEW_INLINE void data_bindings::show(std::size_t i) const noexcept {
  // The binding's parts are copied out: the view written may reach the bindings again (they ignore it, showing).
  reloco::optional<const binding_kind &> kind{};
  reloco::value_ptr<const view> target{};
  const auto doc = data_.borrow();
  reloco::optional<const reloco::json &> value{};
  {
    const auto bound = bound_.borrow();
    const binding &b = (*bound)[i];
    kind = b.kind;
    target = b.v;
    value = find_pointer(*doc, b.pointer.view());
  }
  if (!value || kind->write == nullptr) {
    return;
  }
  const bool was = showing_.replace(true);
  (void)kind->write(view_at(target), *value);
  showing_.set(was);
}

MICROVIEW_INLINE result<void> data_bindings::take(std::size_t i, bool tell) const noexcept {
  reloco::optional<const binding_kind &> kind{};
  reloco::value_ptr<const view> target{};
  // Copied: set may show the value in views whose writes reach the bindings again.
  reloco::string pointer(allocator());
  {
    const auto bound = bound_.borrow();
    const binding &b = (*bound)[i];
    kind = b.kind;
    target = b.v;
    if (const result<void> r = pointer.try_assign(b.pointer.view()); !r) {
      return r;
    }
  }
  if (kind->read == nullptr) {
    return {};
  }
  const result<reloco::json> value = kind->read(view_at(target), allocator());
  if (!value) {
    return {}; // a view that only shows: nothing to put there
  }
  const bool was = showing_.replace(true); // the views shown the value do not hand it back
  const result<void> r = set(pointer.view(), *value);
  showing_.set(was);
  if (r && tell) {
    change_handler handler = on_change_.take(); // Rust's Cell::take: it may set another while it runs
    if (handler) {
      handler(pointer.view());
    }
    change_handler set_meanwhile = on_change_.take();
    on_change_.set(set_meanwhile ? std::move(set_meanwhile) : std::move(handler));
  }
  return r;
}

MICROVIEW_INLINE void data_bindings::watched_value_changed(const view &v) const noexcept {
  if (showing_.get()) {
    return; // shown a value by the bindings: no news
  }
  reloco::optional<std::size_t> found{};
  {
    const auto bound = bound_.borrow();
    for (std::size_t i = 0; i < bound->size(); ++i) {
      if ((*bound)[i].v.get() == &v) {
        found = i;
        break;
      }
    }
  }
  if (found) {
    (void)take(*found, true);
  }
}

MICROVIEW_INLINE void data_bindings::watched_view_leaving(const view &v) const noexcept {
  const auto bound = bound_.borrow_mut();
  bound->retain([&v](const binding &b) noexcept {
    for (reloco::optional<const view &> w = view_of(b); w; w = w->owner()) {
      if (w.as_ptr() == &v) {
        return false;
      }
    }
    return true;
  });
}

} // namespace microview
