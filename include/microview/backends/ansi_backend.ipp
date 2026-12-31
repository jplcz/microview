// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#pragma once

#include "ansi_backend.hpp"

#include <microfmt/microfmt.hpp>

#include <reloco/base64.hpp>
#include <reloco/utf.hpp>

namespace microview {

namespace detail::ansi {

/** @brief An ASCII stand-in for a character a non-Unicode terminal cannot show. */
[[nodiscard]] constexpr char ascii_fallback(char32_t cp) noexcept {
  switch (cp) {
  case U'─':
  case U'━':
    return '-';
  case U'═':
    return '=';
  case U'│':
  case U'┃':
  case U'║':
    return '|';
  case U'░':
  case U'▒':
  case U'▓':
  case U'█':
    return '#';
  case U'▲':
    return '^';
  case U'▼':
    return 'v';
  case U'◄':
    return '<';
  case U'►':
    return '>';
  default:
    break;
  }
  if ((cp >= U'┌' && cp <= U'╋') || (cp >= U'╒' && cp <= U'╬')) {
    return '+'; // corners and junctions
  }
  return '?';
}

[[nodiscard]] constexpr modifiers xterm_modifiers(int param) noexcept {
  // xterm sends 1 + (shift | alt << 1 | ctrl << 2).
  if (param < 2) {
    return modifiers::none;
  }
  const int bits = param - 1;
  modifiers m = modifiers::none;
  if ((bits & 1) != 0) {
    m = m | modifiers::shift;
  }
  if ((bits & 2) != 0) {
    m = m | modifiers::alt;
  }
  if ((bits & 4) != 0) {
    m = m | modifiers::ctrl;
  }
  return m;
}

[[nodiscard]] constexpr key tilde_key(int code) noexcept {
  switch (code) {
  case 1:
  case 7:
    return key::home;
  case 2:
    return key::insert;
  case 3:
    return key::del;
  case 4:
  case 8:
    return key::end;
  case 5:
    return key::page_up;
  case 6:
    return key::page_down;
  case 11:
    return key::f1;
  case 12:
    return key::f2;
  case 13:
    return key::f3;
  case 14:
    return key::f4;
  case 15:
    return key::f5;
  case 17:
    return key::f6;
  case 18:
    return key::f7;
  case 19:
    return key::f8;
  case 20:
    return key::f9;
  case 21:
    return key::f10;
  case 23:
    return key::f11;
  case 24:
    return key::f12;
  case 29:
    return key::menu;
  default:
    return key::none;
  }
}

[[nodiscard]] constexpr key letter_key(char final_byte) noexcept {
  switch (final_byte) {
  case 'A':
    return key::up;
  case 'B':
    return key::down;
  case 'C':
    return key::right;
  case 'D':
    return key::left;
  case 'H':
    return key::home;
  case 'F':
    return key::end;
  case 'P':
    return key::f1;
  case 'Q':
    return key::f2;
  case 'R':
    return key::f3;
  case 'S':
    return key::f4;
  case 'Z':
    return key::back_tab;
  default:
    return key::none;
  }
}

} // namespace detail::ansi

// ---- ansi_writer ------------------------------------------------------------------------------------------------

MICROVIEW_INLINE void ansi_writer::raw(string_view bytes) noexcept {
  for (std::size_t i = 0; i < bytes.size(); ++i) {
    if (len_ == buf_.size()) {
      flush();
    }
    buf_[len_++] = bytes[i];
  }
}

MICROVIEW_INLINE void ansi_writer::character(char32_t cp, bool unicode) noexcept {
  if (cp < 0x80) {
    const char c = cp < 0x20 || cp == 0x7F ? '?' : static_cast<char>(cp & 0x7FU);
    raw(string_view(&c, 1));
    return;
  }
  if (!unicode) {
    const char c = detail::ansi::ascii_fallback(cp);
    raw(string_view(&c, 1));
    if (char_width(cp) == 2) {
      raw(" ");
    }
    return;
  }
  const reloco::utf8_encoded e = reloco::encode_utf8(cp);
  raw(e.view());
}

MICROVIEW_INLINE void ansi_writer::move_to(point p) noexcept {
  microfmt::format_to(as_sink(), "\x1b[{};{}H", p.y + 1, p.x + 1);
}

MICROVIEW_INLINE void ansi_writer::color_params(color c, bool background) noexcept {
  switch (c.type()) {
  case color::kind::terminal_default:
    return; // the reset at the start of the sequence already selected it
  case color::kind::indexed: {
    const int i = c.index();
    if (i < 8) {
      microfmt::format_to(as_sink(), ";{}", (background ? 40 : 30) + i);
    } else if (i < 16) {
      microfmt::format_to(as_sink(), ";{}", (background ? 100 : 90) + i - 8);
    } else {
      microfmt::format_to(as_sink(), ";{};5;{}", background ? 48 : 38, i);
    }
    return;
  }
  case color::kind::rgb: {
    const std::uint32_t v = c.rgb_value();
    microfmt::format_to(as_sink(), ";{};2;{};{};{}", background ? 48 : 38, (v >> 16U) & 0xFFU, (v >> 8U) & 0xFFU,
                        v & 0xFFU);
    return;
  }
  }
}

MICROVIEW_INLINE void ansi_writer::set_style(const style &st, color_depth depth) noexcept {
  if (have_style_ && st == current_) {
    return;
  }
  current_ = st;
  have_style_ = true;
  raw("\x1b[0");
  struct sgr {
    attr a{};
    string_view code{};
  };
  static constexpr reloco::array<sgr, 7> codes{{{attr::bold, ";1"},
                                                {attr::dim, ";2"},
                                                {attr::italic, ";3"},
                                                {attr::underline, ";4"},
                                                {attr::blink, ";5"},
                                                {attr::reverse, ";7"},
                                                {attr::strike, ";9"}}};
  for (const sgr &s : codes) {
    if (has(st.attrs, s.a)) {
      raw(s.code);
    }
  }
  color_params(downgrade(st.fg, depth), false);
  color_params(downgrade(st.bg, depth), true);
  raw("m");
}

MICROVIEW_INLINE void ansi_writer::flush() noexcept {
  if (len_ > 0) {
    out_.write(string_view(reloco::span<const char>(buf_).first(len_)));
    len_ = 0;
  }
}

MICROVIEW_INLINE reloco::sink ansi_writer::as_sink() & noexcept RELOCO_LIFETIMEBOUND {
  return reloco::sink::to<&ansi_writer::raw>(*this);
}

// ---- ansi_input_decoder -----------------------------------------------------------------------------------------

MICROVIEW_INLINE void ansi_input_decoder::ground(unsigned char b, modifiers mods, input_queue &out) noexcept {
  switch (b) {
  case 0x0D:
  case 0x0A:
    (void)out.push(event::key_press(key::enter, mods));
    return;
  case 0x09:
    (void)out.push(event::key_press(key::tab, mods));
    return;
  case 0x7F:
  case 0x08:
    (void)out.push(event::key_press(key::backspace, mods));
    return;
  case 0x00:
    (void)out.push(event::character(U' ', mods | modifiers::ctrl));
    return;
  default:
    break;
  }
  if (b < 0x20) { // Ctrl+letter, Ctrl+\ ] ^ _
    (void)out.push(
        event::character(static_cast<char32_t>(b < 0x1B ? 'a' + b - 1 : '\\' + b - 0x1C), mods | modifiers::ctrl));
    return;
  }
  if (b < 0x80) {
    (void)out.push(event::character(b, mods));
    return;
  }
  // A UTF-8 lead byte; continuation bytes arrive in state::utf8.
  if ((b & 0xE0U) == 0xC0U) {
    cp_ = b & 0x1FU;
    utf8_left_ = 1;
  } else if ((b & 0xF0U) == 0xE0U) {
    cp_ = b & 0x0FU;
    utf8_left_ = 2;
  } else if ((b & 0xF8U) == 0xF0U) {
    cp_ = b & 0x07U;
    utf8_left_ = 3;
  } else {
    (void)out.push(event::character(U'�', mods));
    return;
  }
  utf8_mods_ = mods;
  state_ = state::utf8;
}

MICROVIEW_INLINE void ansi_input_decoder::feed(char byte, input_queue &out) noexcept {
  const auto b = static_cast<unsigned char>(byte);
  switch (state_) {
  case state::ground:
    if (b == 0x1B) {
      state_ = state::escape;
    } else {
      ground(b, modifiers::none, out);
    }
    return;
  case state::escape:
    if (b == '[') {
      state_ = state::csi;
      len_ = 0;
    } else if (b == 'O') {
      state_ = state::ss3;
    } else if (b == ']') {
      state_ = state::osc; // an OSC string: a clipboard reply, here
      text_.clear();
    } else if (b == '_' && apc_expected_) {
      state_ = state::apc; // an APC string: a kitty graphics reply, here
      text_.clear();
    } else if (b == 0x1B) {
      (void)out.push(event::key_press(key::escape)); // ESC ESC: the first was a key; the second may start more
    } else {
      state_ = state::ground;
      ground(b, modifiers::alt, out); // ESC + key is how terminals send Alt+key
    }
    return;
  case state::csi:
    if (b >= 0x40 && b <= 0x7E) {
      state_ = state::ground;
      finish_csi(static_cast<char>(b), out);
    } else if (len_ == seq_.size()) {
      state_ = state::ground; // too long to be anything we know: drop it
    } else {
      seq_[len_++] = static_cast<char>(b);
    }
    return;
  case state::ss3:
    state_ = state::ground;
    finish_ss3(static_cast<char>(b), out);
    return;
  case state::osc:
    if (b == 0x07) { // BEL ends it, as xterm sends
      state_ = state::ground;
      finish_osc();
    } else if (b == 0x1B) {
      state_ = state::osc_escape;
    } else {
      keep(byte);
    }
    return;
  case state::osc_escape: // ESC \ (ST) ends it; ESC anything else ends it too and starts a new sequence
    state_ = state::ground;
    finish_osc();
    if (b != '\\') {
      state_ = state::escape;
      feed(byte, out); // one level: state is escape now
    }
    return;
  case state::apc:
    if (b == 0x1B) {
      state_ = state::apc_escape;
    } else if (text_.size() < 256) { // a reply is short; the rest is dropped
      keep(byte);
    }
    return;
  case state::apc_escape: // ESC \ ends it, as OSC
    state_ = state::ground;
    finish_apc();
    if (b != '\\') {
      state_ = state::escape;
      feed(byte, out);
    }
    return;
  case state::paste:
    paste_byte(byte);
    return;
  case state::utf8:
    if ((b & 0xC0U) != 0x80U) { // cut short
      state_ = state::ground;
      (void)out.push(event::character(U'�', utf8_mods_));
      feed(byte, out); // one level: state is ground now
      return;
    }
    cp_ = (cp_ << 6U) | (b & 0x3FU);
    if (--utf8_left_ == 0) {
      state_ = state::ground;
      (void)out.push(event::character(reloco::is_unicode_scalar(cp_) ? cp_ : U'�', utf8_mods_));
    }
    return;
  }
}

MICROVIEW_INLINE void ansi_input_decoder::flush(input_queue &out) noexcept {
  switch (state_) {
  case state::escape:
    (void)out.push(event::key_press(key::escape));
    break;
  case state::ss3:
    (void)out.push(event::character(U'O', modifiers::alt));
    break;
  case state::csi:
    if (len_ == 0) {
      (void)out.push(event::character(U'[', modifiers::alt));
    }
    break;
  case state::utf8:
    (void)out.push(event::character(U'�', utf8_mods_));
    break;
  case state::osc:
  case state::osc_escape:
  case state::apc:
  case state::apc_escape:
  case state::paste:
    return; // these wait for their terminator, however long it takes
  case state::ground:
    break;
  }
  state_ = state::ground;
}

MICROVIEW_INLINE void ansi_input_decoder::paste_byte(char c) noexcept {
  // The end marker is held back until it is complete, so the text never contains it.
  constexpr string_view end = "\x1b[201~";
  for (;;) {
    if (c == end[paste_match_]) {
      if (++paste_match_ == end.size()) {
        paste_match_ = 0;
        have_paste_ = true;
        state_ = state::ground;
      }
      return;
    }
    if (paste_match_ == 0) {
      keep(c);
      return;
    }
    for (std::size_t i = 0; i < paste_match_; ++i) { // a false start: it was text after all
      keep(end[i]);
    }
    paste_match_ = 0; // and c may begin the marker itself
  }
}

MICROVIEW_INLINE void ansi_input_decoder::finish_apc() noexcept {
  // ESC _ G <keys> ; OK ESC \ answers a kitty graphics query; an error names itself instead of OK.
  const string_view s = text();
  const std::size_t semi = s.find(';');
  if (!s.empty() && s[0] == 'G' && semi != string_view::npos && s.substr(semi + 1) == "OK") {
    reply_.kitty_graphics = true;
  }
  text_.clear();
}

MICROVIEW_INLINE void ansi_input_decoder::finish_osc() noexcept {
  // OSC 52 ; selection ; base64 -- anything else (or a "?" query echoed back) is dropped.
  const string_view s = text();
  if (s.size() < 3 || s.substr(0, 3) != "52;") {
    return;
  }
  const std::size_t semi = s.find(';', 3);
  if (semi == string_view::npos || s.substr(semi + 1) == "?") {
    return;
  }
  std::size_t out = 0;
  std::uint32_t acc = 0;
  unsigned bits = 0;
  for (std::size_t i = semi + 1; i < text_.size(); ++i) { // decoded in place: the output is always shorter
    const char c = text_[i];
    const unsigned u = static_cast<unsigned char>(c);
    unsigned v = 0;
    if (c >= 'A' && c <= 'Z') {
      v = u - unsigned{'A'};
    } else if (c >= 'a' && c <= 'z') {
      v = u - unsigned{'a'} + 26U;
    } else if (c >= '0' && c <= '9') {
      v = u - unsigned{'0'} + 52U;
    } else if (c == '+') {
      v = 62U;
    } else if (c == '/') {
      v = 63U;
    } else {
      continue; // padding, line breaks
    }
    acc = (acc << 6U) | v;
    bits += 6U;
    if (bits >= 8U) {
      bits -= 8U;
      text_[out++] = static_cast<char>((acc >> bits) & 0xFFU);
    }
  }
  (void)text_.try_resize(out, '\0');
  have_clipboard_ = true;
}

MICROVIEW_INLINE void ansi_input_decoder::finish_kitty_key(int code, modifiers mods, input_queue &out) noexcept {
  switch (code) {
  case 27:
    (void)out.push(event::key_press(key::escape, mods));
    return;
  case 13:
    (void)out.push(event::key_press(key::enter, mods));
    return;
  case 9:
    (void)out.push(event::key_press(has(mods, modifiers::shift) ? key::back_tab : key::tab, mods));
    return;
  case 8:
  case 127:
    (void)out.push(event::key_press(key::backspace, mods));
    return;
  default:
    break;
  }
  if (code >= 57399 && code <= 57408) { // the keypad's digits
    (void)out.push(event::character(reloco::checked_cast<char32_t>('0' + (code - 57399)).unwrap_or(U'0'), mods));
    return;
  }
  char32_t cp = reloco::checked_cast<char32_t>(code).unwrap_or(0);
  if (cp < 0x20 || cp >= 0xE000 || !reloco::is_unicode_scalar(cp)) {
    return; // modifier keys alone, media keys, ...: nothing here
  }
  // Keys come as their unshifted character: Shift alone makes the capital, as typing would; with Ctrl or Alt the
  // plain letter and the modifiers are reported, as the other terminals' Ctrl and Alt combinations are.
  const bool chord = has(mods, modifiers::ctrl) || has(mods, modifiers::alt);
  if (!chord && has(mods, modifiers::shift) && cp >= U'a' && cp <= U'z') {
    cp = cp - U'a' + U'A';
  }
  (void)out.push(event::character(cp, chord ? mods : modifiers::none));
}

MICROVIEW_INLINE void ansi_input_decoder::finish_ss3(char final_byte, input_queue &out) noexcept {
  const key k = detail::ansi::letter_key(final_byte);
  if (k != key::none) {
    (void)out.push(event::key_press(k));
  }
}

MICROVIEW_INLINE void ansi_input_decoder::finish_csi(char final_byte, input_queue &out) noexcept {
  // Parameters: an optional private marker ('<', '?'), then numbers separated by ';'.
  std::size_t i = 0;
  const char marker = len_ > 0 && (seq_[0] == '<' || seq_[0] == '?') ? seq_[i++] : '\0';
  reloco::array<int, 4> p{};
  std::size_t count = 0;
  bool any = false;
  for (; i < len_; ++i) {
    const char c = seq_[i];
    if (c >= '0' && c <= '9') {
      if (count < p.size() && p[count] < 100000) {
        p[count] = p[count] * 10 + (c - '0');
      }
      any = true;
    } else if (c == ';') {
      ++count;
    }
  }
  if (any || count > 0) {
    ++count;
  }

  if (marker == '<' && (final_byte == 'M' || final_byte == 'm') && count >= 3) { // SGR mouse
    const int b = p[0];
    modifiers m = modifiers::none;
    if ((b & 4) != 0) {
      m = m | modifiers::shift;
    }
    if ((b & 8) != 0) {
      m = m | modifiers::alt;
    }
    if ((b & 16) != 0) {
      m = m | modifiers::ctrl;
    }
    const point pos{p[1] - 1, p[2] - 1};
    mouse_button button = mouse_button::none;
    if ((b & 64) != 0) {
      button = (b & 1) != 0 ? mouse_button::wheel_down : mouse_button::wheel_up;
    } else {
      switch (b & 3) {
      case 0:
        button = mouse_button::left;
        break;
      case 1:
        button = mouse_button::middle;
        break;
      case 2:
        button = mouse_button::right;
        break;
      default:
        break;
      }
    }
    const mouse_action action = final_byte == 'm' ? mouse_action::release
                                : (b & 32) != 0   ? mouse_action::move
                                                  : mouse_action::press;
    (void)out.push(event::mouse(action, button, pos, m));
    return;
  }
  if (marker == '?' && final_byte == 'c') { // primary device attributes: ? class ; feature ; feature ... c
    int value = 0;
    int index = 0; // the first is the terminal's class, the rest its features
    for (std::size_t j = 1; j <= len_; ++j) {
      if (j < len_ && seq_[j] >= '0' && seq_[j] <= '9') {
        value = value < 1000 ? (value * 10) + (seq_[j] - '0') : value;
      } else {
        reply_.sixel = reply_.sixel || (index > 0 && value == 4);
        value = 0;
        ++index;
      }
    }
    have_attributes_ = true;
    return;
  }
  if (marker != '\0') {
    return; // other private reports (focus, mode replies): not used yet
  }
  if (final_byte == 't' && count == 3 && p[0] == 6) { // CSI 6 ; height ; width t: a cell's pixels
    reply_.cell_pixels = {p[2], p[1]};
    return;
  }
  // Shift+F3 and friends are CSI 1;modifier R, the modifier 2 or more: row 1 at column 1 is a report.
  if (final_byte == 'R' && expected_reports_ > 0 && count == 2 && (p[0] > 1 || p[1] == 1) && p[1] > 0) {
    report_ = {p[1], p[0]};
    have_report_ = true;
    --expected_reports_;
    return;
  }
  if (final_byte == '~' && p[0] == 200) {
    state_ = state::paste; // bracketed paste: text until ESC [ 201 ~
    text_.clear();
    paste_match_ = 0;
    return;
  }
  if ((final_byte == 'I' || final_byte == 'O') && count == 0) {
    focus_gained_ = final_byte == 'I';
    (void)out.push(event::focus(final_byte == 'I'));
    return;
  }
  if (final_byte == 'u') {
    finish_kitty_key(p[0], detail::ansi::xterm_modifiers(count > 1 ? p[1] : 0), out);
    return;
  }
  if (final_byte == '~') {
    const key k = detail::ansi::tilde_key(p[0]);
    if (k != key::none) {
      (void)out.push(event::key_press(k, detail::ansi::xterm_modifiers(count > 1 ? p[1] : 0)));
    }
    return;
  }
  const key k = detail::ansi::letter_key(final_byte);
  if (k == key::back_tab) {
    (void)out.push(event::key_press(k, modifiers::shift));
  } else if (k != key::none) {
    (void)out.push(event::key_press(k, detail::ansi::xterm_modifiers(count > 1 ? p[1] : 0)));
  }
}

// ---- ansi_backend -----------------------------------------------------------------------------------------------

MICROVIEW_INLINE result<void> detail::ansi::backend_state::open() noexcept {
  if (open_) {
    return {};
  }
  open_ = true;
  if (is_inline()) {
    // Room for the rows from the cursor's line down: the screen scrolls if they do not fit below.
    writer_.raw("\x1b[?25l\x1b[0m\r");
    for (int i = 1; i < size_.height; ++i) {
      writer_.raw("\n");
    }
    origin_ = terminal_.height - size_.height; // until the terminal says
    request_origin(size_.height - 1);
    clear_screen_ = true; // the rows are erased by the first frame
  } else {
    if (options_.alternate_screen) {
      writer_.raw("\x1b[?1049h");
    }
    writer_.raw("\x1b[?25l\x1b[0m\x1b[2J");
  }
  if (options_.mouse) {
    writer_.raw("\x1b[?1000h\x1b[?1002h\x1b[?1006h"); // press/release, drag, SGR coordinates
    if (options_.pointer_motion) {
      writer_.raw("\x1b[?1003h"); // any motion: hover
    }
  }
  if (options_.bracketed_paste) {
    writer_.raw("\x1b[?2004h");
  }
  if (options_.focus_events || options_.osc52_read) {
    writer_.raw("\x1b[?1004h"); // focus reports: OSC 52 reading asks again on each focus-in
  }
  if (options_.kitty_keyboard) {
    writer_.raw("\x1b[>1u"); // push "disambiguate escape codes"; terminals without it ignore the sequence
  }
  writer_.reset_style();
  writer_.flush();
  if (options_.query_size) {
    request_size();
  }
  if (options_.osc52_read) {
    request_clipboard();
  }
  if (options_.probe_graphics) {
    // A 1x1 picture kitty checks and forgets (no reply from others), the cell size, then the device attributes,
    // which every terminal answers: their reply says all answers are in.
    writer_.raw("\x1b_Gi=31,s=1,v=1,a=q,t=d,f=24;AAAA\x1b\\\x1b[16t\x1b[c");
    writer_.flush();
    probing_ = true;
    decoder_.expect_apc(true);
  }
  if (const auto r = previous_.resize({}); !r) { // forces a full redraw
    return r;
  }
  return {};
}

MICROVIEW_INLINE void detail::ansi::backend_state::request_size() noexcept {
  // Save the cursor, go as far right and down as the terminal lets us, report where that is, restore.
  writer_.raw("\x1b"
              "7\x1b[999;999H\x1b[6n\x1b"
              "8");
  writer_.flush();
  expect_report(false);
}

MICROVIEW_INLINE void detail::ansi::backend_state::expect_report(bool origin) noexcept {
  if (reports_ >= 8) {
    return; // the terminal answers nothing, it seems: no more questions
  }
  if (origin) {
    report_kinds_ |= 1U << reports_;
  }
  ++reports_;
  decoder_.expect_cursor_report();
}

MICROVIEW_INLINE void detail::ansi::backend_state::request_origin(int row) noexcept {
  writer_.raw("\r\x1b[6n"); // the first column: the report cannot be mistaken for Shift+F3
  writer_.flush();
  asked_row_ = row; // frames drawn before the answer move the cursor, not where it was asked from
  expect_report(true);
}

MICROVIEW_INLINE void detail::ansi::backend_state::erase_rows(int origin) noexcept {
  for (int y = 0; y < size_.height; ++y) {
    writer_.move_to({0, origin + y});
    writer_.raw("\x1b[2K");
  }
}

MICROVIEW_INLINE void detail::ansi::backend_state::request_clipboard() noexcept {
  writer_.raw("\x1b]52;c;?\x1b\\");
  writer_.flush();
}

MICROVIEW_INLINE bool detail::ansi::backend_state::read_clipboard(const reloco::sink &out) noexcept {
  if (!have_clipboard_cache_) {
    return false;
  }
  out.write(clipboard_cache_.empty() ? string_view() : string_view(clipboard_cache_.data(), clipboard_cache_.size()));
  return true;
}

MICROVIEW_INLINE void detail::ansi::backend_state::take_decoder_text() noexcept {
  input_queue &out = queue_;
  if (decoder_.take_paste()) {
    decoder_.move_text_to(clipboard_cache_);
    have_clipboard_cache_ = true;
    (void)out.push(event::make_command(commands::paste)); // the focused editor pastes it, as it would Ctrl+V
  }
  if (decoder_.take_clipboard()) {
    decoder_.move_text_to(clipboard_cache_);
    have_clipboard_cache_ = true;
  }
  if (decoder_.take_focus_gained() && options_.osc52_read) {
    request_clipboard(); // something else may have been copied meanwhile
  }
}

MICROVIEW_INLINE void detail::ansi::backend_state::set_clipboard(string_view text) noexcept {
  have_clipboard_cache_ = false; // the program's own copy is newer than the terminal's
  if (!options_.osc52_clipboard || !open_) {
    return;
  }
  constexpr string_view digits = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  writer_.raw("\x1b]52;c;");
  for (std::size_t i = 0; i < text.size(); i += 3) {
    const std::size_t n = text.size() - i < 3 ? text.size() - i : 3;
    std::uint32_t v = 0;
    for (std::size_t j = 0; j < 3; ++j) {
      v = (v << 8U) | (j < n ? static_cast<unsigned char>(text[i + j]) : 0U);
    }
    reloco::array<char, 4> quad{};
    for (std::size_t j = 0; j < 4; ++j) {
      quad[j] = j <= n ? digits[(v >> (18U - 6U * j)) & 0x3FU] : '=';
    }
    writer_.raw(string_view(quad.data(), quad.size()));
  }
  writer_.raw("\x1b\\");
  writer_.flush();
}

MICROVIEW_INLINE void detail::ansi::backend_state::close() noexcept {
  if (!open_) {
    return;
  }
  if (options_.graphics == graphics_protocol::kitty) {
    writer_.raw("\x1b_Ga=d,d=A,q=2\x1b\\"); // every picture, and its placements
  }
  images_.clear();
  shown_.clear();
  open_ = false;
  if (options_.kitty_keyboard) {
    writer_.raw("\x1b[<u");
  }
  if (options_.focus_events || options_.osc52_read) {
    writer_.raw("\x1b[?1004l");
  }
  if (options_.bracketed_paste) {
    writer_.raw("\x1b[?2004l");
  }
  if (options_.mouse) {
    writer_.raw("\x1b[?1003l\x1b[?1006l\x1b[?1002l\x1b[?1000l");
  }
  writer_.raw("\x1b[0m\x1b[?25h");
  if (is_inline()) {
    writer_.reset_style();
    if (options_.inline_erase) {
      erase_rows(origin_);
      move({0, 0}); // the program's output, if any, goes where the rows were
    } else {
      move({0, size_.height - 1});
      writer_.raw("\r\n"); // below the last frame, scrolling if it was the last line
    }
  } else if (options_.alternate_screen) {
    writer_.raw("\x1b[?1049l");
  }
  writer_.flush();
}

MICROVIEW_INLINE result<void>
detail::ansi::backend_state::present(const screen_buffer &frame, reloco::optional<const link_table &> links) noexcept {
  point at{-1, -1}; // where the terminal's cursor is; unknown at first
  if (options_.synchronized_output) {
    writer_.raw("\x1b[?2026h"); // the terminal holds the frame until 2026l: no tearing
  }
  writer_.raw("\x1b[?25l");
  if (clear_screen_) {
    clear_screen_ = false;
    if (is_inline()) {
      writer_.raw("\x1b[0m");
      if (stale_origin_ >= 0) {
        erase_rows(stale_origin_); // drawn where the terminal said they were not
        stale_origin_ = -1;
      }
      erase_rows(origin_);
    } else {
      writer_.raw("\x1b[0m\x1b[2J");
    }
    writer_.reset_style();
    if (options_.graphics == graphics_protocol::kitty) {
      writer_.raw("\x1b_Ga=d,d=a,q=2\x1b\\"); // every placement goes, to be placed again
    }
    shown_.clear(); // sixels went with the cells
  }
  std::uint16_t link = 0; // the hyperlink the terminal is in, while options_.hyperlinks
  links = options_.hyperlinks ? links : reloco::nullopt;
  // Drawing changes this object, so the loop has the previous frame for itself.
  screen_buffer previous = std::exchange(previous_, screen_buffer(previous_.get_allocator()));
  for_each_change(previous, frame, [this, &at, &link, links](point p, const cell &c) noexcept {
    if (p != at) {
      move(p);
    }
    if (links && c.link != link) {
      link = c.link;
      write_link(link, links->at(link));
    }
    if (c.ch == image_placeholder) { // under a picture: blank, which the picture covers
      writer_.set_style({}, options_.colors);
      writer_.character(U' ', options_.unicode);
    } else {
      writer_.set_style(c.st, options_.colors);
      writer_.character(c.ch, options_.unicode);
    }
    at = {p.x + (c.width == 2 ? 2 : 1), p.y};
  });
  previous_ = std::move(previous);
  if (link != 0) {
    write_link(0, {}); // what is written next is no link
  }
  if (options_.graphics != graphics_protocol::none) {
    find_images(frame);
    show_images();
  }
  if (cursor_visible_ && frame.contains(cursor_)) {
    move(cursor_);
    writer_.raw("\x1b[?25h");
    parked_row_ = cursor_.y;
  } else if (is_inline()) {
    move({0, 0}); // a place known in the program's rows, to ask from after a resize
    parked_row_ = 0;
  }
  if (options_.synchronized_output) {
    writer_.raw("\x1b[?2026l");
  }
  writer_.flush();
  return previous_.assign(frame);
}

MICROVIEW_INLINE void detail::ansi::backend_state::write_link(std::uint16_t id, string_view uri) noexcept {
  if (id == 0 || uri.empty()) {
    writer_.raw("\x1b]8;;\x1b\\");
    return;
  }
  // The id keeps a link wrapped over several rows one link, for the terminal's hover underline.
  microfmt::format_to(writer_.as_sink(), "\x1b]8;id=mv{};", id);
  constexpr string_view hex = "0123456789ABCDEF";
  for (const char ch : uri) {
    const auto b = static_cast<unsigned char>(ch);
    if (b > 0x20U && b < 0x7FU) {
      writer_.raw(string_view(&ch, 1));
    } else { // controls (an ESC would end the sequence), spaces and UTF-8 go percent-encoded, as URIs carry them
      const reloco::array<char, 3> esc{{'%', hex[std::size_t{b} >> 4U], hex[std::size_t{b} & 0xFU]}};
      writer_.raw(string_view(esc.data(), esc.size()));
    }
  }
  writer_.raw("\x1b\\");
}

// ---- pictures ----------------------------------------------------------------------------------------------------

namespace detail::ansi {

// The 6x6x6 color cube entry nearest to @p p (0xAARRGGBB).
[[nodiscard]] constexpr std::size_t cube_index(std::uint32_t p) noexcept {
  return (std::size_t{cube_level(static_cast<std::uint8_t>((p >> 16U) & 0xFFU))} * 36) +
         (std::size_t{cube_level(static_cast<std::uint8_t>((p >> 8U) & 0xFFU))} * 6) +
         cube_level(static_cast<std::uint8_t>(p & 0xFFU));
}

using color_set = reloco::array<std::uint8_t, 27>; // a bit for each of the 216 cube colors

constexpr void add_color(color_set &s, std::size_t i) noexcept {
  s[i / 8] = static_cast<std::uint8_t>(s[i / 8] | (1U << (i % 8)));
}
[[nodiscard]] constexpr bool has_color(const color_set &s, std::size_t i) noexcept {
  return ((static_cast<unsigned>(s[i / 8]) >> (i % 8U)) & 1U) != 0;
}

// The pixels of a rectangle of a picture's cells, scaled to the cells' pixels.
class RELOCO_POINTER sixel_source {
public:
  sixel_source(const image_entry &e RELOCO_LIFETIMEBOUND, const image_area &a, extent cell_px) noexcept
      : image_(e.image), x0_(std::int64_t{a.column} * cell_px.width), y0_(std::int64_t{a.row} * cell_px.height),
        span_x_(std::int64_t{e.cells.width} * cell_px.width), span_y_(std::int64_t{e.cells.height} * cell_px.height),
        width_(a.screen.width * cell_px.width), height_(a.screen.height * cell_px.height) {}

  [[nodiscard]] int width() const noexcept { return width_; }
  [[nodiscard]] int height() const noexcept { return height_; }
  // The pixel at @p x, @p y; false when it is transparent.
  [[nodiscard]] bool pixel(int x, int y, std::uint32_t &out) const noexcept {
    out = image_.sample(x0_ + x, span_x_, y0_ + y, span_y_);
    return (out >> 24U) >= 128U;
  }

private:
  const pixmap &image_;
  std::int64_t x0_{0};
  std::int64_t y0_{0};
  std::int64_t span_x_{0};
  std::int64_t span_y_{0};
  int width_{0};
  int height_{0};
};

inline void sixel_run(ansi_writer &out, char six, int n) noexcept {
  if (n > 3) {
    microfmt::format_to(out.as_sink(), "!{}", n);
    out.raw(string_view(&six, 1));
    return;
  }
  for (int i = 0; i < n; ++i) {
    out.raw(string_view(&six, 1));
  }
}

// Writes the pixels of @p src as one sixel image, in the colors of the cube, leaving transparent pixels alone.
inline void write_sixel(ansi_writer &out, const sixel_source &src) noexcept {
  color_set used{};
  std::uint32_t p = 0;
  for (int y = 0; y < src.height(); ++y) {
    for (int x = 0; x < src.width(); ++x) {
      if (src.pixel(x, y, p)) {
        add_color(used, cube_index(p));
      }
    }
  }
  microfmt::format_to(out.as_sink(), "\x1bP0;1;0q\"1;1;{};{}", src.width(), src.height());
  for (std::size_t i = 0; i < 216; ++i) {
    if (has_color(used, i)) {
      const auto percent = [](std::size_t level) noexcept {
        return int{cube_value(static_cast<std::uint8_t>(level % 6))} * 100 / 255;
      };
      microfmt::format_to(out.as_sink(), "#{};2;{};{};{}", i, percent(i / 36), percent((i / 6) % 6), percent(i % 6));
    }
  }
  for (int band = 0; band < src.height(); band += 6) {
    color_set here{};
    for (int y = band; y < band + 6 && y < src.height(); ++y) {
      for (int x = 0; x < src.width(); ++x) {
        if (src.pixel(x, y, p)) {
          add_color(here, cube_index(p));
        }
      }
    }
    for (std::size_t i = 0; i < 216; ++i) {
      if (!has_color(here, i)) {
        continue;
      }
      microfmt::format_to(out.as_sink(), "#{}", i);
      char run = 0;
      int count = 0;
      for (int x = 0; x < src.width(); ++x) {
        unsigned bits = 0;
        for (int k = 0; k < 6 && band + k < src.height(); ++k) {
          if (src.pixel(x, band + k, p) && cube_index(p) == i) {
            bits |= 1U << to_size(k);
          }
        }
        const char six = static_cast<char>((63U + bits) & 0x7FU); // bits: six of them
        if (six != run && count > 0) {
          sixel_run(out, run, count);
          count = 0;
        }
        run = six;
        ++count;
      }
      sixel_run(out, run, count);
      out.raw("$");
    }
    out.raw("-");
  }
  out.raw("\x1b\\");
}

} // namespace detail::ansi

MICROVIEW_INLINE std::uint32_t detail::ansi::backend_state::attach_image(const pixmap &image, extent cells) noexcept {
  if ((options_.graphics != graphics_protocol::kitty && options_.graphics != graphics_protocol::sixel) || !open_ ||
      !detail::image_table<16>::fits(image, cells)) {
    return 0;
  }
  if (const std::uint32_t oldest = images_.oldest_if_full(); oldest != 0) {
    release_image(oldest);
  }
  const std::uint32_t id = images_.add(image, cells);
  if (options_.graphics == graphics_protocol::kitty) {
    if (const reloco::optional<const detail::ansi::image_entry &> e = images_.find(id)) {
      send_kitty(*e);
    }
  }
  return id;
}

MICROVIEW_INLINE void detail::ansi::backend_state::release_image(std::uint32_t id) noexcept {
  if (images_.remove(id) && options_.graphics == graphics_protocol::kitty && open_) {
    microfmt::format_to(writer_.as_sink(), "\x1b_Ga=d,d=I,i={},q=2\x1b\\", id); // its placements too
  }
  shown_.retain([id](const detail::ansi::image_area &a) noexcept { return a.id != id; });
}

MICROVIEW_INLINE void detail::ansi::backend_state::send_kitty(const detail::ansi::image_entry &e) noexcept {
  // RGBA bytes, in base64, in chunks of at most 4096 characters.
  constexpr std::size_t chunk = 4096;
  constexpr std::size_t group_pixels = 12; // 48 bytes: 64 characters, no padding but at the end
  const std::size_t pixels = to_size(e.image.width) * to_size(e.image.height);
  const std::size_t total = reloco::base64_encoded_size(pixels * 4);
  std::size_t written = 0;
  reloco::array<std::byte, group_pixels * 4> bytes{};
  reloco::array<char, (group_pixels * 4 / 3) * 4> chars{};
  for (std::size_t first = 0; first < pixels; first += group_pixels) {
    if (written % chunk == 0) {
      if (written != 0) {
        writer_.raw("\x1b\\");
      }
      const int more = total - written > chunk ? 1 : 0;
      if (written == 0) {
        microfmt::format_to(writer_.as_sink(), "\x1b_Ga=t,f=32,s={},v={},i={},q=2,m={};", e.image.width, e.image.height,
                            e.id, more);
      } else {
        microfmt::format_to(writer_.as_sink(), "\x1b_Gm={};", more);
      }
    }
    const std::size_t n = pixels - first < group_pixels ? pixels - first : group_pixels;
    for (std::size_t i = 0; i < n; ++i) {
      const std::uint32_t p = e.image.pixels[first + i];
      bytes[(i * 4) + 0] = static_cast<std::byte>((p >> 16U) & 0xFFU);
      bytes[(i * 4) + 1] = static_cast<std::byte>((p >> 8U) & 0xFFU);
      bytes[(i * 4) + 2] = static_cast<std::byte>(p & 0xFFU);
      bytes[(i * 4) + 3] = static_cast<std::byte>((p >> 24U) & 0xFFU);
    }
    const result<std::size_t> made = reloco::base64_encode(bytes.as_span().first_chunks(n, 4), chars.as_span());
    const std::size_t len = made ? *made : 0;
    writer_.raw(string_view(reloco::span<const char>(chars).first(len)));
    written += len;
  }
  writer_.raw("\x1b\\");
}

MICROVIEW_INLINE void detail::ansi::backend_state::find_images(const screen_buffer &frame) noexcept {
  found_.clear();
  if (images_.empty()) {
    return;
  }
  const extent s = frame.size();
  for (int y = 0; y < s.height; ++y) {
    for (int x = 0; x < s.width;) {
      image_spot first;
      if (!is_image_cell(frame.at({x, y}), first) || !images_.find(first.id)) {
        ++x;
        continue;
      }
      // The run along the row: the same picture's next cells, one after another.
      int n = 1;
      image_spot next;
      while (x + n < s.width && is_image_cell(frame.at({x + n, y}), next) && next.id == first.id &&
             next.row == first.row && next.column == first.column + n) {
        ++n;
      }
      // Onto the area above, if it is the same columns of the row before; else an area of its own.
      bool joined = false;
      for (detail::ansi::image_area &a : found_) {
        if (a.id == first.id && a.screen.x == x && a.screen.width == n && a.screen.bottom() == y &&
            a.column == first.column && a.row + a.screen.height == first.row) {
          ++a.screen.height;
          joined = true;
          break;
        }
      }
      if (!joined && !found_.try_push_back({first.id, {x, y, n, 1}, first.column, first.row})) {
        return; // out of memory: what was found shows
      }
      x += n;
    }
  }
}

MICROVIEW_INLINE void detail::ansi::backend_state::show_images() noexcept {
  const auto same_areas = [this](std::uint32_t id) noexcept {
    std::size_t a = 0;
    std::size_t b = 0;
    for (;;) {
      while (a < shown_.size() && shown_[a].id != id) {
        ++a;
      }
      while (b < found_.size() && found_[b].id != id) {
        ++b;
      }
      if (a == shown_.size() || b == found_.size()) {
        return a == shown_.size() && b == found_.size();
      }
      if (!(shown_[a] == found_[b])) {
        return false;
      }
      ++a;
      ++b;
    }
  };
  if (options_.graphics == graphics_protocol::kitty) {
    for (const detail::ansi::image_entry &e : images_.entries()) {
      if (e.id == 0 || same_areas(e.id)) {
        continue;
      }
      // Placed again where it is now, cut to each area: placements are over the text, not in its cells.
      bool placed = false;
      for (const detail::ansi::image_area &a : shown_) {
        placed = placed || a.id == e.id;
      }
      if (placed) {
        microfmt::format_to(writer_.as_sink(), "\x1b_Ga=d,d=i,i={},q=2\x1b\\", e.id);
      }
      int placement = 0;
      for (const detail::ansi::image_area &a : found_) {
        if (a.id != e.id) {
          continue;
        }
        const auto from = [](int cell, int cells, int pixels) noexcept {
          return reloco::checked_cast<int>(std::int64_t{cell} * pixels / cells).unwrap_or(0);
        };
        const int x = from(a.column, e.cells.width, e.image.width);
        const int y = from(a.row, e.cells.height, e.image.height);
        const int w = from(a.column + a.screen.width, e.cells.width, e.image.width) - x;
        const int h = from(a.row + a.screen.height, e.cells.height, e.image.height) - y;
        writer_.move_to(on_screen(a.screen.origin()));
        microfmt::format_to(writer_.as_sink(), "\x1b_Ga=p,i={},p={},x={},y={},w={},h={},c={},r={},C=1,q=2\x1b\\", e.id,
                            ++placement, x, y, w > 0 ? w : 1, h > 0 ? h : 1, a.screen.width, a.screen.height);
      }
    }
  } else {
    // Sixels are drawn into the cells: each area not drawn there last frame is drawn. Not on the last row, where
    // the terminal would scroll the screen for the band below it.
    for (const detail::ansi::image_area &a : found_) {
      bool shown = false;
      for (const detail::ansi::image_area &b : shown_) {
        shown = shown || a == b;
      }
      const reloco::optional<const detail::ansi::image_entry &> e = images_.find(a.id);
      detail::ansi::image_area cut = a;
      if (cut.screen.bottom() >= size_.height) {
        cut.screen.height = size_.height - 1 - cut.screen.y;
      }
      if (shown || !e || cut.screen.height <= 0) {
        continue;
      }
      writer_.move_to(on_screen(cut.screen.origin()));
      detail::ansi::write_sixel(writer_, detail::ansi::sixel_source(*e, cut, options_.cell_pixels));
    }
    writer_.reset_style();
  }
  std::swap(shown_, found_);
}

MICROVIEW_INLINE result<bool> detail::ansi::backend_state::poll_event(event &out, int timeout_ms) noexcept {
  // Values, not the result copied: gcc 11 and 12 copy a result<bool> through its converting constructor, which
  // reads the bool from `operator bool` (has a value), so false would come back true.
  for (;;) {
    const result<bool> r = poll_terminal(out, timeout_ms);
    if (!r) {
      return reloco::unexpected(r.error());
    }
    if (!*r) {
      return false;
    }
    if (out.kind != event_kind::mouse || !is_inline()) {
      return true;
    }
    out.pos.y -= origin_; // the decoder's are the screen's
    if (out.pos.y >= 0 && out.pos.y < size_.height) {
      return true;
    }
    timeout_ms = 0; // above or below the program's rows: not its; whatever else came
  }
}

MICROVIEW_INLINE result<bool> detail::ansi::backend_state::poll_terminal(event &out, int timeout_ms) noexcept {
  // May return false before the timeout when input arrived that made no event (a focus report, for instance):
  // callers poll in a loop anyway. A zero timeout never turns half a sequence into keys: only a poll that waited for
  // the rest (or expire_pending_input, from a reactor's timer) does, so a sequence split across reads stays whole.
  reloco::array<char, 256> buf{};
  while (!queue_.pop(out)) {
    int wait = timeout_ms;
    if (decoder_.pending() && (wait < 0 || wait > options_.escape_timeout_ms)) {
      wait = options_.escape_timeout_ms; // the rest of a sequence comes at once, or it was a lone ESC
    }
    auto n = in_.read(buf.as_span(), wait);
    if (!n) {
      return reloco::unexpected(n.error());
    }
    if (*n == 0 && (!decoder_.pending() || wait == 0)) {
      return false;
    }
    if (*n == 0) {
      decoder_.flush(queue_);
      return queue_.pop(out);
    }
    for (std::size_t i = 0; i < *n; ++i) {
      decoder_.feed(buf[i], queue_);
      take_decoder_text();
      point reported;
      if (decoder_.take_cursor_report(reported)) { // the resize goes in order with the keys around it
        const bool origin = (report_kinds_ & 1U) != 0;
        report_kinds_ >>= 1U;
        reports_ = reports_ > 0 ? reports_ - 1U : 0U;
        if (origin) {
          take_origin(reported.y - 1 - asked_row_);
        } else {
          set_size({reported.x, reported.y});
        }
      }
      if (terminal_reply reply; decoder_.take_device_attributes(reply)) {
        take_probe_answer(reply);
      }
    }
    if (queue_.empty() && !decoder_.pending()) {
      return false;
    }
  }
  return true;
}

MICROVIEW_INLINE void detail::ansi::backend_state::expire_pending_input() noexcept {
  if (decoder_.pending()) {
    decoder_.flush(queue_);
  }
}

MICROVIEW_INLINE void detail::ansi::backend_state::set_size(extent s) noexcept {
  if (s == terminal_) {
    return;
  }
  terminal_ = s;
  size_ = area_of(s);
  clear_screen_ = open_;
  (void)previous_.resize({}); // the terminal may have reflowed: redraw everything
  if (is_inline()) {
    take_origin(origin_); // clamped to the new height
    if (open_) {
      request_origin(parked_row_); // the reflow may have moved the rows
    }
  }
  (void)queue_.push(event::resized(size_));
}

MICROVIEW_INLINE void detail::ansi::backend_state::take_origin(int row) noexcept {
  const int last = terminal_.height - size_.height;
  row = row < 0 ? 0 : (row > last ? last : row);
  if (row == origin_) {
    return;
  }
  if (open_ && stale_origin_ < 0) {
    stale_origin_ = origin_; // what was drawn there goes with the next frame
  }
  origin_ = row;
  clear_screen_ = open_;
  moved_ = open_;
  (void)previous_.resize({});
}

MICROVIEW_INLINE void detail::ansi::backend_state::take_probe_answer(const terminal_reply &reply) noexcept {
  if (!probing_) {
    return; // device attributes nobody asked for here
  }
  probing_ = false;
  decoder_.expect_apc(false);
  if (reply.cell_pixels.width > 0 && reply.cell_pixels.height > 0) {
    options_.cell_pixels = reply.cell_pixels;
  }
  if (options_.graphics == graphics_protocol::none) {
    options_.graphics = reply.kitty_graphics ? graphics_protocol::kitty
                        : reply.sixel        ? graphics_protocol::sixel
                                             : graphics_protocol::none;
  }
}

MICROVIEW_INLINE capabilities detail::ansi::backend_state::caps() const noexcept {
  return {options_.colors, options_.unicode, options_.mouse, options_.graphics};
}

MICROVIEW_INLINE extent detail::ansi::backend_state::cell_pixels() const noexcept { return options_.cell_pixels; }

MICROVIEW_INLINE void detail::ansi::backend_state::show_cursor(point p) noexcept {
  cursor_ = p;
  cursor_visible_ = true;
}

MICROVIEW_INLINE int detail::ansi::backend_state::pending_input_timeout_ms() const noexcept {
  return decoder_.pending() ? options_.escape_timeout_ms : -1;
}

MICROVIEW_INLINE void detail::ansi::backend_state::refresh_size() noexcept {
  if (options_.query_size) {
    request_size();
  }
}

} // namespace microview
