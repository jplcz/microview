// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#pragma once

#include "key_bindings.hpp"

#include <reloco/array.hpp>
#include <reloco/utf.hpp>

namespace microview {

namespace detail::key_names {

// Whether @p a and @p b are the same, ASCII letters in either case.
[[nodiscard]] constexpr bool same(string_view a, string_view b) noexcept {
  if (a.size() != b.size()) {
    return false;
  }
  for (std::size_t i = 0; i < a.size(); ++i) {
    const char x = a[i];
    const char y = b[i];
    if (x != y && !(x >= 'A' && x <= 'Z' && x - 'A' == y - 'a') && !(y >= 'A' && y <= 'Z' && y - 'A' == x - 'a')) {
      return false;
    }
  }
  return true;
}

struct RELOCO_POINTER RELOCO_COPYABLE key_name {
  string_view name{};
  key code{key::none};
};

inline constexpr reloco::array<key_name, 30> names{{
    {"F1", key::f1},         {"F2", key::f2},         {"F3", key::f3},        {"F4", key::f4},
    {"F5", key::f5},         {"F6", key::f6},         {"F7", key::f7},        {"F8", key::f8},
    {"F9", key::f9},         {"F10", key::f10},       {"F11", key::f11},      {"F12", key::f12},
    {"Enter", key::enter},   {"Esc", key::escape},    {"Tab", key::tab},      {"Backspace", key::backspace},
    {"Ins", key::insert},    {"Insert", key::insert}, {"Del", key::del},      {"Delete", key::del},
    {"Home", key::home},     {"End", key::end},       {"PgUp", key::page_up}, {"PgDn", key::page_down},
    {"Up", key::up},         {"Down", key::down},     {"Left", key::left},    {"Right", key::right},
    {"Escape", key::escape}, {"Menu", key::menu},
}};

} // namespace detail::key_names

MICROVIEW_INLINE reloco::optional<event> key_event_of(string_view name) noexcept {
  using detail::key_names::same;
  modifiers mods = modifiers::none;
  for (;;) {
    const std::size_t plus = name.find('+');
    if (plus == string_view::npos || plus + 1 == name.size()) {
      break; // the last part is the key ("Ctrl++" is Ctrl with +)
    }
    const string_view part = name.substr(0, plus);
    if (same(part, "Ctrl")) {
      mods = mods | modifiers::ctrl;
    } else if (same(part, "Alt")) {
      mods = mods | modifiers::alt;
    } else if (same(part, "Shift")) {
      mods = mods | modifiers::shift;
    } else {
      return reloco::nullopt;
    }
    name = name.substr(plus + 1);
  }
  for (const detail::key_names::key_name &k : detail::key_names::names) {
    if (same(name, k.name)) {
      return event::key_press(k.code, mods);
    }
  }
  if (same(name, "Space")) {
    return event::character(U' ', mods);
  }
  const reloco::utf_decoded d = reloco::decode_utf8(name, 0);
  if (!d.valid || d.length != name.size()) {
    return reloco::nullopt;
  }
  const bool lower = has(mods, modifiers::ctrl) || has(mods, modifiers::alt);
  const char32_t ch = lower && d.code_point >= U'A' && d.code_point <= U'Z' ? d.code_point - U'A' + U'a' : d.code_point;
  return event::character(ch, mods);
}

} // namespace microview
