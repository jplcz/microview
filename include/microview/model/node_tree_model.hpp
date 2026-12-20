// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#pragma once

/**
 * @file node_tree_model.hpp
 * @brief `node_tree_model<T>`: a tree of `T` nodes the model owns, with columns that read and write them.
 *
 * The columns are those of `vector_table_model` (`vector_column<T>`): a title, a getter, and for editable columns a
 * setter. Nodes are added under a parent (`insert`, `append`, which give back the new node's index) and removed
 * with everything under them (`remove`).
 *
 * The nodes live in one `reloco::vector` from the model's allocator, linked by slot numbers rather than pointers, so
 * a whole tree is a handful of allocations: the slots, and one list of child slots per node that has children. A
 * removed node's slot is reused; its key is not. An index's internal id is its node's slot (plus one), so `parent`
 * and `index` cost one lookup each.
 *
 * ```cpp
 * microview::node_tree_model<entry> files(columns);
 * const auto src = files.append({}, {"src", 0});
 * if (src) { (void)files.append(*src, {"main.cpp", 1200}); }
 * ```
 *
 * Keys are counted (never reused) unless `set_key_of` takes them from the nodes. Removing walks the subtree with a
 * loop and frees it without allocating, so it cannot fail.
 */

#include "vector_table_model.hpp"

#include <reloco/optional.hpp>
#include <reloco/vector.hpp>

#include <cstddef>
#include <cstdint>
#include <utility>

namespace microview {

/** @brief A tree of owned `T` nodes; see the file comment. */
template <typename T> class RELOCO_OWNER node_tree_model final : public item_model {
public:
  MICROVIEW_OBJECT(node_tree_model, item_model);
  using key_fn = typename vector_table_model<T>::key_fn;

  explicit node_tree_model(reloco::span<const vector_column<T>> columns RELOCO_LIFETIMEBOUND
                               RELOCO_LIFETIME_CAPTURE_BY_THIS,
                           reloco::allocator_ref alloc RELOCO_LIFETIMEBOUND = reloco::default_allocator()) noexcept
      : item_model(alloc), columns_(columns), slots_(alloc), top_(alloc) {}
  node_tree_model(const node_tree_model &) = delete;
  node_tree_model &operator=(const node_tree_model &) = delete;
  node_tree_model(node_tree_model &&) = delete;
  node_tree_model &operator=(node_tree_model &&) = delete;
  ~node_tree_model() override = default;

  /** @brief Takes each node's key from the node itself (a reset: keys change). */
  template <typename F> void set_key_of(F &&key_of) noexcept {
    begin_reset();
    key_of_ = std::forward<F>(key_of);
    end_reset();
  }

  /** @brief How many nodes there are. */
  [[nodiscard]] std::size_t size() const noexcept { return live_; }

  /** @brief The value of the node @p at names; it must name one. */
  [[nodiscard]] const T &value(const model_index &at) const & noexcept RELOCO_LIFETIMEBOUND {
    return *slots_[slot_of(at)].value;
  }
  const T &value(const model_index &at) const && = delete;

  /**
   * @brief Adds @p value as row @p row (at most the parent's row count) under @p parent (the top level when
   * invalid); gives back its index (column 0).
   */
  [[nodiscard]] result<model_index> insert(const model_index &parent, std::size_t row,
                                           T value) noexcept RELOCO_LIFETIMEBOUND {
    const std::size_t up = parent.valid() ? slot_of(parent) : none;
    if ((parent.valid() && up == none) || row > children_of(up).size()) {
      return reloco::unexpected(error::out_of_bounds);
    }
    // Make room first, so nothing below can fail once listeners have been told.
    if (const result<void> r = children_of(up).try_reserve(children_of(up).size() + 1); !r) {
      return reloco::unexpected(r.error());
    }
    if (free_ == none) {
      if (const result<void> r = slots_.try_reserve(slots_.size() + 1); !r) {
        return reloco::unexpected(r.error());
      }
    }
    begin_insert_rows(parent.valid() ? index(parent.row(), 0, this->parent(parent)) : model_index{}, row, row);
    std::size_t slot = free_;
    if (slot != none) {
      free_ = slots_[slot].parent; // the free list runs through `parent`
    } else {
      slot = slots_.size();
      const auto made = slots_.try_emplace_back(allocator());
      RELOCO_ASSERT(made.has_value(), "node_tree_model: reserved room was not enough");
    }
    node &n = slots_[slot];
    n.value.emplace(std::move(value));
    n.parent = up;
    n.key = next_key_++;
    reloco::vector<std::size_t> &siblings = children_of(up); // after the emplace: slots_ may have moved
    const auto placed = siblings.try_insert_at(row, slot);
    RELOCO_ASSERT(placed.has_value(), "node_tree_model: reserved room was not enough");
    renumber(siblings, row);
    ++live_;
    end_insert_rows();
    return make_index(row, 0, slot + 1);
  }

  /** @brief Adds @p value after the last row under @p parent. */
  [[nodiscard]] result<model_index> append(const model_index &parent, T value) noexcept RELOCO_LIFETIMEBOUND {
    const std::size_t up = parent.valid() ? slot_of(parent) : none;
    if (parent.valid() && up == none) {
      return reloco::unexpected(error::out_of_bounds);
    }
    return insert(parent, children_of(up).size(), std::move(value));
  }

  /** @brief Removes the node @p at names and every node under it. */
  void remove(const model_index &at) noexcept {
    const std::size_t slot = slot_of(at);
    if (slot == none) {
      return;
    }
    const std::size_t up = slots_[slot].parent;
    const std::size_t row = slots_[slot].row;
    begin_remove_rows(this->parent(at), row, row);
    reloco::vector<std::size_t> &siblings = children_of(up);
    (void)siblings.try_erase_at(row); // in range: cannot fail
    renumber(siblings, row);
    release(slot);
    end_remove_rows();
  }

  /** @brief Removes every node (a reset). */
  void clear() noexcept {
    begin_reset();
    slots_.clear();
    top_.clear();
    free_ = none;
    live_ = 0;
    end_reset();
  }

  /** @brief Changes the node @p at names with @p edit (called with a `T &`), announcing its row as changed. */
  template <typename F> [[nodiscard]] result<void> update(const model_index &at, F &&edit) noexcept {
    const std::size_t slot = slot_of(at);
    if (slot == none) {
      return reloco::unexpected(error::out_of_bounds);
    }
    std::forward<F>(edit)(*slots_[slot].value);
    if (!columns_.empty()) {
      const model_index up = this->parent(at);
      emit_data_changed(index(at.row(), 0, up), index(at.row(), columns_.size() - 1, up));
    }
    return {};
  }

  // ---- item_model --------------------------------------------------------------------------------------------------

  [[nodiscard]] model_index index(std::size_t row, std::size_t column,
                                  const model_index &parent) const noexcept RELOCO_LIFETIMEBOUND override {
    const std::size_t up = parent.valid() ? slot_of(parent) : none;
    if ((parent.valid() && up == none) || column >= columns_.size()) {
      return {};
    }
    const reloco::vector<std::size_t> &siblings = children_of(up);
    return row < siblings.size() ? make_index(row, column, siblings[row] + 1) : model_index{};
  }

  [[nodiscard]] model_index parent(const model_index &child) const noexcept RELOCO_LIFETIMEBOUND override {
    const std::size_t slot = slot_of(child);
    if (slot == none || slots_[slot].parent == none) {
      return {};
    }
    const std::size_t up = slots_[slot].parent;
    return make_index(slots_[up].row, 0, up + 1);
  }

  [[nodiscard]] std::size_t row_count(const model_index &parent) const noexcept override {
    if (!parent.valid()) {
      return top_.size();
    }
    const std::size_t slot = slot_of(parent);
    return slot == none || parent.column() != 0 ? 0 : slots_[slot].children.size();
  }

  [[nodiscard]] std::size_t column_count(const model_index & /*parent*/) const noexcept override {
    return columns_.size();
  }

  [[nodiscard]] bool has_children(const model_index &parent) const noexcept override { return row_count(parent) > 0; }

  [[nodiscard]] result<reloco::any> data(const model_index &at, item_role role) const noexcept override {
    const std::size_t slot = slot_of(at);
    if (slot == none) {
      return reloco::any{};
    }
    if (role == item_role::key) {
      return make_value(key(at).value);
    }
    const vector_column<T> &column = columns_[at.column()];
    return column.get != nullptr ? column.get(*slots_[slot].value, role, *this) : result<reloco::any>(reloco::any{});
  }

  [[nodiscard]] result<void> set_data(const model_index &at, reloco::any value, item_role role) noexcept override {
    const std::size_t slot = slot_of(at);
    if (slot == none || columns_[at.column()].set == nullptr) {
      return reloco::unexpected(error::unsupported_operation);
    }
    if (const result<void> r = columns_[at.column()].set(*slots_[slot].value, value, role); !r) {
      return r;
    }
    emit_data_changed(at, at);
    return {};
  }

  [[nodiscard]] result<reloco::any> header_data(std::size_t section, orientation o,
                                                item_role role) const noexcept override {
    if (o == orientation::horizontal && role == item_role::display) {
      return section < columns_.size() ? make_value(columns_[section].title) : result<reloco::any>(reloco::any{});
    }
    return item_model::header_data(section, o, role);
  }

  [[nodiscard]] item_flags flags(const model_index &at) const noexcept override {
    item_flags f = item_model::flags(at);
    if (slot_of(at) == none) {
      return f;
    }
    const vector_column<T> &column = columns_[at.column()];
    f |= item_flags(column.flags);
    if (column.set != nullptr && !column.flags.contains(item_flag::checkable)) { // a check box's setter sets the check
      f.insert(item_flag::editable);
    }
    return f;
  }

  [[nodiscard]] item_key key(const model_index &at) const noexcept override {
    const std::size_t slot = slot_of(at);
    if (slot == none) {
      return {};
    }
    return {key_of_ ? key_of_(*slots_[slot].value) : slots_[slot].key};
  }

  [[nodiscard]] model_index find(item_key k, const model_index &root) const noexcept RELOCO_LIFETIMEBOUND override {
    const std::size_t under = root.valid() ? slot_of(root) : none;
    if (root.valid() && under == none) {
      return {};
    }
    for (std::size_t slot = 0; slot < slots_.size(); ++slot) {
      const node &n = slots_[slot];
      if (!n.value.has_value() || (key_of_ ? key_of_(*n.value) : n.key) != k.value) {
        continue;
      }
      if (under != none) { // it must be below the root
        std::size_t up = n.parent;
        while (up != none && up != under) {
          up = slots_[up].parent;
        }
        if (up != under) {
          return {};
        }
      }
      return make_index(n.row, 0, slot + 1);
    }
    return {};
  }

private:
  static constexpr std::size_t none = ~std::size_t{0};

  struct node {
    explicit node(reloco::allocator_ref alloc RELOCO_LIFETIMEBOUND) noexcept : children(alloc) {}

    reloco::optional<T> value{};          // none: a free slot
    reloco::vector<std::size_t> children; // child slots, in row order
    std::size_t parent = none;            // the parent's slot; for a free slot, the next free one
    std::size_t row = 0;                  // the row under its parent
    std::uint64_t key = 0;
  };

  // The slot @p at names; `none` when it names no live node of this model.
  [[nodiscard]] std::size_t slot_of(const model_index &at) const noexcept {
    if (!at.valid() || at.model().get() != this || at.internal_id() == 0) {
      return none;
    }
    const std::size_t slot = at.internal_id() - 1;
    return slot < slots_.size() && slots_[slot].value.has_value() && at.column() < columns_.size() ? slot : none;
  }

  [[nodiscard]] reloco::vector<std::size_t> &children_of(std::size_t slot) noexcept RELOCO_LIFETIMEBOUND {
    return slot == none ? top_ : slots_[slot].children;
  }
  [[nodiscard]] const reloco::vector<std::size_t> &children_of(std::size_t slot) const noexcept RELOCO_LIFETIMEBOUND {
    return slot == none ? top_ : slots_[slot].children;
  }

  // Gives the nodes in @p siblings from @p from on their row numbers again.
  void renumber(const reloco::vector<std::size_t> &siblings, std::size_t from) noexcept {
    for (std::size_t r = from; r < siblings.size(); ++r) {
      slots_[siblings[r]].row = r;
    }
  }

  // Frees @p slot and everything under it, walking down and back up the tree (no recursion, no allocation).
  void release(std::size_t slot) noexcept {
    std::size_t at = slot;
    for (;;) {
      node &n = slots_[at];
      if (!n.children.empty()) { // free the children first: go down to the last one
        at = n.children[n.children.size() - 1];
        continue;
      }
      const std::size_t up = n.parent;
      n.value.reset();
      n.parent = free_;
      free_ = at;
      --live_;
      if (at == slot) {
        return;
      }
      (void)slots_[up].children.try_pop_back(); // it was the last child: cannot fail
      at = up;
    }
  }

  reloco::span<const vector_column<T>> columns_;
  reloco::vector<node> slots_;
  reloco::vector<std::size_t> top_; // the top-level slots, in row order
  // key_of_ is called from const lookups; calling it changes nothing.
  mutable key_fn key_of_{};
  std::size_t free_ = none; // the first free slot
  std::size_t live_ = 0;
  std::uint64_t next_key_ = 1;
};

template <typename T> MICROVIEW_IMPL(node_tree_model<T>)

} // namespace microview
