// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#pragma once

/**
 * @file vector_table_model.hpp
 * @brief `vector_table_model<T>`: a table whose rows are `T`s the model owns, with columns that read and write them.
 *
 * Each column has a title and a getter, a plain function (a lambda without captures will do), which gives a row's
 * value for a role (`item_role::display` mostly); a column with a setter is editable. The columns are the caller's
 * (they must outlive the model), so a table of them costs no allocation; the rows live in a `reloco::vector` from the
 * model's allocator.
 *
 * Each row has a key: by default one handed out when it was added (never reused), so a row keeps its key while rows
 * around it come, go or are sorted by a proxy; or, given `key_of`, one taken from the row itself (a record id), which
 * also survives `assign`ing fresh rows.
 *
 * ```cpp
 * struct task { reloco::string title; int done; };
 * const reloco::array<microview::vector_column<task>, 2> columns{{
 *     {"Task", [](const task &t, microview::item_role role, const microview::item_model &m) noexcept {
 *        return role == microview::item_role::display ? m.make_value(t.title.view())
 *                                                     : result<item_value>(item_value{}); }},
 *     {"%", [](const task &t, microview::item_role role, const microview::item_model &m) noexcept {
 *        return role == microview::item_role::display ? m.make_value(t.done)
 *                                                     : result<item_value>(item_value{}); }},
 * }};
 * microview::vector_table_model<task> tasks(columns);
 * ```
 */

#include "table_model.hpp"

#include <reloco/span.hpp>
#include <reloco/vector.hpp>

#include <cstddef>
#include <cstdint>
#include <utility>

namespace microview {

/** @brief A column of a `vector_table_model<T>`: its title, how to read a row's value, and how to set one. */
template <typename T> struct RELOCO_POINTER vector_column {
  // Plain functions, like reloco::sink's: a column describes, it holds no state (captureless lambdas convert).
  using getter = result<item_value> (*)(const T &row, item_role role, const item_model &model) noexcept;
  using setter = result<void> (*)(T &row, const item_value &value, item_role role) noexcept;

  string_view title{};
  getter get = nullptr;
  setter set = nullptr; ///< none: the column is read-only
  /// Added to the cells' flags. With `item_flag::checkable` the setter sets `item_role::checked`, and the column is
  /// not edited as text.
  item_flags flags{};
};

/** @brief A table of owned `T` rows; see the file comment. */
template <typename T> class RELOCO_OWNER vector_table_model final : public table_model {
public:
  MICROVIEW_OBJECT(vector_table_model, table_model);
  /**
   * @brief A row's own key, for models whose rows carry one. A plain function (captureless lambdas convert), as the
   * columns': it reads the row and keeps no state (Rust's `fn(&T) -> u64`), so const lookups can call it.
   */
  using key_fn = std::uint64_t (*)(const T &row) noexcept;

  explicit vector_table_model(reloco::span<const vector_column<T>> columns RELOCO_LIFETIMEBOUND
                                  RELOCO_LIFETIME_CAPTURE_BY_THIS,
                              reloco::allocator_ref alloc RELOCO_LIFETIMEBOUND = reloco::default_allocator()) noexcept
      : table_model(alloc), columns_(columns), rows_(reloco::vector<entry>(alloc)) {}
  vector_table_model(const vector_table_model &) = delete;
  vector_table_model &operator=(const vector_table_model &) = delete;
  vector_table_model(vector_table_model &&) = delete;
  vector_table_model &operator=(vector_table_model &&) = delete;
  ~vector_table_model() override = default;

  /** @brief Takes each row's key from the row itself (a reset: keys change). */
  void set_key_of(key_fn key_of) const noexcept {
    begin_reset();
    key_of_.set(key_of);
    end_reset();
  }

  [[nodiscard]] std::size_t rows() const noexcept override {
    const auto rows = rows_.borrow();
    return rows->size();
  }
  [[nodiscard]] std::size_t columns() const noexcept override { return columns_.size(); }

  /** @brief Row @p row; it must exist. */
  [[nodiscard]] reloco::cell_ref<const T &> row(std::size_t row) const & noexcept RELOCO_LIFETIMEBOUND {
    return rows_.borrow().map([row](const reloco::vector<entry> &rows) noexcept -> const T & {
      return rows[row].value;
    });
  }
  reloco::cell_ref<const T &> row(std::size_t row) const && = delete;

  /** @brief Adds @p value as row @p at (at most `rows()`). */
  [[nodiscard]] result<void> insert(std::size_t at, T value) const noexcept {
    {
      const auto rows = rows_.borrow_mut();
      if (at > rows->size()) {
        return reloco::unexpected(error::out_of_bounds);
      }
      if (const result<void> room = rows->try_reserve(rows->size() + 1); !room) {
        return room; // before begin_insert_rows: listeners never see a change that did not happen
      }
    }
    begin_insert_rows({}, at, at);
    {
      const auto rows = rows_.borrow_mut();
      const auto placed = rows->try_insert_at(at, entry{std::move(value), next_key_.get()});
      RELOCO_ASSERT(placed.has_value(), "vector_table_model: reserved room was not enough");
      next_key_.set(next_key_.get() + 1);
    }
    end_insert_rows();
    return {};
  }

  /** @brief Adds @p value after the last row. */
  [[nodiscard]] result<void> append(T value) const noexcept { return insert(rows(), std::move(value)); }

  /** @brief Removes @p count rows from @p first (as many as there are). */
  void remove(std::size_t first, std::size_t count = 1) const noexcept {
    const std::size_t size = rows();
    if (first >= size || count == 0) {
      return;
    }
    const std::size_t n = count < size - first ? count : size - first;
    begin_remove_rows({}, first, first + n - 1);
    {
      const auto rows = rows_.borrow_mut();
      (void)rows->try_erase_range(first, n); // in range: cannot fail
    }
    end_remove_rows();
  }

  /** @brief Removes every row (a reset). */
  void clear() const noexcept {
    begin_reset();
    {
      const auto rows = rows_.borrow_mut();
      rows->clear();
    }
    end_reset();
  }

  /**
   * @brief Changes row @p row with @p edit (called with a `T &`, while the rows are borrowed), and announces the
   * whole row as changed.
   */
  template <typename F> [[nodiscard]] result<void> update(std::size_t row, F &&edit) const noexcept {
    {
      const auto rows = rows_.borrow_mut();
      if (row >= rows->size()) {
        return reloco::unexpected(error::out_of_bounds);
      }
      std::forward<F>(edit)((*rows)[row].value);
    }
    announce_row(row);
    return {};
  }

  [[nodiscard]] result<item_ref> data(const model_index &index, item_role role) const noexcept override {
    auto rows = rows_.borrow();
    // Read while the rows are borrowed, then lent with that borrow.
    result<item_value> value = [&]() noexcept -> result<item_value> {
      if (!mine_in(*rows, index)) {
        return item_value{};
      }
      const vector_column<T> &column = columns_[index.column()];
      if (role == item_role::key) {
        return make_value(key_in((*rows)[index.row()]).value);
      }
      return column.get != nullptr ? column.get((*rows)[index.row()].value, role, *this)
                                   : result<item_value>(item_value{});
    }();
    return lend(std::move(rows), std::move(value));
  }

  [[nodiscard]] result<void> set_data(const model_index &index, item_value value, item_role role) const noexcept override {
    {
      const auto rows = rows_.borrow_mut();
      if (!mine_in(*rows, index) || columns_[index.column()].set == nullptr) {
        return reloco::unexpected(error::unsupported_operation);
      }
      if (const result<void> r = columns_[index.column()].set((*rows)[index.row()].value, value, role); !r) {
        return r;
      }
    }
    emit_data_changed(index, index);
    return {};
  }

  [[nodiscard]] result<item_value> header_data(std::size_t section, orientation o,
                                               item_role role) const noexcept override {
    if (o == orientation::horizontal && role == item_role::display) {
      return section < columns_.size() ? make_value(columns_[section].title) : result<item_value>(item_value{});
    }
    return table_model::header_data(section, o, role);
  }

  [[nodiscard]] item_flags flags(const model_index &index) const noexcept override {
    item_flags f = table_model::flags(index);
    if (!mine(index)) {
      return f;
    }
    const vector_column<T> &column = columns_[index.column()];
    f |= item_flags(column.flags);
    if (column.set != nullptr && !column.flags.contains(item_flag::checkable)) { // a check box's setter sets the check
      f.insert(item_flag::editable);
    }
    return f;
  }

  [[nodiscard]] item_key key(const model_index &index) const noexcept override {
    const auto rows = rows_.borrow();
    if (!index.valid() || index.model().as_ptr() != this || index.row() >= rows->size()) {
      return {};
    }
    return key_in((*rows)[index.row()]);
  }

  [[nodiscard]] model_index find(item_key k, const model_index &root) const noexcept RELOCO_LIFETIMEBOUND override {
    const auto rows = rows_.borrow();
    if (root.valid()) {
      return {};
    }
    for (std::size_t i = 0; i < rows->size(); ++i) {
      if (key_in((*rows)[i]).value == k.value) {
        return index(i, 0, {});
      }
    }
    return {};
  }

private:
  struct entry {
    T value;
    std::uint64_t key = 0;
  };

  [[nodiscard]] bool mine_in(const reloco::vector<entry> &rows, const model_index &index) const noexcept {
    return index.valid() && index.model().as_ptr() == this && index.row() < rows.size() &&
           index.column() < columns_.size();
  }

  [[nodiscard]] bool mine(const model_index &index) const noexcept {
    const auto rows = rows_.borrow();
    return mine_in(*rows, index);
  }

  [[nodiscard]] item_key key_in(const entry &e) const noexcept {
    const key_fn key_of = key_of_.get();
    return {key_of != nullptr ? key_of(e.value) : e.key};
  }

  void announce_row(std::size_t row) const noexcept {
    if (columns_.empty()) {
      return;
    }
    emit_data_changed(index(row, 0, {}), index(row, columns_.size() - 1, {}));
  }

  reloco::span<const vector_column<T>> columns_;
  reloco::ref_cell<reloco::vector<entry>> rows_{};
  reloco::cell<key_fn> key_of_{nullptr};
  reloco::cell<std::uint64_t> next_key_{1};
};

template <typename T> MICROVIEW_IMPL(vector_table_model<T>)

} // namespace microview
