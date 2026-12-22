// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#pragma once

/**
 * @file sort_filter_proxy.hpp
 * @brief `sort_filter_proxy`: a flat model's rows, some of them, in another order.
 *
 * The proxy shows the source's top-level rows that its filter keeps, sorted by a column if asked to; the source is not
 * changed. A table showing the proxy sorts it when a column title is clicked (`item_model::sort`), and a search field
 * can narrow it down as the user types (`set_text_filter`). Sorting is stable, so rows that compare equal keep the
 * source's order; values are compared with `compare_values` unless a `less` is given.
 *
 * ```cpp
 * microview::sort_filter_proxy shown;
 * shown.set_source(files);
 * (void)shown.set_text_filter("rep", 0);   // names containing "rep", in any case
 * table.set_model(shown);                   // and a click on a title sorts
 * ```
 *
 * It is flat: only the source's top level is shown, and rows have no children. The mapping (two arrays of row
 * numbers) comes from the proxy's allocator; when it cannot be had the proxy shows no rows, and `status` says why.
 */

#include "proxy_model.hpp"

#include <reloco/string.hpp>
#include <reloco/vector.hpp>

#include <cstddef>

namespace microview {

/** @brief The source's top-level rows, filtered and sorted; see the file comment. */
class RELOCO_OWNER MICROVIEW_API sort_filter_proxy final : public proxy_model {
public:
  MICROVIEW_OBJECT(sort_filter_proxy, proxy_model);
  /** @brief Whether source row @p row of @p source is shown. */
  using filter_fn = function<bool(const item_model &source, std::size_t row)>;

  /** @brief Whether source cell @p a goes before source cell @p b (a strict weak order). */
  using less_fn = function<bool(const model_index &a, const model_index &b)>;

  explicit sort_filter_proxy(reloco::allocator_ref alloc RELOCO_LIFETIMEBOUND = reloco::default_allocator()) noexcept;
  sort_filter_proxy(const sort_filter_proxy &) = delete;
  sort_filter_proxy &operator=(const sort_filter_proxy &) = delete;
  sort_filter_proxy(sort_filter_proxy &&) = delete;
  sort_filter_proxy &operator=(sort_filter_proxy &&) = delete;
  ~sort_filter_proxy() override;

  /** @brief Shows only the rows @p keep accepts (replacing a text filter). */
  template <typename F> void set_filter(F &&keep) const noexcept {
    {
      const auto text = text_.borrow_mut();
      const auto filter = filter_.borrow_mut();
      (*filter) = std::forward<F>(keep);
      text->clear();
    }
    refresh();
  }

  /**
   * @brief Shows only the rows whose @p column contains @p text, ignoring ASCII case (values that are not text as
   * `write_value` writes them, cut at 128 bytes); an empty @p text shows every row. Replaces a filter function.
   */
  [[nodiscard]] result<void> set_text_filter(string_view text, std::size_t column) const noexcept;

  /** @brief Shows every row. */
  void clear_filter() const noexcept;

  /** @brief Orders rows by @p column (its values for the sort role), stable; a reset. */
  [[nodiscard]] result<void> sort(std::size_t column, bool ascending) const noexcept override;

  /** @brief Back to the source's order. */
  void clear_sort() const noexcept;

  /** @brief Compares with @p less instead of `compare_values` (it is given the cells of the sort column). */
  template <typename F> void set_less(F &&less) const noexcept {
    {
      const auto less_ref = less_.borrow_mut();
      (*less_ref) = std::forward<F>(less);
    }
    if (sorted_.get()) {
      refresh();
    }
  }

  /** @brief Which values sorting and the text filter look at; `item_role::display` by default. */
  void set_sort_role(item_role role) const noexcept;

  [[nodiscard]] bool sorted() const noexcept { return sorted_.get(); }
  [[nodiscard]] std::size_t sort_column() const noexcept { return sort_column_.get(); }
  [[nodiscard]] bool sort_ascending() const noexcept { return ascending_.get(); }

  /** @brief Whether the last mapping could be made; when not, the proxy shows no rows. */
  [[nodiscard]] result<void> status() const noexcept { return status_.get(); }

  [[nodiscard]] model_index map_to_source(const model_index &proxy) const noexcept override;
  [[nodiscard]] model_index map_from_source(const model_index &source) const noexcept RELOCO_LIFETIMEBOUND override;
  [[nodiscard]] model_index index(std::size_t row, std::size_t column,
                                  const model_index &parent) const noexcept RELOCO_LIFETIMEBOUND override;
  [[nodiscard]] model_index parent(const model_index &child) const noexcept override;
  [[nodiscard]] std::size_t row_count(const model_index &parent) const noexcept override;
  [[nodiscard]] std::size_t column_count(const model_index &parent) const noexcept override;
  [[nodiscard]] bool has_children(const model_index &parent) const noexcept override;

private:
  void rebuild() const noexcept override;
  [[nodiscard]] result<void> build() const noexcept;
  [[nodiscard]] bool keeps(const item_model &source, std::size_t row) const noexcept;
  [[nodiscard]] bool goes_before(const item_model &source, std::size_t a, std::size_t b) const noexcept;

  static constexpr std::size_t hidden = ~std::size_t{0};

  reloco::ref_cell<reloco::vector<std::size_t>> to_source_{}; // proxy row -> source row
  reloco::ref_cell<reloco::vector<std::size_t>> to_proxy_{};  // source row -> proxy row, or `hidden`
  reloco::ref_cell<filter_fn> filter_{};
  reloco::ref_cell<less_fn> less_{};
  reloco::ref_cell<reloco::string> text_{};
  reloco::cell<std::size_t> text_column_{0};
  reloco::cell<std::size_t> sort_column_{0};
  reloco::cell<item_role> role_{item_role::display};
  reloco::cell<bool> sorted_{false};
  reloco::cell<bool> ascending_{true};
  reloco::cell<result<void>> status_{};
};

} // namespace microview

RELOCO_TYPE_ID_NAME(microview::sort_filter_proxy, "microview::sort_filter_proxy");

#if MICROVIEW_SHARED_PROVIDE_DEFINITIONS
#include "sort_filter_proxy.ipp"
#endif
