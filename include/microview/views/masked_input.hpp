// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#pragma once

/** @file masked_input.hpp
 * @brief `masked_input`: an input line with a fixed shape, such as a date, a phone number or an address. Its mask
 * says what each position takes:
 *
 * - `9` a digit, `A` a letter, `X` a letter or digit, `*` any printable ASCII character;
 * - anything else is a literal that stays put (`-`, `/`, `.`, `(`, ...).
 *
 * @code
 * reloco::array<char, 10> date{};
 * microview::masked_input when({10, 2, 12, 1}, "9999-99-99", date);
 * @endcode
 *
 * Typing fills the next free position and skips literals (typing a literal moves past it); Backspace clears the
 * position before the cursor, Del the one under it. Empty positions show the placeholder (`_`). `validate()`
 * accepts the field empty or complete: a dialog's OK refuses it half filled.
 *
 * Ctrl+C copies the text, Ctrl+X copies and empties it, and Ctrl+V fills the positions from the cursor on with the
 * clipboard's characters that fit them (the application's edit bindings, as `input_line`). With an undo buffer
 * (`set_undo_buffer`), Ctrl+Z takes edits back and Ctrl+Y makes them again: each typed or cleared position is a
 * step, and so is a paste or a cut of up to 32 positions (a longer one takes a step per 32).
 */

#include "text_buffer.hpp"
#include "view.hpp"

#include <reloco/int_ops.hpp>
#include <reloco/lifetime.hpp>
#include <reloco/span.hpp>

#include <cstddef>

namespace microview {

class MICROVIEW_API masked_input : public view {
public:
  MICROVIEW_OBJECT(masked_input, view);
  /**
   * @brief @p mask (ASCII, it must outlive the view) shapes the text, which @p storage holds: its first
   * `mask.size()` bytes (fewer if it is shorter).
   */
  masked_input(rect bounds, string_view mask RELOCO_LIFETIMEBOUND,
               reloco::span<char> storage RELOCO_LIFETIMEBOUND RELOCO_LIFETIME_CAPTURE_BY_THIS) noexcept;

  ~masked_input() override;
  masked_input(const masked_input &) = delete;
  masked_input &operator=(const masked_input &) = delete;
  masked_input(masked_input &&) = delete;
  masked_input &operator=(masked_input &&) = delete;

  /** @brief The text with its literals, and the placeholder in empty positions. */
  [[nodiscard]] string_view text() const noexcept {
    RELOCO_UNSAFE("the characters are this object's own, and the length counts those written") {
      return {text_.data(), length_};
    }
  }

  /** @brief Fills the positions in order from the characters of @p value that fit them (literals in it are skipped). */
  void set_text(string_view value) const noexcept;

  /** @brief Empties every position. */
  void clear() const noexcept;

  /** @brief Whether every position is filled. */
  [[nodiscard]] bool complete() const noexcept;

  /** @brief Whether no position is filled. */
  [[nodiscard]] bool empty() const noexcept;

  /** @brief What an empty position shows (`_` by default). */
  void set_placeholder(char c) const noexcept;

  /** @brief Where the cursor is, as a position in the text. */
  [[nodiscard]] std::size_t cursor_position() const noexcept { return cursor_.get(); }

  /** @brief Whether @p c may go at position @p i (false for a literal). */
  [[nodiscard]] bool accepts(std::size_t i, char32_t c) const noexcept;

  /** @brief Whether position @p i is one to fill (not a literal). */
  [[nodiscard]] bool is_slot(std::size_t i) const noexcept;

  /** @brief Keeps the undo history in @p storage (it must outlive the view); empty storage turns undo off. */
  void set_undo_buffer(reloco::span<char> storage RELOCO_LIFETIME_CAPTURE_BY_THIS) const noexcept {
    const auto history = history_.borrow_mut();
    history->set_storage(storage);
  }
  [[nodiscard]] bool can_undo() const noexcept { const auto history = history_.borrow(); return history->can_undo(); }
  [[nodiscard]] bool can_redo() const noexcept { const auto history = history_.borrow(); return history->can_redo(); }
  /** @brief Takes the last edit back; false if there is none. */
  bool undo() const noexcept;
  /** @brief Makes the edit undone last again; false if there is none. */
  bool redo() const noexcept;

  void draw(canvas &c) const noexcept override;
  void handle_event(event &e) const noexcept override;
  void describe(description &d) const noexcept override;
  [[nodiscard]] reloco::optional<point> cursor() const noexcept override;
  /** @brief Empty or complete; `invalid_argument` half filled. */
  [[nodiscard]] result<void> validate() const noexcept override;

private:
  // The first slot at or after @p i (forward) or before @p i (backward); `length_` (forward) or `i` if none.
  [[nodiscard]] std::size_t next_slot(std::size_t i) const noexcept;
  [[nodiscard]] std::size_t previous_slot(std::size_t i) const noexcept;
  void move_to(std::size_t i) const noexcept;
  bool handle_key(const event &e) const noexcept;
  void edit_command(command_id c) const noexcept;
  // Sets position @p at to @p ch, recording the edit.
  void put(std::size_t at, char ch) const noexcept;
  // Records that the bytes from @p at are becoming @p bytes, then writes them.
  void commit(std::size_t at, string_view bytes) const noexcept;
  // Empties every position, recording it (a cut).
  void clear_recorded() const noexcept;
  // Fills the positions from the cursor on with the characters of @p text that fit them, recording it.
  void paste(string_view text) const noexcept;

  string_view mask_;
  reloco::span<char> text_;
  std::size_t length_{0};
  reloco::cell<std::size_t> cursor_{0};
  reloco::cell<char> placeholder_{'_'};
  reloco::ref_cell<edit_history> history_{};
};

} // namespace microview

RELOCO_TYPE_ID_NAME(microview::masked_input, "microview::masked_input");

#if MICROVIEW_SHARED_PROVIDE_DEFINITIONS
#include "masked_input.ipp"
#endif
