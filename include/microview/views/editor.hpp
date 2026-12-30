// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#pragma once

/** @file editor.hpp
 * @brief `editor`: a multi-line text editor over a buffer you provide.
 *
 * @code
 * static reloco::array<char, 4096> notes{};
 * static reloco::array<char, 1024> notes_undo{};
 * microview::editor ed({1, 1, 40, 10}, notes.as_span()); // or: (bounds, allocator) to grow as needed
 * ed.set_undo_buffer(notes_undo.as_span()); // optional: Ctrl+Z and Ctrl+Y
 * ed.set_word_wrap(true);                   // optional: no sideways scrolling
 * microview::scroll_bar vbar({41, 1, 1, 10});
 * ed.set_scroll_bars(reloco::nullopt, vbar); // no horizontal bar
 * window.insert(ed);
 * window.insert(vbar);
 * @endcode
 *
 * The arrows, Home/End (Ctrl: of the text), PgUp/PgDn, Ctrl+Left/Right (by word), Backspace/Delete, Enter (keeping
 * the line's indentation) and typing edit it; Shift with a movement key, a mouse drag, a double click (a word) or a
 * triple click (a line) selects. The clipboard keys and commands work as in an input line, and so does the right-click
 * menu. Tab is left to the window, to move the focus.
 *
 * With an undo buffer, Ctrl+Z takes edits back and Ctrl+Y (or Ctrl+Shift+Z) makes them again; typing is undone a word
 * at a time. The buffer holds as many steps as fit, the oldest going first; `set_undo_allocator` grows it instead.
 *
 * Ctrl+F searches as you type (`start_search`): the bottom row asks for the text, and the first match from where the
 * search began is selected as it grows. Ctrl+F or F3 again finds the next one, Backspace takes a character back,
 * Enter stops there and Esc goes back to where it began; any other key stops the search and does what it does.
 *
 * Without word wrap, a long line runs past the right edge and the view scrolls sideways. With it, a line breaks into
 * rows at spaces (inside a word only when the word is wider than the view); Up and Down move by row, Home and End
 * still go to the ends of the line.
 *
 * - **Line numbers** (`set_line_numbers`) show in a gutter at the left, as wide as the last line's number.
 * - **Highlighting** (`set_highlighter`) colours the text as it is drawn: the highlighter is called with each line
 *   shown (its number and text) and marks byte ranges of it with a colour and attributes, up to 32 a line. The
 *   selection is drawn over them. It sees one line at a time; one that needs state across lines (a block comment)
 *   keeps it itself.
 * - **Source code** (`set_syntax`) is coloured as C++, JSON, TOML, shell or Python (`syntax.hpp`), in the theme's
 *   colours; comments and strings over several lines too. What a highlighter marks goes over it.
 *
 * The text lives in a span you provide, which bounds it, or grows from an allocator (`editor(bounds, alloc, limit)`):
 * contiguous, doubling as needed and never shrinking. Positions are byte offsets into `text()`. Finding a line or a
 * row walks the text, which suits files of up to a few hundred kilobytes.
 */

#include "../config.hpp"
#include "list.hpp"
#include "popup.hpp"
#include "syntax.hpp"
#include "text_buffer.hpp"
#include "view.hpp"

#include <reloco/array.hpp>
#include <reloco/int_ops.hpp>
#include <reloco/lifetime.hpp>
#include <reloco/span.hpp>
#include <reloco/utf.hpp>
#include <reloco/value_ptr.hpp>

#include <cstddef>

namespace microview {

/** @brief How `editor::find_next` and `editor::replace_all` match. */
struct find_options {
  bool match_case{false};  ///< Otherwise ASCII letters match either case.
  bool whole_words{false}; ///< Only matches with no letter, digit or `_` either side.
  bool backwards{false};   ///< Look before the selection instead of after it.
  bool wrap{true};         ///< Go on from the other end when nothing is found.
};

namespace detail {

/**
 * @brief The first match of @p needle in @p text starting in [@p from, @p to) (or, backwards, the last), if any.
 */
[[nodiscard]] MICROVIEW_API reloco::optional<std::size_t>
find_text(string_view text, string_view needle, std::size_t from, std::size_t to, const find_options &options) noexcept;

} // namespace detail

/** @brief A coloured byte range of a line, from an editor's highlighter: offsets are in the line's text. */
struct highlight_span {
  std::size_t from{0};
  std::size_t to{0};
  color fg{};
  attr attrs{attr::none};
};

/** @brief What an editor's highlighter marks a line's ranges through. */
class RELOCO_POINTER highlight_sink {
public:
  explicit highlight_sink(
      reloco::span<highlight_span> spans RELOCO_LIFETIMEBOUND RELOCO_LIFETIME_CAPTURE_BY_THIS) noexcept
      : spans_(spans) {}
  /** @brief Bytes [@p from, @p to) of the line in @p fg (the default colour keeps the text's) with @p attrs. */
  void mark(std::size_t from, std::size_t to, color fg, attr attrs = attr::none) noexcept {
    if (count_ < spans_.size() && from < to) {
      spans_[count_++] = highlight_span{from, to, fg, attrs};
    }
  }
  [[nodiscard]] std::size_t count() const noexcept { return count_; }

private:
  reloco::span<highlight_span> spans_;
  std::size_t count_{0};
};

class RELOCO_OWNER MICROVIEW_API editor : public view, public scroll_client {
public:
  MICROVIEW_OBJECT(editor, view);
  void describe(description &d) const noexcept override;
  using highlighter = function<void(std::size_t, string_view, highlight_sink &)>;

  editor(rect bounds, reloco::span<char> storage RELOCO_LIFETIMEBOUND RELOCO_LIFETIME_CAPTURE_BY_THIS) noexcept
      : view(bounds), buffer_(std::in_place, storage) {
    set_focusable(true);
  }
  /** @brief Text that grows from @p alloc as needed, up to @p limit bytes. */
  editor(rect bounds, reloco::allocator_ref alloc RELOCO_LIFETIMEBOUND, std::size_t limit = SIZE_MAX) noexcept
      : view(bounds), buffer_(std::in_place, alloc, limit) {
    set_focusable(true);
  }
  ~editor() override;
  editor(const editor &) = delete;
  editor &operator=(const editor &) = delete;
  editor(editor &&) = delete;
  editor &operator=(editor &&) = delete;

  /** @brief The text (valid until the next edit). */
  [[nodiscard]] reloco::cell_ref<string_view> text() const noexcept RELOCO_LIFETIMEBOUND {
    return buffer_.borrow().map([](const text_buffer &b) noexcept { return b.text(); });
  }

  /**
   * @brief Replaces the text; `out_of_bounds` (no change) if it does not fit. The cursor goes to the start and the
   * undo history is cleared.
   */
  [[nodiscard]] result<void> set_text(string_view t) const noexcept;

  /** @brief Whether the text changed since `set_text` or `set_modified(false)`. */
  [[nodiscard]] bool modified() const noexcept { return modified_.get(); }
  void set_modified(bool m) const noexcept { modified_.set(m); }

  /** @brief A read-only editor still moves, selects and copies. */
  void set_read_only(bool r) const noexcept { read_only_.set(r); }
  [[nodiscard]] bool read_only() const noexcept { return read_only_.get(); }

  /** @brief Keeps the undo history in @p storage (it must outlive the editor); empty storage turns undo off. */
  void set_undo_buffer(reloco::span<char> storage RELOCO_LIFETIME_CAPTURE_BY_THIS) const noexcept {
    const auto history = history_.borrow_mut();
    history->set_storage(storage);
  }
  /** @brief Keeps the undo history in memory from @p alloc, growing up to @p limit bytes (1 MiB by default). */
  void set_undo_allocator(reloco::allocator_ref alloc RELOCO_LIFETIME_CAPTURE_BY_THIS,
                          std::size_t limit = std::size_t{1} << 20U) const noexcept {
    const auto history = history_.borrow_mut();
    history->set_allocator(alloc, limit);
  }
  [[nodiscard]] bool can_undo() const noexcept { const auto history = history_.borrow(); return history->can_undo() && !read_only_.get(); }
  [[nodiscard]] bool can_redo() const noexcept { const auto history = history_.borrow(); return history->can_redo() && !read_only_.get(); }
  /** @brief Takes back the last edit (or run of typing); false when there is none. */
  bool undo() const noexcept;
  /** @brief Makes the edit last taken back again; false when there is none. */
  bool redo() const noexcept;

  /** @brief Breaks long lines into rows that fit the view, instead of scrolling sideways. */
  void set_word_wrap(bool wrap) const noexcept;
  [[nodiscard]] bool word_wrap() const noexcept { return wrap_.get(); }

  [[nodiscard]] std::size_t cursor_offset() const noexcept { return pos_.get(); }
  /** @brief The cursor's line and column, counted from 0 (the column in cells, from the start of the line). */
  [[nodiscard]] std::size_t cursor_line() const noexcept { return line_of(pos_.get()); }
  [[nodiscard]] int cursor_column() const noexcept { return column_of(pos_.get()); }
  /** @brief The number of lines (an empty text has one). */
  [[nodiscard]] std::size_t line_count() const noexcept { return lines_.get(); }
  /** @brief The number of rows on screen the text takes: the lines, or more with word wrap. */
  [[nodiscard]] std::size_t row_count() const noexcept;

  [[nodiscard]] std::size_t selection_start() const noexcept { return pos_.get() < anchor_.get() ? pos_.get() : anchor_.get(); }
  [[nodiscard]] std::size_t selection_end() const noexcept { return pos_.get() < anchor_.get() ? anchor_.get() : pos_.get(); }
  [[nodiscard]] reloco::cell_ref<string_view> selected_text() const noexcept RELOCO_LIFETIMEBOUND {
    const std::size_t from = selection_start();
    const std::size_t n = selection_end() - from;
    return text().map([from, n](string_view all) noexcept { return all.substr(from, n); });
  }
  /** @brief Selects bytes @p from to @p to (clamped), with the cursor at @p to. */
  void select(std::size_t from, std::size_t to) const noexcept;

  /** @brief Inserts @p s at the cursor, in place of the selection; false (no change) when it does not fit. */
  bool insert_text(string_view s) const noexcept { return replace_selection(s, edit_kind::other); }

  /** @brief Whether line numbers show in a gutter at the left; off by default. */
  void set_line_numbers(bool on) const noexcept {
    numbers_.set(on);
    changed();
  }
  [[nodiscard]] bool line_numbers() const noexcept { return numbers_.get(); }
  /** @brief The gutter's width in cells (0 without line numbers). */
  [[nodiscard]] int gutter_width() const noexcept;
  /**
   * @brief Calls `f(std::size_t line, string_view text, highlight_sink &)` for each line drawn (0: the first line);
   * an empty function turns highlighting off.
   */
  template <typename F> void set_highlighter(F &&f) const noexcept {
    const auto slot = highlighter_.borrow_mut();
    (*slot) = std::forward<F>(f);
    invalidate();
  }

  /** @brief Colours the text as @p language (`syntax::cpp`, `syntax::language_of(name)`); nothing turns it off. */
  void set_syntax(reloco::optional<const syntax_language &> language RELOCO_LIFETIME_CAPTURE_BY_THIS) const noexcept {
    syntax_.set(language);
    syntax_at_.set(0);
    syntax_state_.set({});
    invalidate();
  }

  /**
   * @brief Selects the next match of @p needle after the selection (before it, backwards), going on from the other
   * end if @p options say so. False, with the selection left alone, if there is none.
   */
  bool find_next(string_view needle, const find_options &options = {}) const noexcept;
  /**
   * @brief Replaces the selection with @p replacement if it matches @p needle, then finds the next match. False if
   * there is no next match (or the text would not fit).
   */
  bool replace_next(string_view needle, string_view replacement, const find_options &options = {}) const noexcept;
  /** @brief Replaces every match, from the start; returns how many. Each is one undo step. */
  std::size_t replace_all(string_view needle, string_view replacement, const find_options &options = {}) const noexcept;

  /** @brief Starts searching as you type, from the selection (see the class description). */
  void start_search(const find_options &options = {}) const noexcept;
  /** @brief Ends a search; with @p restore the selection goes back to where it began. */
  void stop_search(bool restore) const noexcept;
  [[nodiscard]] bool searching() const noexcept { return searching_.get(); }
  /** @brief The text searched for, so far. */
  [[nodiscard]] reloco::cell_ref<string_view> search_text() const & noexcept RELOCO_LIFETIMEBOUND {
    const std::size_t n = search_length_.get();
    return search_.borrow().map([n](const reloco::array<char, search_capacity> &s) noexcept {
      return string_view(reloco::span<const char>(s).first(n));
    });
  }
  reloco::cell_ref<string_view> search_text() const && = delete;
  /** @brief Whether the search text matches nowhere. */
  [[nodiscard]] bool search_failed() const noexcept { return search_failed_.get(); }

  /** @brief Follows and moves @p horizontal and @p vertical (either may be null) until any of them is destroyed. */
  // the editor and its bars unlink each other when either is destroyed.
  void set_scroll_bars(reloco::optional<const scroll_bar &> horizontal RELOCO_LIFETIME_CAPTURE_BY_THIS,
                       reloco::optional<const scroll_bar &> vertical RELOCO_LIFETIME_CAPTURE_BY_THIS) const noexcept;

  void scrolled(const scroll_bar &bar) const noexcept override;
  void scroll_bar_gone(const scroll_bar &bar) const noexcept override;
  void draw(canvas &c) const noexcept override;
  [[nodiscard]] reloco::optional<point> cursor() const noexcept override;
  void handle_event(event &e) const noexcept override;

  /** @brief The edit menu (cut, copy, paste, select all) at @p local. */
  bool open_context_menu(point local) const noexcept override;

private:
  static constexpr std::size_t npos = ~std::size_t{0};

  bool replace_selection(string_view s, edit_kind kind) const noexcept;
  void apply_change(std::size_t at, std::size_t remove, string_view insert) const noexcept;
  bool handle_movement(const event &e) const noexcept;
  bool handle_edit(const event &e) const noexcept;
  void insert_line_break() const noexcept;
  void handle_mouse(event &e) const noexcept;
  // A key while searching; false when it ends the search and should do what it does.
  bool handle_search_key(const event &e) const noexcept;
  // Selects the first match of the search text from @p from on, going round; remembers whether there was one.
  void search_from(std::size_t from) const noexcept;
  void edit_command(command_id c) const noexcept;
  void move_to(std::size_t at, bool extend, bool new_column) const noexcept;
  void changed() const noexcept;
  void sync_bars() const noexcept;
  void unlink_bar(const reloco::cell<reloco::value_ptr<const scroll_bar>> &current, const scroll_bar *replacement) const noexcept;

  [[nodiscard]] std::size_t clamp(std::size_t at) const noexcept {
    const auto buffer = buffer_.borrow();
    return at < buffer->size() ? at : buffer->size();
  }
  [[nodiscard]] bool wrapping() const noexcept { return wrap_.get() && text_columns() > 0; }
  // The columns the text has, right of the gutter.
  [[nodiscard]] int text_columns() const noexcept { return size().width - gutter_width(); }
  // The style of byte @p at of a line whose spans are in highlights_, over @p base.
  [[nodiscard]] style highlighted(std::size_t at, const style &base) const noexcept;

  // What the line that starts at @p at begins inside of; remembered, as the next question is mostly about a line near.
  [[nodiscard]] syntax_state syntax_before(const syntax_language &language, std::size_t at) const noexcept;

  // Lines: what '\n' separates.
  [[nodiscard]] std::size_t count_lines() const noexcept;
  [[nodiscard]] std::size_t line_start(std::size_t at) const noexcept;
  [[nodiscard]] std::size_t line_end(std::size_t at) const noexcept;
  [[nodiscard]] std::size_t line_of(std::size_t at) const noexcept;
  [[nodiscard]] int column_of(std::size_t at) const noexcept;

  // Rows: what the view shows on one line of the screen; a line without word wrap.
  [[nodiscard]] std::size_t row_end(std::size_t start) const noexcept;
  [[nodiscard]] std::size_t next_row(std::size_t start) const noexcept;
  [[nodiscard]] std::size_t row_start(std::size_t at) const noexcept;
  [[nodiscard]] std::size_t row_of(std::size_t at) const noexcept;
  [[nodiscard]] std::size_t start_of_row(std::size_t row) const noexcept;
  [[nodiscard]] int column_in_row(std::size_t at) const noexcept;
  [[nodiscard]] std::size_t offset_in_row(std::size_t row, int column) const noexcept;

  reloco::ref_cell<text_buffer> buffer_;
  reloco::ref_cell<edit_history> history_{};
  [[nodiscard]] reloco::optional<const scroll_bar &> hbar() const noexcept {
    RELOCO_UNSAFE("a bar and its client unlink each other when either is destroyed (scroll_bar_gone, ~editor): the bar "
                  "is null or live") {
      return hbar_.get().as_mut();
    }
  }
  [[nodiscard]] reloco::optional<const scroll_bar &> vbar() const noexcept {
    RELOCO_UNSAFE("a bar and its client unlink each other when either is destroyed (scroll_bar_gone, ~editor): the bar "
                  "is null or live") {
      return vbar_.get().as_mut();
    }
  }
  reloco::cell<reloco::value_ptr<const scroll_bar>> hbar_{};
  reloco::cell<reloco::value_ptr<const scroll_bar>> vbar_{};
  reloco::cell<std::size_t> pos_{0};
  reloco::cell<std::size_t> anchor_{0};
  reloco::cell<std::size_t> top_{0};   // first row shown
  reloco::cell<std::size_t> lines_{1}; // line count
  reloco::cell<int> left_{0};          // first column shown (0 with word wrap)
  reloco::cell<int> want_column_{0};   // where Up/Down aim, kept across short rows
  reloco::cell<bool> modified_{false};
  reloco::cell<bool> read_only_{false};
  reloco::cell<bool> selecting_{false};
  reloco::cell<bool> wrap_{false};
  reloco::cell<bool> numbers_{false};
  reloco::ref_cell<highlighter> highlighter_{};
  reloco::ref_cell<reloco::array<highlight_span, 32>> highlights_{}; // the line being drawn
  reloco::cell<std::size_t> highlight_count_{0};
  reloco::cell<reloco::optional<const syntax_language &>> syntax_{};
  reloco::cell<std::size_t> syntax_at_{0}; // the start of a line, and what it begins inside of
  reloco::cell<syntax_state> syntax_state_{};
  static constexpr std::size_t search_capacity = 64;
  reloco::ref_cell<reloco::array<char, search_capacity>> search_{}; // the text searched for as it is typed
  reloco::cell<std::size_t> search_length_{0};
  reloco::cell<std::size_t> search_pos_{0}; // where the search began: the cursor and anchor
  reloco::cell<std::size_t> search_anchor_{0};
  reloco::cell<find_options> search_options_{};
  reloco::cell<bool> searching_{false};
  reloco::cell<bool> search_failed_{false};
};

} // namespace microview

RELOCO_TYPE_ID_NAME(microview::editor, "microview::editor");

#if MICROVIEW_SHARED_PROVIDE_DEFINITIONS
#include "editor.ipp"
#endif
