// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#pragma once

/**
 * @file item_model.hpp
 * @brief `item_model`, the data side of microview's model/view layer, and `model_listener`, how views follow it.
 *
 * A model describes data without saying how it is stored or drawn: how many rows and columns there are under a
 * parent (`row_count`, `column_count`), how to name a cell (`index`, `parent`), and what each cell holds for each
 * role (`data`). A flat list or table answers only for the top level; a tree answers again for each node. Values come
 * back as an `item_value` (Rust's `enum Value<'a>`): text, borrowed from the model or owned, a whole number, a flag,
 * a character, with `RELOCO_ENABLE_FLOAT` a floating-point number, or a value of another type in a `reloco::any`
 * the application's views know. `write_value` turns the common kinds into text. `make_value` builds a value from a
 * C++ one; text the model keeps is lent, not copied.
 *
 * A value borrows the model it came from: read it before the model changes.
 *
 * Models announce changes to their `model_listener`s, views and proxies alike, which they keep in an intrusive list
 * (no allocation; a listener leaves the list when it is destroyed, and is told when the model goes first). Changes
 * to the shape come in two steps, so listeners can look at the rows before they go and again after: a model calls
 * `begin_insert_rows` before it adds rows and `end_insert_rows` after, and likewise for removing rows, for columns
 * and for a whole reset. Changed values need one call, `emit_data_changed`.
 *
 * ```cpp
 * struct planets final : microview::table_model {
 *   std::size_t rows() const noexcept override { return 8; }
 *   std::size_t columns() const noexcept override { return 2; }
 *   result<item_ref> data(const model_index &i, item_role role) const noexcept override {
 *     if (role != item_role::display) return lend(item_value{});
 *     return lend(i.column() == 0 ? make_value(names[i.row()]) : make_value(moons[i.row()]));
 *   }
 * };
 * ```
 */

#include "../object.hpp"
#include "item_value.hpp"
#include "model_index.hpp"

#include <reloco/allocator.hpp>
#include <reloco/any.hpp>
#include <reloco/cell.hpp>
#include <reloco/default_allocator.hpp>
#include <reloco/fmt.hpp>
#include <reloco/optional.hpp>
#include <reloco/ordering.hpp>
#include <reloco/pin_list.hpp>

#include <cstddef>
#include <cstdint>
#include <type_traits>
#include <utility>

namespace microview {

/**
 * @brief A value a model lends (`item_model::data`): the `item_value` with the borrow of the model's cell it was read
 * from, as Rust's `Ref<'_, T>`. `*v` reads it; the model's rows cannot change while it is held.
 */
using item_ref = reloco::cell_ref<item_value>;

namespace detail {

// @p c with ASCII capitals made small, as an int (for comparing text ignoring ASCII case).
[[nodiscard]] constexpr int ascii_folded(char c) noexcept { return c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c; }

} // namespace detail

/**
 * @brief What a model tells the views and proxies that follow it; see the file comment. Every hook does nothing by
 * default. A listener follows one model at a time (`item_model::listen`) and leaves it when destroyed. A hook may
 * make its own listener leave the model, but not another one.
 */
class RELOCO_POINTER MICROVIEW_API model_listener {
public:
  model_listener() noexcept = default;
  model_listener(const model_listener &) = delete;
  model_listener &operator=(const model_listener &) = delete;
  model_listener(model_listener &&) = delete;
  model_listener &operator=(model_listener &&) = delete;
  virtual ~model_listener();

  /** @brief The model this listener follows; none when it follows none. */
  [[nodiscard]] reloco::optional<const item_model &> listened() const noexcept {
    RELOCO_UNSAFE(
        "a model unlinks its listeners when it is destroyed, and a listener its model: model_ is null or live") {
      return model_.get().as_mut();
    }
  }

  /** @brief Values changed in the rectangle of cells from @p first to @p last (same parent). */
  virtual void data_changed(const model_index &first, const model_index &last) const noexcept;
  /** @brief Header sections @p first to @p last of orientation @p o changed. */
  virtual void header_changed(orientation o, std::size_t first, std::size_t last) const noexcept;
  /** @brief Rows @p first to @p last are about to be added under @p parent; the model does not have them yet. */
  virtual void rows_inserting(const model_index &parent, std::size_t first, std::size_t last) const noexcept;
  /** @brief Rows @p first to @p last were added under @p parent. */
  virtual void rows_inserted(const model_index &parent, std::size_t first, std::size_t last) const noexcept;
  /** @brief Rows @p first to @p last under @p parent are about to go; they can still be read. */
  virtual void rows_removing(const model_index &parent, std::size_t first, std::size_t last) const noexcept;
  /** @brief Rows @p first to @p last under @p parent went. */
  virtual void rows_removed(const model_index &parent, std::size_t first, std::size_t last) const noexcept;
  /** @brief Columns @p first to @p last are about to be added under @p parent. */
  virtual void columns_inserting(const model_index &parent, std::size_t first, std::size_t last) const noexcept;
  /** @brief Columns @p first to @p last were added under @p parent. */
  virtual void columns_inserted(const model_index &parent, std::size_t first, std::size_t last) const noexcept;
  /** @brief Columns @p first to @p last under @p parent are about to go. */
  virtual void columns_removing(const model_index &parent, std::size_t first, std::size_t last) const noexcept;
  /** @brief Columns @p first to @p last under @p parent went. */
  virtual void columns_removed(const model_index &parent, std::size_t first, std::size_t last) const noexcept;
  /** @brief Everything is about to change: forget what was kept about the rows (keep `item_key`s). */
  virtual void model_resetting() const noexcept;
  /** @brief Everything changed: read the model again. */
  virtual void model_reset() const noexcept;
  /** @brief The model is being destroyed; this listener no longer follows it. */
  virtual void model_gone() const noexcept;

private:
  friend class item_model;

  reloco::cell<reloco::value_ptr<const item_model>> model_{};
  reloco::pin_list_hook link_; // on model_'s listeners; it takes itself off as it goes
};

/** @brief A data source for microview's item views; see the file comment. */
class RELOCO_POINTER MICROVIEW_API item_model : public object {
public:
  MICROVIEW_ABSTRACT(item_model, object);
  explicit item_model(reloco::allocator_ref alloc RELOCO_LIFETIMEBOUND = reloco::default_allocator()) noexcept
      : alloc_(alloc) {}
  item_model(const item_model &) = delete;
  item_model &operator=(const item_model &) = delete;
  item_model(item_model &&) = delete;
  item_model &operator=(item_model &&) = delete;
  virtual ~item_model();

  /** @brief What the model allocates its values and storage from. */
  [[nodiscard]] reloco::allocator_ref allocator() const noexcept { return alloc_; }

  // ---- shape -----------------------------------------------------------------------------------------------------

  /** @brief The cell at @p row, @p column under @p parent (the top level when invalid); invalid when there is none. */
  [[nodiscard]] virtual model_index index(std::size_t row, std::size_t column,
                                          const model_index &parent) const noexcept = 0;

  /** @brief The parent of @p child; invalid for a top-level cell. */
  [[nodiscard]] virtual model_index parent(const model_index &child) const noexcept = 0;

  /** @brief How many rows @p parent has (the top level when invalid). */
  [[nodiscard]] virtual std::size_t row_count(const model_index &parent) const noexcept = 0;

  /** @brief How many columns the rows under @p parent have. */
  [[nodiscard]] virtual std::size_t column_count(const model_index &parent) const noexcept = 0;

  /** @brief Whether @p parent has rows under it, or may have once fetched; by default `row_count(parent) > 0`. */
  [[nodiscard]] virtual bool has_children(const model_index &parent) const noexcept;

  // ---- content ---------------------------------------------------------------------------------------------------

  /**
   * @brief The value of cell @p index for @p role, lent with the borrow of the model's rows (`*v` reads it); an
   * empty value when it has none. It borrows the model.
   */
  [[nodiscard]] virtual result<item_ref> data(const model_index &index,
                                              item_role role) const noexcept RELOCO_LIFETIMEBOUND = 0;

  /**
   * @brief Sets the value of cell @p index for @p role, and announces it (`emit_data_changed`). @p value may borrow
   * (the text being edited): a model keeps a copy. By default nothing can be set: `error::unsupported_operation`.
   */
  [[nodiscard]] virtual result<void> set_data(const model_index &index, item_value value, item_role role) const noexcept;

  /**
   * @brief The title of header section @p section of orientation @p o for @p role. By default, for
   * `item_role::display`, the section's number counted from 1 (a `std::uint64_t`); nothing for other roles. It
   * borrows the model.
   */
  [[nodiscard]] virtual result<item_value> header_data(std::size_t section, orientation o,
                                                       item_role role) const noexcept RELOCO_LIFETIMEBOUND;

  /** @brief What cell @p index allows; by default enabled and selectable (nothing for an invalid index). */
  [[nodiscard]] virtual item_flags flags(const model_index &index) const noexcept;

  // ---- identity --------------------------------------------------------------------------------------------------

  /**
   * @brief The stable name of @p index's row. By default: its `item_role::key` value when the model has one (a
   * `std::uint64_t` or `std::int64_t`); else its internal id when not 0; else a hash of its row numbers from the top,
   * which only survives changes that do not move it.
   */
  [[nodiscard]] virtual item_key key(const model_index &index) const noexcept;

  /**
   * @brief The first-column index of the row named @p k under @p root (the whole model when invalid); invalid
   * when there is none. By default walks the rows in order, one at a time (no recursion); models that can look keys
   * up directly should override it.
   */
  [[nodiscard]] virtual model_index find(item_key k, const model_index &root) const noexcept RELOCO_LIFETIMEBOUND;

  // ---- ordering -------------------------------------------------------------------------------------------------

  /**
   * @brief Orders the rows by @p column, ascending or not, announcing it as a reset (keys stay, so views keep their
   * current row). By default the model keeps its order: `error::unsupported_operation`. Views call it when the user
   * sorts by a column; a sort proxy implements it over any model.
   */
  [[nodiscard]] virtual result<void> sort(std::size_t column, bool ascending) const noexcept;

  // ---- lazy loading ----------------------------------------------------------------------------------------------

  /** @brief Whether @p parent has rows not loaded yet; by default no. */
  [[nodiscard]] virtual bool can_fetch_more(const model_index &parent) const noexcept;

  /** @brief Loads more rows under @p parent, announcing them as inserted; by default does nothing. */
  [[nodiscard]] virtual result<void> fetch_more(const model_index &parent) const noexcept;

  /**
   * @brief A hint: a view shows top-level rows [@p first, @p end). Nothing by default; a model that loads lazily may
   * start loading what those rows need (a tree proxy loads more rows under an open node whose last row shows).
   */
  virtual void rows_shown(std::size_t first, std::size_t end) const noexcept;

  // ---- helpers ---------------------------------------------------------------------------------------------------

  /**
   * @brief Writes the value of @p index for @p role as text (`write_value`). False when it has none, it is of a type
   * `write_value` does not know, or it could not be read.
   */
  [[nodiscard]] bool write_text(const model_index &index, const reloco::sink &out, item_role role) const noexcept;

  /**
   * @brief @p value as an `item_value`: text lent (a `string_view`, or a `reloco::string` the model keeps) or owned
   * (a `reloco::string` moved in), numbers, flags and characters as such, and any other type in a `reloco::any`
   * allocated from the model's allocator (it must borrow nothing, as Rust's `dyn Any`).
   */
  [[nodiscard]] result<item_value> make_value(string_view text RELOCO_LIFETIMEBOUND) const noexcept {
    return item_value(text);
  }

  /**
   * @brief Lends @p value, read while @p guard (a `borrow()` of the model's cell) was held, with that borrow (Rust's
   * `Ref::map`): what `data` returns.
   */
  template <typename Guard>
  [[nodiscard]] static result<item_ref> lend(Guard guard, result<item_value> value) noexcept {
    if (!value) {
      return reloco::unexpected(value.error());
    }
    return std::move(guard).map([&value](const auto & /*rows*/) noexcept { return std::move(*value); });
  }
  /** @brief Lends @p value, which comes from no cell (an empty value, or one from data outside any cell). */
  [[nodiscard]] static result<item_ref> lend(result<item_value> value) noexcept {
    if (!value) {
      return reloco::unexpected(value.error());
    }
    return item_ref::unborrowed(std::move(*value));
  }
  [[nodiscard]] result<item_value> make_value(const reloco::string &text RELOCO_LIFETIMEBOUND) const noexcept {
    return item_value(text.view()); // the model keeps it: lent
  }
  [[nodiscard]] result<item_value> make_value(reloco::string &&text) const noexcept {
    return item_value(std::move(text));
  }
  template <typename T,
            std::enable_if_t<
                !std::is_convertible_v<T &&, string_view> && !std::is_same_v<std::decay_t<T>, reloco::string>, int> = 0>
  [[nodiscard]] result<item_value> make_value(T &&value RELOCO_REQUIRE_STATIC) const noexcept {
    if constexpr (std::is_constructible_v<item_value, T &&>) {
      return item_value(std::forward<T>(value));
    } else {
      result<reloco::any> other = reloco::any::try_allocate(alloc_, std::forward<T>(value));
      if (!other) {
        return reloco::unexpected(other.error());
      }
      return item_value(std::move(*other));
    }
  }

  /** @brief Makes @p l follow this model (leaving the model it followed). */
  void listen(const model_listener &l) const noexcept;

  /** @brief Makes @p l stop following this model (nothing when it does not). */
  void unlisten(const model_listener &l) const noexcept;

protected:
  /** @brief A valid index of this model: @p row, @p column, and the model's own @p id for the node. */
  [[nodiscard]] model_index make_index(std::size_t row, std::size_t column,
                                       std::uintptr_t id = 0) const noexcept RELOCO_LIFETIMEBOUND {
    return model_index(row, column, id, *this);
  }

  void begin_insert_rows(const model_index &parent, std::size_t first, std::size_t last) const noexcept;
  void end_insert_rows() const noexcept;
  void begin_remove_rows(const model_index &parent, std::size_t first, std::size_t last) const noexcept;
  void end_remove_rows() const noexcept;
  void begin_insert_columns(const model_index &parent, std::size_t first, std::size_t last) const noexcept;
  void end_insert_columns() const noexcept;
  void begin_remove_columns(const model_index &parent, std::size_t first, std::size_t last) const noexcept;
  void end_remove_columns() const noexcept;
  void begin_reset() const noexcept;
  void end_reset() const noexcept;
  void emit_data_changed(const model_index &first, const model_index &last) const noexcept;
  void emit_header_changed(orientation o, std::size_t first, std::size_t last) const noexcept;

private:
  enum class change : std::uint8_t { none, insert_rows, remove_rows, insert_columns, remove_columns, reset };

  void begin(change c, const model_index &parent, std::size_t first, std::size_t last) const noexcept;
  void end(change c) const noexcept;

  // Calls @p f with each listener; @p f may make that listener leave.
  template <typename F> void notify(F &&f) const noexcept { listeners_.for_each(f); }

  reloco::allocator_ref alloc_;
  reloco::pin_list<model_listener, &model_listener::link_> listeners_;
  reloco::cell<change> pending_{change::none};
  reloco::cell<model_index> pending_parent_{};
  reloco::cell<std::size_t> pending_first_{0};
  reloco::cell<std::size_t> pending_last_{0};
};

/**
 * @brief Writes @p value as text: its text, `true`/`false`, a number, a character; with `RELOCO_ENABLE_FLOAT`
 * (reloco's opt-in, see `reloco_config.hpp`) a floating-point number too. False for none or a value of another type:
 * the views draw those themselves, or not at all. With the shared library, the library's build decides
 * `RELOCO_ENABLE_FLOAT`.
 */
[[nodiscard]] MICROVIEW_API bool write_value(const item_value &value, const reloco::sink &out) noexcept;

/**
 * @brief Orders two values the way a sorted column should: nothing first, then flags (false first), then numbers
 * (whole numbers and characters, their code points, and with `RELOCO_ENABLE_FLOAT` floating point, by value), then
 * text (ignoring ASCII case first and then not), then values of other types, which are all equal.
 */
[[nodiscard]] MICROVIEW_API reloco::ordering compare_values(const item_value &a, const item_value &b) noexcept;

/**
 * @brief A value of the kind @p like holds, read from @p text, for a cell edited as text: a whole number held the
 * same way (`error::invalid_argument` when @p text is not one, `error::out_of_range` when it does not fit), a flag
 * (`true`/`false`, `1`/`0`, `yes`/`no`), and for anything else @p text itself, lent: the result borrows @p text, and a
 * model keeping it copies it.
 */
[[nodiscard]] MICROVIEW_API result<item_value> value_from_text(const item_value &like,
                                                               string_view text RELOCO_LIFETIMEBOUND) noexcept;

/**
 * @brief Flips @p index's `item_role::checked` value (a `bool`; none counts as false) through `set_data`;
 * `error::unsupported_operation` when it is not `item_flag::checkable`.
 */
[[nodiscard]] MICROVIEW_API result<void> toggle_checked(const item_model &model, const model_index &index) noexcept;

} // namespace microview

#if MICROVIEW_SHARED_PROVIDE_DEFINITIONS
#include "item_model.ipp"
#endif
