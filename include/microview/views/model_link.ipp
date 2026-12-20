// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#pragma once

#include "model_link.hpp"

namespace microview {

MICROVIEW_INLINE model_client::~model_client() = default;

MICROVIEW_INLINE model_link::~model_link() = default; // the listener leaves the model itself

MICROVIEW_INLINE void model_link::drop() noexcept {
  if (const reloco::optional<item_model &> m = listened()) {
    m->unlisten(*this);
  }
  later_.stop();
  keyed_ = false;
}

MICROVIEW_INLINE std::size_t model_link::rows() const noexcept {
  const reloco::optional<item_model &> m = listened();
  return m ? m->row_count({}) : 0;
}

MICROVIEW_INLINE void model_link::show_rows(std::size_t first, std::size_t visible) noexcept {
  shown_first_ = first;
  shown_count_ = visible;
  const reloco::optional<item_model &> m = listened();
  if (!m || fetching_) {
    return;
  }
  if (telling_) {
    (void)later_.start(0); // no clock: the next move or scroll asks again
    return;
  }
  fetching_ = true;
  const std::size_t page = visible > 0 ? visible : 1;
  const std::size_t rows = m->row_count({});
  m->rows_shown(first < rows ? first : rows, first + page < rows ? first + page : rows);
  // Until a page past what shows is there: each fetch must add rows now, or the rest comes when they arrive.
  for (std::size_t n = m->row_count({}); n < first + 2 * page && m->can_fetch_more({}); n = m->row_count({})) {
    // A model that cannot load now is asked again the next time rows show.
    if (!m->fetch_more({}) || m->row_count({}) <= n) {
      break;
    }
  }
  fetching_ = false;
}

MICROVIEW_INLINE void model_link::remember() noexcept {
  keyed_ = false;
  const reloco::optional<item_model &> m = listened();
  const reloco::optional<std::size_t> row = client().model_current_row();
  if (!m || !row.has_value()) {
    return;
  }
  const model_index at = m->index(*row, 0, {});
  if (at.valid()) {
    key_ = m->key(at);
    keyed_ = true;
  }
}

MICROVIEW_INLINE void model_link::restore() noexcept {
  const reloco::optional<item_model &> m = listened();
  reloco::optional<std::size_t> current{};
  if (m && keyed_) {
    if (const model_index at = m->find(key_, {}); at.valid() && !m->parent(at).valid()) {
      current = at.row();
    }
  }
  keyed_ = false;
  telling_ = true;
  client().model_rows_changed(reloco::optional<std::size_t>(current));
  telling_ = false;
}

MICROVIEW_INLINE void model_link::data_changed(const model_index & /*first*/, const model_index & /*last*/) noexcept {
  telling_ = true;
  client().model_values_changed();
  telling_ = false;
}

MICROVIEW_INLINE void model_link::header_changed(orientation /*o*/, std::size_t /*first*/,
                                                 std::size_t /*last*/) noexcept {
  telling_ = true;
  client().model_values_changed();
  telling_ = false;
}

MICROVIEW_INLINE void model_link::rows_inserting(const model_index & /*parent*/, std::size_t /*first*/,
                                                 std::size_t /*last*/) noexcept {
  remember();
}

MICROVIEW_INLINE void model_link::rows_inserted(const model_index & /*parent*/, std::size_t /*first*/,
                                                std::size_t /*last*/) noexcept {
  restore();
}

MICROVIEW_INLINE void model_link::rows_removing(const model_index & /*parent*/, std::size_t /*first*/,
                                                std::size_t /*last*/) noexcept {
  remember();
}

MICROVIEW_INLINE void model_link::rows_removed(const model_index & /*parent*/, std::size_t /*first*/,
                                               std::size_t /*last*/) noexcept {
  restore();
}

MICROVIEW_INLINE void model_link::columns_inserted(const model_index & /*parent*/, std::size_t /*first*/,
                                                   std::size_t /*last*/) noexcept {
  telling_ = true;
  client().model_values_changed();
  telling_ = false;
}

MICROVIEW_INLINE void model_link::columns_removed(const model_index & /*parent*/, std::size_t /*first*/,
                                                  std::size_t /*last*/) noexcept {
  telling_ = true;
  client().model_values_changed();
  telling_ = false;
}

MICROVIEW_INLINE void model_link::model_resetting() noexcept { remember(); }

MICROVIEW_INLINE void model_link::model_reset() noexcept { restore(); }

MICROVIEW_INLINE void model_link::model_gone() noexcept {
  keyed_ = false;
  telling_ = true;
  client().model_detached();
  telling_ = false;
}

} // namespace microview
