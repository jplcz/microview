// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#pragma once

/**
 * @file string_list_model.hpp
 * @brief `string_list_model`: an editable list of strings the model owns.
 *
 * Each row keeps its text, allocated from the model's allocator, and a key handed out when the row was added, so a
 * row keeps its `item_key` while rows before it come and go. Cells hand out their text as a `string_view` (for
 * `item_role::display` and `item_role::edit`), valid until the model changes; `set_data` takes a `string_view` or a
 * `reloco::string`.
 *
 * ```cpp
 * microview::string_list_model fruit;
 * const microview::string_view names[] = {"apple", "pear"};
 * if (!fruit.assign(names)) { ... }
 * (void)fruit.insert(1, "fig");    // apple, fig, pear
 * ```
 */

#include "table_model.hpp"

#include <reloco/span.hpp>
#include <reloco/string.hpp>
#include <reloco/vector.hpp>

#include <cstddef>
#include <cstdint>

namespace microview {

/** @brief An editable list of owned strings; see the file comment. */
class RELOCO_OWNER MICROVIEW_API string_list_model : public list_model {
public:
  MICROVIEW_OBJECT(string_list_model, list_model);
  explicit string_list_model(reloco::allocator_ref alloc RELOCO_LIFETIMEBOUND = reloco::default_allocator()) noexcept;
  string_list_model(const string_list_model &) = delete;
  string_list_model &operator=(const string_list_model &) = delete;
  string_list_model(string_list_model &&) = delete;
  string_list_model &operator=(string_list_model &&) = delete;
  ~string_list_model() override;

  [[nodiscard]] std::size_t rows() const noexcept override { const auto entries = entries_.borrow(); return entries->size(); }

  /** @brief The text of row @p row; empty past the end. */
  [[nodiscard]] reloco::cell_ref<string_view> text(std::size_t row) const & noexcept RELOCO_LIFETIMEBOUND;
  reloco::cell_ref<string_view> text(std::size_t row) const && = delete;

  /** @brief Replaces every row with @p texts (a reset). On failure the model is left empty. */
  [[nodiscard]] result<void> assign(reloco::span<const string_view> texts) const noexcept;

  /** @brief Adds @p text as row @p row (at most `rows()`). */
  [[nodiscard]] result<void> insert(std::size_t row, string_view text) const noexcept;

  /** @brief Adds @p text after the last row. */
  [[nodiscard]] result<void> append(string_view text) const noexcept { return insert(rows(), text); }

  /** @brief Removes @p count rows from @p first (as many as there are). */
  void remove(std::size_t first, std::size_t count = 1) const noexcept;

  /** @brief Removes every row (a reset). */
  void clear() const noexcept;

  /** @brief Sets the text of row @p row, announcing the change. */
  [[nodiscard]] result<void> set_text(std::size_t row, string_view text) const noexcept;

  [[nodiscard]] result<item_ref> data(const model_index &index, item_role role) const noexcept RELOCO_LIFETIMEBOUND override;
  [[nodiscard]] result<void> set_data(const model_index &index, item_value value, item_role role) const noexcept override;
  [[nodiscard]] item_flags flags(const model_index &index) const noexcept override;
  [[nodiscard]] item_key key(const model_index &index) const noexcept override;
  [[nodiscard]] model_index find(item_key k, const model_index &root) const noexcept RELOCO_LIFETIMEBOUND override;

private:
  struct entry {
    reloco::string text;
    std::uint64_t key = 0;
  };

  // A row of @p text with key @p key, its text allocated from @p alloc.
  [[nodiscard]] static result<entry> make_entry(reloco::allocator_ref alloc RELOCO_LIFETIMEBOUND, string_view text,
                                                std::uint64_t key) noexcept;

  reloco::ref_cell<reloco::vector<entry>> entries_{};
  reloco::cell<std::uint64_t> next_key_{1};
};

} // namespace microview

RELOCO_TYPE_ID_NAME(microview::string_list_model, "microview::string_list_model");

#if MICROVIEW_SHARED_PROVIDE_DEFINITIONS
#include "string_list_model.ipp"
#endif
