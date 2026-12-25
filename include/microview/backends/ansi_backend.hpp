// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#pragma once

/** @file ansi_backend.hpp
 * @brief microview's own terminal backend: VT100/xterm escape sequences over any byte stream, with no OS or library
 * underneath.
 *
 * `ansi_backend` needs only a way to write bytes (a `reloco::sink`) and a way to read them with a timeout (a
 * `byte_source`), so the same code drives a POSIX tty (`posix_terminal_backend`), a serial port on a
 * microcontroller, a telnet/ssh channel or a pty. Output goes through `ansi_writer`, which buffers in a fixed array
 * and degrades colors to the terminal's depth; input through `ansi_input_decoder`, a byte-at-a-time state machine
 * for keys, function keys, modifiers and SGR (1006) mouse reports. Nothing allocates except the previous frame kept
 * for diffing, through the allocator you pass.
 *
 * A serial line has no way to tell its size, so `ansi_options::query_size` asks the terminal: the cursor goes to the
 * far corner, and the position the terminal reports back (a cursor-position report) is the size. The answer comes
 * with the input like any key, so nothing waits for it: the first frame uses the size you gave, and a resize event
 * follows. Call `request_size()` again whenever the terminal may have changed (on Ctrl+L, or now and then).
 *
 * Not every program wants the whole screen: with `ansi_options::inline_rows` it takes that many rows from the cursor
 * down, as `fzf --height` does, and what was printed above stays (scrollback too). Where those rows are is asked
 * the same way, with a cursor-position report; until the answer comes they are taken to be the bottom rows, and the
 * program is drawn again where the terminal said. On `close` the last frame stays and the cursor goes below it, or
 * with `inline_erase` the rows are erased.
 *
 * @code
 * // A UART on a board: write and read hooks are all it takes.
 * microview::ansi_options o;
 * o.query_size = true;
 * microview::ansi_backend term(uart_sink, {&uart, &uart_read}, {80, 24}, o);
 * @endcode
 */

#include "../backend.hpp"
#include "../config.hpp"
#include "../links.hpp"

#include <reloco/array.hpp>
#include <reloco/cell.hpp>
#include <reloco/default_allocator.hpp>
#include <reloco/fmt.hpp>
#include <reloco/lifetime.hpp>
#include <reloco/span.hpp>
#include <reloco/vector.hpp>

#include <cstddef>
#include <cstdint>
#include <utility>

namespace microview {

using input_queue = event_queue<64>;

/**
 * @brief Reads up to `buf.size()` bytes, waiting at most `timeout_ms` (-1: forever). Returns 0 on timeout; one made
 * empty always does.
 */
class RELOCO_POINTER byte_source {
public:
  constexpr byte_source() noexcept = default;

  /**
   * @brief A source that reads from @p target through @p Read, as `reloco::sink::to` writes: safe code builds it,
   * and the source borrows @p target.
   *
   * @tparam Read A member function of `T`, `result<std::size_t> (T::*)(reloco::span<char>, int) noexcept`, or a
   * function `result<std::size_t> (*)(T &, reloco::span<char>, int) noexcept`.
   */
  template <auto Read, typename T> [[nodiscard]] static byte_source from(T &target RELOCO_LIFETIMEBOUND) noexcept {
    static_assert(std::is_nothrow_invocable_r_v<result<std::size_t>, decltype(Read), T &, reloco::span<char>, int>,
                  "byte_source::from: Read must be callable noexcept with (T &, reloco::span<char>, int)");
    RELOCO_UNSAFE("ctx is target's address, which the source borrows (RELOCO_LIFETIMEBOUND), and read_fn is the "
                  "trampoline that casts it back to T, the type it was taken as") {
      // A const target (`&self` with interior mutability) is read as the T it was taken as, const still.
      return byte_source(const_cast<void *>(static_cast<const void *>(std::addressof(target))), &read_from<Read, T>);
    }
  }

  [[nodiscard]] result<std::size_t> read(reloco::span<char> buf, int timeout_ms) const noexcept {
    return read_fn_ != nullptr ? read_fn_(ctx_, buf, timeout_ms) : result<std::size_t>(std::size_t{0});
  }

private:
  using read_fn_t = result<std::size_t> (*)(void *ctx, reloco::span<char> buf, int timeout_ms) noexcept;

  constexpr byte_source(void *ctx RELOCO_LIFETIMEBOUND, read_fn_t read_fn) noexcept : ctx_(ctx), read_fn_(read_fn) {}

  template <auto Read, typename T>
  static result<std::size_t> read_from(void *ctx, reloco::span<char> buf, int timeout_ms) noexcept {
    RELOCO_UNSAFE("only byte_source::from stores this trampoline, beside the address of a T") {
      T &target = *static_cast<T *>(ctx);
      if constexpr (std::is_member_function_pointer_v<decltype(Read)>) {
        return (target.*Read)(buf, timeout_ms);
      } else {
        return Read(target, buf, timeout_ms);
      }
    }
  }

  void *ctx_{nullptr};
  read_fn_t read_fn_{nullptr};
};

/** @brief Buffered escape-sequence output. Call `flush()` to hand the bytes to the sink. */
class RELOCO_POINTER MICROVIEW_API ansi_writer {
public:
  explicit ansi_writer(reloco::sink out RELOCO_LIFETIMEBOUND) noexcept : out_(out) {}

  void raw(string_view bytes) noexcept;
  /** @brief Writes @p cp as UTF-8; without @p unicode, non-ASCII becomes an ASCII look-alike or '?'. */
  void character(char32_t cp, bool unicode) noexcept;
  void move_to(point p) noexcept;
  /** @brief Switches to @p st, as far as @p depth allows; does nothing if it is already current. */
  void set_style(const style &st, color_depth depth) noexcept;
  /** @brief Forgets the current style, so the next `set_style` writes it in full. */
  void reset_style() noexcept { have_style_ = false; }
  void flush() noexcept;

  /** @brief A sink appending to this writer's buffer, for `microfmt::format_to`. */
  [[nodiscard]] reloco::sink as_sink() & noexcept RELOCO_LIFETIMEBOUND;

private:
  void color_params(color c, bool background) noexcept;
  // the sink callback signature: ctx is this writer, from as_sink().

  reloco::sink out_;
  reloco::array<char, 1024> buf_{};
  std::size_t len_{0};
  style current_{};
  bool have_style_{false};
};

/**
 * @brief Turns terminal input bytes into events, one byte at a time.
 *
 * Besides keys and the mouse it understands bracketed paste (`ESC [ 200 ~` ... `ESC [ 201 ~`: the text is kept,
 * not typed), focus reports (`ESC [ I`, `ESC [ O`), the Kitty keyboard protocol's `CSI code ; modifiers u` keys,
 * and OSC 52 clipboard replies. Pasted and clipboard text waits in the decoder until `take_paste` or
 * `take_clipboard`, which the backend asks after every byte.
 */
/** @brief What a terminal said of itself in reply to `ansi_options::probe_graphics`'s questions. */
struct terminal_reply {
  bool kitty_graphics{false}; ///< It answered the kitty graphics query OK.
  bool sixel{false};          ///< Its primary device attributes list sixel graphics (4).
  extent cell_pixels{};       ///< A cell's size in pixels (`CSI 16 t`); zero if it did not say.
};

class RELOCO_OWNER MICROVIEW_API ansi_input_decoder {
public:
  explicit ansi_input_decoder(reloco::allocator_ref alloc RELOCO_LIFETIMEBOUND = reloco::default_allocator()) noexcept
      : text_(alloc) {}

  void feed(char byte, input_queue &out) noexcept;
  /**
   * @brief Whether an escape sequence has started but not finished (a lone ESC so far, for instance), so a quiet
   * period should end it. A paste or an OSC string in progress is not pending: it waits for its terminator.
   */
  [[nodiscard]] bool pending() const noexcept {
    return state_ == state::escape || state_ == state::csi || state_ == state::ss3 || state_ == state::utf8;
  }
  /** @brief A bracketed paste ended: true once, and then `text()` is what was pasted. */
  [[nodiscard]] bool take_paste() noexcept { return take(have_paste_); }
  /** @brief An OSC 52 reply came: true once, and then `text()` is the terminal's clipboard, decoded. */
  [[nodiscard]] bool take_clipboard() noexcept { return take(have_clipboard_); }
  /** @brief The terminal reported that it gained the focus: true once. */
  [[nodiscard]] bool take_focus_gained() noexcept { return take(focus_gained_); }
  /** @brief The text of the last paste or clipboard reply; moved out by `move_text_to`. */
  [[nodiscard]] string_view text() const & noexcept RELOCO_LIFETIMEBOUND {
    return text_.empty() ? string_view() : string_view(text_.data(), text_.size());
  }
  string_view text() const && = delete;
  /** @brief Moves the text into @p into (to keep it without copying); the decoder starts empty again. */
  void move_text_to(reloco::vector<char> &into) noexcept {
    reloco::vector<char> fresh(text_.get_allocator());
    into = std::exchange(text_, std::move(fresh));
  }

  /** @brief The most text a paste or a clipboard reply keeps; the rest is dropped. */
  static constexpr std::size_t text_limit = std::size_t{1} << 20U;
  /** @brief Ends an unfinished sequence after a quiet period: a lone ESC becomes the Escape key. */
  void flush(input_queue &out) noexcept;

  /**
   * @brief Takes the next `CSI row;column R` as a cursor-position report rather than a key. Shift+F3 and friends
   * are sent the same way, but always with row 1, so a report of row 1 stays a key. Each call expects one more.
   */
  void expect_cursor_report() noexcept {
    if (expected_reports_ < 255) {
      ++expected_reports_;
    }
  }
  /**
   * @brief Whether `ESC _` starts an APC string (a kitty graphics reply) rather than being Alt+_: only while one is
   * awaited, so the key works otherwise.
   */
  void expect_apc(bool on) noexcept { apc_expected_ = on; }
  /**
   * @brief The terminal's primary device attributes came (the last answer to `probe_graphics`'s questions): true
   * once, with what it said in all its answers to them in @p out.
   */
  [[nodiscard]] bool take_device_attributes(terminal_reply &out) noexcept {
    if (!have_attributes_) {
      return false;
    }
    out = reply_;
    reply_ = {};
    have_attributes_ = false;
    return true;
  }
  /** @brief The cursor position (1-based column and row) of a report that came in, once. */
  [[nodiscard]] bool take_cursor_report(point &column_row) noexcept {
    if (!have_report_) {
      return false;
    }
    column_row = report_;
    have_report_ = false;
    return true;
  }

private:
  enum class state : std::uint8_t { ground, escape, csi, ss3, utf8, osc, osc_escape, apc, apc_escape, paste };

  [[nodiscard]] static bool take(bool &flag) noexcept {
    const bool was = flag;
    flag = false;
    return was;
  }
  void keep(char c) noexcept {
    if (text_.size() < text_limit) {
      (void)text_.try_push_back(c);
    }
  }
  void ground(unsigned char b, modifiers mods, input_queue &out) noexcept;
  void finish_csi(char final_byte, input_queue &out) noexcept;
  void finish_ss3(char final_byte, input_queue &out) noexcept;
  void finish_kitty_key(int code, modifiers mods, input_queue &out) noexcept;
  void paste_byte(char c) noexcept;
  void finish_osc() noexcept;
  void finish_apc() noexcept;

  reloco::array<char, 64> seq_{}; // a device attributes reply can be 40 bytes long
  std::size_t len_{0};
  char32_t cp_{0};
  int utf8_left_{0};
  modifiers utf8_mods_{modifiers::none};
  state state_{state::ground};
  point report_{};
  std::uint8_t expected_reports_{0};
  bool have_report_{false};
  terminal_reply reply_{};
  bool have_attributes_{false};
  bool apc_expected_{false};
  reloco::vector<char> text_;   // a paste or an OSC string as it arrives
  std::uint8_t paste_match_{0}; // how much of the paste's end marker has arrived
  bool have_paste_{false};
  bool have_clipboard_{false};
  bool focus_gained_{false};
};

struct ansi_options {
  color_depth colors{color_depth::ansi16};
  bool unicode{true};
  bool mouse{true};
  /** @brief With `mouse`, also report the pointer moving with no button down (mode 1003), for hover and tooltips. */
  bool pointer_motion{true};
  bool alternate_screen{true};
  int escape_timeout_ms{25}; ///< How long a lone ESC waits for the rest of a sequence.
  bool query_size{false};    ///< Ask the terminal for its size on `open` (for serial lines); see above.
  /** @brief Copy to the terminal's clipboard with OSC 52 (xterm, kitty, tmux with `set-clipboard on`, ...). */
  bool osc52_clipboard{true};
  /**
   * @brief Also read the terminal's clipboard with OSC 52, on `open` and whenever the terminal gains the focus, so
   * paste can take what other programs copied. Off by default: many terminals refuse, or ask the user each time.
   */
  bool osc52_read{false};
  /** @brief Bracketed paste: text pasted into the terminal arrives as one paste, not as typed keys. */
  bool bracketed_paste{true};
  /** @brief Focus reports: `event_kind::focus` events when the terminal window gains or loses the focus. */
  bool focus_events{false};
  /** @brief Synchronized output (mode 2026): the terminal shows each frame whole, without tearing. */
  bool synchronized_output{true};
  /**
   * @brief Hyperlinks (OSC 8): text drawn with `canvas::linked`, links in markdown, open in a browser when clicked
   * (Ctrl+click in many terminals). Off by default, as terminals that do not know OSC 8 may print it (the Linux
   * console, a VT220); `posix_terminal_backend` turns it on for the ones known to take it.
   */
  bool hyperlinks{false};
  /**
   * @brief The Kitty keyboard protocol (its first level, "disambiguate"): Escape, and Ctrl or Alt with any key,
   * arrive unambiguously. For kitty, foot, WezTerm, ghostty, ...; `posix_terminal_backend` turns it on for those.
   */
  bool kitty_keyboard{false};
  /**
   * @brief How `image_view`s show: the kitty graphics protocol, sixels, or half blocks (none, the default).
   * `posix_terminal_backend` picks kitty for the terminals known to speak it; sixel is yours to turn on.
   */
  graphics_protocol graphics{graphics_protocol::none};
  /** @brief With sixels, the pixels of a cell, which the pictures are scaled to (the terminal's font). */
  extent cell_pixels{10, 20};
  /**
   * @brief Ask the terminal, on `open`, whether it shows kitty graphics or sixels, and its cell size in pixels: with
   * `graphics` none, the answer picks it (kitty first); either way a cell size said replaces `cell_pixels`. The
   * answers come with the input; pictures drawn before them use half blocks, and are drawn again after.
   */
  bool probe_graphics{false};
  /**
   * @brief Inline: the program takes this many rows from the cursor down instead of the whole screen (0, the
   * default), as `fzf --height` does, and what is above stays, scrollback too. The screen scrolls up to make room
   * when the cursor is near the bottom. There is no alternate screen and no clearing of the rest; the size the
   * program sees is the terminal's width by these rows. The rows' place is asked of the terminal (`CSI 6n`) on
   * `open` and after it is resized; until it answers, or if it never does, they are taken to be the bottom rows.
   */
  int inline_rows{0};
  /** @brief Inline: on `close`, erase the rows, leaving the cursor where they started, rather than keep the last frame.
   */
  bool inline_erase{false};
};

namespace detail::ansi {

using image_entry = microview::detail::image_entry;

// Cells of a picture in sight in a frame, a rectangle of them: where on screen, and from which of its cells.
struct image_area {
  std::uint32_t id{0};
  rect screen{};
  int column{0};
  int row{0};
  [[nodiscard]] friend constexpr bool operator==(const image_area &a, const image_area &b) noexcept {
    return a.id == b.id && a.screen == b.screen && a.column == b.column && a.row == b.row;
  }
};

} // namespace detail::ansi

namespace detail::ansi {

// What an ansi_backend changes as it draws and reads (Rust: its RefCell's contents); the backend lends it per call.
class MICROVIEW_API backend_state {
public:
  backend_state(reloco::sink out RELOCO_LIFETIMEBOUND, byte_source in RELOCO_LIFETIMEBOUND, extent size,
                const ansi_options &options = {},
                reloco::allocator_ref alloc RELOCO_LIFETIMEBOUND = reloco::default_allocator()) noexcept
      : writer_(out), decoder_(alloc), in_(in), options_(options), size_(size), terminal_(size), previous_(alloc),
        clipboard_cache_(alloc), shown_(alloc), found_(alloc) {
    if (options_.graphics == graphics_protocol::pixels) {
      options_.graphics = graphics_protocol::none; // a terminal draws no pixels of ours
    }
    size_ = area_of(size);
    origin_ = terminal_.height - size_.height;
  }

  [[nodiscard]] result<void> open() noexcept;
  void close() noexcept;
  [[nodiscard]] extent size() const noexcept { return size_; }
  [[nodiscard]] capabilities caps() const noexcept;
  [[nodiscard]] result<void> present(const screen_buffer &frame, reloco::optional<const link_table &> links) noexcept;
  void show_cursor(point p) noexcept;
  void hide_cursor() noexcept { cursor_visible_ = false; }
  [[nodiscard]] int pending_input_timeout_ms() const noexcept;
  void expire_pending_input() noexcept;
  void set_clipboard(string_view text) noexcept;
  [[nodiscard]] bool read_clipboard(const reloco::sink &out) noexcept;
  [[nodiscard]] result<bool> poll_event(event &out, int timeout_ms) noexcept;
  [[nodiscard]] std::uint32_t attach_image(const pixmap &image, extent cells) noexcept;
  void release_image(std::uint32_t id) noexcept;

  [[nodiscard]] bool take_redraw() noexcept {
    const bool r = moved_;
    moved_ = false;
    return r;
  }

  [[nodiscard]] extent cell_pixels() const noexcept;

  void set_size(extent s) noexcept;

  void request_size() noexcept;
  void request_clipboard() noexcept;
  void refresh_size() noexcept;

  [[nodiscard]] bool is_open() const noexcept { return open_; }
  void set_size_quietly(extent s) noexcept {
    terminal_ = s;
    size_ = area_of(s);
    origin_ = s.height - size_.height;
  }

private:
  ansi_writer writer_;
  ansi_input_decoder decoder_;
  input_queue queue_{};
  byte_source in_;
  ansi_options options_;
  extent size_;     // what the program draws: the terminal, or inline its rows
  extent terminal_; // the whole terminal
  screen_buffer previous_;
  int origin_{0};            // the screen row of the program's first row (inline)
  int stale_origin_{-1};     // inline: where the rows were, to erase, after the terminal said otherwise
  int parked_row_{0};        // inline: the program's row the terminal's cursor was left on
  int asked_row_{0};         // inline: the program's row the last origin question was asked from
  unsigned report_kinds_{0}; // the cursor reports asked for and not in, oldest lowest: 1 for an origin
  unsigned reports_{0};      // how many
  point cursor_{};
  bool cursor_visible_{false};
  bool open_{false};
  bool clear_screen_{false};             // the size changed: what was drawn may have wrapped
  bool moved_{false};                    // inline: the rows moved since take_redraw
  bool probing_{false};                  // probe_graphics asked; the answers are not all in
  reloco::vector<char> clipboard_cache_; // the last paste or OSC 52 reply
  bool have_clipboard_cache_{false};
  microview::detail::image_table<16> images_{};
  reloco::vector<image_area> shown_; // where the pictures were shown, as of the last frame
  reloco::vector<image_area> found_; // where they are in the frame being presented

  [[nodiscard]] bool is_inline() const noexcept { return options_.inline_rows > 0; }
  // The size the program sees for a terminal of @p terminal.
  [[nodiscard]] extent area_of(extent terminal) const noexcept {
    if (!is_inline()) {
      return terminal;
    }
    return {terminal.width, options_.inline_rows < terminal.height ? options_.inline_rows : terminal.height};
  }
  // The screen cell of the program's cell @p p.
  [[nodiscard]] point on_screen(point p) const noexcept { return {p.x, p.y + origin_}; }
  // Moves the terminal's cursor to the program's cell @p p.
  void move(point p) noexcept { writer_.move_to(on_screen(p)); }
  // Notes one more cursor report asked for: an origin (inline) or a size.
  void expect_report(bool origin) noexcept;
  // Inline: asks where the cursor, on program row @p row and moved to the first column, is.
  void request_origin(int row) noexcept;
  // Inline: the program's first row is screen row @p row (clamped); everything is drawn there next.
  void take_origin(int row) noexcept;
  // Erases the rows of the program, placed at @p origin.
  void erase_rows(int origin) noexcept;
  [[nodiscard]] result<bool> poll_terminal(event &out, int timeout_ms) noexcept;
  // Moves pasted or read clipboard text out of the decoder; a paste queues its command.
  void take_decoder_text() noexcept;
  void take_probe_answer(const terminal_reply &reply) noexcept;
  void find_images(const screen_buffer &frame) noexcept;
  void show_images() noexcept;
  void send_kitty(const image_entry &e) noexcept;
  // OSC 8: starts the link @p id to @p uri, or ends the one open (id 0).
  void write_link(std::uint16_t id, string_view uri) noexcept;
};

} // namespace detail::ansi

/**
 * @brief A VT100/xterm terminal over any byte stream (UART, socket, pty). Shared, as every `backend`: its state is in
 * a `ref_cell` lent to each call, so a call must not reach this backend again (its sink and byte source do not).
 */
class MICROVIEW_API ansi_backend : public backend {
public:
  ansi_backend(reloco::sink out RELOCO_LIFETIMEBOUND, byte_source in RELOCO_LIFETIMEBOUND, extent size,
               const ansi_options &options = {},
               reloco::allocator_ref alloc RELOCO_LIFETIMEBOUND = reloco::default_allocator()) noexcept
      : s_(std::in_place, out, in, size, options, alloc) {}

  [[nodiscard]] result<void> open() const noexcept override { return s_.borrow_mut()->open(); }
  void close() const noexcept override { s_.borrow_mut()->close(); }
  [[nodiscard]] extent size() const noexcept override { return s_.borrow()->size(); }
  [[nodiscard]] capabilities caps() const noexcept override { return s_.borrow()->caps(); }
  [[nodiscard]] result<void> present(const screen_buffer &frame,
                                     reloco::optional<const link_table &> links) const noexcept override {
    return s_.borrow_mut()->present(frame, links);
  }
  void show_cursor(point p) const noexcept override { s_.borrow_mut()->show_cursor(p); }
  void hide_cursor() const noexcept override { s_.borrow_mut()->hide_cursor(); }
  /** @brief The escape timeout while part of a key sequence waits for the rest. */
  [[nodiscard]] int pending_input_timeout_ms() const noexcept override {
    return s_.borrow()->pending_input_timeout_ms();
  }
  /** @brief Turns the waiting part of a sequence into keys now (a lone ESC becomes Escape). */
  void expire_pending_input() const noexcept override { s_.borrow_mut()->expire_pending_input(); }
  /** @brief Sends @p text to the terminal's clipboard with OSC 52, if enabled; terminals without it ignore it. */
  void set_clipboard(string_view text) const noexcept override { s_.borrow_mut()->set_clipboard(text); }
  /**
   * @brief The text of the last bracketed paste or OSC 52 reply, if the program has not copied anything since;
   * false otherwise (the application then pastes its own clipboard).
   */
  [[nodiscard]] bool read_clipboard(const reloco::sink &out) const noexcept override {
    return s_.borrow_mut()->read_clipboard(out);
  }
  [[nodiscard]] result<bool> poll_event(event &out, int timeout_ms) const noexcept override {
    return s_.borrow_mut()->poll_event(out, timeout_ms);
  }
  /** @brief With `ansi_options::graphics`, keeps @p image (sending it, with kitty) for `image_cell`s to show. */
  [[nodiscard]] std::uint32_t attach_image(const pixmap &image, extent cells) const noexcept override {
    return s_.borrow_mut()->attach_image(image, cells);
  }
  void release_image(std::uint32_t id) const noexcept override { s_.borrow_mut()->release_image(id); }

  /** @brief The inline rows moved (the terminal said where they are): everything is to be drawn there. */
  [[nodiscard]] bool take_redraw() const noexcept override { return s_.borrow_mut()->take_redraw(); }

  /** @brief A cell's size in pixels: `ansi_options::cell_pixels`, or what the terminal said (`probe_graphics`). */
  [[nodiscard]] extent cell_pixels() const noexcept { return s_.borrow()->cell_pixels(); }

  /**
   * @brief Tells the backend the terminal's size changed; queues a resize event and redraws everything next. Inline,
   * @p s is still the whole terminal's, and the rows' place is asked again.
   */
  void set_size(extent s) const noexcept { s_.borrow_mut()->set_size(s); }

  /** @brief Asks the terminal for its size; the answer arrives with the input and becomes `set_size`. */
  void request_size() const noexcept { s_.borrow_mut()->request_size(); }
  /** @brief Asks the terminal for its clipboard (OSC 52); the answer, if any, arrives with the input. */
  void request_clipboard() const noexcept { s_.borrow_mut()->request_clipboard(); }
  /** @brief With `query_size`, asks the terminal for its size again (`io_driver` calls this on SIGWINCH). */
  void refresh_size() const noexcept override { s_.borrow_mut()->refresh_size(); }

protected:
  [[nodiscard]] bool is_open() const noexcept { return s_.borrow()->is_open(); }
  /** @brief Sets the size without queuing a resize event (before `open`). */
  void set_size_quietly(extent s) const noexcept { s_.borrow_mut()->set_size_quietly(s); }

private:
  reloco::ref_cell<detail::ansi::backend_state> s_;
};

} // namespace microview

#if MICROVIEW_SHARED_PROVIDE_DEFINITIONS
#include "ansi_backend.ipp"
#endif
