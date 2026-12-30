// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#pragma once

#include "sort_filter_proxy.hpp"

#include <reloco/array.hpp>
#include <reloco/span.hpp>

namespace microview {

namespace detail::proxy {

// Whether @p text contains @p part, ignoring ASCII case.
[[nodiscard]] inline bool contains_folded(string_view text, string_view part) noexcept {
  if (part.size() > text.size()) {
    return false;
  }
  for (std::size_t at = 0; at + part.size() <= text.size(); ++at) {
    std::size_t i = 0;
    while (i < part.size() && ascii_folded(text[at + i]) == ascii_folded(part[i])) {
      ++i;
    }
    if (i == part.size()) {
      return true;
    }
  }
  return false;
}

// A value as text, cut at the buffer's size.
struct value_text {
  reloco::array<char, 128> bytes{};
  std::size_t size{0};

  void append(string_view sv) noexcept {
    for (const char c : sv) {
      if (size < bytes.size()) {
        bytes[size++] = c;
      }
    }
  }
  [[nodiscard]] reloco::sink as_sink() & noexcept RELOCO_LIFETIMEBOUND {
    return reloco::sink::to<&value_text::append>(*this);
  }
  [[nodiscard]] string_view view() const & noexcept RELOCO_LIFETIMEBOUND {
    return string_view(reloco::span<const char>(bytes).first(size));
  }
  string_view view() const && = delete;
};

} // namespace detail::proxy

MICROVIEW_INLINE sort_filter_proxy::sort_filter_proxy(reloco::allocator_ref alloc) noexcept
    : proxy_model(alloc), to_source_(std::in_place, alloc), to_proxy_(std::in_place, alloc), text_(std::in_place, alloc) {}

MICROVIEW_INLINE sort_filter_proxy::~sort_filter_proxy() = default;

MICROVIEW_INLINE result<void> sort_filter_proxy::set_text_filter(string_view text, std::size_t column) const noexcept {
  {
    const auto text_ref = text_.borrow_mut();
    if (const result<void> r = text_ref->try_assign(text); !r) {
      return r;
    }
    const auto filter = filter_.borrow_mut();
    (*filter) = nullptr;
  }
  text_column_.set(column);
  refresh();
  return status_.get();
}

MICROVIEW_INLINE void sort_filter_proxy::clear_filter() const noexcept {
  {
    const auto text = text_.borrow_mut();
    const auto filter = filter_.borrow_mut();
    (*filter) = nullptr;
    text->clear();
  }
  refresh();
}

MICROVIEW_INLINE result<void> sort_filter_proxy::sort(std::size_t column, bool ascending) const noexcept {
  sorted_.set(true);
  sort_column_.set(column);
  ascending_.set(ascending);
  refresh();
  return status_.get();
}

MICROVIEW_INLINE void sort_filter_proxy::clear_sort() const noexcept {
  sorted_.set(false);
  refresh();
}

MICROVIEW_INLINE void sort_filter_proxy::set_sort_role(item_role role) const noexcept {
  role_.set(role);
  refresh();
}

MICROVIEW_INLINE bool sort_filter_proxy::keeps(const item_model &source, std::size_t row) const noexcept {
  const auto text_ref = text_.borrow();
  const auto filter = filter_.borrow_mut();
  if ((*filter)) {
    return (*filter)(source, row);
  }
  if (text_ref->empty()) {
    return true;
  }
  const result<item_ref> value = source.data(source.index(row, text_column_.get(), {}), role_.get());
  if (!value) {
    return false;
  }
  if (const reloco::optional<string_view> s = (*value)->text()) {
    return detail::proxy::contains_folded(*s, text_ref->view());
  }
  detail::proxy::value_text written;
  return write_value(**value, written.as_sink()) && detail::proxy::contains_folded(written.view(), text_ref->view());
}

MICROVIEW_INLINE bool sort_filter_proxy::goes_before(const item_model &source, std::size_t a, std::size_t b) const noexcept {
  const auto less_ref = less_.borrow_mut();
  const model_index x = source.index(a, sort_column_.get(), {});
  const model_index y = source.index(b, sort_column_.get(), {});
  if ((*less_ref)) {
    return (*less_ref)(x, y);
  }
  const result<item_ref> u = source.data(x, role_.get());
  const result<item_ref> v = source.data(y, role_.get());
  if (!u || !v) {
    return false; // unreadable values keep their order
  }
  return compare_values(**u, **v) == reloco::ordering::less;
}

MICROVIEW_INLINE result<void> sort_filter_proxy::build() const noexcept {
  const auto to_source = to_source_.borrow_mut();
  const auto to_proxy = to_proxy_.borrow_mut();
  to_source->clear();
  to_proxy->clear();
  const reloco::optional<const item_model &> s = source();
  if (!s) {
    return {};
  }
  const std::size_t n = s->row_count({});
  if (const result<void> r = to_source->try_reserve(n); !r) {
    return r;
  }
  if (const result<void> r = to_proxy->try_resize(n, hidden); !r) {
    return r;
  }
  for (std::size_t row = 0; row < n; ++row) {
    if (keeps(*s, row)) {
      (void)to_source->try_push_back(row); // reserved: cannot fail
    }
  }
  if (sorted_.get() && sort_column_.get() < s->column_count({})) {
    const item_model &src = *s;
    const reloco::span<std::size_t> rows((*to_source));
    rows.sort_by([this, &src](std::size_t a, std::size_t b) noexcept {
      return ascending_.get() ? goes_before(src, a, b) : goes_before(src, b, a);
    });
  }
  for (std::size_t i = 0; i < to_source->size(); ++i) {
    (*to_proxy)[(*to_source)[i]] = i;
  }
  return {};
}

MICROVIEW_INLINE void sort_filter_proxy::rebuild() const noexcept {
  status_.set(build());
  if (!status_.get()) {
    const auto to_source = to_source_.borrow_mut();
    const auto to_proxy = to_proxy_.borrow_mut();
    to_source->clear();
    to_proxy->clear();
  }
}

MICROVIEW_INLINE model_index sort_filter_proxy::map_to_source(const model_index &proxy) const noexcept {
  const auto to_source = to_source_.borrow();
  const reloco::optional<const item_model &> s = source();
  if (!s || !proxy.valid() || proxy.model().as_ptr() != this || proxy.row() >= to_source->size()) {
    return {};
  }
  return s->index((*to_source)[proxy.row()], proxy.column(), {});
}

MICROVIEW_INLINE model_index sort_filter_proxy::map_from_source(const model_index &src) const noexcept {
  const auto to_proxy = to_proxy_.borrow();
  const reloco::optional<const item_model &> s = source();
  if (!s || !src.valid() || src.model().as_ptr() != s.as_ptr() || s->parent(src).valid() ||
      src.row() >= to_proxy->size()) {
    return {};
  }
  const std::size_t row = (*to_proxy)[src.row()];
  return row == hidden ? model_index{} : index(row, src.column(), {});
}

MICROVIEW_INLINE model_index sort_filter_proxy::index(std::size_t row, std::size_t column,
                                                      const model_index &parent) const noexcept {
  const auto to_source = to_source_.borrow();
  if (parent.valid() || row >= to_source->size() || column >= column_count({})) {
    return {};
  }
  return make_index(row, column);
}

MICROVIEW_INLINE model_index sort_filter_proxy::parent(const model_index & /*child*/) const noexcept { return {}; }

MICROVIEW_INLINE std::size_t sort_filter_proxy::row_count(const model_index &parent) const noexcept {
  const auto to_source = to_source_.borrow();
  return parent.valid() ? 0 : to_source->size();
}

MICROVIEW_INLINE std::size_t sort_filter_proxy::column_count(const model_index &parent) const noexcept {
  const reloco::optional<const item_model &> s = source();
  return parent.valid() || !s ? 0 : s->column_count({});
}

MICROVIEW_INLINE bool sort_filter_proxy::has_children(const model_index &parent) const noexcept {
  const auto to_source = to_source_.borrow();
  return !parent.valid() && !to_source->empty();
}

MICROVIEW_INLINE MICROVIEW_IMPL(sort_filter_proxy)

} // namespace microview
