// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#pragma once

/**
 * @file table_model.hpp
 * @brief `table_model` and `list_model`: bases for flat models, which have rows only at the top level.
 *
 * A flat model only says how many rows and columns it has (`rows`, `columns`) and what its cells hold (`data`); the
 * base answers the tree questions for it: no cell has a parent or children, and an index is valid only inside the
 * grid. A `list_model` is a table with one column.
 */

#include "item_model.hpp"

#include <cstddef>

namespace microview {

/** @brief A model whose rows are all at the top level; see the file comment. */
class RELOCO_POINTER MICROVIEW_API table_model : public item_model {
public:
  MICROVIEW_ABSTRACT(table_model, item_model);
  using item_model::item_model;
  table_model(const table_model &) = delete;
  table_model &operator=(const table_model &) = delete;
  table_model(table_model &&) = delete;
  table_model &operator=(table_model &&) = delete;
  ~table_model() override;

  /** @brief How many rows the table has. */
  [[nodiscard]] virtual std::size_t rows() const noexcept = 0;

  /** @brief How many columns the table has. */
  [[nodiscard]] virtual std::size_t columns() const noexcept = 0;

  [[nodiscard]] model_index index(std::size_t row, std::size_t column,
                                  const model_index &parent) const noexcept RELOCO_LIFETIMEBOUND override;
  [[nodiscard]] model_index parent(const model_index &child) const noexcept override;
  [[nodiscard]] std::size_t row_count(const model_index &parent) const noexcept override;
  [[nodiscard]] std::size_t column_count(const model_index &parent) const noexcept override;
  [[nodiscard]] bool has_children(const model_index &parent) const noexcept override;
};

/** @brief A flat model with one column. */
class RELOCO_POINTER MICROVIEW_API list_model : public table_model {
public:
  MICROVIEW_ABSTRACT(list_model, table_model);
  using table_model::table_model;
  list_model(const list_model &) = delete;
  list_model &operator=(const list_model &) = delete;
  list_model(list_model &&) = delete;
  list_model &operator=(list_model &&) = delete;
  ~list_model() override;

  [[nodiscard]] std::size_t columns() const noexcept override;
};

} // namespace microview

#if MICROVIEW_SHARED_PROVIDE_DEFINITIONS
#include "table_model.ipp"
#endif
