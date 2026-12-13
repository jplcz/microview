// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#pragma once

/** @file terminal.hpp
 * @brief `terminal_view`: a terminal emulator in a view. A program's output goes in with `write`; what the user
 * types, pastes and clicks comes out, encoded as a terminal would send it, through `on_send`.
 *
 * @code
 * microview::terminal_view term({1, 1, 80, 24});
 * term.on_send([&pty](microview::string_view bytes) noexcept { pty.write(bytes); });
 * term.on_resize([&pty](microview::extent s) noexcept { pty.set_window_size(s); });
 * window.insert(term);
 * ...
 * term.write(bytes_read_from_the_pty);
 * @endcode
 *
 * ## The emulator
 *
 * structo's `vt100_terminal` interprets the output, drawing into the view's cells (`terminal_screen`, a structo
 * console with rich cells): Unicode and wide characters, 16/256/RGB colours, bold, dim, italic, underline, blink,
 * reverse and strike, the DEC line-drawing set, cursor movement, erasing and editing, a scroll region, deferred
 * autowrap, the alternate screen, and replies to status and attribute queries (sent back through `on_send`). See
 * structo's `vt100.hpp` for the details. Line feed only moves down, as on a real terminal: a pty's `onlcr` adds
 * the carriage return. The window title (OSC 0 and 2) goes to `on_title`, BEL to `on_bell`.
 *
 * ## Input
 *
 * Keys are encoded as xterm sends them, with the cursor-key mode the program chose. A paste command sends the
 * clipboard, bracketed if the program asked (`?2004`). Mouse events are reported when the program asked for them
 * (`?9`, `?1000`, `?1002`, `?1003`, with `?1006` SGR coordinates); otherwise they are left to the application.
 *
 * A focused terminal takes every key it can encode, so an application's shortcuts stop working inside it: pass
 * the ones to keep to `set_passthrough`.
 *
 * ## Scrollback and selection
 *
 * With `set_scrollback(lines)`, rows that scroll off the top of the main screen are kept. Shift+PgUp/PgDn scroll
 * back and forth a page, Shift+Home/End to the oldest row and back to the live screen, and so does the wheel while
 * the program has not asked for the mouse. Typing goes back to the live screen. New output leaves a scrolled-back
 * view where it is.
 *
 * Dragging with the left button selects text (hold Shift when the program has the mouse). On release the text goes
 * to the application's clipboard; Ctrl+Shift+C copies it again. The selection follows its text as it scrolls. The size
 * follows the view's: the grid is resized, keeping what it can, when the view is drawn or written to at a new size, and
 * `on_resize` hears of it.
 */

#include "../config.hpp"
#include "../screen.hpp"
#include "view.hpp"

#include <structo/hw/console_ref.hpp>
#include <structo/hw/vt100.hpp>

#include <reloco/default_allocator.hpp>
#include <reloco/vector.hpp>

#include <cstddef>
#include <cstdint>
#include <utility>

namespace microview {

/** @brief The cells a terminal shows, with its cursor: a structo console with rich cells, which `terminal_view`
 * draws. */
class RELOCO_OWNER MICROVIEW_API terminal_screen {
public:
  explicit terminal_screen(reloco::allocator_ref alloc = reloco::default_allocator()) noexcept
      : cells_(alloc), alloc_(alloc) {}

  [[nodiscard]] extent size() const noexcept { return cells_.size(); }
  [[nodiscard]] bool contains(point p) const noexcept { return cells_.contains(p); }
  /** @brief The cell at @p p, which must be inside. */
  [[nodiscard]] const cell &at(point p) const & noexcept RELOCO_LIFETIMEBOUND { return cells_.at(p); }
  const cell &at(point p) const && = delete;
  /**
   * @brief Puts @p c at @p p if it is inside. Writing over half of a wide character blanks its other half (the
   * right half of a new wide character, `width == 0`, comes right after its left half and is just stored).
   */
  void put(point p, const cell &c) noexcept;
  /** @brief Changes the size, keeping the top-left part of what is shown. */
  [[nodiscard]] result<void> resize(extent s) noexcept;

  /** @brief A structo rich cell as a microview cell, and back. */
  [[nodiscard]] static cell from_rich(const structo::hw::console_rich_cell &c) noexcept;
  [[nodiscard]] static structo::hw::console_rich_cell to_rich(const cell &c) noexcept;

  point cursor{};
  bool cursor_visible{true};

private:
  screen_buffer cells_;
  reloco::allocator_ref alloc_;
};

} // namespace microview

/** @brief `terminal_screen` as a structo console with rich cells, for `vt100_terminal`. */
template <> struct structo::hw::console_traits<microview::terminal_screen> {
  static void put_cell(microview::terminal_screen &s, std::size_t x, std::size_t y, char ch, console_color fg,
                       console_color bg) noexcept {
    put_rich_cell(s, x, y, console_rich_of(console_cell{ch, fg, bg}));
  }
  static result<console_cell> get_cell(const microview::terminal_screen &s, std::size_t x, std::size_t y) noexcept {
    const result<console_rich_cell> c = get_rich_cell(s, x, y);
    if (!c) {
      return reloco::unexpected(c.error());
    }
    return console_legacy_cell(*c);
  }
  static void put_rich_cell(microview::terminal_screen &s, std::size_t x, std::size_t y,
                            const console_rich_cell &c) noexcept {
    s.put({microview::to_int(x), microview::to_int(y)}, microview::terminal_screen::from_rich(c));
  }
  static result<console_rich_cell> get_rich_cell(const microview::terminal_screen &s, std::size_t x,
                                                 std::size_t y) noexcept {
    const microview::point p{microview::to_int(x), microview::to_int(y)};
    if (!s.contains(p)) {
      return reloco::unexpected(reloco::error::out_of_bounds);
    }
    return microview::terminal_screen::to_rich(s.at(p));
  }
  static std::size_t columns(const microview::terminal_screen &s) noexcept {
    return microview::to_size(s.size().width);
  }
  static std::size_t rows(const microview::terminal_screen &s) noexcept { return microview::to_size(s.size().height); }
  static void move_cursor(microview::terminal_screen &s, std::size_t x, std::size_t y) noexcept {
    s.cursor = {microview::to_int(x), microview::to_int(y)};
  }
  static void set_cursor_visible(microview::terminal_screen &s, bool visible) noexcept { s.cursor_visible = visible; }
};

namespace microview {

class RELOCO_OWNER MICROVIEW_API terminal_view : public view {
public:
  MICROVIEW_OBJECT(terminal_view, view);
  using send_fn = function<void(string_view)>;
  using resize_fn = function<void(extent)>;
  using filter_fn = function<bool(const event &)>;

  explicit terminal_view(rect bounds, reloco::allocator_ref alloc = reloco::default_allocator()) noexcept;
  terminal_view(const terminal_view &) = delete;
  terminal_view &operator=(const terminal_view &) = delete;
  terminal_view(terminal_view &&) = delete;
  terminal_view &operator=(terminal_view &&) = delete;
  ~terminal_view() override;

  /** @brief Where typed keys, pastes, mouse reports and replies go: the program's input. */
  template <typename F> void on_send(F &&f) noexcept { send_ = std::forward<F>(f); }
  /** @brief Called with the new size when the grid follows the view's. */
  template <typename F> void on_resize(F &&f) noexcept { resize_ = std::forward<F>(f); }
  /** @brief Called with the text of OSC 0 and OSC 2 (the window title). */
  template <typename F> void on_title(F &&f) noexcept { title_ = std::forward<F>(f); }
  /** @brief Called for BEL. */
  template <typename F> void on_bell(F &&f) noexcept { bell_ = std::forward<F>(f); }
  /** @brief Events for which @p f returns true are left to the application (its shortcuts, say). */
  template <typename F> void set_passthrough(F &&f) noexcept { passthrough_ = std::forward<F>(f); }

  /** @brief The program's output: interprets @p bytes and redraws. */
  void write(string_view bytes) noexcept;
  /** @brief Resets the terminal (as `ESC c` does): clears the screen, modes and colours. */
  void reset() noexcept {
    write("\x1b"
          "c");
  }

  [[nodiscard]] terminal_screen &screen() & noexcept RELOCO_LIFETIMEBOUND { return screen_; }
  [[nodiscard]] const terminal_screen &screen() const & noexcept RELOCO_LIFETIMEBOUND { return screen_; }
  const terminal_screen &screen() const && = delete;
  /** @brief The emulator, for its modes. */
  [[nodiscard]] const structo::hw::vt100_terminal &terminal() const & noexcept RELOCO_LIFETIMEBOUND { return vt_; }
  const structo::hw::vt100_terminal &terminal() const && = delete;

  /**
   * @brief Keeps up to @p lines rows that scroll off the top, for scrolling back; 0 (the default) keeps none.
   * False if the storage could not be had (then there is none).
   */
  [[nodiscard]] bool set_scrollback(std::size_t lines) noexcept;
  /** @brief The rows kept so far. */
  [[nodiscard]] std::size_t scrollback_rows() const noexcept { return sb_count_; }
  /** @brief How many rows the view is scrolled back from the live screen. */
  [[nodiscard]] std::size_t scroll_offset() const noexcept { return offset_; }
  /** @brief Scrolls back @p rows (forward when negative), within what is kept. */
  void scroll_back(int rows) noexcept;

  /** @brief Selects from @p from to @p to (in the view's coordinates, both included, in either order). */
  void select(point from, point to) noexcept;
  void clear_selection() noexcept {
    if (has_selection_) {
      has_selection_ = false;
      invalidate();
    }
  }
  [[nodiscard]] bool has_selection() const noexcept { return has_selection_; }
  /** @brief Writes the selected text to @p out: UTF-8, rows joined by `\n`, without their trailing spaces. */
  void write_selection(const reloco::sink &out) const noexcept;

  /** @brief The cell shown at @p p (in the view's coordinates), scrollback included; a blank outside. */
  [[nodiscard]] cell shown_cell(point p) const noexcept;

  /** @brief The colours that cells in "the terminal's default colour" are drawn with; light gray on black. */
  void set_default_style(const style &st) noexcept {
    default_style_ = st;
    invalidate();
  }

  void draw(canvas &c) noexcept override;
  void handle_event(event &e) noexcept override;
  [[nodiscard]] reloco::optional<point> cursor() const noexcept override;

  /** @brief Encodes @p e as a terminal sends it (into @p out), with the program's modes; false if it has none. */
  [[nodiscard]] bool encode_key(const event &e, reloco::sink out) const noexcept;

private:
  void send(string_view bytes) noexcept {
    if (send_) {
      send_(bytes);
    }
  }
  void follow_size() noexcept;
  void report_mouse(const event &e) noexcept;
  // Scrollback and selection work in absolute rows: row 0 is the first row ever shown at the top of the screen.
  struct RELOCO_COPYABLE text_pos {
    std::uint64_t row{0};
    int col{0};
  };
  [[nodiscard]] static bool before(text_pos a, text_pos b) noexcept {
    return a.row < b.row || (a.row == b.row && a.col < b.col);
  }
  [[nodiscard]] text_pos pos_of(point p) const noexcept;
  [[nodiscard]] cell row_cell(std::uint64_t row, int x) const noexcept;
  [[nodiscard]] bool selected(std::uint64_t row, int x) const noexcept;
  bool handle_local_mouse(event &e) noexcept;
  void copy_selection() noexcept;
  void keep_row(std::size_t row) noexcept;
  void rewidth_scrollback(int width) noexcept;
  // NOLINTBEGIN(reloco-no-raw-pointer): structo's vt100_callbacks signatures: ctx is this view.
  static void bell_thunk(void *ctx) noexcept;
  static void title_thunk(void *ctx, reloco::string_view text) noexcept;
  static void reply_thunk(void *ctx, reloco::string_view bytes) noexcept;
  static void scrolled_off_thunk(void *ctx, std::size_t row) noexcept;
  // NOLINTEND(reloco-no-raw-pointer)

  terminal_screen screen_;
  structo::hw::vt100_terminal vt_;
  reloco::vector<structo::hw::console_rich_cell> alt_; // the main screen while the alternate one shows
  send_fn send_{};
  resize_fn resize_{};
  send_fn title_{};
  function<void()> bell_{};
  filter_fn passthrough_{};
  style default_style_{color::light_gray(), color::black(), attr::none};
  // Scrollback: a ring of sb_capacity_ rows of sb_width_ cells, the oldest at sb_head_.
  reloco::vector<cell> sb_;
  std::size_t sb_capacity_{0};
  std::size_t sb_count_{0};
  std::size_t sb_head_{0};
  int sb_width_{0};
  std::size_t offset_{0};
  std::uint64_t scrolled_{0}; // rows that ever scrolled off the top: the absolute row of the screen's first row
  text_pos anchor_{};
  text_pos caret_{};
  bool selecting_{false};
  bool has_selection_{false};
};

} // namespace microview

RELOCO_TYPE_ID_NAME(microview::terminal_view, "microview::terminal_view");

#if MICROVIEW_SHARED_PROVIDE_DEFINITIONS
#include "terminal.ipp"
#endif
