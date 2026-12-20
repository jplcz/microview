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

MICROVIEW_INLINE concat_proxy::part::part(concat_proxy &owner, item_model &source) noexcept : owner_(&owner) {
  source.listen(*this);
  owner.join(*this);
}

MICROVIEW_INLINE concat_proxy::part::~part() {
  if (const reloco::value_ptr<concat_proxy> o = owner_) {
    o->leave(*this);
  }
}

MICROVIEW_INLINE std::size_t concat_proxy::part::rows() const noexcept {
  const reloco::optional<item_model &> s = source();
  return s ? s->row_count({}) : 0;
}

MICROVIEW_INLINE void concat_proxy::part::data_changed(const model_index &first, const model_index &last) noexcept {
  const reloco::value_ptr<concat_proxy> o = owner_;
  const std::size_t columns = o ? o->column_count({}) : 0;
  if (!o || hidden(first.valid() ? source()->parent(first) : model_index{}) || columns == 0 ||
      first.column() >= columns) {
    return;
  }
  const std::size_t at = o->offset_of(*this);
  const std::size_t last_column = last.column() < columns ? last.column() : columns - 1;
  o->emit_data_changed(o->index(at + first.row(), first.column(), {}), o->index(at + last.row(), last_column, {}));
}

MICROVIEW_INLINE void concat_proxy::part::header_changed(orientation o, std::size_t first, std::size_t last) noexcept {
  if (const reloco::value_ptr<concat_proxy> p = owner_; p && p->first_.get() == this) {
    p->emit_header_changed(o, first, last); // the titles are the first part's
  }
}

MICROVIEW_INLINE void concat_proxy::part::rows_inserting(const model_index &parent, std::size_t /*first*/,
                                                         std::size_t /*last*/) noexcept {
  if (owner_ && !hidden(parent)) {
    owner_->begin_reset();
  }
}

MICROVIEW_INLINE void concat_proxy::part::rows_inserted(const model_index &parent, std::size_t /*first*/,
                                                        std::size_t /*last*/) noexcept {
  if (owner_ && !hidden(parent)) {
    owner_->end_reset();
  }
}

MICROVIEW_INLINE void concat_proxy::part::rows_removing(const model_index &parent, std::size_t /*first*/,
                                                        std::size_t /*last*/) noexcept {
  if (owner_ && !hidden(parent)) {
    owner_->begin_reset();
  }
}

MICROVIEW_INLINE void concat_proxy::part::rows_removed(const model_index &parent, std::size_t /*first*/,
                                                       std::size_t /*last*/) noexcept {
  if (owner_ && !hidden(parent)) {
    owner_->end_reset();
  }
}

MICROVIEW_INLINE void concat_proxy::part::columns_inserting(const model_index &parent, std::size_t /*first*/,
                                                            std::size_t /*last*/) noexcept {
  if (owner_ && !hidden(parent)) {
    owner_->begin_reset();
  }
}

MICROVIEW_INLINE void concat_proxy::part::columns_inserted(const model_index &parent, std::size_t /*first*/,
                                                           std::size_t /*last*/) noexcept {
  if (owner_ && !hidden(parent)) {
    owner_->end_reset();
  }
}

MICROVIEW_INLINE void concat_proxy::part::columns_removing(const model_index &parent, std::size_t /*first*/,
                                                           std::size_t /*last*/) noexcept {
  if (owner_ && !hidden(parent)) {
    owner_->begin_reset();
  }
}

MICROVIEW_INLINE void concat_proxy::part::columns_removed(const model_index &parent, std::size_t /*first*/,
                                                          std::size_t /*last*/) noexcept {
  if (owner_ && !hidden(parent)) {
    owner_->end_reset();
  }
}

MICROVIEW_INLINE void concat_proxy::part::model_resetting() noexcept {
  if (owner_) {
    owner_->begin_reset();
  }
}

MICROVIEW_INLINE void concat_proxy::part::model_reset() noexcept {
  if (owner_) {
    owner_->end_reset();
  }
}

MICROVIEW_INLINE void concat_proxy::part::model_gone() noexcept {
  // The model has already let go of the part (source() is none), so views see its rows gone.
  if (owner_) {
    owner_->begin_reset();
    owner_->end_reset();
  }
}

// ---- concat_proxy
// -----------------------------------------------------------------------------------------------------

MICROVIEW_INLINE concat_proxy::~concat_proxy() {
  for (reloco::value_ptr<part> p = first_; p; p = p->next_) {
    p->owner_ = nullptr; // the parts stay with their models, attached to nothing
  }
}

MICROVIEW_INLINE void concat_proxy::join(part &p) noexcept {
  begin_reset();
  p.number_ = next_number_++;
  if (!first_) {
    first_ = &p;
  } else {
    reloco::value_ptr<part> last = first_;
    while (last->next_) {
      last = last->next_;
    }
    last->next_ = &p;
  }
  end_reset();
}

MICROVIEW_INLINE void concat_proxy::leave(part &p) noexcept {
  begin_reset();
  if (first_.get() == &p) {
    first_ = p.next_;
  } else {
    for (reloco::value_ptr<part> q = first_; q; q = q->next_) {
      if (q->next_.get() == &p) {
        q->next_ = p.next_;
        break;
      }
    }
  }
  p.next_ = nullptr;
  p.owner_ = nullptr;
  end_reset();
}

MICROVIEW_INLINE std::size_t concat_proxy::offset_of(const part &p) const noexcept {
  std::size_t at = 0;
  for (reloco::value_ptr<part> q = first_; q && q.get() != &p; q = q->next_) {
    at += q->rows();
  }
  return at;
}

MICROVIEW_INLINE reloco::value_ptr<concat_proxy::part> concat_proxy::part_of(std::size_t row,
                                                                             std::size_t &source_row) const noexcept {
  for (reloco::value_ptr<part> p = first_; p; p = p->next_) {
    const std::size_t n = p->rows();
    if (row < n) {
      source_row = row;
      return p;
    }
    row -= n;
  }
  return nullptr;
}

MICROVIEW_INLINE model_index concat_proxy::map_to_source(const model_index &proxy) const noexcept {
  if (!proxy.valid() || proxy.model().get() != this) {
    return {};
  }
  std::size_t row = 0;
  const reloco::value_ptr<part> p = part_of(proxy.row(), row);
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
  for (reloco::value_ptr<part> p = first_; p; p = p->next_) {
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
  for (reloco::value_ptr<part> p = first_; p; p = p->next_) {
    if (const reloco::optional<item_model &> s = p->source()) {
      const std::size_t n = s->column_count({});
      least = any && least < n ? least : n;
      any = true;
    }
  }
  return least;
}

MICROVIEW_INLINE bool concat_proxy::has_children(const model_index & /*parent*/) const noexcept { return false; }

MICROVIEW_INLINE result<reloco::any> concat_proxy::data(const model_index &at, item_role role) const noexcept {
  if (role == item_role::key) {
    const item_key k = key(at);
    return k.value != 0 ? make_value(k.value) : result<reloco::any>(reloco::any{});
  }
  const model_index s = map_to_source(at);
  return s.valid() ? s.model()->data(s, role) : result<reloco::any>(reloco::any{});
}

MICROVIEW_INLINE result<void> concat_proxy::set_data(const model_index &at, reloco::any value,
                                                     item_role role) noexcept {
  std::size_t row = 0;
  const reloco::value_ptr<part> p = at.valid() && at.model().get() == this ? part_of(at.row(), row) : nullptr;
  if (!p) {
    return reloco::unexpected(error::out_of_bounds);
  }
  const reloco::optional<item_model &> s = p->source();
  return s->set_data(s->index(row, at.column(), {}), std::move(value), role);
}

MICROVIEW_INLINE result<reloco::any> concat_proxy::header_data(std::size_t section, orientation o,
                                                               item_role role) const noexcept {
  if (o == orientation::horizontal && first_ && first_->source()) {
    return first_->source()->header_data(section, o, role);
  }
  return item_model::header_data(section, o, role);
}

MICROVIEW_INLINE item_flags concat_proxy::flags(const model_index &at) const noexcept {
  const model_index s = map_to_source(at);
  return s.valid() ? s.model()->flags(s) : item_flags{};
}

MICROVIEW_INLINE item_key concat_proxy::key(const model_index &at) const noexcept {
  std::size_t row = 0;
  const reloco::value_ptr<part> p = at.valid() && at.model().get() == this ? part_of(at.row(), row) : nullptr;
  if (!p) {
    return {};
  }
  const reloco::optional<item_model &> s = p->source();
  return {detail::concat::mix(p->number_, s->key(s->index(row, 0, {})).value)};
}

MICROVIEW_INLINE model_index concat_proxy::find(item_key k, const model_index &root) const noexcept {
  if (root.valid()) {
    return {};
  }
  std::size_t at = 0;
  for (reloco::value_ptr<part> p = first_; p; p = p->next_) {
    const reloco::optional<item_model &> s = p->source();
    const std::size_t n = p->rows();
    for (std::size_t r = 0; r < n; ++r) {
      if (detail::concat::mix(p->number_, s->key(s->index(r, 0, {})).value) == k.value) {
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
  for (reloco::value_ptr<part> p = first_; p; p = p->next_) {
    if (const reloco::optional<item_model &> s = p->source(); s && s->can_fetch_more({})) {
      return true;
    }
  }
  return false;
}

MICROVIEW_INLINE result<void> concat_proxy::fetch_more(const model_index &parent) noexcept {
  if (parent.valid()) {
    return {};
  }
  for (reloco::value_ptr<part> p = first_; p; p = p->next_) {
    if (const reloco::optional<item_model &> s = p->source(); s && s->can_fetch_more({})) {
      return s->fetch_more({}); // the first that can: its rows come before the others'
    }
  }
  return {};
}

MICROVIEW_INLINE MICROVIEW_IMPL(concat_proxy)

} // namespace microview
