// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#pragma once

/** @file testing.hpp
 * @brief Test helpers: screens as text to compare with stored snapshots, and input scripts to replay and record.
 *
 * @code
 * microview::memory_backend screen({40, 10});
 * microview::application app(screen);
 * // ... views ...
 * (void)app.start();
 * ASSERT_TRUE(microview::run_input_script(app, screen, R"(
 *   type hello
 *   key ctrl+a ctrl+c
 *   click 3 4
 * )"));
 * EXPECT_EQ(microview::first_screen_difference(screen.frame(), expected_text), -1);
 * @endcode
 *
 * ## Snapshots
 *
 * `write_screen` writes a frame as UTF-8 text, a line per row, with each row's trailing spaces left out.
 * `first_screen_difference` compares a frame with such text and returns the first row that differs, or -1. Only
 * characters are compared, not colors. Keep the expected text in a file next to the test, and write it again with
 * `write_screen` when the screen is meant to change.
 *
 * ## Input scripts
 *
 * One command per line; blank lines and lines starting with `#` are skipped:
 *
 * | Command | Events |
 * |---|---|
 * | `type <text>` | a character per code point of the rest of the line |
 * | `key <key>...` | each key: `enter`, `esc`, `tab`, `backtab`, `backspace`, `insert`, `delete`, `home`, `end`,
 * `pgup`, `pgdn`, `up`, `down`, `left`, `right`, `space`, `f1`..`f12`, or one character; prefixed by any of `ctrl+`,
 * `alt+`, `shift+` | | `click X Y`, `rclick X Y`, `mclick X Y` | a press and a release of the left, right or middle
 * button | | `press X Y`, `release X Y`, `move X Y` | the left button's press, release, or a move | | `drag X1 Y1 X2
 * Y2` | a press at the first point, a move to the second and a release there | | `wheel up X Y`, `wheel down X Y` | a
 * wheel step | | `resize W H` | a new screen size | | `wait MS` | the memory backend's clock moves on by MS
 * milliseconds (timers fire) | | `command N` | command N |
 *
 * `run_input_script` sends each line's events and pumps the application after each line. `record_event` writes an
 * event as a script line, and `recording_backend` wraps a backend and records everything it reads, so a session
 * driven by hand can become a test.
 */

#include "application.hpp"
#include "backend.hpp"
#include "backends/memory_backend.hpp"
#include "config.hpp"
#include "event.hpp"
#include "screen.hpp"

#include <reloco/allocator.hpp>
#include <reloco/cell.hpp>
#include <reloco/fmt.hpp>
#include <reloco/function_ref.hpp>
#include <reloco/lifetime.hpp>
#include <reloco/optional.hpp>
#include <reloco/value_ptr.hpp>
#include <reloco/vector.hpp>

#include <cstddef>
#include <cstdint>

namespace microview {

/** @brief Writes @p frame to @p out as UTF-8, a line per row (each ending in `\n`) without its trailing spaces. */
MICROVIEW_API void write_screen(const screen_buffer &frame, const reloco::sink &out) noexcept;

/**
 * @brief The first row where @p frame's characters differ from @p expected (text as `write_screen` writes it;
 * trailing spaces and a missing final newline do not matter), or -1 when they match. Rows past the end of
 * @p expected must be blank; lines past the frame's last row must be blank too, else the row index is the frame's
 * height.
 */
[[nodiscard]] MICROVIEW_API int first_screen_difference(const screen_buffer &frame, string_view expected) noexcept;

/**
 * @brief Parses one script line into events, calling `f(const event &)` for each. A blank line or a comment gives
 * none. Fails with `invalid_argument` on a line it does not understand, before calling @p f. `wait` and `resize`
 * have no events: they are for `run_input_script`, and give `unsupported_operation` here.
 */
[[nodiscard]] MICROVIEW_API result<void> parse_script_line(string_view line,
                                                           reloco::function_ref<void(const event &)> f) noexcept;

/**
 * @brief Runs @p script against @p app, whose backend is @p screen: each line's events, then a pump. Stops at the
 * first line it cannot run (its number, from 1, goes to @p failed_line) with `invalid_argument`, or with the error
 * of a failing pump.
 */
[[nodiscard]] MICROVIEW_API result<void> run_input_script(const application &app, const memory_backend &screen,
                                                          string_view script, std::size_t &failed_line) noexcept;
[[nodiscard]] inline result<void> run_input_script(const application &app, const memory_backend &screen,
                                                   string_view script) noexcept {
  std::size_t line = 0;
  return run_input_script(app, screen, script, line);
}

/**
 * @brief Writes @p e as a script line (with its `\n`) to @p out; false, and nothing written, for events a script
 * cannot express (focus changes, mouse moves with a button held other than the left one).
 */
MICROVIEW_API bool record_event(const event &e, const reloco::sink &out) noexcept;

/**
 * @brief A backend that passes everything to another one and records the events it reads as a script.
 * Consecutive characters are joined into one `type` line.
 */
class RELOCO_OWNER MICROVIEW_API recording_backend final : public backend {
public:
  explicit recording_backend(const backend &inner RELOCO_LIFETIMEBOUND,
                             reloco::allocator_ref alloc RELOCO_LIFETIMEBOUND = reloco::default_allocator()) noexcept
      : inner_(inner), script_(std::in_place, alloc) {}

  /** @brief The script so far. */
  [[nodiscard]] reloco::cell_ref<string_view> script() const & noexcept RELOCO_LIFETIMEBOUND {
    return script_.borrow().map([](const reloco::vector<char> &s) noexcept {
      return s.empty() ? string_view() : string_view(s.data(), s.size());
    });
  }
  reloco::cell_ref<string_view> script() const && = delete;
  /** @brief False once the script could not grow (it is cut short there). */
  [[nodiscard]] bool complete() const noexcept { return complete_.get(); }
  void clear() const noexcept {
    script_.borrow_mut()->clear();
    typing_.set(false);
    complete_.set(true);
  }

  [[nodiscard]] result<void> open() const noexcept override { return inner_.open(); }
  void close() const noexcept override { inner_.close(); }
  [[nodiscard]] extent size() const noexcept override { return inner_.size(); }
  [[nodiscard]] capabilities caps() const noexcept override { return inner_.caps(); }
  [[nodiscard]] result<void> present(const screen_buffer &frame,
                                     reloco::optional<const link_table &> links) const noexcept override {
    return inner_.present(frame, links);
  }
  void show_cursor(point p) const noexcept override { inner_.show_cursor(p); }
  void hide_cursor() const noexcept override { inner_.hide_cursor(); }
  [[nodiscard]] result<bool> poll_event(event &out, int timeout_ms) const noexcept override;
  [[nodiscard]] int input_descriptor() const noexcept override { return inner_.input_descriptor(); }
  [[nodiscard]] bool notify_input(input_notify notify) const noexcept override;
  [[nodiscard]] int pending_input_timeout_ms() const noexcept override { return inner_.pending_input_timeout_ms(); }
  void expire_pending_input() const noexcept override { inner_.expire_pending_input(); }
  void refresh_size() const noexcept override { inner_.refresh_size(); }
  void set_clipboard(string_view text) const noexcept override { inner_.set_clipboard(text); }
  [[nodiscard]] bool read_clipboard(const reloco::sink &out) const noexcept override {
    return inner_.read_clipboard(out);
  }
  [[nodiscard]] std::uint64_t now_ms() const noexcept override { return inner_.now_ms(); }

private:
  void record(const event &e) const noexcept;
  void append(string_view text) const noexcept;

  const backend &inner_;
  reloco::ref_cell<reloco::vector<char>> script_;
  reloco::cell<bool> typing_{false}; // the last line is a `type` line still open
  reloco::cell<bool> complete_{true};
};

} // namespace microview

#if MICROVIEW_SHARED_PROVIDE_DEFINITIONS
#include "testing.ipp"
#endif
