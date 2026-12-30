// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#pragma once

#include "hex_view.hpp"
#include "text_buffer.hpp" // edit_command_of

#include <reloco/int_ops.hpp>

namespace microview {

namespace detail::hex {

inline constexpr string_view digits = "0123456789abcdef";
inline constexpr reloco::array<char32_t, 22> digit_codes{{U'0', U'1', U'2', U'3', U'4', U'5', U'6', U'7',
                                                          U'8', U'9', U'a', U'b', U'c', U'd', U'e', U'f',
                                                          U'A', U'B', U'C', U'D', U'E', U'F'}};
inline constexpr reloco::array<std::uint8_t, 22> digit_values{
    {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 10, 11, 12, 13, 14, 15}};

// The value of hex digit @p c, or 16.
[[nodiscard]] constexpr std::uint8_t value_of(char32_t c) noexcept {
  for (std::size_t i = 0; i < digit_codes.size(); ++i) {
    if (digit_codes[i] == c) {
      return digit_values[i];
    }
  }
  return 16;
}

// Byte @p b as the printable character it is, or '.'.
[[nodiscard]] constexpr char shown(std::uint8_t b) noexcept {
  constexpr string_view printable =
      " !\"#$%&'()*+,-./0123456789:;<=>?@ABCDEFGHIJKLMNOPQRSTUVWXYZ[\\]^_`abcdefghijklmnopqrstuvwxyz{|}~";
  return b >= 0x20U && b < 0x7fU ? printable[std::size_t{b} - 0x20U] : '.';
}

// The byte printable character @p c is, or none past ASCII.
[[nodiscard]] inline reloco::optional<std::uint8_t> byte_of(char32_t c) noexcept {
  if (c < U' ' || c > U'~') {
    return reloco::nullopt;
  }
  const result<std::uint8_t> b = reloco::checked_cast<std::uint8_t>(c);
  return b ? reloco::optional<std::uint8_t>(*b) : reloco::nullopt;
}

} // namespace detail::hex

MICROVIEW_INLINE hex_view::hex_view(rect bounds, reloco::span<std::uint8_t> data) noexcept : view(bounds), data_(data) {
  set_focusable(true);
}

MICROVIEW_INLINE hex_view::~hex_view() = default;

MICROVIEW_INLINE void hex_view::set_data(reloco::span<std::uint8_t> data) const noexcept {
  data_.set(data);
  changes_.set(0);
  first_.set(0);
  undone_.set(0);
  offset_.set(0);
  top_.set(0);
  low_nibble_.set(false);
  invalidate();
}

// The offset (8 digits) and two spaces, then "xx " per byte, a space, then a character per byte.
MICROVIEW_INLINE std::size_t hex_view::bytes_per_row() const noexcept {
  const int w = size().width;
  for (const std::size_t n : {std::size_t{16}, std::size_t{8}}) {
    if (w >= 11 + reloco::checked_cast<int>(n * 4).unwrap_or(0)) {
      return n;
    }
  }
  return 4;
}

MICROVIEW_INLINE int hex_view::hex_x(std::size_t column) const noexcept {
  return 10 + reloco::checked_cast<int>(column * 3).unwrap_or(0);
}

MICROVIEW_INLINE int hex_view::text_x(std::size_t column) const noexcept {
  return hex_x(bytes_per_row()) + 1 + reloco::checked_cast<int>(column).unwrap_or(0);
}

MICROVIEW_INLINE std::size_t hex_view::rows() const noexcept {
  const std::size_t per = bytes_per_row();
  return (data_.get().size() + per - 1) / per;
}

MICROVIEW_INLINE void hex_view::scroll_to_cursor() const noexcept {
  const std::size_t row = offset_.get() / bytes_per_row();
  const std::size_t height = to_size(size().height > 0 ? size().height : 1);
  if (row < top_.get()) {
    top_.set(row);
  } else if (row >= reloco::saturating_sum(top_.get(), height)) {
    top_.set(row - height + 1);
  }
}

MICROVIEW_INLINE void hex_view::set_offset(std::size_t offset) const noexcept {
  const std::size_t last = data_.get().empty() ? 0 : data_.get().size() - 1;
  offset_.set(offset < last ? offset : last);
  low_nibble_.set(false);
  scroll_to_cursor();
  invalidate();
}

MICROVIEW_INLINE void hex_view::write(std::size_t offset, std::uint8_t value, bool merge) const noexcept {
  const auto history = history_.borrow_mut();
  if (offset >= data_.get().size() || data_.get()[offset] == value) {
    return;
  }
  if (merge && undone_.get() == 0 && changes_.get() > 0) {
    change &last = (*history)[(first_.get() + changes_.get() - 1) % history_size];
    if (last.offset == offset) {
      last.after = value;
      data_.get()[offset] = value;
      invalidate();
      return;
    }
  }
  changes_.set(changes_.get() - (undone_.get())); // a new change forgets what was taken back
  undone_.set(0);
  if (changes_.get() == history_size) {
    first_.set((first_.get() + 1) % history_size); // the oldest goes
    changes_.set(changes_.get() - 1);
  }
  (*history)[(first_.get() + changes_.get()) % history_size] = {offset, data_.get()[offset], value};
  changes_.set(changes_.get() + 1);
  data_.get()[offset] = value;
  invalidate();
}

MICROVIEW_INLINE bool hex_view::undo() const noexcept {
  const auto history = history_.borrow();
  if (read_only_.get() || undone_.get() == changes_.get()) {
    return false;
  }
  undone_.set(undone_.get() + 1);
  const change &c = (*history)[(first_.get() + changes_.get() - undone_.get()) % history_size];
  data_.get()[c.offset] = c.before;
  set_offset(c.offset);
  return true;
}

MICROVIEW_INLINE bool hex_view::redo() const noexcept {
  const auto history = history_.borrow();
  if (read_only_.get() || undone_.get() == 0) {
    return false;
  }
  const change &c = (*history)[(first_.get() + changes_.get() - undone_.get()) % history_size];
  undone_.set(undone_.get() - 1);
  data_.get()[c.offset] = c.after;
  set_offset(c.offset);
  return true;
}

MICROVIEW_INLINE bool hex_view::handle_key(const event &e) const noexcept {
  const std::size_t per = bytes_per_row();
  const std::size_t page = reloco::saturating_product(per, to_size(size().height > 1 ? size().height - 1 : 1));
  const std::size_t last = data_.get().empty() ? 0 : data_.get().size() - 1;
  if (e.is_key(key::left)) {
    set_offset(offset_.get() > 0 ? offset_.get() - 1 : 0);
  } else if (e.is_key(key::right)) {
    set_offset(offset_.get() + 1);
  } else if (e.is_key(key::up)) {
    set_offset(offset_.get() >= per ? offset_.get() - per : offset_.get());
  } else if (e.is_key(key::down)) {
    set_offset(reloco::saturating_sum(offset_.get(), per) <= last ? offset_.get() + per : offset_.get());
  } else if (e.is_key(key::page_up)) {
    set_offset(offset_.get() >= page ? offset_.get() - page : offset_.get() % per);
  } else if (e.is_key(key::page_down)) {
    set_offset(reloco::saturating_sum(offset_.get(), page) <= last ? offset_.get() + page : last);
  } else if (e.is_key(key::home)) {
    set_offset(offset_.get() - offset_.get() % per);
  } else if (e.is_key(key::end)) {
    set_offset(offset_.get() - offset_.get() % per + per - 1);
  } else if (e.is_key(key::home, modifiers::ctrl)) {
    set_offset(0);
  } else if (e.is_key(key::end, modifiers::ctrl)) {
    set_offset(last);
  } else if (e.is_char(U't', modifiers::ctrl)) {
    in_text_.set(!in_text_.get());
    low_nibble_.set(false);
    invalidate();
  } else if (e.code == key::character && e.mods == modifiers::none && !read_only_.get() && !data_.get().empty()) {
    if (in_text_.get()) {
      const reloco::optional<std::uint8_t> b = detail::hex::byte_of(e.ch);
      if (b) {
        write(offset_.get(), *b);
        set_offset(offset_.get() + 1);
      }
      return true;
    }
    const std::uint8_t v = detail::hex::value_of(e.ch);
    if (v < 16) {
      const std::uint8_t old = data_.get()[offset_.get()];
      const unsigned high = low_nibble_.get() ? (old & 0xf0U) : ((unsigned{v} << 4U) & 0xf0U);
      const unsigned low = low_nibble_.get() ? unsigned{v} : (old & 0x0fU);
      write(offset_.get(), static_cast<std::uint8_t>((high | low) & 0xffU), low_nibble_.get());
      if (low_nibble_.get()) {
        set_offset(offset_.get() + 1);
      } else {
        low_nibble_.set(true);
        invalidate();
      }
    }
    return true; // other characters: nothing, but no one else's either
  } else {
    return false;
  }
  return true;
}

MICROVIEW_INLINE void hex_view::handle_mouse(event &e) const noexcept {
  if (e.button == mouse_button::wheel_up || e.button == mouse_button::wheel_down) {
    const std::size_t n = rows();
    const std::size_t height = to_size(size().height);
    const std::size_t most = n > height ? n - height : 0;
    top_.set(e.button == mouse_button::wheel_up
                 ? (top_.get() > 3 ? top_.get() - 3 : 0)
                 : (reloco::saturating_sum(top_.get(), 3U) < most ? top_.get() + 3 : most));
    invalidate();
    e.clear();
    return;
  }
  if (e.button != mouse_button::left || e.action != mouse_action::press || e.pos.y < 0) {
    return;
  }
  e.clear();
  const std::size_t per = bytes_per_row();
  const std::size_t row = top_.get() + to_size(e.pos.y);
  for (std::size_t col = 0; col < per; ++col) {
    const bool on_hex = e.pos.x >= hex_x(col) && e.pos.x < hex_x(col) + 2;
    const bool on_text = e.pos.x == text_x(col);
    if (on_hex || on_text) {
      in_text_.set(on_text);
      set_offset(row * per + col);
      return;
    }
  }
}

MICROVIEW_INLINE void hex_view::handle_event(event &e) const noexcept {
  if (e.kind == event_kind::mouse) {
    handle_mouse(e);
    return;
  }
  const reloco::optional<const view_host &> h = host();
  const reloco::span<const key_binding> keys =
      h ? h->edit_key_bindings() : reloco::span<const key_binding>(default_edit_key_bindings);
  if (const command_id c = detail::edit_command_of(e, keys); c == commands::undo || c == commands::redo) {
    (void)(c == commands::undo ? undo() : redo());
    e.clear();
    return;
  }
  if (e.kind == event_kind::key && handle_key(e)) {
    e.clear();
  }
}

MICROVIEW_INLINE void hex_view::draw(canvas &c) const noexcept {
  const theme &t = c.colors();
  const style &body = t.input;
  const style address = theme::overlay(body, t.muted);
  const style mark = focused() ? t.list_focused : t.list_selected;
  c.fill(c.bounds(), U' ', body);
  const std::size_t per = bytes_per_row();
  for (int y = 0; y < size().height; ++y) {
    const std::size_t row = reloco::saturating_sum(top_.get(), to_size(y));
    const std::size_t start = reloco::saturating_product(row, per);
    if (start >= data_.get().size()) {
      break;
    }
    (void)c.print({0, y}, address, "{:08x}", base_.get() + start);
    for (std::size_t col = 0; col < per && start + col < data_.get().size(); ++col) {
      const std::size_t at = start + col;
      const std::uint8_t b = data_.get()[at];
      const bool here = at == offset_.get();
      const reloco::array<char, 2> hex{
          {detail::hex::digits[(std::size_t{b} >> 4U) & 0x0fU], detail::hex::digits[std::size_t{b} & 0x0fU]}};
      const char ch = detail::hex::shown(b);
      (void)c.text({hex_x(col), y}, string_view(hex.data(), hex.size()), here && in_text_.get() ? mark : body);
      (void)c.text({text_x(col), y}, string_view(&ch, 1), here && !in_text_.get() ? mark : body);
    }
  }
}

MICROVIEW_INLINE reloco::optional<point> hex_view::cursor() const noexcept {
  if (data_.get().empty()) {
    return reloco::nullopt;
  }
  const std::size_t per = bytes_per_row();
  const std::size_t row = offset_.get() / per;
  if (row < top_.get() || row >= reloco::saturating_sum(top_.get(), to_size(size().height))) {
    return reloco::nullopt;
  }
  const int y = reloco::checked_cast<int>(row - top_.get()).unwrap_or(0);
  const std::size_t col = offset_.get() % per;
  return point{in_text_.get() ? text_x(col) : hex_x(col) + (low_nibble_.get() ? 1 : 0), y};
}

MICROVIEW_INLINE void hex_view::describe(description &d) const noexcept {
  d.add("hex");
  if (data_.get().empty()) {
    return;
  }
  d.add("byte");
  d.add_position(offset_.get() + 1, data_.get().size());
  d.add_number(data_.get()[offset_.get()]);
}

MICROVIEW_INLINE MICROVIEW_IMPL(hex_view)

} // namespace microview
