// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#pragma once

#include "table_model.hpp"

namespace microview {

MICROVIEW_INLINE table_model::~table_model() = default;

MICROVIEW_INLINE model_index table_model::index(std::size_t row, std::size_t column,
                                                const model_index &parent) const noexcept {
  if (parent.valid() || row >= rows() || column >= columns()) {
    return {};
  }
  return make_index(row, column);
}

MICROVIEW_INLINE model_index table_model::parent(const model_index & /*child*/) const noexcept { return {}; }

MICROVIEW_INLINE std::size_t table_model::row_count(const model_index &parent) const noexcept {
  return parent.valid() ? 0 : rows();
}

MICROVIEW_INLINE std::size_t table_model::column_count(const model_index &parent) const noexcept {
  return parent.valid() ? 0 : columns();
}

MICROVIEW_INLINE bool table_model::has_children(const model_index &parent) const noexcept {
  return !parent.valid() && rows() > 0;
}

MICROVIEW_INLINE list_model::~list_model() = default;

MICROVIEW_INLINE std::size_t list_model::columns() const noexcept { return 1; }

} // namespace microview
