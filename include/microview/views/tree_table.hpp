// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#pragma once

/** @file tree_table.hpp
 * @brief `tree_table`: a `table_view` whose rows are an outline (`tree_node`s, as in a `tree_view`): rows open and
 * close, and the first column shows each row's depth and marker.
 *
 * @code
 * reloco::array<microview::tree_node, 4> nodes{{{"src", 0, true}, {"main.cpp", 1}, {"util.cpp", 1}, {"README", 0}}};
 * reloco::array<microview::table_column, 2> columns{{{"Name", 20}, {"Size", 8, microview::text_align::right}}};
 * microview::tree_table files({1, 1, 32, 8}, columns, nodes);
 * files.on_cell([&sizes](std::size_t node, std::size_t column, const reloco::sink &out) noexcept {
 *   (void)reloco::format_to(out, "{}", sizes[node]); // column 0 shows the node's text unless this writes it
 * });
 * @endcode
 *
 * In the first column, Right opens a row (Left closes it, or goes to its parent) before moving between columns;
 * `+` and `-` open and close anywhere, and so does a click on the marker. The rest is a `table_view`'s.
 *
 * **From a model.** Given a tree `item_model` instead (`set_model`), the table shows its columns through a
 * `tree_rows_proxy` of its own (`outline()`), as a `tree_view` does: open nodes are kept by key, lazily loaded ones
 * load when opened, and the current row stays on its node (`current_index()`). Column titles left empty come from
 * the model's header. The node functions are for nodes given as an array.
 */

#include "table.hpp"
#include "tree.hpp"

#include <reloco/int_ops.hpp>
#include <reloco/lifetime.hpp>
#include <reloco/span.hpp>

#include <cstddef>
#include <utility>

namespace microview {

class RELOCO_OWNER MICROVIEW_API tree_table : public table_view {
public:
  MICROVIEW_OBJECT(tree_table, table_view);
  /** @brief Writes cell (node, column) to the sink; for column 0, after the outline marks (nothing: the node's text).
   */
  using node_cell_fn = function<void(std::size_t, std::size_t, const reloco::sink &)>;

  static constexpr std::size_t none = ~std::size_t{0};

  /** @brief @p columns and @p nodes must outlive the view. */
  tree_table(rect bounds, reloco::span<table_column> columns RELOCO_LIFETIMEBOUND RELOCO_LIFETIME_CAPTURE_BY_THIS,
             reloco::span<tree_node> nodes RELOCO_LIFETIMEBOUND RELOCO_LIFETIME_CAPTURE_BY_THIS) noexcept;

  ~tree_table() override;
  tree_table(const tree_table &) = delete;
  tree_table &operator=(const tree_table &) = delete;
  tree_table(tree_table &&) = delete;
  tree_table &operator=(tree_table &&) = delete;

  /** @brief The nodes it shows without a model. */
  [[nodiscard]] reloco::span<const tree_node> nodes() const noexcept { return nodes_.get(); }

  /** @brief The text of cells by node (hides `table_view::on_cell`, which goes by row). */
  template <typename F> void on_cell(F &&f) const noexcept {
    const auto node_cell = node_cell_.borrow_mut();
    (*node_cell) = std::forward<F>(f);
    invalidate();
  }

  /** @brief Shows @p nodes instead (they must outlive the view). */
  void set_nodes(reloco::span<tree_node> nodes RELOCO_LIFETIME_CAPTURE_BY_THIS) const noexcept;

  /** @brief Shows tree model @p tree instead of the nodes; @p tree must outlive the view or be cleared. */
  void set_model(const item_model &tree) const noexcept;

  /** @brief Shows the nodes again. */
  void clear_model() const noexcept;

  /** @brief The rows a model is shown through: which nodes are open, `open_all`, ... */
  [[nodiscard]] const tree_rows_proxy &outline() const & noexcept RELOCO_LIFETIMEBOUND { return outline_; }
  const tree_rows_proxy &outline() && = delete;

  /** @brief The model's node on the current row (column 0); invalid with no model or no rows. */
  [[nodiscard]] model_index current_index() const noexcept {
    return outline_.map_to_source(outline_.index(current_row(), 0, {}));
  }

  /** @brief The node of the current row, or `none`. */
  [[nodiscard]] std::size_t current_node() const noexcept { return node_at(current_row()); }

  [[nodiscard]] bool has_children(std::size_t i) const noexcept {
    return reloco::saturating_sum(i, 1U) < nodes_.get().size() && nodes_.get()[i + 1].depth > nodes_.get()[i].depth;
  }

  /** @brief Opens or closes node @p i; the current row stays on its node, or goes to @p i if that is now hidden. */
  void set_open(std::size_t i, bool open) const noexcept;

  /** @brief The parent of node @p i, or `none`. */
  [[nodiscard]] std::size_t parent_of(std::size_t i) const noexcept;

  /** @brief The node row @p row shows, or `none`. */
  [[nodiscard]] std::size_t node_at(std::size_t row) const noexcept;

  /** @brief The row node @p node is on, or `none` when it is inside a closed node. */
  [[nodiscard]] std::size_t row_of(std::size_t node) const noexcept;

  void handle_event(event &e) const noexcept override;
  void describe(description &d) const noexcept override;

protected:
  [[nodiscard]] int model_cell_indent(std::size_t row, std::size_t column) const noexcept override;
  void draw_model_indent(canvas &area, std::size_t row, std::size_t column, const style &st) const noexcept override;

private:
  // The node after @p i on screen: its first child when open, else the next node not inside it.
  [[nodiscard]] std::size_t next_shown(std::size_t i) const noexcept;
  void write_cell(std::size_t row, std::size_t column, const reloco::sink &out) const noexcept;
  void sync_rows() const noexcept;
  // Tree keys and clicks; true if one was.
  bool handle_tree_event(const event &e) const noexcept;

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
  reloco::ref_cell<node_cell_fn> node_cell_{};
};

} // namespace microview

RELOCO_TYPE_ID_NAME(microview::tree_table, "microview::tree_table");

#if MICROVIEW_SHARED_PROVIDE_DEFINITIONS
#include "tree_table.ipp"
#endif
