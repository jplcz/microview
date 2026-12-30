// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#pragma once

/** @file tree.hpp
 * @brief `tree_view`: an outline of nodes that open and close, over nodes you provide.
 *
 * The nodes are a flat array in outline order (a node, then its children, then its next sibling), each with its
 * depth; whether a node is open is kept in the node, so the array must be writable:
 *
 * @code
 * static reloco::array<microview::tree_node, 4> nodes{{
 *     {"src", 0, true},
 *     {"main.cpp", 1},
 *     {"util.cpp", 1},
 *     {"README", 0},
 * }};
 * microview::tree_view tree({1, 1, 30, 8}, nodes.as_span());
 * @endcode
 *
 * Right opens a node (or goes to its first child), Left closes it (or goes to its parent); `+` and `-` open and
 * close, and so do a click on the marker and a double click. Everything else is as in a `list_box`, whose current
 * item is a row: `current_node()` says which node that is.
 *
 * **From a model.** Given a tree `item_model` instead (`set_model`), the view shows its column 0 through a
 * `tree_rows_proxy` of its own (`outline()`), which keeps which nodes are open, by key: they stay open while the model
 * changes, and opening one the model loads lazily loads it. The current row stays on its node; `current_index()` says
 * which node of the model that is. The node functions (`set_open`, `current_node`, ...) are for nodes given as an
 * array, and do nothing for a model.
 */

#include "../model/tree_rows_proxy.hpp"
#include "list.hpp"

#include <reloco/int_ops.hpp>
#include <reloco/lifetime.hpp>
#include <reloco/span.hpp>

#include <cstddef>
#include <cstdint>

namespace microview {

struct RELOCO_POINTER tree_node {
  string_view text{};    ///< What the row shows.
  std::uint8_t depth{0}; ///< 0 for a top-level node; a child is one deeper than its parent.
  bool open{false};      ///< Whether its children show.
};

class RELOCO_OWNER MICROVIEW_API tree_view : public list_box {
public:
  MICROVIEW_OBJECT(tree_view, list_box);
  void describe(description &d) const noexcept override;
  static constexpr std::size_t none = ~std::size_t{0};

  /** @brief @p nodes must outlive the view. */
  tree_view(rect bounds, reloco::span<tree_node> nodes RELOCO_LIFETIMEBOUND) noexcept
      : list_box(bounds), nodes_(nodes) {
    items_changed();
  }

  ~tree_view() override;
  tree_view(const tree_view &) = delete;
  tree_view &operator=(const tree_view &) = delete;
  tree_view(tree_view &&) = delete;
  tree_view &operator=(tree_view &&) = delete;

  /** @brief Shows @p nodes instead (they must outlive the view). */
  void set_nodes(reloco::span<tree_node> nodes RELOCO_LIFETIME_CAPTURE_BY_THIS) const noexcept {
    nodes_.set(nodes);
    forget();
    items_changed();
  }

  /** @brief Shows tree model @p tree (column 0), instead of the nodes; @p tree must outlive the view or be cleared. */
  void set_model(const item_model &tree) const noexcept;

  /** @brief Shows the nodes again. */
  void clear_model() const noexcept;

  /** @brief The rows a model is shown through: which nodes are open, `open_all`, ... */
  [[nodiscard]] const tree_rows_proxy &outline() const & noexcept RELOCO_LIFETIMEBOUND { return outline_; }
  const tree_rows_proxy &outline() && = delete;

  /** @brief The model's node on the current row (column 0); invalid with no model or no rows. */
  [[nodiscard]] model_index current_index() const noexcept {
    return outline_.map_to_source(outline_.index(current(), 0, {}));
  }

  /** @brief The node of the current row, or `none` when there are no nodes. */
  /** @brief The nodes it shows without a model. */
  [[nodiscard]] reloco::span<const tree_node> nodes() const noexcept { return nodes_.get(); }
  [[nodiscard]] std::size_t current_node() const noexcept { return node_at(current()); }

  /** @brief Whether node @p i has children. */
  [[nodiscard]] bool has_children(std::size_t i) const noexcept {
    return reloco::saturating_sum(i, 1U) < nodes_.get().size() && nodes_.get()[i + 1].depth > nodes_.get()[i].depth;
  }

  /** @brief Opens or closes node @p i; the current row stays on the same node. */
  void set_open(std::size_t i, bool open) const noexcept;

  /** @brief The parent of node @p i, or `none` for a top-level node. */
  [[nodiscard]] std::size_t parent_of(std::size_t i) const noexcept;

  /** @brief The rows: the nodes not inside a closed one. */
  [[nodiscard]] std::size_t count() const noexcept override;

  /** @brief The node row @p row shows, or `none`; walks the outline from its start. */
  [[nodiscard]] std::size_t node_at(std::size_t row) const noexcept { return walk(0, 0, row); }

  /** @brief The row node @p node shows on, or `none` when it is inside a closed node. */
  [[nodiscard]] std::size_t row_of(std::size_t node) const noexcept {
    std::size_t r = 0;
    for (std::size_t i = 0; i < nodes_.get().size(); i = next_shown(i), ++r) {
      if (i == node) {
        return r;
      }
    }
    return none;
  }

  [[nodiscard]] reloco::cell_ref<string_view> item_text(std::size_t index) const noexcept RELOCO_LIFETIMEBOUND override;

  void draw_item(canvas &row, std::size_t index, const style &st) const noexcept override;

  void handle_event(event &e) const noexcept override;

private:
  // From node @p node shown on row @p row, the node on row @p target (`none` past the end).
  [[nodiscard]] std::size_t walk(std::size_t row, std::size_t node, std::size_t target) const noexcept {
    while (node < nodes_.get().size() && row < target) {
      node = next_shown(node);
      ++row;
    }
    return node < nodes_.get().size() ? node : none;
  }

  // The node after @p i on screen: its first child when open, else the next node not inside it.
  [[nodiscard]] std::size_t next_shown(std::size_t i) const noexcept;

  void forget() const noexcept { cache_row_.set(none); }

  // Row by row, for the nodes or a model alike.
  [[nodiscard]] bool showing_model() const noexcept { return static_cast<bool>(outline_.source()); }
  // Row @p row's depth, at most 255 (as a tree_node's).
  [[nodiscard]] int row_depth(std::size_t row) const noexcept;
  [[nodiscard]] bool row_can_open(std::size_t row) const noexcept;
  [[nodiscard]] bool row_is_open(std::size_t row) const noexcept;
  [[nodiscard]] std::size_t row_parent(std::size_t row) const noexcept;
  // Opens or closes row @p row; the current row stays on its node, or goes to @p row if that is now hidden.
  void open_row(std::size_t row, bool open) const noexcept;

  reloco::cell<reloco::span<tree_node>> nodes_{};
  tree_rows_proxy outline_;
  reloco::cell<std::size_t> cache_row_{none}; // the row draw_item drew last, to make drawing in order cheap
  reloco::cell<std::size_t> cache_node_{0};
};

} // namespace microview

RELOCO_TYPE_ID_NAME(microview::tree_view, "microview::tree_view");

#if MICROVIEW_SHARED_PROVIDE_DEFINITIONS
#include "tree.ipp"
#endif
