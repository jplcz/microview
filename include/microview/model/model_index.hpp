// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#pragma once

/**
 * @file model_index.hpp
 * @brief The vocabulary of the model layer: `model_index`, `item_role`, `item_flag`, `item_key`, `orientation`.
 *
 * A `model_index` is a short-lived handle to one cell of an `item_model`: a row and a column under a parent, an
 * opaque id the model may use to find its node quickly, and the model it came from. It is not meant to be kept: once
 * the model inserts, removes, sorts or resets rows, an index taken before may point at another cell. What survives
 * such changes is an `item_key`, the model's stable name for a row (a record id, a path hash): keep that, and ask
 * the model (`item_model::find`) for a fresh index when it is needed again.
 *
 * Cells carry several values, one per `item_role`: the text to show, the value to edit, a tooltip, a check state.
 * Roles past `item_role::user` are the application's own.
 */

#include "../config.hpp"

#include <reloco/detail/assert.hpp>
#include <reloco/flag_set.hpp>
#include <reloco/value_ptr.hpp>

#include <cstddef>
#include <cstdint>

namespace microview {

class item_model;

/** @brief Which value of a cell is asked for. Roles from `item_role::user` up are the application's. */
enum class item_role : std::uint16_t {
  display, ///< what is shown: text, or a number or flag the view formats
  edit,    ///< the value an editor starts from and `set_data` takes
  tooltip, ///< help text for the cell
  checked, ///< a `bool` check state, for checkable cells
  key,     ///< the row's `item_key` (as a `std::uint64_t`), when the model keeps ids in its data
  user = 1000,
};

/** @brief The application's role @p n: `item_role::user` + @p n (at most 64535). */
[[nodiscard]] constexpr item_role user_role(std::uint16_t n) noexcept {
  RELOCO_ASSERT(n <= 0xFFFFU - static_cast<std::uint16_t>(item_role::user), "user_role: past the last role");
  // NOLINTNEXTLINE(reloco-narrowing-flow): in range, asserted above.
  return static_cast<item_role>(static_cast<std::uint16_t>(static_cast<unsigned>(item_role::user) + n));
}

/** @brief What a cell allows. */
enum class item_flag : std::uint8_t {
  enabled = 1U << 0U,    ///< shown as active; a disabled cell is greyed and skipped
  selectable = 1U << 1U, ///< the cursor may rest on it
  editable = 1U << 2U,   ///< `set_data` with `item_role::edit` may change it
  checkable = 1U << 3U,  ///< the user may toggle its `item_role::checked` state
};

} // namespace microview

template <> struct reloco::flag_set_traits<microview::item_flag> {
  static constexpr std::uint8_t all = 0x0FU;
};

namespace microview {

RELOCO_FLAG_SET_OPERATORS(item_flag)

/** @brief A set of `item_flag`s. */
using item_flags = reloco::flag_set<item_flag>;

/** @brief Which header: the column titles (horizontal) or the row labels (vertical). */
enum class orientation : std::uint8_t { horizontal, vertical };

/**
 * @brief A row's stable name in its model: it stays the same while the row is moved, sorted or filtered, and a new
 * row does not take it over. Models choose what it is (a record id, a node address, a hash of a path).
 */
struct RELOCO_COPYABLE item_key {
  std::uint64_t value = 0;

  [[nodiscard]] friend constexpr bool operator==(item_key a, item_key b) noexcept { return a.value == b.value; }
  [[nodiscard]] friend constexpr bool operator!=(item_key a, item_key b) noexcept { return a.value != b.value; }
};

/**
 * @brief A handle to one cell of a model; see the file comment. The default index is invalid: it stands for "no
 * cell", and as a parent for the model's top level.
 */
class RELOCO_POINTER model_index {
public:
  constexpr model_index() noexcept = default;

  [[nodiscard]] constexpr std::size_t row() const noexcept { return row_; }
  [[nodiscard]] constexpr std::size_t column() const noexcept { return column_; }

  /** @brief The model's own handle to the cell's node (a slot number, an address); 0 when it keeps none. */
  [[nodiscard]] constexpr std::uintptr_t internal_id() const noexcept { return id_; }

  /** @brief The model the index came from; none for an invalid index. */
  // NOLINTNEXTLINE(reloco-ref-qualified-member,reloco-lifetime-annotations): the model is not part of the index.
  [[nodiscard]] constexpr reloco::value_ptr<const item_model> model() const noexcept { return model_; }

  [[nodiscard]] constexpr bool valid() const noexcept { return static_cast<bool>(model_); }

  /** @brief The index of the same row in column @p column (no check that it exists). */
  [[nodiscard]] constexpr model_index sibling(std::size_t column) const noexcept {
    model_index i = *this;
    i.column_ = column;
    return i;
  }

  [[nodiscard]] friend constexpr bool operator==(const model_index &a, const model_index &b) noexcept {
    return a.row_ == b.row_ && a.column_ == b.column_ && a.id_ == b.id_ && a.model_.get() == b.model_.get();
  }
  [[nodiscard]] friend constexpr bool operator!=(const model_index &a, const model_index &b) noexcept {
    return !(a == b);
  }

private:
  friend class item_model; // the only maker of valid indexes

  constexpr model_index(std::size_t row, std::size_t column, std::uintptr_t id,
                        reloco::value_ptr<const item_model> model) noexcept
      : row_(row), column_(column), id_(id), model_(model) {}

  std::size_t row_ = 0;
  std::size_t column_ = 0;
  std::uintptr_t id_ = 0;
  reloco::value_ptr<const item_model> model_{};
};

} // namespace microview
