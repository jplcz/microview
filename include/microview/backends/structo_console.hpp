// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#pragma once

/** @file structo_console.hpp
 * @brief `structo_console_backend`: microview on a structo text console (`structo::hw::console_ref`: VGA text
 * mode, a framebuffer console, ...) with input from structo input devices (`structo::hw::input_device_ref`: a
 * keyboard, and optionally a pointer). No escape sequences: cells go straight to the console, key events
 * straight to microview events.
 *
 * @code
 * structo::hw::console_ref screen(my_vga);           // the text console
 * structo::hw::input_device_ref keyboard(my_ps2);    // HID key events
 * structo::hw::clock_reader clock(my_clock);         // optional: time for view timers and double clicks
 * microview::structo_console_options o;
 * o.clock = clock;
 * microview::structo_console_backend console(screen, keyboard, o);
 * microview::application app(console);
 * (void)app.run(); // on the build's reactor; on a board, structo::io::bare_metal_platform (see below)
 * @endcode
 *
 * - **Glyphs.** Console cells hold one byte. With `console_glyphs::cp437` (the default, for the VGA font and
 *   others in code page 437) box drawing, shades, arrows and Latin-1 letters map to their CP437 bytes; with
 *   `console_glyphs::ascii` the backend reports no Unicode, so views draw ASCII look-alikes. Anything else is `?`.
 *   With `console_glyphs::rich` cells go out whole as rich cells (`console_ref::put_rich`): Unicode, RGB colors and
 *   attributes, for a console that shows them, such as structo's `framebuffer_console` with a Unicode font.
 * - **Colors.** The 16 console colors; others are reduced to the nearest (with `rich`, as they are). Bold brightens
 *   the foreground, reverse swaps the colors; the terminal's default colors are light gray on black.
 * - **Keys.** US layout (`hid_key_to_ascii`), with Shift, Ctrl, Alt and Caps Lock tracked from presses and
 *   releases; auto-repeats count as presses. Ctrl or Alt with a letter is that letter with the modifier, as the
 *   terminal backends report it.
 * - **Pointer.** `x`/`y` in character cells, absolute or relative (structo's convention), clamped to the screen;
 *   left, right and middle buttons and the vertical wheel. A move is reported at the `sync` that ends a group.
 * - **Interrupts.** Devices that raise one (`capabilities().supports_callback`) can wake a loop: `notify_input`
 *   registers with them, and `io_driver` uses it instead of polling on a timer.
 * - **Pointer cell.** A text console shows no mouse pointer, so the backend draws one: the cell under the pointer
 *   in swapped colors (`structo_console_options::show_pointer`), from the first pointer event on.
 * - **Waiting.** The reactor waits, not the backend: with `structo::io::bare_metal_platform` it sleeps in a
 *   wait-for-interrupt until a device's interrupt (through `notify_input`) or a timer. Devices that raise none are
 *   polled by the `io_driver`'s timer, which a periodic interrupt or the platform's wakeup timer brings round.
 *   `poll_event` with a timeout still spins on the devices (calling `on_idle` between polls, measuring with the
 *   clock or `polls_per_ms`), for a loop of your own.
 */

#include "../backend.hpp"
#include "../screen.hpp"
#include "../style.hpp"

#include <structo/hw/clock_ref.hpp>
#include <structo/hw/console_ref.hpp>
#include <structo/hw/cp437.hpp>
#include <structo/hw/input_device_ref.hpp>

#include <reloco/array.hpp>
#include <reloco/cell.hpp>
#include <reloco/int_ops.hpp>
#include <reloco/value_ptr.hpp>

#include <cstddef>
#include <cstdint>
#include <utility>

namespace microview {

/** @brief How `structo_console_backend` puts characters into one-byte cells. */
enum class console_glyphs : std::uint8_t {
  cp437, ///< Code page 437: box drawing, shades and arrows from the font.
  ascii, ///< 7-bit ASCII only: views draw look-alikes.
  rich,  ///< Rich cells (`console_ref::put_rich`): Unicode, RGB colors and attributes.
};

namespace detail {

/** @brief The CP437 byte showing @p ch, or the nearest CP437 has (structo's table). */
[[nodiscard]] constexpr char to_cp437(char32_t ch) noexcept { return structo::hw::console_cp437_from_unicode(ch); }

/** @brief The console color of a microview palette index 0-15 (ANSI order to VGA order: red and blue swap). */
[[nodiscard]] constexpr structo::hw::console_color console_color_of(std::uint8_t ansi) noexcept {
  return structo::hw::console_color_from_256(ansi & 0xFU);
}

/** @brief @p c as a structo rich color. */
[[nodiscard]] constexpr structo::hw::console_rich_color rich_color_of(color c) noexcept {
  switch (c.type()) {
  case color::kind::indexed:
    return structo::hw::console_rich_color::indexed(c.index());
  case color::kind::rgb:
    return structo::hw::console_rich_color{structo::hw::console_rich_color::kind::rgb, c.rgb_value() & 0xFFFFFFU};
  case color::kind::terminal_default:
    return structo::hw::console_rich_color::default_color();
  }
  return structo::hw::console_rich_color::default_color();
}

/** @brief @p c as a structo rich cell; @p swap reverses it once more (the pointer is over it). */
[[nodiscard]] constexpr structo::hw::console_rich_cell rich_cell_of(const cell &c, bool swap) noexcept {
  structo::hw::console_rich_cell r;
  r.ch = c.ch;
  r.width = c.width;
  r.fg = rich_color_of(c.st.fg);
  r.bg = rich_color_of(c.st.bg);
  // microview's attribute bits are structo's.
  r.attrs = static_cast<std::uint16_t>(c.st.attrs);
  if (swap) {
    r.attrs = static_cast<std::uint16_t>(r.attrs ^ structo::hw::console_attr::reverse);
  }
  return r;
}

static_assert(static_cast<std::uint16_t>(attr::bold) == structo::hw::console_attr::bold &&
                  static_cast<std::uint16_t>(attr::dim) == structo::hw::console_attr::dim &&
                  static_cast<std::uint16_t>(attr::underline) == structo::hw::console_attr::underline &&
                  static_cast<std::uint16_t>(attr::reverse) == structo::hw::console_attr::reverse &&
                  static_cast<std::uint16_t>(attr::strike) == structo::hw::console_attr::strike,
              "rich_cell_of copies the attribute bits");

} // namespace detail

struct RELOCO_POINTER structo_console_options {
  console_glyphs glyphs{console_glyphs::cp437};
  /** @brief A pointer device (mouse, tablet), if any; the keyboard device may report pointer events too. */
  structo::hw::input_device_ref pointer{};
  /** @brief Time for view timers, double clicks and poll timeouts; none: reloco's clock if it has one. */
  reloco::optional<structo::hw::clock_reader &> clock{};
  /** @brief Without a clock: how many empty polls make a millisecond of a timeout. */
  std::uint32_t polls_per_ms{1000};
  /** @brief Draw the pointer as a cell in swapped colors once a pointer event came. */
  bool show_pointer{true};
};

namespace detail::console {

// What a structo_console_backend changes as it draws and reads (Rust: its RefCell's contents), lent per call.
class RELOCO_OWNER MICROVIEW_API backend_state {
public:
  backend_state(structo::hw::console_ref screen RELOCO_LIFETIMEBOUND,
                structo::hw::input_device_ref keyboard RELOCO_LIFETIMEBOUND,
                const structo_console_options &options = {},
                reloco::allocator_ref alloc RELOCO_LIFETIMEBOUND = reloco::default_allocator()) noexcept
      : screen_(screen), keyboard_(keyboard), options_(options), previous_(alloc) {}
  ~backend_state();
  backend_state(const backend_state &) = delete;
  backend_state &operator=(const backend_state &) = delete;

  template <typename F> void on_idle(F &&f) noexcept { idle_ = std::forward<F>(f); }

  [[nodiscard]] result<void> open() noexcept;

  void close() noexcept;

  [[nodiscard]] extent size() const noexcept { return {to_int(screen_.columns()), to_int(screen_.rows())}; }

  [[nodiscard]] capabilities caps() const noexcept;

  [[nodiscard]] result<void> present(const screen_buffer &frame, reloco::optional<const link_table &> links) noexcept;

  void show_cursor(point p) noexcept;
  void hide_cursor() noexcept { cursor_visible_ = false; }

  [[nodiscard]] result<bool> poll_event(event &out, int timeout_ms) noexcept;

  [[nodiscard]] std::uint64_t now_ms() const noexcept;

  // Copies of the device handles: they borrow the devices, not the state.
  [[nodiscard]] structo::hw::input_device_ref keyboard() const noexcept { return keyboard_; }
  [[nodiscard]] structo::hw::input_device_ref pointer() const noexcept { return options_.pointer; }

private:
  struct input_state {
    modifiers mods{modifiers::none};
    bool shift{false};
    bool ctrl{false};
    bool alt{false};
    bool caps_lock{false};
  };

  // Writes one cell; @p pointer swaps its colors (the pointer is over it).
  void put_cell(point p, const cell &c, bool pointer) noexcept;

  // Moves the drawn pointer to `pointer_` at once, without waiting for a frame: the old cell gets its own look
  // back from the last frame shown.
  void show_pointer_now() noexcept;

  [[nodiscard]] static structo::hw::console_color fg_of(const style &st) noexcept;
  [[nodiscard]] static structo::hw::console_color bg_of(const style &st) noexcept {
    return st.bg.is_default() ? structo::hw::console_color::black
                              : microview::detail::console_color_of(downgrade(st.bg, color_depth::ansi16).index());
  }

  // One pass over both devices: true when an event came out.
  [[nodiscard]] result<bool> poll_devices(event &out) noexcept {
    // Values, not k copied: gcc 11 and 12 copy a result<bool> declared here through its converting constructor,
    // turning an error into false.
    // The device handles are copied out: polling changes the backend (Rust: no `&mut self` with `&self.keyboard`).
    const structo::hw::input_device_ref keyboard = keyboard_;
    if (const result<bool> k = poll_device(keyboard, out); !k) {
      return reloco::unexpected(k.error());
    } else if (*k) {
      return true;
    }
    const structo::hw::input_device_ref pointer = options_.pointer;
    return pointer ? poll_device(pointer, out) : result<bool>(false);
  }

  // Reads the device's pending events until one makes a microview event.
  [[nodiscard]] result<bool> poll_device(const structo::hw::input_device_ref &dev, event &out) noexcept;

  [[nodiscard]] bool translate(const structo::hw::input_event &in, event &out) noexcept;

  void update_mods() noexcept {
    keys_.mods = (keys_.shift ? modifiers::shift : modifiers::none) | (keys_.alt ? modifiers::alt : modifiers::none) |
                 (keys_.ctrl ? modifiers::ctrl : modifiers::none);
  }

  [[nodiscard]] bool translate_key(const structo::hw::input_event &in, event &out) noexcept;

  [[nodiscard]] bool key_down(std::uint16_t usage, event &out) noexcept;

  [[nodiscard]] bool translate_button(const structo::hw::input_event &in, event &out) noexcept;

  [[nodiscard]] bool translate_axis(const structo::hw::input_event &in, event &out) noexcept;

  structo::hw::console_ref screen_;
  structo::hw::input_device_ref keyboard_;
  structo_console_options options_;
  function<void()> idle_{};
  screen_buffer previous_;
  input_state keys_{};
  point cursor_{};
  point pointer_{};
  extent reported_size_{};
  mouse_button held_{mouse_button::none};
  bool cursor_visible_{false};
  bool pointer_moved_{false};
  bool open_{false};
  point drawn_pointer_{};
  bool pointer_shown_{false};
};

} // namespace detail::console

/**
 * @brief A text console and input devices from structo. Shared, as every `backend`: its state is in a `ref_cell`
 * lent to each call; the input interrupts only read the registered callable.
 */
class MICROVIEW_API structo_console_backend final : public backend {
public:
  structo_console_backend(structo::hw::console_ref screen RELOCO_LIFETIMEBOUND,
                          structo::hw::input_device_ref keyboard RELOCO_LIFETIMEBOUND,
                          const structo_console_options &options = {},
                          reloco::allocator_ref alloc RELOCO_LIFETIMEBOUND = reloco::default_allocator()) noexcept
      : s_(std::in_place, screen, keyboard, options, alloc) {}
  ~structo_console_backend() override;
  structo_console_backend(const structo_console_backend &) = delete;
  structo_console_backend &operator=(const structo_console_backend &) = delete;
  structo_console_backend(structo_console_backend &&) = delete;
  structo_console_backend &operator=(structo_console_backend &&) = delete;

  /** @brief Called between polls while `poll_event` waits (halt until an interrupt, say); nothing by default. */
  template <typename F> void on_idle(F &&f) const noexcept { s_.borrow_mut()->on_idle(std::forward<F>(f)); }

  /** @brief Fails with `invalid_argument` without a console of at least one cell. */
  [[nodiscard]] result<void> open() const noexcept override { return s_.borrow_mut()->open(); }

  /** @brief Clears the console to light gray on black and shows its cursor at the top left. */
  void close() const noexcept override { s_.borrow_mut()->close(); }

  [[nodiscard]] extent size() const noexcept override { return s_.borrow()->size(); }

  [[nodiscard]] capabilities caps() const noexcept override { return s_.borrow()->caps(); }

  [[nodiscard]] result<void> present(const screen_buffer &frame,
                                     reloco::optional<const link_table &> links) const noexcept override {
    return s_.borrow_mut()->present(frame, links);
  }

  void show_cursor(point p) const noexcept override { s_.borrow_mut()->show_cursor(p); }
  void hide_cursor() const noexcept override { s_.borrow_mut()->hide_cursor(); }

  [[nodiscard]] result<bool> poll_event(event &out, int timeout_ms) const noexcept override {
    return s_.borrow_mut()->poll_event(out, timeout_ms);
  }

  /**
   * @brief Registers with the keyboard and the pointer for their interrupts, if they have them (both must, for
   * a loop to sleep safely); an empty @p notify unregisters.
   */
  [[nodiscard]] bool notify_input(input_notify notify RELOCO_LIFETIME_CAPTURE_BY_THIS) const noexcept override;

  [[nodiscard]] std::uint64_t now_ms() const noexcept override { return s_.borrow()->now_ms(); }

private:
  // The devices' interrupt: calls what notify_input registered.
  void input_arrived() const noexcept {
    const auto notify = notify_.borrow_mut();
    if (*notify) {
      (*notify)();
    }
  }

  reloco::ref_cell<detail::console::backend_state> s_;
  reloco::ref_cell<input_notify> notify_{};
  reloco::cell<bool> registered_{false};
};

} // namespace microview

#if MICROVIEW_SHARED_PROVIDE_DEFINITIONS
#include "structo_console.ipp"
#endif
