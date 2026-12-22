// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#pragma once

#include "terminal.hpp"

#include "../canvas.hpp"

#include <microfmt/microfmt.hpp>

#include <reloco/array.hpp>
#include <reloco/int_ops.hpp>
#include <reloco/utf.hpp>

namespace microview {

namespace detail::term {

/** @brief A short reply or key sequence, built through a sink. */
/** @brief Appends @p sv to @p out, as much as there is room to grow it for. */
inline void append_to(reloco::vector<char> &out, string_view sv) noexcept {
  if (out.try_reserve(out.size() + sv.size())) {
    for (const char ch : sv) {
      (void)out.try_push_back(ch);
    }
  }
}

struct small_text {
  reloco::array<char, 48> bytes{};
  std::size_t len{0};

  [[nodiscard]] string_view view() const & noexcept RELOCO_LIFETIMEBOUND { return {bytes.data(), len}; }
  string_view view() const && = delete;
  [[nodiscard]] reloco::sink as_sink() & noexcept RELOCO_LIFETIMEBOUND {
    return reloco::sink::to<&small_text::append>(*this);
  }
  // Appends what fits of @p sv.
  void append(string_view sv) noexcept {
    for (std::size_t i = 0; i < sv.size() && len < bytes.size(); ++i) {
      bytes[len++] = sv[i];
    }
  }
};

/** @brief xterm's modifier parameter: 1 + (shift | alt << 1 | ctrl << 2); 1 means none. */
[[nodiscard]] constexpr int modifier_param(modifiers m) noexcept {
  int bits = 0;
  if (has(m, modifiers::shift)) {
    bits |= 1;
  }
  if (has(m, modifiers::alt)) {
    bits |= 2;
  }
  if (has(m, modifiers::ctrl)) {
    bits |= 4;
  }
  return bits + 1;
}

struct key_code {
  key k{key::none};
  int code{0};
};

// The number in `CSI number ~` of the keys sent that way.
inline constexpr reloco::array<key_code, 13> tilde_codes{{{key::insert, 2},
                                                          {key::del, 3},
                                                          {key::page_up, 5},
                                                          {key::page_down, 6},
                                                          {key::f5, 15},
                                                          {key::f6, 17},
                                                          {key::f7, 18},
                                                          {key::f8, 19},
                                                          {key::f9, 20},
                                                          {key::f10, 21},
                                                          {key::f11, 23},
                                                          {key::f12, 24},
                                                          {key::menu, 29}}};

// The final letter of the `CSI`/`SS3` sequence of cursor keys, Home, End and F1-F4.
inline constexpr reloco::array<key_code, 10> letter_codes{{{key::up, 'A'},
                                                           {key::down, 'B'},
                                                           {key::right, 'C'},
                                                           {key::left, 'D'},
                                                           {key::home, 'H'},
                                                           {key::end, 'F'},
                                                           {key::f1, 'P'},
                                                           {key::f2, 'Q'},
                                                           {key::f3, 'R'},
                                                           {key::f4, 'S'}}};

/** @brief The number in `CSI number ~` for @p k, or 0. */
[[nodiscard]] constexpr int tilde_code(key k) noexcept {
  for (const key_code &c : tilde_codes) {
    if (c.k == k) {
      return c.code;
    }
  }
  return 0;
}

/** @brief The final letter of @p k's `CSI`/`SS3` sequence (cursor keys, Home, End, F1-F4), or '\0'. */
[[nodiscard]] constexpr char letter_of(key k) noexcept {
  for (const key_code &c : letter_codes) {
    if (c.k == k) {
      return static_cast<char>(c.code & 0x7F);
    }
  }
  return '\0';
}

} // namespace detail::term

// ---- terminal_screen --------------------------------------------------------------------------------------------

MICROVIEW_INLINE void terminal_screen::put(point p, const cell &c) noexcept {
  if (!cells_.contains(p)) {
    return;
  }
  const std::uint8_t old_width = cells_.at(p).width;
  if (old_width == 0 && c.width != 0 && cells_.contains({p.x - 1, p.y})) {
    cell &left = cells_.at({p.x - 1, p.y}); // the left half of a wide character loses its right half
    left = cell{U' ', left.st, 1};
  } else if (old_width == 2 && cells_.contains({p.x + 1, p.y})) {
    cell &right = cells_.at({p.x + 1, p.y}); // and the right half its left one
    right = cell{U' ', right.st, 1};
  }
  cells_.at(p) = c;
}

MICROVIEW_INLINE result<void> terminal_screen::resize(extent s) noexcept {
  if (s == size()) {
    return {};
  }
  screen_buffer fresh(alloc_);
  if (const auto r = fresh.resize(s); !r) {
    return r;
  }
  const rect keep = cells_.bounds().intersect(fresh.bounds());
  for (int y = 0; y < keep.height; ++y) {
    for (int x = 0; x < keep.width; ++x) {
      fresh.at({x, y}) = cells_.at({x, y});
    }
    if (keep.width > 0 && fresh.at({keep.width - 1, y}).width == 2) { // its right half was cut off
      fresh.at({keep.width - 1, y}) = cell{U' ', fresh.at({keep.width - 1, y}).st, 1};
    }
  }
  cells_ = std::move(fresh);
  return {};
}

namespace detail::term {

[[nodiscard]] constexpr color from_rich_color(const structo::hw::console_rich_color &c) noexcept {
  switch (c.type) {
  case structo::hw::console_rich_color::kind::indexed:
    return color::indexed(static_cast<std::uint8_t>(c.value & 0xFFU));
  case structo::hw::console_rich_color::kind::rgb:
    return color::rgb(static_cast<std::uint8_t>((c.value >> 16U) & 0xFFU),
                      static_cast<std::uint8_t>((c.value >> 8U) & 0xFFU), static_cast<std::uint8_t>(c.value & 0xFFU));
  case structo::hw::console_rich_color::kind::default_color:
    break;
  }
  return color::terminal_default();
}

[[nodiscard]] constexpr structo::hw::console_rich_color to_rich_color(color c) noexcept {
  switch (c.type()) {
  case color::kind::indexed:
    return structo::hw::console_rich_color::indexed(static_cast<std::uint8_t>(c.index()));
  case color::kind::rgb: {
    const std::uint32_t v = c.rgb_value();
    return structo::hw::console_rich_color::rgb(static_cast<std::uint8_t>((v >> 16U) & 0xFFU),
                                                static_cast<std::uint8_t>((v >> 8U) & 0xFFU),
                                                static_cast<std::uint8_t>(v & 0xFFU));
  }
  case color::kind::terminal_default:
    break;
  }
  return structo::hw::console_rich_color::default_color();
}

struct attr_bit {
  std::uint16_t structo_bit{};
  attr microview_attr{};
};
inline constexpr reloco::array<attr_bit, 7> attr_bits{{{structo::hw::console_attr::bold, attr::bold},
                                                       {structo::hw::console_attr::dim, attr::dim},
                                                       {structo::hw::console_attr::italic, attr::italic},
                                                       {structo::hw::console_attr::underline, attr::underline},
                                                       {structo::hw::console_attr::blink, attr::blink},
                                                       {structo::hw::console_attr::reverse, attr::reverse},
                                                       {structo::hw::console_attr::strike, attr::strike}}};

} // namespace detail::term

MICROVIEW_INLINE cell terminal_screen::from_rich(const structo::hw::console_rich_cell &c) noexcept {
  attr a = attr::none;
  for (const detail::term::attr_bit &b : detail::term::attr_bits) {
    if ((c.attrs & b.structo_bit) != 0) {
      a = a | b.microview_attr;
    }
  }
  const char32_t ch = c.width == 0 || reloco::is_unicode_scalar(c.ch) ? c.ch : U'\uFFFD';
  return cell{c.width == 0 ? U' ' : ch,
              style{detail::term::from_rich_color(c.fg), detail::term::from_rich_color(c.bg), a},
              static_cast<std::uint8_t>(c.width > 2 ? 1 : c.width)};
}

MICROVIEW_INLINE structo::hw::console_rich_cell terminal_screen::to_rich(const cell &c) noexcept {
  structo::hw::console_rich_cell r;
  r.ch = c.ch;
  r.fg = detail::term::to_rich_color(c.st.fg);
  r.bg = detail::term::to_rich_color(c.st.bg);
  for (const detail::term::attr_bit &b : detail::term::attr_bits) {
    if (has(c.st.attrs, b.microview_attr)) {
      r.attrs = static_cast<std::uint16_t>(r.attrs | b.structo_bit);
    }
  }
  r.width = c.width;
  return r;
}

// ---- terminal_view ----------------------------------------------------------------------------------------------

MICROVIEW_INLINE terminal_view::terminal_view(rect bounds, reloco::allocator_ref alloc) noexcept
    : view(bounds), emu_(std::in_place, *this, alloc), sb_(std::in_place, alloc) {
  set_focusable(true);
  follow_size();
}

MICROVIEW_INLINE terminal_view::emulator::emulator(const terminal_view &owner, reloco::allocator_ref alloc) noexcept
    : screen(alloc), alt(alloc), vt(structo::hw::console_ref(screen)), owner_(&owner) {
  structo::hw::vt100_callbacks cb;
  RELOCO_UNSAFE("the thunks cast ctx back to this emulator, which owns vt, so outlives every call; it does not move "
                "(built in place in its cell, its copy and move deleted)") {
    cb.ctx = this;
  }
  cb.bell = &terminal_view::bell_thunk;
  cb.title = &terminal_view::title_thunk;
  cb.reply = &terminal_view::reply_thunk;
  cb.scrolled_off = &terminal_view::scrolled_off_thunk;
  vt.set_callbacks(cb);
}

// structo's vt100_callbacks signature: ctx is the emulator.
MICROVIEW_INLINE void terminal_view::bell_thunk(void *ctx) noexcept {
  RELOCO_UNSAFE("ctx is the emulator, set by its constructor; it makes this call, so it is alive") {
    const terminal_view &self = static_cast<const emulator *>(ctx)->owner();
    const auto bell = self.bell_.borrow_mut();
    if (*bell) {
      (*bell)();
    }
  }
}

// structo's vt100_callbacks signature: ctx is the emulator.
MICROVIEW_INLINE void terminal_view::title_thunk(void *ctx, reloco::string_view text) noexcept {
  RELOCO_UNSAFE("ctx is the emulator, set by its constructor; it makes this call, so it is alive") {
    const terminal_view &self = static_cast<const emulator *>(ctx)->owner();
    const auto title = self.title_.borrow_mut();
    if (*title) {
      (*title)(text);
    }
  }
}

// structo's vt100_callbacks signature: ctx is the emulator.
MICROVIEW_INLINE void terminal_view::reply_thunk(void *ctx, reloco::string_view bytes) noexcept {
  RELOCO_UNSAFE("ctx is the emulator, set by its constructor; it makes this call, so it is alive") {
    static_cast<const emulator *>(ctx)->owner().send(bytes);
  }
}

// structo's vt100_callbacks signature: ctx is the emulator.
MICROVIEW_INLINE void terminal_view::scrolled_off_thunk(void *ctx, std::size_t row) noexcept {
  RELOCO_UNSAFE("ctx is the emulator, set by its constructor; vt makes this call between its writes to the screen, "
                "which it reads only after the call returns, so the screen is read here while nothing writes it") {
    const emulator &e = *static_cast<const emulator *>(ctx);
    e.owner().keep_row(row, e.screen);
  }
}

MICROVIEW_INLINE void terminal_view::keep_row(std::size_t row, const terminal_screen &screen) const noexcept {
  const auto sb = sb_.borrow_mut();
  scrolled_.set(scrolled_.get() + 1);
  if (sb_capacity_.get() == 0 || sb_width_.get() <= 0) {
    return;
  }
  std::size_t slot = 0;
  if (sb_count_.get() < sb_capacity_.get()) {
    slot = (sb_head_.get() + sb_count_.get()) % sb_capacity_.get();
    sb_count_.set(sb_count_.get() + 1);
  } else {
    slot = sb_head_.get(); // full: the oldest row goes
    sb_head_.set((sb_head_.get() + 1) % sb_capacity_.get());
  }
  const int y = to_int(row);
  for (int x = 0; x < sb_width_.get(); ++x) {
    (*sb)[slot * to_size(sb_width_.get()) + to_size(x)] = screen.contains({x, y}) ? screen.at({x, y}) : cell{};
  }
  if (offset_.get() > 0) {
    offset_.set(offset_.get() + 1 < sb_count_.get() ? offset_.get() + 1 : sb_count_.get()); // a scrolled-back view stays on its rows
  }
}

MICROVIEW_INLINE bool terminal_view::set_scrollback(std::size_t lines) const noexcept {
  const auto screen = this->screen();
  const auto sb = sb_.borrow_mut();
  sb->clear();
  sb_capacity_.set(0);
  sb_count_.set(0);
  sb_head_.set(0);
  offset_.set(0);
  const int width = screen->size().width;
  if (lines == 0 || width <= 0) {
    sb_width_.set(width);
    sb_capacity_.set(lines);
    return true;
  }
  if (!sb->try_resize(lines * to_size(width), cell{})) {
    return false;
  }
  sb_capacity_.set(lines);
  sb_width_.set(width);
  invalidate();
  return true;
}

// Keeps the rows kept so far, cut or padded to @p width.
MICROVIEW_INLINE void terminal_view::rewidth_scrollback(int width) const noexcept {
  const auto sb = sb_.borrow_mut();
  if (width == sb_width_.get() || sb_capacity_.get() == 0) {
    sb_width_.set(width);
    return;
  }
  reloco::vector<cell> fresh(sb->get_allocator());
  if (width <= 0 || !fresh.try_resize(sb_capacity_.get() * to_size(width), cell{})) {
    sb->clear();
    sb_count_.set(0);
    sb_head_.set(0);
    offset_.set(0);
    sb_width_.set(width);
    return;
  }
  for (std::size_t k = 0; k < sb_count_.get(); ++k) { // oldest first, from slot 0
    const std::size_t from = (sb_head_.get() + k) % sb_capacity_.get();
    for (int x = 0; x < width && x < sb_width_.get(); ++x) {
      fresh[k * to_size(width) + to_size(x)] = (*sb)[from * to_size(sb_width_.get()) + to_size(x)];
    }
  }
  (*sb) = std::move(fresh);
  sb_head_.set(0);
  sb_width_.set(width);
}

MICROVIEW_INLINE cell terminal_view::row_cell(std::uint64_t row, int x) const noexcept {
  const auto screen = this->screen();
  const auto sb = sb_.borrow();
  if (x < 0) {
    return cell{};
  }
  if (row >= scrolled_.get()) {
    const point at{x, reloco::checked_cast<int>(row - scrolled_.get()).unwrap_or(-1)};
    return screen->contains(at) ? screen->at(at) : cell{};
  }
  const std::uint64_t back = scrolled_.get() - row; // 1: the newest row kept
  if (back > sb_count_.get() || x >= sb_width_.get()) {
    return cell{};
  }
  const std::size_t k = sb_count_.get() - reloco::checked_cast<std::size_t>(back).unwrap_or(0);
  return (*sb)[((sb_head_.get() + k) % sb_capacity_.get()) * to_size(sb_width_.get()) + to_size(x)];
}

MICROVIEW_INLINE cell terminal_view::shown_cell(point p) const noexcept {
  if (p.y < 0) {
    return cell{};
  }
  return row_cell(scrolled_.get() - offset_.get() + to_size(p.y), p.x);
}

MICROVIEW_INLINE terminal_view::text_pos terminal_view::pos_of(point p) const noexcept {
  const int y = p.y < 0 ? 0 : (p.y >= size().height ? size().height - 1 : p.y);
  const int x = p.x < 0 ? 0 : (p.x >= size().width ? size().width - 1 : p.x);
  return {scrolled_.get() - offset_.get() + to_size(y > 0 ? y : 0), x > 0 ? x : 0};
}

MICROVIEW_INLINE bool terminal_view::selected(std::uint64_t row, int x) const noexcept {
  if (!has_selection_.get()) {
    return false;
  }
  const text_pos first = before(caret_.get(), anchor_.get()) ? caret_.get() : anchor_.get();
  const text_pos last = before(caret_.get(), anchor_.get()) ? anchor_.get() : caret_.get();
  const text_pos p{row, x};
  return !before(p, first) && !before(last, p);
}

MICROVIEW_INLINE void terminal_view::scroll_back(int rows) const noexcept {
  std::size_t want = offset_.get();
  if (rows >= 0) {
    want += to_size(rows);
  } else {
    const std::size_t down = to_size(-rows);
    want = down < want ? want - down : 0;
  }
  want = want < sb_count_.get() ? want : sb_count_.get();
  if (want != offset_.get()) {
    offset_.set(want);
    invalidate();
  }
}

MICROVIEW_INLINE void terminal_view::select(point from, point to) const noexcept {
  anchor_.set(pos_of(from));
  caret_.set(pos_of(to));
  has_selection_.set(true);
  invalidate();
}

MICROVIEW_INLINE void terminal_view::write_selection(const reloco::sink &out) const noexcept {
  if (!has_selection_.get()) {
    return;
  }
  const text_pos first = before(caret_.get(), anchor_.get()) ? caret_.get() : anchor_.get();
  const text_pos last = before(caret_.get(), anchor_.get()) ? anchor_.get() : caret_.get();
  const int width = size().width;
  for (std::uint64_t row = first.row; row <= last.row; ++row) {
    const int from = row == first.row ? first.col : 0;
    const int to = row == last.row ? last.col : width - 1;
    int spaces = 0; // trailing ones are left out
    for (int x = from; x <= to; ++x) {
      const cell c = row_cell(row, x);
      if (c.width == 0) {
        continue;
      }
      if (c.ch == U' ' || c.ch == 0) {
        ++spaces;
        continue;
      }
      for (; spaces > 0; --spaces) {
        out.put(' ');
      }
      const reloco::utf8_encoded e = reloco::encode_utf8(c.ch);
      out.write(e.view());
    }
    if (row != last.row) {
      out.put('\n');
    }
  }
}

MICROVIEW_INLINE void terminal_view::copy_selection() const noexcept {
  const auto sb = sb_.borrow();
  const reloco::optional<const view_host &> h = host();
  if (!h || !has_selection_.get()) {
    return;
  }
  reloco::vector<char> text(sb->get_allocator());
  write_selection(reloco::sink::to<&detail::term::append_to>(text));
  h->copy_to_clipboard(text.empty() ? string_view() : string_view(text.data(), text.size()));
}

// The wheel scrolls back, the left button selects: while the program has not asked for the mouse, or with Shift.
MICROVIEW_INLINE bool terminal_view::handle_local_mouse(event &e) const noexcept {
  if (e.button == mouse_button::wheel_up || e.button == mouse_button::wheel_down) {
    scroll_back(e.button == mouse_button::wheel_up ? 3 : -3);
    return true;
  }
  if (e.button == mouse_button::left && e.action == mouse_action::press) {
    selecting_.set(true);
    clear_selection();
    anchor_.set(pos_of(e.pos));
    caret_.set(anchor_.get());
    return true;
  }
  if (selecting_.get() && e.action == mouse_action::move) {
    const text_pos p = pos_of(e.pos);
    if (has_selection_.get() || p.row != anchor_.get().row || p.col != anchor_.get().col) {
      caret_.set(p);
      has_selection_.set(true);
      invalidate();
    }
    return true;
  }
  if (selecting_.get() && e.action == mouse_action::release) {
    selecting_.set(false);
    copy_selection();
    return true;
  }
  return false;
}

MICROVIEW_INLINE void terminal_view::write(string_view bytes) const noexcept {
  follow_size();
  {
    const auto emu = emu_.borrow_mut();
    emu->vt.feed(bytes); // its callbacks reach the emulator through their context, not through emu_
  }
  invalidate();
}

MICROVIEW_INLINE void terminal_view::follow_size() const noexcept {
  if (const auto screen = this->screen(); screen->size() == size()) {
    return; // nothing to lay out: readers of the screen may go on holding it
  }
  extent old{};
  {
    const auto emu = emu_.borrow_mut();
    terminal_screen &screen = emu->screen;
    reloco::vector<structo::hw::console_rich_cell> &alt = emu->alt;
    old = screen.size();
    if (old == size() || !screen.resize(size())) {
      return;
    }
    rewidth_scrollback(size().width);
    // The saved main screen (while the alternate one shows) is laid out again the same way.
    const std::size_t cells = to_size(size().width) * to_size(size().height);
    reloco::vector<structo::hw::console_rich_cell> fresh(alt.get_allocator());
    if (fresh.try_resize(cells, structo::hw::console_rich_cell{})) {
      for (int y = 0; y < old.height && y < size().height; ++y) {
        for (int x = 0; x < old.width && x < size().width; ++x) {
          const std::size_t from = to_size(y) * to_size(old.width) + to_size(x);
          if (from < alt.size()) {
            fresh[to_size(y) * to_size(size().width) + to_size(x)] = alt[from];
          }
        }
      }
      alt = std::move(fresh);
    } else {
      alt.clear(); // the alternate screen then only gets reported
    }
    emu->vt.set_alternate_screen_storage(reloco::span<structo::hw::console_rich_cell>(alt.data(), alt.size()));
    structo::hw::console_ref &con = emu->vt.console();
    con.set_cursor(con.cursor_x(), con.cursor_y()); // clamped to the new size
  }
  // Told once the emulator is let go: the handler may write to the terminal.
  const auto resize_ref = resize_.borrow_mut();
  if ((*resize_ref) && old != extent{}) {
    (*resize_ref)(size());
  }
}

MICROVIEW_INLINE void terminal_view::draw(canvas &c) const noexcept {
  follow_size(); // before the screen is borrowed: it may resize it
  const auto screen = this->screen();
  const extent s = screen->size();
  for (int y = 0; y < s.height; ++y) {
    const std::uint64_t row = scrolled_.get() - offset_.get() + to_size(y);
    for (int x = 0; x < s.width; ++x) {
      const cell k = row_cell(row, x);
      if (k.width == 0) {
        continue; // the right half of a wide character, drawn with it
      }
      style st = k.st;
      if (st.fg.is_default()) {
        st.fg = default_style_.get().fg;
      }
      if (st.bg.is_default()) {
        st.bg = default_style_.get().bg;
      }
      if (selected(row, x)) {
        const color fg = st.fg;
        st.fg = st.bg;
        st.bg = fg;
      }
      if (c.put({x, y}, k.ch == 0 ? U' ' : k.ch, st) == 2) {
        ++x;
      }
    }
  }
  if (offset_.get() > 0) { // how far back, in the top right corner
    detail::term::small_text label;
    microfmt::format_to(label.as_sink(), " -{} ", offset_.get());
    const string_view text = label.view();
    const style tag{default_style_.get().bg, default_style_.get().fg, attr::none};
    (void)c.text({s.width - to_int(text.size()), 0}, text, tag);
  }
}

MICROVIEW_INLINE bool terminal_view::encode_key(const event &e, reloco::sink out) const noexcept {
  if (e.kind != event_kind::key) {
    return false;
  }
  const bool alt = has(e.mods, modifiers::alt);
  const bool ctrl = has(e.mods, modifiers::ctrl);
  if (e.code == key::character) {
    char32_t cp = e.ch;
    if (alt) {
      out.write("\x1b");
    }
    if (ctrl) {
      if (cp >= U'a' && cp <= U'z') {
        cp = cp - U'a' + 1;
      } else if (cp >= U'A' && cp <= U'Z') {
        cp = cp - U'A' + 1;
      } else if (cp == U' ' || cp == U'@' || cp == U'2') {
        cp = 0;
      } else if (cp >= U'[' && cp <= U'_') {
        cp = cp - U'[' + 0x1B;
      } else if (cp == U'?') {
        cp = 0x7F;
      } else {
        return alt; // nothing for Ctrl with this one
      }
    }
    const reloco::utf8_encoded u = reloco::encode_utf8(cp);
    out.write(cp == 0 ? string_view("\0", 1) : u.view());
    return true;
  }
  const int mod = detail::term::modifier_param(e.mods);
  if (e.code == key::enter) {
    out.write(alt ? "\x1b\r" : "\r");
    return true;
  }
  if (e.code == key::tab) {
    out.write(alt ? "\x1b\t" : "\t");
    return true;
  }
  if (e.code == key::back_tab) {
    out.write("\x1b[Z");
    return true;
  }
  if (e.code == key::backspace) {
    out.write(alt ? "\x1b\x7f" : (ctrl ? "\x08" : "\x7f"));
    return true;
  }
  if (e.code == key::escape) {
    out.write("\x1b");
    return true;
  }
  if (const char letter = detail::term::letter_of(e.code); letter != '\0') {
    const bool function_key = letter >= 'P';
    if (mod > 1) {
      microfmt::format_to(out, "\x1b[1;{}{}", mod, letter);
    } else if (function_key || terminal()->application_cursor_keys()) {
      microfmt::format_to(out, "\x1bO{}", letter);
    } else {
      microfmt::format_to(out, "\x1b[{}", letter);
    }
    return true;
  }
  if (const int code = detail::term::tilde_code(e.code); code != 0) {
    if (mod > 1) {
      microfmt::format_to(out, "\x1b[{};{}~", code, mod);
    } else {
      microfmt::format_to(out, "\x1b[{}~", code);
    }
    return true;
  }
  return false;
}

MICROVIEW_INLINE void terminal_view::report_mouse(const event &e) const noexcept {
  // The program asked for reports: press and release always, motion while dragging (1002) or always (1003).
  int b = 0;
  switch (e.button) {
  case mouse_button::left:
    b = 0;
    break;
  case mouse_button::middle:
    b = 1;
    break;
  case mouse_button::right:
    b = 2;
    break;
  case mouse_button::wheel_up:
    b = 64;
    break;
  case mouse_button::wheel_down:
    b = 65;
    break;
  case mouse_button::none:
    b = 3;
    break;
  }
  using structo::hw::vt100_mouse_tracking;
  const vt100_mouse_tracking tracking = terminal()->mouse_tracking();
  const bool x10 = tracking == vt100_mouse_tracking::x10; // presses only, no modifiers
  if (x10 && e.action != mouse_action::press) {
    return;
  }
  if (e.action == mouse_action::move) {
    if (tracking == vt100_mouse_tracking::normal ||
        (tracking == vt100_mouse_tracking::button && e.button == mouse_button::none)) {
      return;
    }
    b += 32;
  }
  if (!x10 && has(e.mods, modifiers::shift)) {
    b += 4;
  }
  if (!x10 && has(e.mods, modifiers::alt)) {
    b += 8;
  }
  if (!x10 && has(e.mods, modifiers::ctrl)) {
    b += 16;
  }
  detail::term::small_text buf;
  if (terminal()->mouse_sgr()) {
    microfmt::format_to(buf.as_sink(), "\x1b[<{};{};{}{}", b, e.pos.x + 1, e.pos.y + 1,
                        e.action == mouse_action::release ? 'm' : 'M');
  } else {
    // X10 coordinates: one byte each, offset by 32, so at most 223; a release does not say which button.
    const int code = e.action == mouse_action::release && b < 64 ? 3 + (b & ~3) : b;
    const int x = e.pos.x + 33 < 255 ? e.pos.x + 33 : 255;
    const int y = e.pos.y + 33 < 255 ? e.pos.y + 33 : 255;
    // X10 reports are raw bytes 32-255; char carries their bit pattern.
    const reloco::array<char, 6> legacy{
        {'\x1b', '[', 'M', static_cast<char>(code + 32), static_cast<char>(x), static_cast<char>(y)}};
    buf.append(string_view(legacy.data(), legacy.size()));
  }
  send(buf.view());
}

MICROVIEW_INLINE void terminal_view::handle_event(event &e) const noexcept {
  const auto passthrough = passthrough_.borrow_mut();
  if ((*passthrough) && (*passthrough)(e)) {
    return;
  }
  if (e.kind == event_kind::mouse) {
    const bool program_has_mouse = terminal()->mouse_tracking() != structo::hw::vt100_mouse_tracking::off;
    if ((!program_has_mouse || has(e.mods, modifiers::shift) || selecting_.get()) && handle_local_mouse(e)) {
      e.clear();
    } else if (program_has_mouse && rect::at({}, size()).contains(e.pos)) {
      report_mouse(e);
      e.clear();
    }
    return;
  }
  if (has_selection_.get() &&
      (e.is_char(U'c', modifiers::ctrl | modifiers::shift) || e.is_char(U'C', modifiers::ctrl | modifiers::shift))) {
    copy_selection();
    e.clear();
    return;
  }
  if (sb_capacity_.get() > 0 && e.kind == event_kind::key && e.mods == modifiers::shift) {
    const int page = size().height > 1 ? size().height - 1 : 1;
    if (e.code == key::page_up || e.code == key::page_down || e.code == key::home || e.code == key::end) {
      scroll_back(e.code == key::page_up     ? page
                  : e.code == key::page_down ? -page
                  : e.code == key::home      ? to_int(sb_count_.get())
                                             : -to_int(sb_count_.get()));
      e.clear();
      return;
    }
  }
  if (e.is_command(commands::paste)) {
    const reloco::optional<const view_host &> h = host();
    if (h) {
      const reloco::cell_ref<string_view> clip = h->clipboard();
      const string_view text = *clip;
      if (terminal()->bracketed_paste()) {
        send("\x1b[200~");
      }
      send(text);
      if (terminal()->bracketed_paste()) {
        send("\x1b[201~");
      }
    }
    e.clear();
    return;
  }
  if (e.kind != event_kind::key) {
    return;
  }
  detail::term::small_text buf;
  if (encode_key(e, buf.as_sink())) {
    scroll_back(-to_int(offset_.get())); // typing goes back to the live screen
    send(buf.view());
    e.clear();
  }
}

MICROVIEW_INLINE reloco::optional<point> terminal_view::cursor() const noexcept {
  const auto screen = this->screen();
  if (!screen->cursor_visible || !focused() || !screen->contains(screen->cursor)) {
    return reloco::nullopt;
  }
  return screen->cursor;
}

MICROVIEW_INLINE terminal_view::~terminal_view() = default;

MICROVIEW_INLINE MICROVIEW_IMPL(terminal_view)

} // namespace microview
