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

#include <reloco/optional.hpp>

#include <structo/hw/framebuffer_console.hpp>
#include <structo/io/bare_metal_platform.hpp>

#if MICROVIEW_TEST_STRUCTO_FONT
#include <fonts/terminus_8x16_font.hpp>
#include <microview/backends/framebuffer.hpp>
#include <microview/backends/structo_font.hpp>
#endif

#include <array>
#include <deque>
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

struct fake_console {
  std::array<console_cell, cols * rows> cells{};
  std::size_t cursor_x{0};
  std::size_t cursor_y{0};
  bool cursor_visible{true};
};

struct fake_input {
  std::deque<input_event> events;
  std::uint32_t classes{static_cast<std::uint32_t>(structo::hw::input_class::keyboard)};
  bool interrupts{false};
  reloco::optional<reloco::function_ref<void()>> callback{};

  void arrive(const input_event &e) { // as an interrupt handler would: queue it, then call back
    events.push_back(e);
    if (callback) {
      (*callback)();
    }
  }
};

struct fake_uart {
  std::string tx;
  std::deque<std::uint8_t> rx;
};

} // namespace

template <> struct structo::hw::console_traits<fake_console> {
  static void put_cell(fake_console &b, std::size_t x, std::size_t y, char ch, console_color fg,
                       console_color bg) noexcept {
    b.cells[y * cols + x] = {ch, fg, bg};
  }
  static std::size_t columns(const fake_console &) noexcept { return cols; }
  static std::size_t rows(const fake_console &) noexcept { return ::rows; }
  static void move_cursor(fake_console &b, std::size_t x, std::size_t y) noexcept {
    b.cursor_x = x;
    b.cursor_y = y;
  }
  static void set_cursor_visible(fake_console &b, bool v) noexcept { b.cursor_visible = v; }
};

template <> struct structo::hw::input_traits<fake_input> {
  static input_capabilities capabilities(const fake_input &b) noexcept {
    input_capabilities c;
    c.classes = b.classes;
    c.supports_callback = b.interrupts;
    return c;
  }
  static reloco::result<void> set_callback(fake_input &b, reloco::function_ref<void()> cb) noexcept {
    if (!b.interrupts) {
      return reloco::unexpected(reloco::error::unsupported_operation);
    }
    b.callback = cb;
    return {};
  }
  static reloco::result<void> clear_callback(fake_input &b) noexcept {
    b.callback.reset();
    return {};
  }
  static reloco::result<bool> event_ready(fake_input &b) noexcept { return !b.events.empty(); }
  static reloco::result<input_event> try_read_event(fake_input &b) noexcept {
    if (b.events.empty()) {
      return reloco::unexpected(reloco::error::try_again);
    }
    const input_event e = b.events.front();
    b.events.pop_front();
    return e;
  }
};

template <> struct structo::hw::uart_traits<fake_uart> {
  static reloco::result<void> configure(fake_uart &, const uart_config &) noexcept { return {}; }
  static reloco::result<bool> tx_ready(fake_uart &) noexcept { return true; }
  static reloco::result<bool> rx_ready(fake_uart &b) noexcept { return !b.rx.empty(); }
  static reloco::result<void> try_put_byte(fake_uart &b, std::uint8_t v) noexcept {
    b.tx.push_back(static_cast<char>(v));
    return {};
  }
  static reloco::result<std::uint8_t> try_get_byte(fake_uart &b) noexcept {
    if (b.rx.empty()) {
      return reloco::unexpected(reloco::error::try_again);
    }
    const std::uint8_t v = b.rx.front();
    b.rx.pop_front();
    return v;
  }
};

namespace {

std::uint16_t usage(hid_key k) { return static_cast<std::uint16_t>(k); }
std::uint16_t letter(char c) { return static_cast<std::uint16_t>(0x04 + (c - 'a')); }

void press(fake_input &in, std::uint16_t code) {
  in.events.push_back(structo::hw::make_key_event(code, structo::hw::input_key_state::pressed));
  in.events.push_back(structo::hw::make_key_event(code, structo::hw::input_key_state::released));
}

std::string row(const fake_console &c, std::size_t y) {
  std::string s;
  for (std::size_t x = 0; x < cols; ++x) {
    s.push_back(c.cells[y * cols + x].ch);
  }
  return s;
}

std::string str(string_view s) { return std::string(s.data(), s.size()); }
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
  structo::hw::console_ref screen(vga);
  structo::hw::input_device_ref keyboard(kbd);
  structo_console_backend console(screen, keyboard);
  application app(console);
  window w({0, 0, 30, 8}, "Form");
  std::array<char, 16> buf{};
  input_line line({2, 2, 20, 1}, reloco::span<char>(buf.data(), buf.size()));
  w.insert(line);
  app.desktop().insert(w);
  ASSERT_TRUE(app.start());
  EXPECT_EQ(vga.cells[0].ch, '\xc9'); // ╔ of the active window's double frame

  press(kbd, letter('h'));
  kbd.events.push_back(structo::hw::make_key_event(usage(hid_key::left_shift), structo::hw::input_key_state::pressed));
  press(kbd, letter('i'));
  press(kbd, usage(hid_key::n1)); // with Shift: '!'
  kbd.events.push_back(structo::hw::make_key_event(usage(hid_key::left_shift), structo::hw::input_key_state::released));
  press(kbd, usage(hid_key::caps_lock));
  press(kbd, letter('a'));
  press(kbd, usage(hid_key::left)); // a key that is no character
  press(kbd, usage(hid_key::backspace));
  for (int i = 0; i < 20; ++i) {
    ASSERT_TRUE(app.pump());
  }
  EXPECT_EQ(str(line.text()), "hIA"); // "hI!A", then Left and Backspace took the '!'
  EXPECT_TRUE(vga.cursor_visible);
  EXPECT_EQ(vga.cursor_x, 5U); // between "hI" and "A"
  EXPECT_EQ(row(vga, 2).substr(3, 3), "hIA");
}

TEST(StructoConsole, ModifiersAndQuit) {
  fake_console vga;
  fake_input kbd;
  structo::hw::console_ref screen(vga);
  structo::hw::input_device_ref keyboard(kbd);
  structo_console_backend console(screen, keyboard);
  application app(console);
  ASSERT_TRUE(app.start());
  kbd.events.push_back(structo::hw::make_key_event(usage(hid_key::left_alt), structo::hw::input_key_state::pressed));
  press(kbd, letter('x')); // Alt+X quits
  kbd.events.push_back(structo::hw::make_key_event(usage(hid_key::left_alt), structo::hw::input_key_state::released));
  ASSERT_TRUE(app.pump());
  EXPECT_FALSE(app.running());
  app.stop();
  EXPECT_EQ(vga.cells[0].ch, ' '); // cleared on close
  EXPECT_TRUE(vga.cursor_visible);
}

TEST(StructoConsole, PointerInCells) {
  fake_console vga;
  fake_input kbd;
  fake_input mouse;
  mouse.classes = static_cast<std::uint32_t>(structo::hw::input_class::mouse);
  structo::hw::console_ref screen(vga);
  structo::hw::input_device_ref keyboard(kbd);
  structo_console_options o;
  o.pointer = structo::hw::input_device_ref(mouse);
  structo_console_backend console(screen, keyboard, o);
  ASSERT_TRUE(console.open());
  EXPECT_TRUE(console.caps().mouse);
  using structo::hw::input_axis;
  mouse.events.push_back(structo::hw::make_rel_event(input_axis::x, 7));
  mouse.events.push_back(structo::hw::make_rel_event(input_axis::y, 3));
  mouse.events.push_back(structo::hw::make_sync_event());
  mouse.events.push_back(structo::hw::make_button_event(structo::hw::input_button::left, true));
  mouse.events.push_back(structo::hw::make_rel_event(input_axis::x, 1000)); // clamped to the screen
  mouse.events.push_back(structo::hw::make_sync_event());
  mouse.events.push_back(structo::hw::make_button_event(structo::hw::input_button::left, false));
  mouse.events.push_back(structo::hw::make_rel_event(input_axis::wheel, -1));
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
  structo::hw::console_ref screen(vga);
  structo::hw::input_device_ref keyboard(kbd);
  structo_console_options o;
  o.glyphs = console_glyphs::ascii;
  o.polls_per_ms = 3;
  int idles = 0;
  structo_console_backend console(screen, keyboard, o);
  console.on_idle([&idles]() noexcept { ++idles; });
  application app(console);
  window w({0, 0, 30, 8}, "Form");
  app.desktop().insert(w);
  ASSERT_TRUE(app.start());
  EXPECT_FALSE(console.caps().unicode);
  for (const console_cell &c : vga.cells) {
    EXPECT_LT(static_cast<unsigned char>(c.ch), 0x80U);
  }
  event e;
  EXPECT_EQ(console.poll_event(e, 2), result<bool>(false)); // 2 ms of 3 polls each
  EXPECT_EQ(idles, 5);
}

TEST(StructoUart, TalksAnsiOverTheUart) {
  fake_uart port;
  structo::hw::uart_ref uart(port);
  structo_uart_backend serial(uart);
  application app(serial);
  window w({0, 0, 30, 8}, "Form");
  std::array<char, 16> buf{};
  input_line line({2, 2, 20, 1}, reloco::span<char>(buf.data(), buf.size()));
  w.insert(line);
  app.desktop().insert(w);
  ASSERT_TRUE(app.start());
  EXPECT_NE(port.tx.find("\x1b[6n"), std::string::npos); // asked the terminal for its size
  EXPECT_NE(port.tx.find("Form"), std::string::npos);
  for (const char ch : std::string("\x1b[30;100Rok")) { // the size report, then typing
    port.rx.push_back(static_cast<std::uint8_t>(ch));
  }
  for (int i = 0; i < 4; ++i) {
    ASSERT_TRUE(app.pump());
  }
  EXPECT_EQ(serial.size(), (extent{100, 30}));
  EXPECT_EQ(str(line.text()), "ok");
  port.rx.push_back(0x1b); // a lone ESC: Escape once the timeout passes (counted in polls, no clock here)
  event e;
  ASSERT_EQ(serial.poll_event(e, 1), result<bool>(true));
  EXPECT_TRUE(e.is_key(key::escape));
  app.stop();
}

TEST(StructoConsole, DrawsThePointerAsACell) {
  fake_console vga;
  fake_input kbd;
  fake_input mouse;
  mouse.classes = static_cast<std::uint32_t>(structo::hw::input_class::mouse);
  structo::hw::console_ref screen(vga);
  structo::hw::input_device_ref keyboard(kbd);
  structo_console_options o;
  o.pointer = structo::hw::input_device_ref(mouse);
  structo_console_backend console(screen, keyboard, o);
  application app(console);
  ASSERT_TRUE(app.start());
  const console_cell plain = vga.cells[3 * cols + 5];
  using structo::hw::input_axis;
  mouse.events.push_back(structo::hw::make_rel_event(input_axis::x, 5));
  mouse.events.push_back(structo::hw::make_rel_event(input_axis::y, 3));
  mouse.events.push_back(structo::hw::make_sync_event());
  ASSERT_TRUE(app.pump());
  const console_cell under = vga.cells[3 * cols + 5];
  EXPECT_EQ(under.ch, plain.ch);
  EXPECT_EQ(under.fg, plain.bg); // swapped
  EXPECT_EQ(under.bg, plain.fg);

  mouse.events.push_back(structo::hw::make_rel_event(input_axis::x, 1));
  mouse.events.push_back(structo::hw::make_sync_event());
  ASSERT_TRUE(app.pump());
  EXPECT_EQ(vga.cells[3 * cols + 5].fg, plain.fg); // restored
  EXPECT_EQ(vga.cells[3 * cols + 6].bg, plain.fg);

  app.desktop().invalidate(); // a redraw keeps it
  ASSERT_TRUE(app.pump());
  EXPECT_EQ(vga.cells[3 * cols + 6].bg, plain.fg);
}

TEST(StructoConsole, InterruptsWakeTheLoop) {
  fake_console vga;
  fake_input kbd;
  structo::hw::console_ref screen(vga);
  structo::hw::input_device_ref keyboard(kbd);
  structo_console_backend console(screen, keyboard);
  int calls = 0;
  EXPECT_FALSE(console.notify_input([&calls]() noexcept { ++calls; })); // a polled keyboard: no
  EXPECT_FALSE(kbd.callback);

  kbd.interrupts = true;
  ASSERT_TRUE(console.notify_input([&calls]() noexcept { ++calls; }));
  ASSERT_TRUE(kbd.callback);
  kbd.arrive(structo::hw::make_key_event(letter('q'), structo::hw::input_key_state::pressed));
  EXPECT_EQ(calls, 1);
  event e;
  ASSERT_EQ(console.poll_event(e, 0), result<bool>(true));
  EXPECT_TRUE(e.is_char(U'q'));

  EXPECT_FALSE(console.notify_input({})); // stops
  EXPECT_FALSE(kbd.callback);
}

TEST(StructoUart, ReceiveInterruptWakesTheLoop) {
  fake_uart port;
  structo::hw::uart_ref uart(port);
  structo_uart_backend polled(uart);
  EXPECT_FALSE(polled.notify_input([]() noexcept {})); // no interrupt promised: poll it

  structo_uart_options o;
  o.rx_interrupt = true;
  structo_uart_backend console(uart, o);
  int calls = 0;
  ASSERT_TRUE(console.notify_input([&calls]() noexcept { ++calls; }));
  console.rx_interrupt();
  EXPECT_EQ(calls, 1);
  EXPECT_FALSE(console.notify_input({}));
  console.rx_interrupt();
  EXPECT_EQ(calls, 1);
}

// ---- on structo's bare-metal reactor ----

namespace {

// A board with no OS: the keyboard's interrupt handler runs when the reactor lowers the mask after a WFI, and each
// sleep lets one scripted key event arrive.
struct board {
  using irq_flags = bool;
  static inline bool masked = false;
  static inline bool irq_pending = false;
  static inline int sleeps = 0;
  static inline std::deque<input_event> script{};
  static inline fake_input *keyboard = nullptr;

  static reloco::instant now() noexcept { return reloco::instant(); }
  static irq_flags save_irqs() noexcept { return std::exchange(masked, true); }
  static void restore_irqs(irq_flags was) noexcept {
    masked = was;
    if (!masked && irq_pending) {
      irq_pending = false;
      const input_event e = script.front(); // the keyboard's handler
      script.pop_front();
      keyboard->arrive(e);
    }
  }
  static void wait_for_interrupt() noexcept {
    ++sleeps;
    EXPECT_FALSE(script.empty()) << "the loop slept with nothing left to wake it";
    irq_pending = !script.empty(); // a key comes in
  }
};

} // namespace

TEST(StructoConsole, RunsOnTheBareMetalReactor) {
  using board_reactor = reloco::io::basic_reactor<structo::io::bare_metal_platform<board>>;
  fake_console vga;
  fake_input kbd;
  kbd.interrupts = true;
  board::keyboard = &kbd;
  board::sleeps = 0;
  board::script.clear();
  const auto key = [](std::uint16_t code, bool down) {
    board::script.push_back(structo::hw::make_key_event(code, down ? structo::hw::input_key_state::pressed
                                                                   : structo::hw::input_key_state::released));
  };
  for (const char c : std::string("hi")) {
    key(letter(c), true);
    key(letter(c), false);
  }
  key(usage(hid_key::left_alt), true);
  key(letter('x'), true); // Alt+X quits

  structo::hw::console_ref screen(vga);
  structo::hw::input_device_ref keyboard(kbd);
  structo_console_backend console(screen, keyboard);
  application app(console);
  window w({0, 0, 30, 8}, "Form");
  std::array<char, 16> buf{};
  input_line line({2, 2, 20, 1}, reloco::span<char>(buf.data(), buf.size()));
  w.insert(line);
  app.desktop().insert(w);

  board_reactor r;
  ASSERT_TRUE(r.open());
  io_driver<board_reactor> ui(app, r);
  bool quit = false;
  ui.on_quit([&quit]() noexcept { quit = true; });
  ASSERT_TRUE(ui.start()); // the keyboard raises interrupts: no polling timer
  ASSERT_TRUE(kbd.callback);
  ASSERT_TRUE(r.run()); // sleeps between keys; returns once Alt+X quit and nothing is armed
  EXPECT_TRUE(quit);
  EXPECT_FALSE(app.running());
  EXPECT_EQ(str(line.text()), "hi");
  EXPECT_EQ(board::sleeps, 6); // one per key event
  EXPECT_TRUE(board::script.empty());
  EXPECT_FALSE(kbd.callback); // unhooked when the application quit
  EXPECT_FALSE(board::masked);
  board::keyboard = nullptr;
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
  structo::hw::input_device_ref keyboard(kbd);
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
  EXPECT_EQ(cells[0].ch, '+'); // the 16-color form has its look-alike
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
    const std::uint8_t *rows_of = terminus::glyph_bitmap_unicode(cp);
    for (int y = 0; y < 16; ++y) {
      for (int x = 0; x < 8; ++x) {
        // NOLINTNEXTLINE(cppcoreguidelines-pro-bounds-pointer-arithmetic): the font's 16 row bytes
        const bool set = (rows_of[y] & (0x80U >> static_cast<unsigned>(x))) != 0;
        EXPECT_EQ(font.glyph_pixel(g, x, y), set);
      }
    }
  }
  EXPECT_FALSE(font.has(U'中')); // not in the console set
}
#endif
