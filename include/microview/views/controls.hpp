// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#pragma once

/** @file controls.hpp
 * @brief Controls for windows and dialogs: `button`, `check_box`, `radio_buttons`, `input_line`.
 *
 * A control reports what happened the Turbo Vision way: a button turns the event that pressed it into a command
 * event (`event::make_command`) and leaves it unhandled, so it travels back up through the window, the dialog and
 * the application, each of which may act on it. Titles may mark a hotkey with `~`: `"~O~K"` is pressed by Alt+O
 * from anywhere in its window.
 */

#include "popup.hpp"
#include "text_buffer.hpp"
#include "validator.hpp"
#include "view.hpp"

#include <reloco/array.hpp>
#include <reloco/span.hpp>
#include <reloco/utf.hpp>

#include <cstddef>

namespace microview {

class RELOCO_POINTER MICROVIEW_API button : public view {
public:
  MICROVIEW_OBJECT(button, view);
  void describe(description &d) noexcept override;
  /** @brief A button sending @p command; @p title (with an optional `~` hotkey) must outlive it. Height 2 adds a
   * shadow. */
  button(rect bounds, string_view title, command_id command) noexcept
      : view(bounds), title_(title), command_(command), hotkey_(hotkey_of(title)) {
    set_focusable(true);
  }

  [[nodiscard]] string_view title() const noexcept { return title_; }
  [[nodiscard]] command_id command() const noexcept { return command_; }

  void draw(canvas &c) noexcept override;

  void handle_event(event &e) noexcept override;

  void handle_hotkey(event &e) noexcept override;

private:
  void hover_changed() noexcept override { invalidate(); } // drawn in the hover style

  void press(event &e) noexcept { e = event::make_command(command_); }

  void set_pressed(bool p) noexcept {
    if (p != pressed_) {
      pressed_ = p;
      invalidate();
    }
  }

  string_view title_;
  command_id command_{0};
  char32_t hotkey_{0};
  bool pressed_{false};  // drawn pushed in
  bool tracking_{false}; // the press was ours: follow the mouse until release
};

class RELOCO_POINTER MICROVIEW_API check_box : public view {
public:
  MICROVIEW_OBJECT(check_box, view);
  void describe(description &d) noexcept override;
  /** @brief `[X] text`; @p text (with an optional `~` hotkey) must outlive the control. */
  check_box(rect bounds, string_view text, bool checked = false) noexcept
      : view(bounds), text_(text), hotkey_(hotkey_of(text)), checked_(checked) {
    set_focusable(true);
  }

  [[nodiscard]] string_view text() const noexcept { return text_; }
  [[nodiscard]] bool checked() const noexcept { return checked_; }
  void set_checked(bool c) noexcept {
    if (c != checked_) {
      checked_ = c;
      invalidate();
      value_changed();
    }
  }

  void draw(canvas &c) noexcept override;

  [[nodiscard]] reloco::optional<point> cursor() const noexcept override { return point{2, 0}; }

  void handle_event(event &e) noexcept override;

  void handle_hotkey(event &e) noexcept override;

private:
  string_view text_;
  char32_t hotkey_{0};
  bool checked_{false};
};

/**
 * @brief A column of mutually exclusive choices, `(•) text`. Up/Down or a click picks one; so does an item's `~`
 * hotkey, with Alt from anywhere in the window or alone while the buttons have the focus. The items must outlive
 * the view.
 */
class RELOCO_POINTER MICROVIEW_API radio_buttons : public view {
public:
  MICROVIEW_OBJECT(radio_buttons, view);
  void describe(description &d) noexcept override;
  radio_buttons(rect bounds, reloco::span<const string_view> items, std::size_t selected = 0) noexcept
      : view(bounds), items_(items), value_(selected < items.size() ? selected : 0) {
    set_focusable(true);
  }

  [[nodiscard]] reloco::span<const string_view> items() const noexcept { return items_; }
  [[nodiscard]] std::size_t value() const noexcept { return value_; }
  void set_value(std::size_t v) noexcept {
    if (v < items_.size() && v != value_) {
      value_ = v;
      invalidate();
      value_changed();
    }
  }

  void draw(canvas &c) noexcept override;

  [[nodiscard]] reloco::optional<point> cursor() const noexcept override { return point{2, to_int(value_)}; }

  void handle_event(event &e) noexcept override;

  void handle_hotkey(event &e) noexcept override;

private:
  void select_hotkey(event &e) noexcept;

  reloco::span<const string_view> items_;
  std::size_t value_{0};
};

class autocomplete;

/**
 * @brief A one-line text editor over a buffer you provide: it never allocates, and holds at most
 * `storage.size()` bytes of UTF-8.
 *
 * Left/Right (Ctrl: by word), Home/End, Backspace/Delete and typing edit it; Shift with a movement key, a mouse drag,
 * a double click (a word) or Ctrl+A selects. Ctrl+X/C/V (or Shift+Del, Ctrl+Ins, Shift+Ins, the clipboard commands,
 * or the right-click menu) cut, copy and paste through the application's clipboard. With an undo buffer
 * (`set_undo_buffer`), Ctrl+Z takes edits back and Ctrl+Y or Ctrl+Shift+Z makes them again. A validator, if set,
 * refuses edits it does not accept and decides whether a dialog may end with `ok`.
 */
class RELOCO_POINTER MICROVIEW_API input_line : public view {
public:
  MICROVIEW_OBJECT(input_line, view);
  void describe(description &d) noexcept override;
  input_line(rect bounds, reloco::span<char> storage) noexcept : view(bounds), buffer_(storage) { set_focusable(true); }
  ~input_line() override;
  input_line(const input_line &) = delete;
  input_line &operator=(const input_line &) = delete;
  input_line(input_line &&) = delete;
  input_line &operator=(input_line &&) = delete;

  /** @brief The current text (valid until the next edit). */
  [[nodiscard]] string_view text() const noexcept { return buffer_.text(); }
  /** @brief The most bytes the text can take: its storage's size. */
  [[nodiscard]] std::size_t capacity() const noexcept { return buffer_.capacity(); }

  /**
   * @brief Replaces the text as an edit (Ctrl+Z takes it back), with the cursor at its end: false, and no change,
   * when it does not fit or the validator refuses it.
   */
  bool replace_text(string_view t) noexcept;
  /** @brief The completion list attached (`autocomplete`), or null. */
  [[nodiscard]] reloco::optional<autocomplete &> completion() const noexcept {
    RELOCO_UNSAFE("an autocomplete unlinks itself from its line when it is destroyed: completion_ is null or live") {
      return completion_.as_mut();
    }
  }
  /** @brief Replaces the text and puts the cursor at its end; `out_of_bounds` (text unchanged) if it does not fit. */
  [[nodiscard]] result<void> set_text(string_view t) noexcept;

  /** @brief Keeps the undo history in @p storage (it must outlive the line); empty storage turns undo off. */
  void set_undo_buffer(reloco::span<char> storage RELOCO_LIFETIME_CAPTURE_BY_THIS) noexcept {
    history_.set_storage(storage);
  }
  [[nodiscard]] bool can_undo() const noexcept { return history_.can_undo(); }
  [[nodiscard]] bool can_redo() const noexcept { return history_.can_redo(); }
  /** @brief Takes back the last edit (or run of typing); false when there is none. */
  bool undo() noexcept;
  /** @brief Makes the edit last taken back again; false when there is none. */
  bool redo() noexcept;

  /** @brief The cursor, as a byte offset into `text()`. */
  [[nodiscard]] std::size_t cursor_offset() const noexcept { return pos_; }

  /** @brief The selected bytes `[first, second)`; empty when nothing is selected. */
  [[nodiscard]] std::size_t selection_start() const noexcept { return pos_ < anchor_ ? pos_ : anchor_; }
  [[nodiscard]] std::size_t selection_end() const noexcept { return pos_ < anchor_ ? anchor_ : pos_; }
  [[nodiscard]] string_view selected_text() const noexcept {
    return text().substr(selection_start(), selection_end() - selection_start());
  }
  /** @brief Selects bytes @p from to @p to (clamped), with the cursor at @p to. */
  void select(std::size_t from, std::size_t to) noexcept {
    anchor_ = from < buffer_.size() ? from : buffer_.size();
    pos_ = to < buffer_.size() ? to : buffer_.size();
    history_.seal();
    scroll_to_cursor();
    invalidate();
  }

  /** @brief Checks edits and the final text with @p v (it must outlive the line, or be cleared first). */
  void set_validator(const validator &v RELOCO_LIFETIME_CAPTURE_BY_THIS) noexcept { validator_ = &v; }
  void clear_validator() noexcept { validator_ = nullptr; }
  [[nodiscard]] reloco::optional<const validator &> current_validator() const noexcept {
    RELOCO_UNSAFE("set_validator captures the validator by this: it outlives the line's use of it") {
      return validator_.as_ref();
    }
  }

  [[nodiscard]] result<void> validate() noexcept override;

  void draw(canvas &c) noexcept override;

  [[nodiscard]] reloco::optional<point> cursor() const noexcept override;

  void handle_event(event &e) noexcept override;

  /** @brief The edit menu (cut, copy, paste, select all) at @p local. */
  bool open_context_menu(point local) noexcept override;

protected:
  /** @brief Leaves the last @p n columns to a subclass (a combo box's button). */
  void set_reserved_columns(int n) noexcept { reserved_ = n; }

private:
  void handle_mouse(event &e) noexcept;

  void edit_command(command_id c) noexcept;

  // Replaces the selection (or inserts at the cursor) with @p s, if it fits and the validator accepts the result.
  bool replace_selection(string_view s, edit_kind kind) noexcept;

  // Asks the validator about the text the edit would make, built in pieces without a copy where it can be.
  [[nodiscard]] bool accepts_after(std::size_t from, std::size_t to, string_view s) noexcept;

  void move_to(std::size_t at, bool extend) noexcept {
    pos_ = at;
    if (!extend) {
      anchor_ = pos_;
    }
    history_.seal();
  }

  [[nodiscard]] std::size_t word_end(std::size_t at) const noexcept {
    while (at < buffer_.size() && text_buffer::is_word(text()[at])) {
      ++at;
    }
    return at;
  }

  [[nodiscard]] std::size_t offset_at(int column) const noexcept;

  // Keeps the cursor inside the visible columns (between the two scroll markers).
  void scroll_to_cursor() noexcept {
    if (pos_ < scroll_) {
      scroll_ = pos_;
    }
    const int visible = size().width - 2 - reserved_;
    while (scroll_ < pos_ && text_width(text().substr(scroll_, pos_ - scroll_)) > visible) {
      scroll_ = buffer_.next(scroll_);
    }
  }

  friend class autocomplete;
  reloco::value_ptr<autocomplete> completion_{};
  text_buffer buffer_;
  edit_history history_;
  reloco::value_ptr<const validator> validator_{};
  std::size_t pos_{0};    // cursor, in bytes
  std::size_t anchor_{0}; // the other end of the selection
  std::size_t scroll_{0}; // first byte shown
  int reserved_{0};       // columns at the right left to a subclass
  bool selecting_{false};
};

} // namespace microview

RELOCO_TYPE_ID_NAME(microview::button, "microview::button");
RELOCO_TYPE_ID_NAME(microview::check_box, "microview::check_box");
RELOCO_TYPE_ID_NAME(microview::radio_buttons, "microview::radio_buttons");
RELOCO_TYPE_ID_NAME(microview::input_line, "microview::input_line");

#if MICROVIEW_SHARED_PROVIDE_DEFINITIONS
#include "controls.ipp"
#endif
