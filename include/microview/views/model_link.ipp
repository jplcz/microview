// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#pragma once

#include "model_link.hpp"

namespace microview {

MICROVIEW_INLINE model_client::~model_client() = default;

MICROVIEW_INLINE model_link::~model_link() = default; // the listener leaves the model itself

MICROVIEW_INLINE void model_link::drop() const noexcept {
  if (const reloco::optional<const item_model &> m = listened()) {
    m->unlisten(*this);
  }
  later_.stop();
  keyed_.set(false);
}

MICROVIEW_INLINE std::size_t model_link::rows() const noexcept {
  const reloco::optional<const item_model &> m = listened();
  return m ? m->row_count({}) : 0;
}

MICROVIEW_INLINE void model_link::show_rows(std::size_t first, std::size_t visible) const noexcept {
  shown_first_.set(first);
  shown_count_.set(visible);
  const reloco::optional<const item_model &> m = listened();
  if (!m || fetching_.get()) {
    return;
  }
  if (telling_.get()) {
    (void)later_.start(0); // no clock: the next move or scroll asks again
    return;
  }
  fetching_.set(true);
  const std::size_t page = visible > 0 ? visible : 1;
  const std::size_t rows = m->row_count({});
  m->rows_shown(first < rows ? first : rows, reloco::saturating_sum(first, page) < rows ? first + page : rows);
  // Until a page past what shows is there: each fetch must add rows now, or the rest comes when they arrive.
  for (std::size_t n = m->row_count({}); n < reloco::saturating_sum(first, page, page) && m->can_fetch_more({});
       n = m->row_count({})) {
    // A model that cannot load now is asked again the next time rows show.
    if (!m->fetch_more({}) || m->row_count({}) <= n) {
      break;
    }
  }
  fetching_.set(false);
}

MICROVIEW_INLINE void model_link::remember() const noexcept {
  keyed_.set(false);
  const reloco::optional<const item_model &> m = listened();
  const reloco::optional<std::size_t> row = client().model_current_row();
  if (!m || !row.has_value()) {
    return;
  }
  const model_index at = m->index(*row, 0, {});
  if (at.valid()) {
    key_.set(m->key(at));
    keyed_.set(true);
  }
}

MICROVIEW_INLINE void model_link::restore() const noexcept {
  const reloco::optional<const item_model &> m = listened();
  reloco::optional<std::size_t> current{};
  if (m && keyed_.get()) {
    if (const model_index at = m->find(key_.get(), {}); at.valid() && !m->parent(at).valid()) {
      current = at.row();
    }
  }
  keyed_.set(false);
  telling_.set(true);
  client().model_rows_changed(reloco::optional<std::size_t>(current));
  telling_.set(false);
}

MICROVIEW_INLINE void model_link::data_changed(const model_index & /*first*/, const model_index & /*last*/) const noexcept {
  telling_.set(true);
  client().model_values_changed();
  telling_.set(false);
}

MICROVIEW_INLINE void model_link::header_changed(orientation /*o*/, std::size_t /*first*/,
                                                 std::size_t /*last*/) const noexcept {
  telling_.set(true);
  client().model_values_changed();
  telling_.set(false);
}

MICROVIEW_INLINE void model_link::rows_inserting(const model_index & /*parent*/, std::size_t /*first*/,
                                                 std::size_t /*last*/) const noexcept {
  remember();
}

MICROVIEW_INLINE void model_link::rows_inserted(const model_index & /*parent*/, std::size_t /*first*/,
                                                std::size_t /*last*/) const noexcept {
  restore();
}

MICROVIEW_INLINE void model_link::rows_removing(const model_index & /*parent*/, std::size_t /*first*/,
                                                std::size_t /*last*/) const noexcept {
  remember();
}

MICROVIEW_INLINE void model_link::rows_removed(const model_index & /*parent*/, std::size_t /*first*/,
                                               std::size_t /*last*/) const noexcept {
  restore();
}

MICROVIEW_INLINE void model_link::columns_inserted(const model_index & /*parent*/, std::size_t /*first*/,
                                                   std::size_t /*last*/) const noexcept {
  telling_.set(true);
  client().model_values_changed();
  telling_.set(false);
}

MICROVIEW_INLINE void model_link::columns_removed(const model_index & /*parent*/, std::size_t /*first*/,
                                                  std::size_t /*last*/) const noexcept {
  telling_.set(true);
  client().model_values_changed();
  telling_.set(false);
}

MICROVIEW_INLINE void model_link::model_resetting() const noexcept { remember(); }

MICROVIEW_INLINE void model_link::model_reset() const noexcept { restore(); }

MICROVIEW_INLINE void model_link::model_gone() const noexcept {
  keyed_.set(false);
  telling_.set(true);
  client().model_detached();
  telling_.set(false);
}

} // namespace microview
