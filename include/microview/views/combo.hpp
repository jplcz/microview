// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#pragma once

/** @file combo.hpp
 * @brief `combo_box`, an input line with a drop-down list, and `history`, the entries typed before.
 *
 * @code
 * static reloco::array<char, 64> text{};
 * static reloco::array<char, 512> history_text{};
 * static reloco::array<reloco::string_view, 16> history_entries{};
 * microview::history recent(history_text.as_span(), history_entries.as_span());
 * microview::combo_box find({10, 2, 30, 1}, text.as_span());
 * find.set_history(recent); // Enter adds the text; the list shows the newest first
 * @endcode
 *
 * Alt+Down, F4 or a click on the `▼` opens the list; picking an item puts it in the line.
 */

#include "controls.hpp"
#include "popup.hpp"

#include <reloco/lifetime.hpp>
#include <reloco/span.hpp>
#include <reloco/value_ptr.hpp>

#include <cstddef>

namespace microview {

/**
 * @brief The texts entered before, newest first, in storage you provide: @p text holds their bytes and @p entries one
 * view each. When either is full, the oldest go. Adding a text already there moves it to the front.
 */
class RELOCO_POINTER MICROVIEW_API history {
public:
  history(reloco::span<char> text RELOCO_LIFETIMEBOUND, reloco::span<string_view> entries RELOCO_LIFETIMEBOUND) noexcept
      : text_(text), entries_(entries) {}
  history(const history &) = delete;
  history &operator=(const history &) = delete;
  history(history &&) = delete;
  history &operator=(history &&) = delete;
  ~history() = default;

  /** @brief The entries, newest first; valid until the next `add`. */
  [[nodiscard]] reloco::span<const string_view> entries() const noexcept {
    return reloco::span<const string_view>(entries_.data(), count_);
  }

  /** @brief Puts @p s first. Empty texts and texts longer than the storage are not kept. */
  void add(string_view s) noexcept;

  void clear() noexcept { count_ = 0; }

private:
  [[nodiscard]] std::size_t used() const noexcept {
    std::size_t n = 0;
    for (std::size_t i = 0; i < count_; ++i) {
      n += entries_[i].size();
    }
    return n;
  }

  // Where entry @p i's bytes start: after the bytes of every older entry.
  [[nodiscard]] std::size_t offset_of(std::size_t i) const noexcept {
    std::size_t n = 0;
    for (std::size_t j = i + 1; j < count_; ++j) {
      n += entries_[j].size();
    }
    return n;
  }

  // Drops entry @p i, closes the gap its bytes leave, and points the newer entries at their moved bytes.
  void remove(std::size_t i) noexcept;

  reloco::span<char> text_;
  reloco::span<string_view> entries_;
  std::size_t count_{0};
};

/** @brief An input line whose last column is a `▼` that drops down a list of texts to pick from. */
class MICROVIEW_API combo_box : public input_line {
public:
  MICROVIEW_OBJECT(combo_box, input_line);
  combo_box(rect bounds, reloco::span<char> storage RELOCO_LIFETIMEBOUND) noexcept : input_line(bounds, storage) {
    set_reserved_columns(1);
  }

  /** @brief Offers @p items (they must outlive the box) in the list. */
  void set_items(reloco::span<const string_view> items RELOCO_LIFETIME_CAPTURE_BY_THIS) const noexcept {
    items_.set(items);
    history_.set(reloco::nullopt);
  }
  /** @brief Offers the entries of @p h instead, and adds the text to it on Enter. */
  void set_history(history &h RELOCO_LIFETIME_CAPTURE_BY_THIS) const noexcept { history_.set(h); }

  /** @brief How many rows the list shows at most; 8 by default. */
  void set_list_rows(int rows) const noexcept { rows_.set(rows > 0 ? rows : 1); }

  /** @brief Drops the list down (in an application); the item picked replaces the text. */
  void open_list() const noexcept;

  void draw(canvas &c) const noexcept override;

  void handle_event(event &e) const noexcept override;

private:
  void picked(std::size_t i) const noexcept {
    const reloco::span<const string_view> items = history_.get() ? history_.get()->entries() : items_.get();
    if (i < items.size()) {
      const string_view chosen = items[i];
      (void)set_text(chosen);
    }
  }

  reloco::cell<reloco::span<const string_view>> items_{};
  reloco::cell<reloco::optional<history &>> history_{};
  reloco::cell<int> rows_{8};
};

} // namespace microview

RELOCO_TYPE_ID_NAME(microview::combo_box, "microview::combo_box");

#if MICROVIEW_SHARED_PROVIDE_DEFINITIONS
#include "combo.ipp"
#endif
