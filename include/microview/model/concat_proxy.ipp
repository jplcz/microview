// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#pragma once

#include "concat_proxy.hpp"

namespace microview {

namespace detail::concat {

// A row's key: the part's number and the row's own key, mixed (splitmix64's finisher), so parts do not collide.
[[nodiscard]] constexpr std::uint64_t mix(std::uint64_t part, std::uint64_t key) noexcept {
  std::uint64_t z = key + part * 0x9e3779b97f4a7c15ULL;
  z = (z ^ (z >> 30U)) * 0xbf58476d1ce4e5b9ULL;
  z = (z ^ (z >> 27U)) * 0x94d049bb133111ebULL;
  return z ^ (z >> 31U);
}

} // namespace detail::concat

// ---- part -----------------------------------------------------------------------------------------------------------

MICROVIEW_INLINE concat_proxy::part::part(const concat_proxy &owner, const item_model &source) noexcept
    : owner_(reloco::optional<const concat_proxy &>(owner)) {
  source.listen(*this);
  owner.join(*this);
}

MICROVIEW_INLINE concat_proxy::part::~part() {
  if (const reloco::optional<const concat_proxy &> o = owner_.get()) {
    o->leave(*this);
  }
}

MICROVIEW_INLINE std::size_t concat_proxy::part::rows() const noexcept {
  const reloco::optional<const item_model &> s = source();
  return s ? s->row_count({}) : 0;
}

MICROVIEW_INLINE void concat_proxy::part::data_changed(const model_index &first, const model_index &last) const noexcept {
  const reloco::optional<const concat_proxy &> o = owner_.get();
  const std::size_t columns = o ? o->column_count({}) : 0;
  if (!o || hidden(first.valid() ? source()->parent(first) : model_index{}) || columns == 0 ||
      first.column() >= columns) {
    return;
  }
  const std::size_t at = o->offset_of(*this);
  const std::size_t last_column = last.column() < columns ? last.column() : columns - 1;
  o->emit_data_changed(o->index(at + first.row(), first.column(), {}), o->index(at + last.row(), last_column, {}));
}

MICROVIEW_INLINE void concat_proxy::part::header_changed(orientation o, std::size_t first, std::size_t last) const noexcept {
  if (const reloco::optional<const concat_proxy &> p = owner_.get(); p && p->parts_.front().as_ptr() == this) {
    p->emit_header_changed(o, first, last); // the titles are the first part's
  }
}

MICROVIEW_INLINE void concat_proxy::part::rows_inserting(const model_index &parent, std::size_t /*first*/,
                                                         std::size_t /*last*/) const noexcept {
  if (owner_.get() && !hidden(parent)) {
    owner_.get()->begin_reset();
  }
}

MICROVIEW_INLINE void concat_proxy::part::rows_inserted(const model_index &parent, std::size_t /*first*/,
                                                        std::size_t /*last*/) const noexcept {
  if (owner_.get() && !hidden(parent)) {
    owner_.get()->end_reset();
  }
}

MICROVIEW_INLINE void concat_proxy::part::rows_removing(const model_index &parent, std::size_t /*first*/,
                                                        std::size_t /*last*/) const noexcept {
  if (owner_.get() && !hidden(parent)) {
    owner_.get()->begin_reset();
  }
}

MICROVIEW_INLINE void concat_proxy::part::rows_removed(const model_index &parent, std::size_t /*first*/,
                                                       std::size_t /*last*/) const noexcept {
  if (owner_.get() && !hidden(parent)) {
    owner_.get()->end_reset();
  }
}

MICROVIEW_INLINE void concat_proxy::part::columns_inserting(const model_index &parent, std::size_t /*first*/,
                                                            std::size_t /*last*/) const noexcept {
  if (owner_.get() && !hidden(parent)) {
    owner_.get()->begin_reset();
  }
}

MICROVIEW_INLINE void concat_proxy::part::columns_inserted(const model_index &parent, std::size_t /*first*/,
                                                           std::size_t /*last*/) const noexcept {
  if (owner_.get() && !hidden(parent)) {
    owner_.get()->end_reset();
  }
}

MICROVIEW_INLINE void concat_proxy::part::columns_removing(const model_index &parent, std::size_t /*first*/,
                                                           std::size_t /*last*/) const noexcept {
  if (owner_.get() && !hidden(parent)) {
    owner_.get()->begin_reset();
  }
}

MICROVIEW_INLINE void concat_proxy::part::columns_removed(const model_index &parent, std::size_t /*first*/,
                                                          std::size_t /*last*/) const noexcept {
  if (owner_.get() && !hidden(parent)) {
    owner_.get()->end_reset();
  }
}

MICROVIEW_INLINE void concat_proxy::part::model_resetting() const noexcept {
  if (owner_.get()) {
    owner_.get()->begin_reset();
  }
}

MICROVIEW_INLINE void concat_proxy::part::model_reset() const noexcept {
  if (owner_.get()) {
    owner_.get()->end_reset();
  }
}

MICROVIEW_INLINE void concat_proxy::part::model_gone() const noexcept {
  // The model has already let go of the part (source() is none), so views see its rows gone.
  if (owner_.get()) {
    owner_.get()->begin_reset();
    owner_.get()->end_reset();
  }
}

// ---- concat_proxy
// -----------------------------------------------------------------------------------------------------

MICROVIEW_INLINE concat_proxy::~concat_proxy() {
  for (reloco::optional<const part &> p = parts_.front(); p; p = parts_.next(*p)) {
    p->owner_.set(reloco::nullopt); // the parts stay with their models, attached to nothing
  }
}

MICROVIEW_INLINE void concat_proxy::join(const part &p) const noexcept {
  begin_reset();
  p.number_.set(next_number_.get());
  next_number_.set(next_number_.get() + 1);
  parts_.push_back(p);
  end_reset();
}

MICROVIEW_INLINE void concat_proxy::leave(const part &p) const noexcept {
  begin_reset();
  if (parts_.contains(p)) {
    parts_.remove(p);
  }
  p.owner_.set(reloco::nullopt);
  end_reset();
}

MICROVIEW_INLINE std::size_t concat_proxy::offset_of(const part &p) const noexcept {
  std::size_t at = 0;
  for (reloco::optional<const part &> q = parts_.front(); q && q.as_ptr() != &p; q = parts_.next(*q)) {
    at += q->rows();
  }
  return at;
}

MICROVIEW_INLINE reloco::optional<const concat_proxy::part &> concat_proxy::part_of(std::size_t row,
                                                                              std::size_t &source_row) const noexcept {
  for (reloco::optional<const part &> p = parts_.front(); p; p = parts_.next(*p)) {
    const std::size_t n = p->rows();
    if (row < n) {
      source_row = row;
      return p;
    }
    row -= n;
  }
  return reloco::nullopt;
}

MICROVIEW_INLINE model_index concat_proxy::map_to_source(const model_index &proxy) const noexcept {
  if (!proxy.valid() || proxy.model().as_ptr() != this) {
    return {};
  }
  std::size_t row = 0;
  const reloco::optional<const part &> p = part_of(proxy.row(), row);
  return p ? p->source()->index(row, proxy.column(), {}) : model_index{};
}

MICROVIEW_INLINE model_index concat_proxy::index(std::size_t row, std::size_t column,
                                                 const model_index &parent) const noexcept {
  if (parent.valid() || row >= row_count({}) || column >= column_count({})) {
    return {};
  }
  return make_index(row, column);
}

MICROVIEW_INLINE model_index concat_proxy::parent(const model_index & /*child*/) const noexcept { return {}; }

MICROVIEW_INLINE std::size_t concat_proxy::row_count(const model_index &parent) const noexcept {
  if (parent.valid()) {
    return 0;
  }
  std::size_t n = 0;
  for (reloco::optional<const part &> p = parts_.front(); p; p = parts_.next(*p)) {
    n += p->rows();
  }
  return n;
}

MICROVIEW_INLINE std::size_t concat_proxy::column_count(const model_index &parent) const noexcept {
  if (parent.valid()) {
    return 0;
  }
  bool any = false;
  std::size_t least = 0;
  for (reloco::optional<const part &> p = parts_.front(); p; p = parts_.next(*p)) {
    if (const reloco::optional<const item_model &> s = p->source()) {
      const std::size_t n = s->column_count({});
      least = any && least < n ? least : n;
      any = true;
    }
  }
  return least;
}

MICROVIEW_INLINE bool concat_proxy::has_children(const model_index & /*parent*/) const noexcept { return false; }

MICROVIEW_INLINE result<item_ref> concat_proxy::data(const model_index &at, item_role role) const noexcept {
  if (role == item_role::key) {
    const item_key k = key(at);
    return lend(k.value != 0 ? make_value(k.value) : result<item_value>(item_value{}));
  }
  const model_index s = map_to_source(at);
  return s.model() ? s.model()->data(s, role) : lend(item_value{});
}

MICROVIEW_INLINE result<void> concat_proxy::set_data(const model_index &at, item_value value, item_role role) const noexcept {
  std::size_t row = 0;
  const reloco::optional<const part &> p =
      at.valid() && at.model().as_ptr() == this ? part_of(at.row(), row) : reloco::optional<const part &>{};
  if (!p) {
    return reloco::unexpected(error::out_of_bounds);
  }
  const reloco::optional<const item_model &> s = p->source();
  return s->set_data(s->index(row, at.column(), {}), std::move(value), role);
}

MICROVIEW_INLINE result<item_value> concat_proxy::header_data(std::size_t section, orientation o,
                                                              item_role role) const noexcept {
  if (o == orientation::horizontal && parts_.front() && parts_.front()->source()) {
    return parts_.front()->source()->header_data(section, o, role);
  }
  return item_model::header_data(section, o, role);
}

MICROVIEW_INLINE item_flags concat_proxy::flags(const model_index &at) const noexcept {
  const model_index s = map_to_source(at);
  return s.model() ? s.model()->flags(s) : item_flags{};
}

MICROVIEW_INLINE item_key concat_proxy::key(const model_index &at) const noexcept {
  std::size_t row = 0;
  const reloco::optional<const part &> p =
      at.valid() && at.model().as_ptr() == this ? part_of(at.row(), row) : reloco::optional<const part &>{};
  if (!p) {
    return {};
  }
  const reloco::optional<const item_model &> s = p->source();
  return {detail::concat::mix(p->number_.get(), s->key(s->index(row, 0, {})).value)};
}

MICROVIEW_INLINE model_index concat_proxy::find(item_key k, const model_index &root) const noexcept {
  if (root.valid()) {
    return {};
  }
  std::size_t at = 0;
  for (reloco::optional<const part &> p = parts_.front(); p; p = parts_.next(*p)) {
    const reloco::optional<const item_model &> s = p->source();
    const std::size_t n = p->rows();
    for (std::size_t r = 0; r < n; ++r) {
      if (detail::concat::mix(p->number_.get(), s->key(s->index(r, 0, {})).value) == k.value) {
        return index(at + r, 0, {});
      }
    }
    at += n;
  }
  return {};
}

MICROVIEW_INLINE bool concat_proxy::can_fetch_more(const model_index &parent) const noexcept {
  if (parent.valid()) {
    return false;
  }
  for (reloco::optional<const part &> p = parts_.front(); p; p = parts_.next(*p)) {
    if (const reloco::optional<const item_model &> s = p->source(); s && s->can_fetch_more({})) {
      return true;
    }
  }
  return false;
}

MICROVIEW_INLINE result<void> concat_proxy::fetch_more(const model_index &parent) const noexcept {
  if (parent.valid()) {
    return {};
  }
  for (reloco::optional<const part &> p = parts_.front(); p; p = parts_.next(*p)) {
    if (const reloco::optional<const item_model &> s = p->source(); s && s->can_fetch_more({})) {
      return s->fetch_more({}); // the first that can: its rows come before the others'
    }
  }
  return {};
}

MICROVIEW_INLINE MICROVIEW_IMPL(concat_proxy)

} // namespace microview
