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
struct RELOCO_COPYABLE value_text {
  reloco::array<char, 128> bytes{};
  std::size_t size{0};

  [[nodiscard]] reloco::sink as_sink() & noexcept RELOCO_LIFETIMEBOUND {
    reloco::sink s;
    s.ctx = this;
    s.write_fn = [](void *ctx, string_view sv) noexcept {
      auto &self = *static_cast<value_text *>(ctx);
      for (const char c : sv) {
        if (self.size < self.bytes.size()) {
          self.bytes[self.size++] = c;
        }
      }
    };
    return s;
  }
  [[nodiscard]] string_view view() const & noexcept RELOCO_LIFETIMEBOUND { return string_view(bytes.data(), size); }
  string_view view() const && = delete;
};

} // namespace detail::proxy

MICROVIEW_INLINE sort_filter_proxy::sort_filter_proxy(reloco::allocator_ref alloc) noexcept
    : proxy_model(alloc), to_source_(alloc), to_proxy_(alloc), text_(alloc) {}

MICROVIEW_INLINE sort_filter_proxy::~sort_filter_proxy() = default;

MICROVIEW_INLINE result<void> sort_filter_proxy::set_text_filter(string_view text, std::size_t column) noexcept {
  if (const result<void> r = text_.try_assign(text); !r) {
    return r;
  }
  filter_ = nullptr;
  text_column_ = column;
  refresh();
  return status_;
}

MICROVIEW_INLINE void sort_filter_proxy::clear_filter() noexcept {
  filter_ = nullptr;
  text_.clear();
  refresh();
}

MICROVIEW_INLINE result<void> sort_filter_proxy::sort(std::size_t column, bool ascending) noexcept {
  sorted_ = true;
  sort_column_ = column;
  ascending_ = ascending;
  refresh();
  return status_;
}

MICROVIEW_INLINE void sort_filter_proxy::clear_sort() noexcept {
  sorted_ = false;
  refresh();
}

MICROVIEW_INLINE void sort_filter_proxy::set_sort_role(item_role role) noexcept {
  role_ = role;
  refresh();
}

MICROVIEW_INLINE bool sort_filter_proxy::keeps(const item_model &source, std::size_t row) noexcept {
  if (filter_) {
    return filter_(source, row);
  }
  if (text_.empty()) {
    return true;
  }
  const result<reloco::any> value = source.data(source.index(row, text_column_, {}), role_);
  if (!value) {
    return false;
  }
  if (const reloco::value_ptr<const string_view> s = value->downcast_ref<string_view>()) {
    return detail::proxy::contains_folded(*s, text_.view());
  }
  detail::proxy::value_text written;
  return write_value(*value, written.as_sink()) && detail::proxy::contains_folded(written.view(), text_.view());
}

MICROVIEW_INLINE bool sort_filter_proxy::goes_before(const item_model &source, std::size_t a, std::size_t b) noexcept {
  const model_index x = source.index(a, sort_column_, {});
  const model_index y = source.index(b, sort_column_, {});
  if (less_) {
    return less_(x, y);
  }
  const result<reloco::any> u = source.data(x, role_);
  const result<reloco::any> v = source.data(y, role_);
  if (!u || !v) {
    return false; // unreadable values keep their order
  }
  return compare_values(*u, *v) == reloco::ordering::less;
}

MICROVIEW_INLINE result<void> sort_filter_proxy::build() noexcept {
  to_source_.clear();
  to_proxy_.clear();
  const reloco::value_ptr<item_model> s = source();
  if (!s) {
    return {};
  }
  const std::size_t n = s->row_count({});
  if (const result<void> r = to_source_.try_reserve(n); !r) {
    return r;
  }
  if (const result<void> r = to_proxy_.try_resize(n, hidden); !r) {
    return r;
  }
  for (std::size_t row = 0; row < n; ++row) {
    if (keeps(*s, row)) {
      (void)to_source_.try_push_back(row); // reserved: cannot fail
    }
  }
  if (sorted_ && sort_column_ < s->column_count({})) {
    const item_model &src = *s;
    const reloco::span<std::size_t> rows(to_source_);
    rows.sort_by([this, &src](std::size_t a, std::size_t b) noexcept {
      return ascending_ ? goes_before(src, a, b) : goes_before(src, b, a);
    });
  }
  for (std::size_t i = 0; i < to_source_.size(); ++i) {
    to_proxy_[to_source_[i]] = i;
  }
  return {};
}

MICROVIEW_INLINE void sort_filter_proxy::rebuild() noexcept {
  status_ = build();
  if (!status_) {
    to_source_.clear();
    to_proxy_.clear();
  }
}

MICROVIEW_INLINE model_index sort_filter_proxy::map_to_source(const model_index &proxy) const noexcept {
  const reloco::value_ptr<item_model> s = source();
  if (!s || !proxy.valid() || proxy.model().get() != this || proxy.row() >= to_source_.size()) {
    return {};
  }
  return s->index(to_source_[proxy.row()], proxy.column(), {});
}

MICROVIEW_INLINE model_index sort_filter_proxy::map_from_source(const model_index &src) const noexcept {
  const reloco::value_ptr<item_model> s = source();
  if (!s || !src.valid() || src.model().get() != s.get() || s->parent(src).valid() || src.row() >= to_proxy_.size()) {
    return {};
  }
  const std::size_t row = to_proxy_[src.row()];
  return row == hidden ? model_index{} : index(row, src.column(), {});
}

MICROVIEW_INLINE model_index sort_filter_proxy::index(std::size_t row, std::size_t column,
                                                      const model_index &parent) const noexcept {
  if (parent.valid() || row >= to_source_.size() || column >= column_count({})) {
    return {};
  }
  return make_index(row, column);
}

MICROVIEW_INLINE model_index sort_filter_proxy::parent(const model_index & /*child*/) const noexcept { return {}; }

MICROVIEW_INLINE std::size_t sort_filter_proxy::row_count(const model_index &parent) const noexcept {
  return parent.valid() ? 0 : to_source_.size();
}

MICROVIEW_INLINE std::size_t sort_filter_proxy::column_count(const model_index &parent) const noexcept {
  const reloco::value_ptr<item_model> s = source();
  return parent.valid() || !s ? 0 : s->column_count({});
}

MICROVIEW_INLINE bool sort_filter_proxy::has_children(const model_index &parent) const noexcept {
  return !parent.valid() && !to_source_.empty();
}

MICROVIEW_INLINE MICROVIEW_IMPL(sort_filter_proxy)

} // namespace microview
