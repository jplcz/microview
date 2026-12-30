// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#pragma once

/**
 * @file tree_rows_proxy.hpp
 * @brief `tree_rows_proxy`: a tree model's open rows, as a flat list, with each row's depth.
 *
 * Tree views draw rows one under another; this proxy gives them those rows: the source's top-level rows, and under
 * each open node its rows, in outline order. Each row knows its depth, whether it can open (it has rows under it, or
 * the source can load some) and whether it is open; `open`, `close` and `toggle` change that, `open_all` and
 * `close_all` do it for the whole tree.
 *
 * Which nodes are open is kept by `item_key`, so it survives the source changing: a node stays open when rows are
 * added around it or it is renamed, and a node that is removed and comes back with the same key opens again.
 * Opening a node the source can load more of (`item_model::can_fetch_more`) asks it to first (`fetch_more`), and so
 * does an open node whose last row comes into sight (`rows_shown`, which views call): a node's rows load a page at a
 * time as they are scrolled to.
 *
 * The rows (an index and a depth each) and the set of open keys come from the proxy's allocator; when the rows cannot
 * be had the proxy shows none, and `status` says why. Walking the tree uses loops, never recursion.
 */

#include "proxy_model.hpp"

#include <reloco/flat_set.hpp>
#include <reloco/int_ops.hpp>
#include <reloco/vector.hpp>

#include <cstddef>
#include <cstdint>

namespace microview {

/** @brief A tree model's open rows, flat; see the file comment. */
class RELOCO_OWNER MICROVIEW_API tree_rows_proxy final : public proxy_model {
public:
  MICROVIEW_OBJECT(tree_rows_proxy, proxy_model);
  static constexpr std::size_t none = ~std::size_t{0};

  explicit tree_rows_proxy(reloco::allocator_ref alloc RELOCO_LIFETIMEBOUND = reloco::default_allocator()) noexcept;
  tree_rows_proxy(const tree_rows_proxy &) = delete;
  tree_rows_proxy &operator=(const tree_rows_proxy &) = delete;
  tree_rows_proxy(tree_rows_proxy &&) = delete;
  tree_rows_proxy &operator=(tree_rows_proxy &&) = delete;
  ~tree_rows_proxy() override;

  /** @brief How deep row @p row's node is: 0 at the top level. */
  [[nodiscard]] std::size_t depth(std::size_t row) const noexcept;

  /** @brief Whether row @p row's node can open: it has rows under it, or the source can load some. */
  [[nodiscard]] bool can_open(std::size_t row) const noexcept;

  /** @brief Whether row @p row's node is open. */
  [[nodiscard]] bool is_open(std::size_t row) const noexcept;

  /** @brief The row of row @p row's parent; `none` for a top-level row. */
  [[nodiscard]] std::size_t parent_row(std::size_t row) const noexcept;

  /** @brief Opens row @p row's node, loading its rows first if the source can (a reset). */
  [[nodiscard]] result<void> open(std::size_t row) const noexcept;

  /** @brief Closes row @p row's node (a reset). */
  void close(std::size_t row) const noexcept;

  /** @brief Opens row @p row's node if closed, else closes it. */
  [[nodiscard]] result<void> toggle(std::size_t row) const noexcept;

  /** @brief Opens every node that has rows under it (not loading any). */
  [[nodiscard]] result<void> open_all() const noexcept;

  /** @brief Closes every node. */
  void close_all() const noexcept;

  /** @brief Whether the last rows could be made; when not, the proxy shows none. */
  [[nodiscard]] result<void> status() const noexcept { return status_.get(); }

  RELOCO_LT_RETURN(source)
  [[nodiscard]] model_index map_to_source(const model_index &proxy) const noexcept override;
  [[nodiscard]] model_index map_from_source(const model_index &source) const noexcept RELOCO_LIFETIMEBOUND override;
  [[nodiscard]] model_index index(std::size_t row, std::size_t column,
                                  const model_index &parent) const noexcept RELOCO_LIFETIMEBOUND override;
  [[nodiscard]] model_index parent(const model_index &child) const noexcept override;
  [[nodiscard]] std::size_t row_count(const model_index &parent) const noexcept override;
  [[nodiscard]] std::size_t column_count(const model_index &parent) const noexcept override;
  [[nodiscard]] bool has_children(const model_index &parent) const noexcept override;
  void rows_shown(std::size_t first, std::size_t end) const noexcept override;

private:
  // A row: its node in the source (column 0, valid until the source changes, when the rows are made anew) and depth.
  struct RELOCO_POINTER shown {
    model_index source;
    std::size_t depth = 0;
  };

  void rebuild() const noexcept override;
  [[nodiscard]] result<void> build() const noexcept;
  // The source node after @p node in outline order, opening a node when @p into says so; @p depth follows.
  template <typename Into>
  [[nodiscard]] model_index next_node(const item_model &source RELOCO_LIFETIMEBOUND, model_index node,
                                      std::size_t &depth, Into &&into) const noexcept;

  reloco::ref_cell<reloco::vector<shown>> rows_ RELOCO_LT(source){};
  reloco::ref_cell<reloco::flat_set<std::uint64_t>> open_{};
  reloco::cell<result<void>> status_{};
};

} // namespace microview

RELOCO_TYPE_ID_NAME(microview::tree_rows_proxy, "microview::tree_rows_proxy");

#if MICROVIEW_SHARED_PROVIDE_DEFINITIONS
#include "tree_rows_proxy.ipp"
#endif
