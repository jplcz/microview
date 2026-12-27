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
      : item_model(alloc), columns_(columns), tree_(std::in_place, alloc) {}
  node_tree_model(const node_tree_model &) = delete;
  node_tree_model &operator=(const node_tree_model &) = delete;
  node_tree_model(node_tree_model &&) = delete;
  node_tree_model &operator=(node_tree_model &&) = delete;
  ~node_tree_model() override = default;

  /** @brief Takes each node's key from the node itself (a reset: keys change). */
  void set_key_of(key_fn key_of) const noexcept {
    begin_reset();
    key_of_.set(key_of);
    end_reset();
  }

  /** @brief How many nodes there are. */
  [[nodiscard]] std::size_t size() const noexcept {
    const auto t = tree_.borrow();
    return t->live;
  }

  /** @brief The value of the node @p at names; it must name one. */
  [[nodiscard]] reloco::cell_ref<const T &> value(const model_index &at) const & noexcept RELOCO_LIFETIMEBOUND {
    const std::size_t slot = slot_of(at);
    return tree_.borrow().map([slot](const tree &t) noexcept -> const T & { return *t.slots[slot].value; });
  }
  reloco::cell_ref<const T &> value(const model_index &at) const && = delete;

  /**
   * @brief Adds @p value as row @p row (at most the parent's row count) under @p parent (the top level when
   * invalid); gives back its index (column 0).
   */
  [[nodiscard]] result<model_index> insert(const model_index &parent, std::size_t row,
                                           T value) const noexcept RELOCO_LIFETIMEBOUND {
    std::size_t up = none;
    { // Make room first, so nothing below can fail once listeners have been told.
      const auto t = tree_.borrow_mut();
      up = parent.valid() ? slot_in(*t, parent) : none;
      if ((parent.valid() && up == none) || row > t->children_of(up).size()) {
        return reloco::unexpected(error::out_of_bounds);
      }
      if (const result<void> r = t->children_of(up).try_reserve(t->children_of(up).size() + 1); !r) {
        return reloco::unexpected(r.error());
      }
      if (t->free == none) {
        if (const result<void> r = t->slots.try_reserve(t->slots.size() + 1); !r) {
          return reloco::unexpected(r.error());
        }
      }
    }
    begin_insert_rows(parent.valid() ? index(parent.row(), 0, this->parent(parent)) : model_index{}, row, row);
    std::size_t slot = none;
    {
      const auto t = tree_.borrow_mut();
      slot = t->free;
      if (slot != none) {
        t->free = t->slots[slot].parent; // the free list runs through `parent`
      } else {
        slot = t->slots.size();
        const auto made = t->slots.try_emplace_back(allocator());
        RELOCO_ASSERT(made.has_value(), "node_tree_model: reserved room was not enough");
      }
      node &n = t->slots[slot];
      n.value.emplace(std::move(value));
      n.parent = up;
      n.key = t->next_key++;
      const auto placed = t->children_of(up).try_insert_at(row, slot);
      RELOCO_ASSERT(placed.has_value(), "node_tree_model: reserved room was not enough");
      t->renumber(up, row);
      ++t->live;
    }
    end_insert_rows();
    return make_index(row, 0, slot + 1);
  }

  /** @brief Adds @p value after the last row under @p parent. */
  [[nodiscard]] result<model_index> append(const model_index &parent, T value) const noexcept RELOCO_LIFETIMEBOUND {
    std::size_t rows = 0;
    {
      const auto t = tree_.borrow();
      const std::size_t up = parent.valid() ? slot_in(*t, parent) : none;
      if (parent.valid() && up == none) {
        return reloco::unexpected(error::out_of_bounds);
      }
      rows = t->children_of(up).size();
    }
    return insert(parent, rows, std::move(value));
  }

  /** @brief Removes the node @p at names and every node under it. */
  void remove(const model_index &at) const noexcept {
    std::size_t slot = none;
    std::size_t up = none;
    std::size_t row = 0;
    {
      const auto t = tree_.borrow();
      slot = slot_in(*t, at);
      if (slot == none) {
        return;
      }
      up = t->slots[slot].parent;
      row = t->slots[slot].row;
    }
    begin_remove_rows(this->parent(at), row, row);
    {
      const auto t = tree_.borrow_mut();
      (void)t->children_of(up).try_erase_at(row); // in range: cannot fail
      t->renumber(up, row);
      t->release(slot);
    }
    end_remove_rows();
  }

  /** @brief Removes every node (a reset). */
  void clear() const noexcept {
    begin_reset();
    {
      const auto t = tree_.borrow_mut();
      t->slots.clear();
      t->top.clear();
      t->free = none;
      t->live = 0;
    }
    end_reset();
  }

  /**
   * @brief Changes the node @p at names with @p edit (called with a `T &`, while the model is borrowed), announcing
   * its row as changed.
   */
  template <typename F> [[nodiscard]] result<void> update(const model_index &at, F &&edit) const noexcept {
    {
      const auto t = tree_.borrow_mut();
      const std::size_t slot = slot_in(*t, at);
      if (slot == none) {
        return reloco::unexpected(error::out_of_bounds);
      }
      std::forward<F>(edit)(*t->slots[slot].value);
    }
    if (!columns_.empty()) {
      const model_index up = this->parent(at);
      emit_data_changed(index(at.row(), 0, up), index(at.row(), columns_.size() - 1, up));
    }
    return {};
  }

  // ---- item_model --------------------------------------------------------------------------------------------------

  [[nodiscard]] model_index index(std::size_t row, std::size_t column,
                                  const model_index &parent) const noexcept RELOCO_LIFETIMEBOUND override {
    const auto t = tree_.borrow();
    const std::size_t up = parent.valid() ? slot_in(*t, parent) : none;
    if ((parent.valid() && up == none) || column >= columns_.size()) {
      return {};
    }
    const reloco::vector<std::size_t> &siblings = t->children_of(up);
    return row < siblings.size() ? make_index(row, column, siblings[row] + 1) : model_index{};
  }

  [[nodiscard]] model_index parent(const model_index &child) const noexcept RELOCO_LIFETIMEBOUND override {
    const auto t = tree_.borrow();
    const std::size_t slot = slot_in(*t, child);
    if (slot == none || t->slots[slot].parent == none) {
      return {};
    }
    const std::size_t up = t->slots[slot].parent;
    return make_index(t->slots[up].row, 0, up + 1);
  }

  [[nodiscard]] std::size_t row_count(const model_index &parent) const noexcept override {
    const auto t = tree_.borrow();
    if (!parent.valid()) {
      return t->top.size();
    }
    const std::size_t slot = slot_in(*t, parent);
    return slot == none || parent.column() != 0 ? 0 : t->slots[slot].children.size();
  }

  [[nodiscard]] std::size_t column_count(const model_index & /*parent*/) const noexcept override {
    return columns_.size();
  }

  [[nodiscard]] bool has_children(const model_index &parent) const noexcept override { return row_count(parent) > 0; }

  [[nodiscard]] result<item_ref> data(const model_index &at, item_role role) const noexcept RELOCO_LIFETIMEBOUND override {
    // Read with the nodes borrowed, and lent with that borrow (Rust's `Ref::filter_map`).
    return tree_.borrow().try_map([&](const tree &t) noexcept -> result<item_value> {
      const std::size_t slot = slot_in(t, at);
      if (slot == none) {
        return item_value{};
      }
      if (role == item_role::key) {
        return make_value(key_in(t, slot).value);
      }
      const vector_column<T> &column = columns_[at.column()];
      return column.get != nullptr ? column.get(*t.slots[slot].value, role, *this) : result<item_value>(item_value{});
    });
  }

  [[nodiscard]] result<void> set_data(const model_index &at, item_value value, item_role role) const noexcept override {
    {
      const auto t = tree_.borrow_mut();
      const std::size_t slot = slot_in(*t, at);
      if (slot == none || columns_[at.column()].set == nullptr) {
        return reloco::unexpected(error::unsupported_operation);
      }
      if (const result<void> r = columns_[at.column()].set(*t->slots[slot].value, value, role); !r) {
        return r;
      }
    }
    emit_data_changed(at, at);
    return {};
  }

  [[nodiscard]] result<item_value> header_data(std::size_t section, orientation o,
                                               item_role role) const noexcept RELOCO_LIFETIMEBOUND override {
    if (o == orientation::horizontal && role == item_role::display) {
      return section < columns_.size() ? make_value(columns_[section].title) : result<item_value>(item_value{});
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
    const auto t = tree_.borrow();
    const std::size_t slot = slot_in(*t, at);
    return slot == none ? item_key{} : key_in(*t, slot);
  }

  [[nodiscard]] model_index find(item_key k, const model_index &root) const noexcept RELOCO_LIFETIMEBOUND override {
    const auto t = tree_.borrow();
    const std::size_t under = root.valid() ? slot_in(*t, root) : none;
    if (root.valid() && under == none) {
      return {};
    }
    for (std::size_t slot = 0; slot < t->slots.size(); ++slot) {
      const node &n = t->slots[slot];
      if (!n.value.has_value() || key_in(*t, slot).value != k.value) {
        continue;
      }
      if (under != none) { // it must be below the root
        std::size_t up = n.parent;
        while (up != none && up != under) {
          up = t->slots[up].parent;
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

  // The nodes, borrowed as one.
  struct RELOCO_OWNER tree {
    explicit tree(reloco::allocator_ref alloc RELOCO_LIFETIMEBOUND) noexcept : slots(alloc), top(alloc) {}

    // The child slots of @p slot, or the top-level slots for `none`.
    [[nodiscard]] reloco::vector<std::size_t> &children_of(std::size_t slot) & noexcept RELOCO_LIFETIMEBOUND {
      return slot == none ? top : slots[slot].children;
    }
    [[nodiscard]] const reloco::vector<std::size_t> &children_of(std::size_t slot) const & noexcept
        RELOCO_LIFETIMEBOUND {
      return slot == none ? top : slots[slot].children;
    }

    // Gives the children of @p up from row @p from on their row numbers again.
    void renumber(std::size_t up, std::size_t from) noexcept {
      for (std::size_t r = from; r < children_of(up).size(); ++r) {
        const std::size_t child = children_of(up)[r];
        slots[child].row = r;
      }
    }

    // Frees @p slot and everything under it, walking down and back up the tree (no recursion, no allocation).
    void release(std::size_t slot) noexcept {
      std::size_t at = slot;
      for (;;) {
        node &n = slots[at];
        if (!n.children.empty()) { // free the children first: go down to the last one
          at = n.children[n.children.size() - 1];
          continue;
        }
        const std::size_t up = n.parent;
        n.value.reset();
        n.parent = free;
        free = at;
        --live;
        if (at == slot) {
          return;
        }
        (void)slots[up].children.try_pop_back(); // it was the last child: cannot fail
        at = up;
      }
    }

    reloco::vector<node> slots;
    reloco::vector<std::size_t> top; // the top-level slots, in row order
    std::size_t free = none;         // the first free slot
    std::size_t live = 0;
    std::uint64_t next_key = 1;
  };

  // The slot @p at names in @p t; `none` when it names no live node of this model.
  [[nodiscard]] std::size_t slot_in(const tree &t, const model_index &at) const noexcept {
    if (!at.valid() || at.model().as_ptr() != this || at.internal_id() == 0) {
      return none;
    }
    const std::size_t slot = at.internal_id() - 1;
    return slot < t.slots.size() && t.slots[slot].value.has_value() && at.column() < columns_.size() ? slot : none;
  }

  [[nodiscard]] std::size_t slot_of(const model_index &at) const noexcept {
    const auto t = tree_.borrow();
    return slot_in(*t, at);
  }

  // The key of the live node in @p slot.
  [[nodiscard]] item_key key_in(const tree &t, std::size_t slot) const noexcept {
    const key_fn key_of = key_of_.get();
    return {key_of != nullptr ? key_of(*t.slots[slot].value) : t.slots[slot].key};
  }

  reloco::span<const vector_column<T>> columns_;
  reloco::ref_cell<tree> tree_;
  reloco::cell<key_fn> key_of_{nullptr};
};

template <typename T> MICROVIEW_IMPL(node_tree_model<T>)

} // namespace microview
