// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#pragma once

#include "testing.hpp"

#include <reloco/array.hpp>
#include <reloco/int_ops.hpp>
#include <reloco/utf.hpp>

namespace microview {

namespace detail::testing {

struct RELOCO_POINTER named_key {
  string_view name{};
  key code{key::none};
};

inline constexpr reloco::array<named_key, 29> key_names{{
    {"enter", key::enter},
    {"esc", key::escape},
    {"escape", key::escape},
    {"tab", key::tab},
    {"backtab", key::back_tab},
    {"backspace", key::backspace},
    {"insert", key::insert},
    {"delete", key::del},
    {"del", key::del},
    {"home", key::home},
    {"end", key::end},
    {"pgup", key::page_up},
    {"pgdn", key::page_down},
    {"up", key::up},
    {"down", key::down},
    {"left", key::left},
    {"right", key::right},
    {"f1", key::f1},
    {"f2", key::f2},
    {"f3", key::f3},
    {"f4", key::f4},
    {"f5", key::f5},
    {"f6", key::f6},
    {"f7", key::f7},
    {"f8", key::f8},
    {"f9", key::f9},
    {"f10", key::f10},
    {"f11", key::f11},
    {"menu", key::menu},
}};

[[nodiscard]] inline bool is_space(char c) noexcept { return c == ' ' || c == '\t' || c == '\r'; }

[[nodiscard]] inline string_view trim(string_view s RELOCO_LIFETIMEBOUND) noexcept {
  std::size_t b = 0;
  while (b < s.size() && is_space(s[b])) {
    ++b;
  }
  std::size_t e = s.size();
  while (e > b && is_space(s[e - 1])) {
    --e;
  }
  return s.substr(b, e - b);
}

// Splits off the first word of @p s (after leading spaces); @p s keeps the rest.
[[nodiscard]] inline string_view next_word(string_view &s) noexcept {
  const string_view in = s; // the word views the text, not the variable that moves on
  std::size_t b = 0;
  while (b < in.size() && is_space(in[b])) {
    ++b;
  }
  std::size_t e = b;
  while (e < in.size() && !is_space(in[e])) {
    ++e;
  }
  s = in.substr(e);
  return in.substr(b, e - b);
}

[[nodiscard]] inline reloco::optional<int> parse_number(string_view s) noexcept {
  if (s.empty() || s.size() > 9) {
    return reloco::nullopt;
  }
  int v = 0;
  for (const char c : s) {
    if (c < '0' || c > '9') {
      return reloco::nullopt;
    }
    v = v * 10 + (c - '0');
  }
  return v;
}

// Reads the X Y after a mouse command.
[[nodiscard]] inline reloco::optional<point> parse_point(string_view &rest) noexcept {
  const reloco::optional<int> x = parse_number(next_word(rest));
  const reloco::optional<int> y = parse_number(next_word(rest));
  if (!x.has_value() || !y.has_value()) {
    return reloco::nullopt;
  }
  return point{*x, *y};
}

[[nodiscard]] inline reloco::optional<event> parse_key(string_view word) noexcept {
  modifiers mods = modifiers::none;
  for (;;) {
    if (word.substr(0, 5) == "ctrl+" && word.size() > 5) {
      mods = mods | modifiers::ctrl;
      word = word.substr(5);
    } else if (word.substr(0, 4) == "alt+" && word.size() > 4) {
      mods = mods | modifiers::alt;
      word = word.substr(4);
    } else if (word.substr(0, 6) == "shift+" && word.size() > 6) {
      mods = mods | modifiers::shift;
      word = word.substr(6);
    } else {
      break;
    }
  }
  if (word == "space") {
    return event::character(U' ', mods);
  }
  if (word == "f12") {
    return event::key_press(key::f12, mods);
  }
  for (const named_key &k : key_names) {
    if (k.name == word) {
      return event::key_press(k.code, mods);
    }
  }
  if (!word.empty()) {
    const reloco::utf_decoded d = reloco::decode_utf8(word, 0);
    if (d.valid && d.length == word.size()) {
      return event::character(d.code_point, mods);
    }
  }
  return reloco::nullopt;
}

// Parses @p line, calling @p f per event when @p emit; the result says whether it parsed.
[[nodiscard]] inline result<void> parse(string_view line, reloco::function_ref<void(const event &)> f,
                                        bool emit) noexcept {
  const auto bad = []() noexcept { return result<void>(reloco::unexpected(reloco::error::invalid_argument)); };
  string_view rest = line;
  const string_view verb = next_word(rest);
  if (verb.empty() || verb[0] == '#') {
    return {};
  }
  if (verb == "type") {
    const string_view text = rest.empty() ? rest : rest.substr(1); // one space after the verb
    for (std::size_t i = 0; i < text.size();) {
      const reloco::utf_decoded d = reloco::decode_utf8(text, i);
      if (!d.valid) {
        return bad();
      }
      if (emit) {
        f(event::character(d.code_point));
      }
      i += d.length;
    }
    return {};
  }
  if (verb == "key") {
    bool any = false;
    for (string_view word = next_word(rest); !word.empty(); word = next_word(rest)) {
      const reloco::optional<event> k = parse_key(word);
      if (!k.has_value()) {
        return bad();
      }
      any = true;
      if (emit) {
        f(*k);
      }
    }
    return any ? result<void>{} : bad();
  }
  if (verb == "click" || verb == "rclick" || verb == "mclick") {
    const reloco::optional<point> p = parse_point(rest);
    if (!p.has_value() || !trim(rest).empty()) {
      return bad();
    }
    const mouse_button b =
        verb == "click" ? mouse_button::left : (verb == "rclick" ? mouse_button::right : mouse_button::middle);
    if (emit) {
      f(event::mouse(mouse_action::press, b, *p));
      f(event::mouse(mouse_action::release, b, *p));
    }
    return {};
  }
  if (verb == "press" || verb == "release" || verb == "move") {
    const reloco::optional<point> p = parse_point(rest);
    if (!p.has_value() || !trim(rest).empty()) {
      return bad();
    }
    const mouse_action a =
        verb == "press" ? mouse_action::press : (verb == "release" ? mouse_action::release : mouse_action::move);
    if (emit) {
      f(event::mouse(a, mouse_button::left, *p));
    }
    return {};
  }
  if (verb == "drag") {
    const reloco::optional<point> from = parse_point(rest);
    const reloco::optional<point> to = parse_point(rest);
    if (!from.has_value() || !to.has_value() || !trim(rest).empty()) {
      return bad();
    }
    if (emit) {
      f(event::mouse(mouse_action::press, mouse_button::left, *from));
      f(event::mouse(mouse_action::move, mouse_button::left, *to));
      f(event::mouse(mouse_action::release, mouse_button::left, *to));
    }
    return {};
  }
  if (verb == "wheel") {
    const string_view dir = next_word(rest);
    const reloco::optional<point> p = parse_point(rest);
    if ((dir != "up" && dir != "down") || !p.has_value() || !trim(rest).empty()) {
      return bad();
    }
    if (emit) {
      f(event::mouse(mouse_action::press, dir == "up" ? mouse_button::wheel_up : mouse_button::wheel_down, *p));
    }
    return {};
  }
  if (verb == "command") {
    const reloco::optional<int> c = parse_number(next_word(rest));
    if (!c.has_value() || !trim(rest).empty()) {
      return bad();
    }
    if (emit) {
      f(event::make_command(reloco::checked_cast<command_id>(*c).unwrap_or(0)));
    }
    return {};
  }
  if (verb == "wait" || verb == "resize") {
    return reloco::unexpected(reloco::error::unsupported_operation);
  }
  return bad();
}

inline void write_number(const reloco::sink &out, int v) noexcept {
  reloco::array<char, 12> digits{};
  std::size_t n = 0;
  unsigned u = reloco::checked_cast<unsigned>(v).unwrap_or(0U);
  do {
    digits[n++] = static_cast<char>('0' + u % 10U);
    u /= 10U;
  } while (u != 0U && n < digits.size());
  while (n > 0) {
    out.put(digits[--n]);
  }
}

inline void write_point(const reloco::sink &out, point p) noexcept {
  out.put(' ');
  write_number(out, p.x);
  out.put(' ');
  write_number(out, p.y);
}

inline void write_utf8(const reloco::sink &out, char32_t ch) noexcept {
  const reloco::utf8_encoded e = reloco::encode_utf8(ch);
  out.write(e.view());
}

} // namespace detail::testing

MICROVIEW_INLINE void write_screen(const screen_buffer &frame, const reloco::sink &out) noexcept {
  const extent size = frame.size();
  for (int y = 0; y < size.height; ++y) {
    int spaces = 0; // held back until something follows them
    for (int x = 0; x < size.width; ++x) {
      const cell &c = frame.at({x, y});
      if (c.width == 0) {
        continue;
      }
      if (c.ch == U' ') {
        ++spaces;
        continue;
      }
      for (; spaces > 0; --spaces) {
        out.put(' ');
      }
      detail::testing::write_utf8(out, c.ch);
    }
    out.put('\n');
  }
}

MICROVIEW_INLINE int first_screen_difference(const screen_buffer &frame, string_view expected) noexcept {
  const extent size = frame.size();
  for (int y = 0; y < size.height; ++y) {
    const std::size_t nl = expected.find('\n');
    const string_view line = nl == string_view::npos ? expected : expected.substr(0, nl);
    expected = nl == string_view::npos ? string_view() : expected.substr(nl + 1);
    std::size_t i = 0;
    bool same = true;
    for (int x = 0; x < size.width && same; ++x) {
      const cell &c = frame.at({x, y});
      if (c.width == 0) {
        continue;
      }
      char32_t want = U' ';
      if (i < line.size()) {
        const reloco::utf_decoded d = reloco::decode_utf8(line, i);
        want = d.valid ? d.code_point : U'�';
        i += d.length;
      }
      same = c.ch == want || (want == U'\r' && c.ch == U' ');
    }
    for (; same && i < line.size(); ++i) {
      same = detail::testing::is_space(line[i]);
    }
    if (!same) {
      return y;
    }
  }
  return detail::testing::trim(expected).find_first_not_of("\n\r \t") == string_view::npos ? -1 : size.height;
}

MICROVIEW_INLINE result<void> parse_script_line(string_view line,
                                                reloco::function_ref<void(const event &)> f) noexcept {
  if (const result<void> ok = detail::testing::parse(line, f, false); !ok) {
    return ok;
  }
  return detail::testing::parse(line, f, true);
}

MICROVIEW_INLINE result<void> run_input_script(application &app, memory_backend &screen, string_view script,
                                               std::size_t &failed_line) noexcept {
  failed_line = 0;
  std::size_t number = 0;
  while (!script.empty()) {
    ++number;
    const std::size_t nl = script.find('\n');
    const string_view line = nl == string_view::npos ? script : script.substr(0, nl);
    script = nl == string_view::npos ? string_view() : script.substr(nl + 1);
    string_view rest = line;
    const string_view verb = detail::testing::next_word(rest);
    if (verb == "wait" || verb == "resize") {
      const reloco::optional<int> a = detail::testing::parse_number(detail::testing::next_word(rest));
      const reloco::optional<int> b =
          verb == "resize" ? detail::testing::parse_number(detail::testing::next_word(rest)) : reloco::optional<int>(0);
      if (!a.has_value() || !b.has_value() || !detail::testing::trim(rest).empty()) {
        failed_line = number;
        return reloco::unexpected(reloco::error::invalid_argument);
      }
      if (verb == "wait") {
        screen.set_now_ms(screen.now_ms() + reloco::checked_cast<std::uint64_t>(*a).unwrap_or(0));
      } else {
        screen.resize({*a, *b});
      }
    } else {
      result<void> pumped{};
      const auto send = [&app, &screen, &pumped](const event &e) noexcept {
        if (!screen.push(e)) { // the queue is full: let the application take what is there
          if (pumped) {
            const result<std::size_t> r = app.pump();
            pumped = r ? result<void>{} : result<void>(reloco::unexpected(r.error()));
          }
          (void)screen.push(e);
        }
      };
      const result<void> parsed = parse_script_line(line, send);
      if (!parsed) {
        failed_line = number;
        return parsed;
      }
      if (!pumped) {
        failed_line = number;
        return pumped;
      }
    }
    if (const result<std::size_t> r = app.pump(); !r) {
      failed_line = number;
      return reloco::unexpected(r.error());
    }
  }
  return {};
}

MICROVIEW_INLINE bool record_event(const event &e, const reloco::sink &out) noexcept {
  using detail::testing::write_point;
  switch (e.kind) {
  case event_kind::key: {
    if (e.code == key::character && e.mods == modifiers::none && e.ch != U' ') {
      out.write("type ");
      detail::testing::write_utf8(out, e.ch);
      out.put('\n');
      return true;
    }
    out.write("key ");
    if (has(e.mods, modifiers::ctrl)) {
      out.write("ctrl+");
    }
    if (has(e.mods, modifiers::alt)) {
      out.write("alt+");
    }
    if (has(e.mods, modifiers::shift)) {
      out.write("shift+");
    }
    if (e.code == key::character) {
      if (e.ch == U' ') {
        out.write("space");
      } else {
        detail::testing::write_utf8(out, e.ch);
      }
    } else if (e.code == key::f12) {
      out.write("f12");
    } else {
      string_view name = "esc";
      for (const detail::testing::named_key &k : detail::testing::key_names) {
        if (k.code == e.code) {
          name = k.name;
          break;
        }
      }
      out.write(name);
    }
    out.put('\n');
    return true;
  }
  case event_kind::mouse:
    if (e.button == mouse_button::wheel_up || e.button == mouse_button::wheel_down) {
      out.write(e.button == mouse_button::wheel_up ? "wheel up" : "wheel down");
    } else if (e.button == mouse_button::right || e.button == mouse_button::middle) {
      if (e.action != mouse_action::press) {
        return true; // the click was written at the press
      }
      out.write(e.button == mouse_button::right ? "rclick" : "mclick");
    } else if (e.action == mouse_action::press) {
      out.write("press");
    } else if (e.action == mouse_action::release) {
      out.write("release");
    } else {
      out.write("move");
    }
    write_point(out, e.pos);
    out.put('\n');
    return true;
  case event_kind::resize:
    out.write("resize");
    write_point(out, {e.size.width, e.size.height});
    out.put('\n');
    return true;
  case event_kind::command:
    out.write("command ");
    detail::testing::write_number(out, reloco::checked_cast<int>(e.command).unwrap_or(0));
    out.put('\n');
    return true;
  case event_kind::none:
  case event_kind::focus:
    return false; // nothing a script can say
  }
  return false;
}

MICROVIEW_INLINE void recording_backend::append(string_view text) noexcept {
  if (!complete_) {
    return;
  }
  if (!script_.try_reserve(script_.size() + text.size())) {
    complete_ = false;
    return;
  }
  for (const char c : text) {
    (void)script_.try_push_back(c);
  }
}

MICROVIEW_INLINE void recording_backend::record(const event &e) noexcept {
  if (e.kind == event_kind::key && e.code == key::character && e.mods == modifiers::none) {
    if (!typing_) {
      append("type ");
      typing_ = true;
    }
    const reloco::utf8_encoded enc = reloco::encode_utf8(e.ch);
    append(enc.view());
    return;
  }
  if (typing_) {
    append("\n");
    typing_ = false;
  }
  reloco::sink into;
  into.ctx = this;
  into.write_fn = [](void *ctx, string_view sv) noexcept { static_cast<recording_backend *>(ctx)->append(sv); };
  (void)record_event(e, into);
}

MICROVIEW_INLINE result<bool> recording_backend::poll_event(event &out, int timeout_ms) noexcept {
  const result<bool> got = inner_.poll_event(out, timeout_ms);
  if (!got) { // values, not got copied: gcc 11 and 12 may copy a result<bool> through its converting constructor
    return reloco::unexpected(got.error());
  }
  if (*got) {
    record(out);
  }
  return *got;
}

MICROVIEW_INLINE bool recording_backend::notify_input(input_notify notify) noexcept {
  return inner_.notify_input(std::move(notify));
}

} // namespace microview
