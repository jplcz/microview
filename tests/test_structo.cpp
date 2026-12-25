// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

// The structo backends, on fake devices: a text console, an input device and a UART.

#include <gtest/gtest.h>

#include <microview/application.hpp>
#include <microview/backends/structo_console.hpp>
#include <microview/backends/structo_uart.hpp>
#include <microview/io.hpp>
#include <microview/views/controls.hpp>
#include <microview/views/window.hpp>

#include <reloco/array.hpp>
#include <reloco/cell.hpp>
#include <reloco/optional.hpp>
#include <reloco/vec_deque.hpp>

#include <structo/hw/framebuffer_console.hpp>
#include <structo/io/bare_metal_platform.hpp>

#if MICROVIEW_TEST_STRUCTO_FONT
#include <fonts/terminus_8x16_font.hpp>
#include <microview/backends/framebuffer.hpp>
#include <microview/backends/structo_font.hpp>
#endif

#include <array>
#include <atomic>
#include <string>
#include <vector>

using namespace microview;
using structo::hw::console_cell;
using structo::hw::console_color;
using structo::hw::hid_key;
using structo::hw::input_event;

namespace {

constexpr std::size_t cols = 40;
constexpr std::size_t rows = 12;

// The fake devices keep their state in cells, and a backend reaches one through a `device_port`, a handle that refers
// to it shared (Rust: the device trait implemented for `&RefCell<Fake>`), so the test feeds and inspects a device
// while a backend holds its port.
template <typename Device> struct RELOCO_POINTER device_port {
  const Device &device;
};

struct fake_console {
  reloco::ref_cell<reloco::array<console_cell, cols * rows>> cells{};
  reloco::cell<std::size_t> cursor_x{0};
  reloco::cell<std::size_t> cursor_y{0};
  reloco::cell<bool> cursor_visible{true};

  [[nodiscard]] console_cell at(std::size_t i) const { return (*cells.borrow())[i]; }
};

struct fake_input {
  reloco::ref_cell<reloco::vec_deque<input_event>> events{};
  reloco::cell<std::uint32_t> classes{static_cast<std::uint32_t>(structo::hw::input_class::keyboard)};
  reloco::cell<bool> interrupts{false};
  reloco::ref_cell<reloco::optional<reloco::function_ref<void()>>> callback{};
  // What arrives with each interrupt the board raises (RunsOnTheBareMetalReactor).
  reloco::ref_cell<reloco::vec_deque<input_event>> script{};

  void push(const input_event &e) const { ASSERT_TRUE(events.borrow_mut()->try_push_back(e)); }
  [[nodiscard]] bool has_callback() const { return callback.borrow()->has_value(); }
  void arrive(const input_event &e) const { // as an interrupt handler would: queue it, then call back
    push(e);
    const reloco::optional<reloco::function_ref<void()>> cb = *callback.borrow(); // not borrowed while it runs
    if (cb) {
      (*cb)();
    }
  }
  // The next scripted event arrives; false when none is left.
  bool raise() const {
    const auto next = [this]() -> reloco::optional<input_event> {
      const auto s = script.borrow_mut();
      const auto front = s->try_at(0);
      if (!front) {
        return reloco::nullopt;
      }
      const input_event e = *front;
      (void)s->try_pop_front();
      return e;
    }();
    if (next) {
      arrive(*next);
    }
    return next.has_value();
  }
};

struct fake_uart {
  reloco::ref_cell<std::string> tx{};
  reloco::ref_cell<reloco::vec_deque<std::uint8_t>> rx{};

  [[nodiscard]] std::string sent() const { return *tx.borrow(); }
  void receive(std::uint8_t b) const { ASSERT_TRUE(rx.borrow_mut()->try_push_back(b)); }
};

} // namespace

template <> struct structo::hw::console_traits<device_port<fake_console>> {
  static void put_cell(device_port<fake_console> &b, std::size_t x, std::size_t y, char ch, console_color fg,
                       console_color bg) noexcept {
    const auto cells = b.device.cells.borrow_mut();
    if (const auto at = cells->try_at(y * cols + x)) {
      *at = {ch, fg, bg};
    }
  }
  static std::size_t columns(const device_port<fake_console> &) noexcept { return cols; }
  static std::size_t rows(const device_port<fake_console> &) noexcept { return ::rows; }
  static void move_cursor(device_port<fake_console> &b, std::size_t x, std::size_t y) noexcept {
    b.device.cursor_x.set(x);
    b.device.cursor_y.set(y);
  }
  static void set_cursor_visible(device_port<fake_console> &b, bool v) noexcept { b.device.cursor_visible.set(v); }
};

template <> struct structo::hw::input_traits<device_port<fake_input>> {
  static input_capabilities capabilities(const device_port<fake_input> &b) noexcept {
    input_capabilities c;
    c.classes = b.device.classes.get();
    c.supports_callback = b.device.interrupts.get();
    return c;
  }
  static reloco::result<void> set_callback(device_port<fake_input> &b,
                                           reloco::function_ref<void()> cb RELOCO_LIFETIME_CAPTURE_BY(b)) noexcept {
    if (!b.device.interrupts.get()) {
      return reloco::unexpected(reloco::error::unsupported_operation);
    }
    *b.device.callback.borrow_mut() = cb;
    return {};
  }
  static reloco::result<void> clear_callback(device_port<fake_input> &b) noexcept {
    b.device.callback.borrow_mut()->reset();
    return {};
  }
  static reloco::result<bool> event_ready(device_port<fake_input> &b) noexcept {
    return !b.device.events.borrow()->empty();
  }
  static reloco::result<input_event> try_read_event(device_port<fake_input> &b) noexcept {
    const auto events = b.device.events.borrow_mut();
    const auto front = events->try_at(0);
    if (!front) {
      return reloco::unexpected(reloco::error::try_again);
    }
    const input_event e = *front;
    (void)events->try_pop_front();
    return e;
  }
};

template <> struct structo::hw::uart_traits<device_port<fake_uart>> {
  static reloco::result<void> configure(device_port<fake_uart> &, const uart_config &) noexcept { return {}; }
  static reloco::result<bool> tx_ready(device_port<fake_uart> &) noexcept { return true; }
  static reloco::result<bool> rx_ready(device_port<fake_uart> &b) noexcept { return !b.device.rx.borrow()->empty(); }
  static reloco::result<void> try_put_byte(device_port<fake_uart> &b, std::uint8_t v) noexcept {
    b.device.tx.borrow_mut()->push_back(static_cast<char>(v));
    return {};
  }
  static reloco::result<std::uint8_t> try_get_byte(device_port<fake_uart> &b) noexcept {
    const auto rx = b.device.rx.borrow_mut();
    const auto front = rx->try_at(0);
    if (!front) {
      return reloco::unexpected(reloco::error::try_again);
    }
    const std::uint8_t v = *front;
    (void)rx->try_pop_front();
    return v;
  }
};

namespace {

std::uint16_t usage(hid_key k) { return static_cast<std::uint16_t>(k); }
std::uint16_t letter(char c) { return static_cast<std::uint16_t>(0x04 + (c - 'a')); }

void press(const fake_input &in, std::uint16_t code) {
  in.push(structo::hw::make_key_event(code, structo::hw::input_key_state::pressed));
  in.push(structo::hw::make_key_event(code, structo::hw::input_key_state::released));
}

std::string row(const fake_console &c, std::size_t y) {
  std::string s;
  for (std::size_t x = 0; x < cols; ++x) {
    s.push_back(c.at(y * cols + x).ch);
  }
  return s;
}

std::string str(string_view s) { return std::string(s.to_std()); }
std::string str(const reloco::cell_ref<string_view> &s) { return str(*s); }

} // namespace

TEST(StructoConsole, GlyphsAndColors) {
  EXPECT_EQ(detail::to_cp437(U'A'), 'A');
  EXPECT_EQ(detail::to_cp437(U'┌'), '\xda');
  EXPECT_EQ(detail::to_cp437(U'═'), '\xcd');
  EXPECT_EQ(detail::to_cp437(U'░'), '\xb0');
  EXPECT_EQ(detail::to_cp437(U'▲'), '\x1e');
  EXPECT_EQ(detail::to_cp437(U'►'), '\x10');
  EXPECT_EQ(detail::to_cp437(U'■'), '\xfe');
  EXPECT_EQ(detail::to_cp437(U'é'), '\x82');
  EXPECT_EQ(detail::to_cp437(U'╭'), '\xda'); // no rounded corners in CP437
  EXPECT_EQ(detail::to_cp437(U'€'), 'E');    // not in CP437: its ASCII look-alike
  EXPECT_EQ(detail::to_cp437(U'中'), '?');
  EXPECT_EQ(detail::console_color_of(1), console_color::red); // ANSI red is VGA 4
  EXPECT_EQ(detail::console_color_of(4), console_color::blue);
  EXPECT_EQ(detail::console_color_of(3), console_color::brown);
  EXPECT_EQ(detail::console_color_of(6), console_color::cyan);
  EXPECT_EQ(detail::console_color_of(11), console_color::yellow);
  EXPECT_EQ(detail::console_color_of(12), console_color::light_blue);
}

TEST(StructoConsole, DrawsWindowsAndTypes) {
  fake_console vga;
  fake_input kbd;
  device_port<fake_console> vga_port{vga};
  structo::hw::console_ref screen(vga_port);
  device_port<fake_input> kbd_port{kbd};
  structo::hw::input_device_ref keyboard(kbd_port);
  structo_console_backend console(screen, keyboard);
  application app(console);
  window w({0, 0, 30, 8}, "Form");
  std::array<char, 16> buf{};
  input_line line({2, 2, 20, 1}, reloco::span<char>(buf.data(), buf.size()));
  w.insert(line);
  app.desktop().insert(w);
  ASSERT_TRUE(app.start());
  EXPECT_EQ(vga.at(0).ch, '\xc9'); // ╔ of the active window's double frame

  press(kbd, letter('h'));
  kbd.push(structo::hw::make_key_event(usage(hid_key::left_shift), structo::hw::input_key_state::pressed));
  press(kbd, letter('i'));
  press(kbd, usage(hid_key::n1)); // with Shift: '!'
  kbd.push(structo::hw::make_key_event(usage(hid_key::left_shift), structo::hw::input_key_state::released));
  press(kbd, usage(hid_key::caps_lock));
  press(kbd, letter('a'));
  press(kbd, usage(hid_key::left)); // a key that is no character
  press(kbd, usage(hid_key::backspace));
  for (int i = 0; i < 20; ++i) {
    ASSERT_TRUE(app.pump());
  }
  EXPECT_EQ(str(line.text()), "hIA"); // "hI!A", then Left and Backspace took the '!'
  EXPECT_TRUE(vga.cursor_visible.get());
  EXPECT_EQ(vga.cursor_x.get(), 5U); // between "hI" and "A"
  EXPECT_EQ(row(vga, 2).substr(3, 3), "hIA");
}

TEST(StructoConsole, ModifiersAndQuit) {
  fake_console vga;
  fake_input kbd;
  device_port<fake_console> vga_port{vga};
  structo::hw::console_ref screen(vga_port);
  device_port<fake_input> kbd_port{kbd};
  structo::hw::input_device_ref keyboard(kbd_port);
  structo_console_backend console(screen, keyboard);
  application app(console);
  ASSERT_TRUE(app.start());
  kbd.push(structo::hw::make_key_event(usage(hid_key::left_alt), structo::hw::input_key_state::pressed));
  press(kbd, letter('x')); // Alt+X quits
  kbd.push(structo::hw::make_key_event(usage(hid_key::left_alt), structo::hw::input_key_state::released));
  ASSERT_TRUE(app.pump());
  EXPECT_FALSE(app.running());
  app.stop();
  EXPECT_EQ(vga.at(0).ch, ' '); // cleared on close
  EXPECT_TRUE(vga.cursor_visible.get());
}

TEST(StructoConsole, PointerInCells) {
  fake_console vga;
  fake_input kbd;
  fake_input mouse;
  mouse.classes.set(static_cast<std::uint32_t>(structo::hw::input_class::mouse));
  device_port<fake_console> vga_port{vga};
  structo::hw::console_ref screen(vga_port);
  device_port<fake_input> kbd_port{kbd};
  structo::hw::input_device_ref keyboard(kbd_port);
  structo_console_options o;
  device_port<fake_input> mouse_port{mouse};
  o.pointer = structo::hw::input_device_ref(mouse_port);
  structo_console_backend console(screen, keyboard, o);
  ASSERT_TRUE(console.open());
  EXPECT_TRUE(console.caps().mouse);
  using structo::hw::input_axis;
  mouse.push(structo::hw::make_rel_event(input_axis::x, 7));
  mouse.push(structo::hw::make_rel_event(input_axis::y, 3));
  mouse.push(structo::hw::make_sync_event());
  mouse.push(structo::hw::make_button_event(structo::hw::input_button::left, true));
  mouse.push(structo::hw::make_rel_event(input_axis::x, 1000)); // clamped to the screen
  mouse.push(structo::hw::make_sync_event());
  mouse.push(structo::hw::make_button_event(structo::hw::input_button::left, false));
  mouse.push(structo::hw::make_rel_event(input_axis::wheel, -1));
  event e;
  ASSERT_EQ(console.poll_event(e, 0), result<bool>(true));
  EXPECT_EQ(e.kind, event_kind::mouse);
  EXPECT_EQ(e.action, mouse_action::move);
  EXPECT_EQ(e.pos, (point{7, 3}));
  ASSERT_EQ(console.poll_event(e, 0), result<bool>(true));
  EXPECT_EQ(e.action, mouse_action::press);
  EXPECT_EQ(e.button, mouse_button::left);
  ASSERT_EQ(console.poll_event(e, 0), result<bool>(true));
  EXPECT_EQ(e.action, mouse_action::move);
  EXPECT_EQ(e.button, mouse_button::left); // a drag
  EXPECT_EQ(e.pos, (point{39, 3}));
  ASSERT_EQ(console.poll_event(e, 0), result<bool>(true));
  EXPECT_EQ(e.action, mouse_action::release);
  ASSERT_EQ(console.poll_event(e, 0), result<bool>(true));
  EXPECT_EQ(e.button, mouse_button::wheel_down);
  EXPECT_EQ(console.poll_event(e, 0), result<bool>(false));
  console.close();
}

TEST(StructoConsole, AsciiGlyphsAndWaitingWithoutAClock) {
  fake_console vga;
  fake_input kbd;
  device_port<fake_console> vga_port{vga};
  structo::hw::console_ref screen(vga_port);
  device_port<fake_input> kbd_port{kbd};
  structo::hw::input_device_ref keyboard(kbd_port);
  structo_console_options o;
  o.glyphs = console_glyphs::ascii;
  o.polls_per_ms = 3;
  reloco::cell<int> idles{0};
  structo_console_backend console(screen, keyboard, o);
  console.on_idle([&idles]() noexcept { idles.set(idles.get() + 1); });
  application app(console);
  window w({0, 0, 30, 8}, "Form");
  app.desktop().insert(w);
  ASSERT_TRUE(app.start());
  EXPECT_FALSE(console.caps().unicode);
  const auto shown = vga.cells.borrow();
  for (const console_cell &c : *shown) {
    EXPECT_LT(static_cast<unsigned char>(c.ch), 0x80U);
  }
  event e;
  EXPECT_EQ(console.poll_event(e, 2), result<bool>(false)); // 2 ms of 3 polls each
  EXPECT_EQ(idles.get(), 5);
}

TEST(StructoUart, TalksAnsiOverTheUart) {
  fake_uart port;
  device_port<fake_uart> uart_port{port};
  structo::hw::uart_ref uart(uart_port);
  structo_uart_backend serial(uart);
  application app(serial);
  window w({0, 0, 30, 8}, "Form");
  std::array<char, 16> buf{};
  input_line line({2, 2, 20, 1}, reloco::span<char>(buf.data(), buf.size()));
  w.insert(line);
  app.desktop().insert(w);
  ASSERT_TRUE(app.start());
  EXPECT_NE(port.sent().find("\x1b[6n"), std::string::npos); // asked the terminal for its size
  EXPECT_NE(port.sent().find("Form"), std::string::npos);
  for (const char ch : std::string("\x1b[30;100Rok")) { // the size report, then typing
    port.receive(static_cast<std::uint8_t>(ch));
  }
  for (int i = 0; i < 4; ++i) {
    ASSERT_TRUE(app.pump());
  }
  EXPECT_EQ(serial.size(), (extent{100, 30}));
  EXPECT_EQ(str(line.text()), "ok");
  port.receive(0x1b); // a lone ESC: Escape once the timeout passes (counted in polls, no clock here)
  event e;
  ASSERT_EQ(serial.poll_event(e, 1), result<bool>(true));
  EXPECT_TRUE(e.is_key(key::escape));
  app.stop();
}

TEST(StructoConsole, DrawsThePointerAsACell) {
  fake_console vga;
  fake_input kbd;
  fake_input mouse;
  mouse.classes.set(static_cast<std::uint32_t>(structo::hw::input_class::mouse));
  device_port<fake_console> vga_port{vga};
  structo::hw::console_ref screen(vga_port);
  device_port<fake_input> kbd_port{kbd};
  structo::hw::input_device_ref keyboard(kbd_port);
  structo_console_options o;
  device_port<fake_input> mouse_port{mouse};
  o.pointer = structo::hw::input_device_ref(mouse_port);
  structo_console_backend console(screen, keyboard, o);
  application app(console);
  ASSERT_TRUE(app.start());
  const console_cell plain = vga.at(3 * cols + 5);
  using structo::hw::input_axis;
  mouse.push(structo::hw::make_rel_event(input_axis::x, 5));
  mouse.push(structo::hw::make_rel_event(input_axis::y, 3));
  mouse.push(structo::hw::make_sync_event());
  ASSERT_TRUE(app.pump());
  const console_cell under = vga.at(3 * cols + 5);
  EXPECT_EQ(under.ch, plain.ch);
  EXPECT_EQ(under.fg, plain.bg); // swapped
  EXPECT_EQ(under.bg, plain.fg);

  mouse.push(structo::hw::make_rel_event(input_axis::x, 1));
  mouse.push(structo::hw::make_sync_event());
  ASSERT_TRUE(app.pump());
  EXPECT_EQ(vga.at(3 * cols + 5).fg, plain.fg); // restored
  EXPECT_EQ(vga.at(3 * cols + 6).bg, plain.fg);

  app.desktop().invalidate(); // a redraw keeps it
  ASSERT_TRUE(app.pump());
  EXPECT_EQ(vga.at(3 * cols + 6).bg, plain.fg);
}

TEST(StructoConsole, InterruptsWakeTheLoop) {
  fake_console vga;
  fake_input kbd;
  device_port<fake_console> vga_port{vga};
  structo::hw::console_ref screen(vga_port);
  device_port<fake_input> kbd_port{kbd};
  structo::hw::input_device_ref keyboard(kbd_port);
  reloco::cell<int> calls{0}; // before the backend, which keeps a callable that counts here
  structo_console_backend console(screen, keyboard);
  EXPECT_FALSE(console.notify_input([&calls]() noexcept { calls.set(calls.get() + 1); })); // a polled keyboard: no
  EXPECT_FALSE(kbd.has_callback());

  kbd.interrupts.set(true);
  ASSERT_TRUE(console.notify_input([&calls]() noexcept { calls.set(calls.get() + 1); }));
  ASSERT_TRUE(kbd.has_callback());
  kbd.arrive(structo::hw::make_key_event(letter('q'), structo::hw::input_key_state::pressed));
  EXPECT_EQ(calls.get(), 1);
  event e;
  ASSERT_EQ(console.poll_event(e, 0), result<bool>(true));
  EXPECT_TRUE(e.is_char(U'q'));

  EXPECT_FALSE(console.notify_input({})); // stops
  EXPECT_FALSE(kbd.has_callback());
}

TEST(StructoUart, ReceiveInterruptWakesTheLoop) {
  fake_uart port;
  device_port<fake_uart> uart_port{port};
  structo::hw::uart_ref uart(uart_port);
  structo_uart_backend polled(uart);
  EXPECT_FALSE(polled.notify_input([]() noexcept {})); // no interrupt promised: poll it

  structo_uart_options o;
  o.rx_interrupt = true;
  reloco::cell<int> calls{0}; // before the backend, which keeps a callable that counts here
  structo_uart_backend console(uart, o);
  ASSERT_TRUE(console.notify_input([&calls]() noexcept { calls.set(calls.get() + 1); }));
  console.rx_interrupt();
  EXPECT_EQ(calls.get(), 1);
  EXPECT_FALSE(console.notify_input({}));
  console.rx_interrupt();
  EXPECT_EQ(calls.get(), 1);
}

// ---- on structo's bare-metal reactor ----

namespace {

// A board with no OS: the keyboard's interrupt handler runs when the reactor lowers the mask after a WFI, and each
// sleep lets one scripted key event arrive. Its state is global, as a board's is: atomics, and the keyboard the
// test lends it for one run (Rust: a `static` `AtomicPtr` read in `unsafe`).
struct board {
  using irq_flags = bool;
  static inline std::atomic<bool> masked{false};
  static inline std::atomic<bool> irq_pending{false};
  static inline std::atomic<int> sleeps{0};
  static inline std::atomic<const fake_input *> keyboard{nullptr};

  static reloco::instant now() noexcept { return reloco::instant(); }
  static irq_flags save_irqs() noexcept { return masked.exchange(true); }
  static void restore_irqs(irq_flags was) noexcept {
    masked.store(was);
    if (!was && irq_pending.exchange(false)) {
      (void)lent_keyboard().raise(); // the keyboard's handler
    }
  }
  static void wait_for_interrupt() noexcept {
    sleeps.fetch_add(1);
    const bool left = !lent_keyboard().script.borrow()->empty();
    EXPECT_TRUE(left) << "the loop slept with nothing left to wake it";
    irq_pending.store(left); // a key comes in
  }

private:
  static const fake_input &lent_keyboard() noexcept {
    RELOCO_UNSAFE("the test lends its keyboard for the reactor's run alone: set before it, cleared after it") {
      return *keyboard.load();
    }
  }
};

} // namespace

TEST(StructoConsole, RunsOnTheBareMetalReactor) {
  using board_reactor = reloco::io::basic_reactor<structo::io::bare_metal_platform<board>>;
  fake_console vga;
  fake_input kbd;
  kbd.interrupts.set(true);
  RELOCO_UNSAFE("lent to the board for the reactor's run alone: cleared below, before kbd goes") {
    board::keyboard.store(&kbd);
  }
  board::sleeps.store(0);
  const auto key = [&kbd](std::uint16_t code, bool down) {
    ASSERT_TRUE(kbd.script.borrow_mut()->try_push_back(structo::hw::make_key_event(
        code, down ? structo::hw::input_key_state::pressed : structo::hw::input_key_state::released)));
  };
  for (const char c : std::string("hi")) {
    key(letter(c), true);
    key(letter(c), false);
  }
  key(usage(hid_key::left_alt), true);
  key(letter('x'), true); // Alt+X quits

  device_port<fake_console> vga_port{vga};
  structo::hw::console_ref screen(vga_port);
  device_port<fake_input> kbd_port{kbd};
  structo::hw::input_device_ref keyboard(kbd_port);
  structo_console_backend console(screen, keyboard);
  application app(console);
  window w({0, 0, 30, 8}, "Form");
  std::array<char, 16> buf{};
  input_line line({2, 2, 20, 1}, reloco::span<char>(buf.data(), buf.size()));
  w.insert(line);
  app.desktop().insert(w);

  board_reactor r;
  ASSERT_TRUE(r.open());
  reloco::cell<bool> quit{false}; // before the driver, which keeps a callable that sets it
  io_driver<board_reactor> ui(app, r);
  ui.on_quit([&quit]() noexcept { quit.set(true); });
  ASSERT_TRUE(ui.start()); // the keyboard raises interrupts: no polling timer
  ASSERT_TRUE(kbd.has_callback());
  ASSERT_TRUE(r.run()); // sleeps between keys; returns once Alt+X quit and nothing is armed
  EXPECT_TRUE(quit.get());
  EXPECT_FALSE(app.running());
  EXPECT_EQ(str(line.text()), "hi");
  EXPECT_EQ(board::sleeps.load(), 6); // one per key event
  EXPECT_TRUE(kbd.script.borrow()->empty());
  EXPECT_FALSE(kbd.has_callback()); // unhooked when the application quit
  EXPECT_FALSE(board::masked.load());
  board::keyboard.store(nullptr);
}

TEST(StructoConsole, RichGlyphsGoOutWholeToAFramebufferConsole) {
  // A 40x12 framebuffer console with rich storage; its placeholder font does not matter here.
  constexpr std::size_t w = cols * 8;
  constexpr std::size_t h = rows * 8;
  std::vector<std::byte> pixels(w * h * 4);
  auto fb = structo::hw::framebuffer<structo::hw::xrgb8888>::try_create(
      reloco::span<std::byte>(pixels.data(), pixels.size()), w, h, w * 4);
  ASSERT_TRUE(fb);
  std::array<console_cell, cols * rows> cells{};
  std::array<structo::hw::console_rich_cell, cols * rows> rich{};
  auto fbc = structo::hw::framebuffer_console<structo::hw::xrgb8888>::try_create(
      *fb, reloco::span<console_cell>(cells.data(), cells.size()),
      reloco::span<structo::hw::console_rich_cell>(rich.data(), rich.size()));
  ASSERT_TRUE(fbc);
  fake_input kbd;
  structo::hw::console_ref screen(*fbc);
  device_port<fake_input> kbd_port{kbd};
  structo::hw::input_device_ref keyboard(kbd_port);
  structo_console_options o;
  o.glyphs = console_glyphs::rich;
  structo_console_backend console(screen, keyboard, o);
  EXPECT_TRUE(console.caps().unicode);
  EXPECT_EQ(console.caps().colors, color_depth::true_color);
  application app(console);
  window win({0, 0, 30, 8}, "Form");
  app.desktop().insert(win);
  ASSERT_TRUE(app.start());
  auto corner = screen.get_rich(0, 0);
  ASSERT_TRUE(corner);
  EXPECT_EQ(corner->ch, U'╔'); // the focused window's double frame, whole
  EXPECT_EQ(cells.at(0).ch, '+'); // the 16-color form has its look-alike
  // A wide character covers two cells; colors and attributes go through as they are.
  label wide({2, 2, 10, 1}, "中x");
  win.insert(wide);
  ASSERT_TRUE(app.pump());
  const point at = wide.screen_origin();
  auto left = screen.get_rich(to_size(at.x), to_size(at.y));
  auto right = screen.get_rich(to_size(at.x + 1), to_size(at.y));
  ASSERT_TRUE(left && right);
  EXPECT_EQ(left->ch, U'中');
  EXPECT_EQ(left->width, 2);
  EXPECT_EQ(right->width, 0);
  EXPECT_EQ(left->bg, structo::hw::console_rich_color::indexed(default_theme.window_body.bg.index()));
}

#if MICROVIEW_TEST_STRUCTO_FONT
TEST(StructoFont, MakesABitmapFontWithUnicodeGlyphs) {
  using terminus = structo::examples::fonts::terminus_8x16;
  static constexpr structo_font_data<terminus> data{};
  const bitmap_font font = data.font();
  EXPECT_EQ(font.width, 8);
  EXPECT_EQ(font.height, 16);
  for (const char32_t cp : {U'A', U'é', U'ł', U'Ж', U'π', U'▲', U'▼', U'←', U'✓', U'█', U'┌'}) {
    const std::uint32_t g = font.glyph_of(cp);
    ASSERT_NE(g, bitmap_font::no_glyph) << static_cast<unsigned>(cp);
    const auto rows_of = terminus::glyph_bitmap_unicode(cp);
    ASSERT_TRUE(rows_of.has_value()) << static_cast<unsigned>(cp);
    for (int y = 0; y < 16; ++y) {
      for (int x = 0; x < 8; ++x) {
        const bool set = ((*rows_of)[static_cast<std::size_t>(y)] & (0x80U >> static_cast<unsigned>(x))) != 0;
        EXPECT_EQ(font.glyph_pixel(g, x, y), set);
      }
    }
  }
  EXPECT_FALSE(font.has(U'中')); // not in the console set
}
#endif
