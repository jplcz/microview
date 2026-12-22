// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#pragma once

#include "proxy_model.hpp"

namespace microview {

MICROVIEW_INLINE proxy_model::~proxy_model() = default; // the follower leaves the source itself

MICROVIEW_INLINE void proxy_model::set_source(const item_model &source) const noexcept {
  begin_reset();
  source.listen(follower_);
  rebuild();
  end_reset();
}

MICROVIEW_INLINE void proxy_model::clear_source() const noexcept {
  begin_reset();
  if (const reloco::optional<const item_model &> s = source()) {
    s->unlisten(follower_);
  }
  rebuild();
  end_reset();
}

MICROVIEW_INLINE void proxy_model::refresh() const noexcept {
  begin_reset();
  rebuild();
  end_reset();
}

MICROVIEW_INLINE void proxy_model::source_changing() const noexcept { begin_reset(); }

MICROVIEW_INLINE void proxy_model::source_changed() const noexcept {
  rebuild();
  end_reset();
}

MICROVIEW_INLINE result<item_ref> proxy_model::data(const model_index &index, item_role role) const noexcept {
  const reloco::optional<const item_model &> s = source();
  return s ? s->data(map_to_source(index), role) : lend(item_value{});
}

MICROVIEW_INLINE result<void> proxy_model::set_data(const model_index &index, item_value value,
                                                    item_role role) const noexcept {
  const reloco::optional<const item_model &> s = source();
  if (!s) {
    return reloco::unexpected(error::unsupported_operation);
  }
  return s->set_data(map_to_source(index), std::move(value), role); // the source announces it; the proxy follows
}

MICROVIEW_INLINE result<item_value> proxy_model::header_data(std::size_t section, orientation o,
                                                             item_role role) const noexcept {
  const reloco::optional<const item_model &> s = source();
  return s ? s->header_data(section, o, role) : item_model::header_data(section, o, role);
}

MICROVIEW_INLINE item_flags proxy_model::flags(const model_index &index) const noexcept {
  const reloco::optional<const item_model &> s = source();
  return s ? s->flags(map_to_source(index)) : item_flags::none();
}

MICROVIEW_INLINE item_key proxy_model::key(const model_index &index) const noexcept {
  const reloco::optional<const item_model &> s = source();
  return s ? s->key(map_to_source(index)) : item_key{};
}

MICROVIEW_INLINE model_index proxy_model::find(item_key k, const model_index &root) const noexcept {
  const reloco::optional<const item_model &> s = source();
  if (!s) {
    return {};
  }
  const model_index source_root = map_to_source(root);
  if (root.valid() && !source_root.valid()) {
    return {};
  }
  return map_from_source(s->find(k, source_root));
}

MICROVIEW_INLINE bool proxy_model::can_fetch_more(const model_index &parent) const noexcept {
  const reloco::optional<const item_model &> s = source();
  return s && s->can_fetch_more(map_to_source(parent));
}

MICROVIEW_INLINE result<void> proxy_model::fetch_more(const model_index &parent) const noexcept {
  const reloco::optional<const item_model &> s = source();
  return s ? s->fetch_more(map_to_source(parent)) : result<void>{};
}

// ---- follower ---------------------------------------------------------------------------------------------------

MICROVIEW_INLINE proxy_model::follower::~follower() = default;

MICROVIEW_INLINE void proxy_model::follower::data_changed(const model_index & /*first*/,
                                                          const model_index & /*last*/) const noexcept {
  // Already changed: the rows are the same, so the old mapping still names them while views look before the reset.
  owner().source_changing();
  owner().source_changed();
}

MICROVIEW_INLINE void proxy_model::follower::header_changed(orientation o, std::size_t first,
                                                            std::size_t last) const noexcept {
  owner().emit_header_changed(o, first, last);
}

MICROVIEW_INLINE void proxy_model::follower::rows_inserting(const model_index & /*parent*/, std::size_t /*first*/,
                                                            std::size_t /*last*/) const noexcept {
  owner().source_changing();
}

MICROVIEW_INLINE void proxy_model::follower::rows_inserted(const model_index & /*parent*/, std::size_t /*first*/,
                                                           std::size_t /*last*/) const noexcept {
  owner().source_changed();
}

MICROVIEW_INLINE void proxy_model::follower::rows_removing(const model_index & /*parent*/, std::size_t /*first*/,
                                                           std::size_t /*last*/) const noexcept {
  owner().source_changing();
}

MICROVIEW_INLINE void proxy_model::follower::rows_removed(const model_index & /*parent*/, std::size_t /*first*/,
                                                          std::size_t /*last*/) const noexcept {
  owner().source_changed();
}

MICROVIEW_INLINE void proxy_model::follower::columns_inserting(const model_index & /*parent*/, std::size_t /*first*/,
                                                               std::size_t /*last*/) const noexcept {
  owner().source_changing();
}

MICROVIEW_INLINE void proxy_model::follower::columns_inserted(const model_index & /*parent*/, std::size_t /*first*/,
                                                              std::size_t /*last*/) const noexcept {
  owner().source_changed();
}

MICROVIEW_INLINE void proxy_model::follower::columns_removing(const model_index & /*parent*/, std::size_t /*first*/,
                                                              std::size_t /*last*/) const noexcept {
  owner().source_changing();
}

MICROVIEW_INLINE void proxy_model::follower::columns_removed(const model_index & /*parent*/, std::size_t /*first*/,
                                                             std::size_t /*last*/) const noexcept {
  owner().source_changed();
}

MICROVIEW_INLINE void proxy_model::follower::model_resetting() const noexcept { owner().source_changing(); }

MICROVIEW_INLINE void proxy_model::follower::model_reset() const noexcept { owner().source_changed(); }

MICROVIEW_INLINE void proxy_model::follower::model_gone() const noexcept {
  // The source is half destroyed: its rows can no longer be read, so views see only the empty proxy.
  owner().begin_reset();
  owner().rebuild(); // no source any more: no rows
  owner().end_reset();
}

} // namespace microview
