// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#pragma once

/** @file canvas.hpp
 * @brief `canvas`: a clipped, translated window onto a `screen_buffer` that views draw through.
 *
 * Coordinates are local: (0, 0) is the canvas' top-left cell. Everything outside the clip rectangle is dropped, so
 * a view can draw without knowing where it is on screen or what covers it. `sub()` makes the canvas of a child.
 *
 * @code
 * void my_view::draw(microview::canvas &c) noexcept {
 *   c.fill(c.bounds(), U' ', c.colors().window_body);
 *   c.frame(c.bounds(), c.colors().window_frame, microview::frame_kind::double_line);
 *   c.print({2, 1}, c.colors().window_body, "{} items, {:.1f}% done", count, percent); // microfmt
 * }
 * @endcode
 */

#include "cell.hpp"
#include "geometry.hpp"
#include "links.hpp"
#include "screen.hpp"
#include "theme.hpp"

#include <microfmt/microfmt.hpp>

#include <reloco/array.hpp>
#include <reloco/utf.hpp>
#include <reloco/value_ptr.hpp>

#include <cstddef>

namespace microview {

enum class frame_kind : std::uint8_t { single_line, double_line, ascii };

/** @brief Columns UTF-8 @p text takes (invalid bytes count as one U+FFFD each). */
[[nodiscard]] inline int text_width(string_view text) noexcept {
  int w = 0;
  for (std::size_t i = 0; i < text.size();) {
    const reloco::utf_decoded d = reloco::decode_utf8(text, i);
    w += char_width(d.valid ? d.code_point : U'\uFFFD');
    i += d.length;
  }
  return w;
}

/** @brief @p text without its `~` hotkey markers: how many columns it takes. */
[[nodiscard]] inline int hotkey_text_width(string_view text) noexcept {
  int w = 0;
  std::size_t start = 0;
  for (std::size_t i = 0; i <= text.size(); ++i) {
    if (i == text.size() || text[i] == '~') {
      w += text_width(text.substr(start, i - start));
      start = i + 1;
    }
  }
  return w;
}

/** @brief Whether bytes @p a and @p b are equal, ASCII letters in either case. */
[[nodiscard]] constexpr bool equal_folded(char a, char b) noexcept {
  return a == b || (a >= 'A' && a <= 'Z' && a - 'A' == b - 'a') || (b >= 'A' && b <= 'Z' && b - 'A' == a - 'a');
}

/** @brief @p c lower-cased if it is an ASCII capital, else @p c. */
[[nodiscard]] constexpr char32_t to_lower_ascii(char32_t c) noexcept {
  return c >= U'A' && c <= U'Z' ? c - U'A' + U'a' : c;
}

/** @brief The hotkey of a `"~O~pen"`-style text, lower-cased (ASCII); 0 when there is none. */
[[nodiscard]] inline char32_t hotkey_of(string_view text) noexcept {
  for (std::size_t i = 0; i + 1 < text.size(); ++i) {
    if (text[i] == '~') {
      const reloco::utf_decoded d = reloco::decode_utf8(text, i + 1);
      const char32_t c = d.valid ? d.code_point : 0;
      return c >= U'A' && c <= U'Z' ? c - U'A' + U'a' : c;
    }
  }
  return 0;
}

/**
 * @brief Calls `f(string_view line)` for each line of @p text wrapped to @p width columns: lines break at spaces
 * (the space is dropped) and at `'\n'`; a word longer than a line is cut. Nothing for empty text.
 */
template <typename F> void for_each_wrapped_line(string_view text, int width, F &&f) noexcept {
  if (width <= 0) {
    return;
  }
  std::size_t pos = 0;
  while (pos < text.size()) {
    std::size_t i = pos;
    std::size_t space = string_view::npos; // the last space on this line
    int col = 0;
    for (;;) {
      if (i >= text.size()) {
        f(text.substr(pos));
        return;
      }
      if (text[i] == '\n') {
        f(text.substr(pos, i - pos));
        pos = i + 1;
        break;
      }
      const reloco::utf_decoded d = reloco::decode_utf8(text, i);
      const int w = char_width(d.valid ? d.code_point : U'\uFFFD');
      if (col + w > width) {
        if (text[i] == ' ') { // the line is full right before a space: break there
          f(text.substr(pos, i - pos));
          pos = i + 1;
        } else if (space != string_view::npos) {
          f(text.substr(pos, space - pos));
          pos = space + 1;
        } else {
          const std::size_t end = i > pos ? i : i + d.length; // at least one character per line
          f(text.substr(pos, end - pos));
          pos = end;
        }
        break;
      }
      if (text[i] == ' ') {
        space = i;
      }
      col += w;
      i += d.length;
    }
  }
}

/** @brief How many lines `for_each_wrapped_line` makes of @p text at @p width. */
[[nodiscard]] inline int wrapped_line_count(string_view text, int width) noexcept {
  int n = 0;
  for_each_wrapped_line(text, width, [&n](string_view) noexcept { ++n; });
  return n;
}

/** @brief The characters a frame is drawn with. */
struct frame_chars {
  char32_t horizontal{};
  char32_t vertical{};
  char32_t top_left{};
  char32_t top_right{};
  char32_t bottom_left{};
  char32_t bottom_right{};

  [[nodiscard]] static constexpr frame_chars of(frame_kind k) noexcept {
    switch (k) {
    case frame_kind::double_line:
      return {U'═', U'║', U'╔', U'╗', U'╚', U'╝'};
    case frame_kind::ascii:
      return {U'-', U'|', U'+', U'+', U'+', U'+'};
    case frame_kind::single_line:
      break;
    }
    return {U'─', U'│', U'┌', U'┐', U'└', U'┘'};
  }
};

/**
 * @brief A canvas is a handle: copying one is cheap, and drawing through it changes the buffer it points to, not the
 * canvas, so the drawing functions are `const`.
 */
class RELOCO_POINTER canvas {
public:
  /** @brief A canvas over the whole of @p buffer, drawing with @p colors (which must outlive the canvas). */
  explicit canvas(screen_buffer &buffer RELOCO_LIFETIMEBOUND,
                  const theme &colors RELOCO_LIFETIMEBOUND = default_theme) noexcept
      : buffer_(buffer), theme_(colors), clip_(buffer.bounds()), size_(buffer.size()) {}

  /** @brief The theme views take their styles from. */
  // the theme is the caller's (see the constructor), not the canvas'.
  [[nodiscard]] const theme &colors() const noexcept { return *theme_; }

  /**
   * @brief The same canvas, whose cells link to @p uri (a hyperlink, where the terminal shows them): text drawn
   * through it is the link's. The address is copied into the canvas' `link_table` (`with_links`); an empty one draws
   * without a link, as does a canvas without a table or a full table.
   */
  [[nodiscard]] canvas linked(string_view uri) & noexcept RELOCO_LIFETIMEBOUND { return canvas(*this).linked(uri); }
  // On a temporary canvas: consumes it (Rust: `self` by value), so a chain borrows only what the first one did.
  [[nodiscard]] canvas linked(string_view uri) && noexcept {
    canvas c(*this);
    c.link_ = links_ ? links_->intern(uri) : std::uint16_t{0};
    return c;
  }
  /** @brief The number of the link the canvas draws with, in the frame's `link_table`; 0 for none. */
  [[nodiscard]] std::uint16_t link() const noexcept { return link_; }

  /**
   * @brief The same canvas, numbering its cells' links (`cell::link`, `linked`) in @p links, which must outlive it.
   * Without a table, the default, links are not drawn.
   */
  [[nodiscard]] canvas with_links(link_table &links RELOCO_LIFETIMEBOUND) & noexcept RELOCO_LIFETIMEBOUND { return canvas(*this).with_links(links); }
  // On a temporary canvas: consumes it (Rust: `self` by value), so a chain borrows only what the first one did.
  [[nodiscard]] canvas with_links(link_table &links RELOCO_LIFETIMEBOUND) && noexcept {
    canvas c(*this);
    c.links_ = links;
    return c;
  }

  /** @brief The same canvas, drawing with @p colors (which must outlive it) instead of its theme. */
  [[nodiscard]] canvas with_colors(const theme &colors RELOCO_LIFETIMEBOUND) & noexcept RELOCO_LIFETIMEBOUND { return canvas(*this).with_colors(colors); }
  // On a temporary canvas: consumes it (Rust: `self` by value), so a chain borrows only what the first one did.
  [[nodiscard]] canvas with_colors(const theme &colors RELOCO_LIFETIMEBOUND) && noexcept {
    canvas c(*this);
    c.theme_ = colors;
    return c;
  }

  /** @brief The canvas of a child occupying @p local (in this canvas' coordinates); clipped to this canvas. */
  [[nodiscard]] canvas sub(rect local) & noexcept RELOCO_LIFETIMEBOUND { return canvas(*this).sub(local); }
  // On a temporary canvas: consumes it (Rust: `self` by value), so a chain borrows only what the first one did.
  [[nodiscard]] canvas sub(rect local) && noexcept {
    canvas c(*this);
    c.origin_ = origin_ + local.origin();
    c.clip_ = clip_.intersect(rect::at(c.origin_, local.size()));
    c.size_ = local.size();
    return c;
  }

  /** @brief The same canvas, drawing only inside @p local as well (in this canvas' coordinates). */
  [[nodiscard]] canvas clipped(rect local) & noexcept RELOCO_LIFETIMEBOUND { return canvas(*this).clipped(local); }
  // On a temporary canvas: consumes it (Rust: `self` by value), so a chain borrows only what the first one did.
  [[nodiscard]] canvas clipped(rect local) && noexcept {
    canvas c(*this);
    c.clip_ = clip_.intersect(local.moved(origin_));
    return c;
  }

  [[nodiscard]] extent size() const noexcept { return size_; }
  [[nodiscard]] rect bounds() const noexcept { return {0, 0, size_.width, size_.height}; }
  /** @brief The part of the canvas drawing reaches, in its own coordinates (empty when it is all clipped). */
  [[nodiscard]] rect visible_area() const noexcept { return clip_.moved({-origin_.x, -origin_.y}); }
  /** @brief Where the local (0, 0) is on screen. */
  [[nodiscard]] point origin() const noexcept { return origin_; }

  /**
   * @brief Puts one character at @p p. A wide character takes two cells; it is dropped when its second half would
   * be clipped. Returns the columns used (0 when clipped or for a zero-width character).
   */
  int put(point p, char32_t ch, const style &st) noexcept {
    const int w = char_width(ch);
    if (w <= 0) {
      return 0;
    }
    const point abs = origin_ + p;
    if (!clip_.contains(abs) || (w == 2 && !clip_.contains({abs.x + 1, abs.y}))) {
      return w;
    }
    break_wide_at(abs);
    if (w == 2) {
      break_wide_at({abs.x + 1, abs.y});
      buffer_.at({abs.x + 1, abs.y}) = cell{U' ', st, 0, link_};
    }
    buffer_.at(abs) = cell{ch, st, static_cast<std::uint8_t>(w == 2 ? 2 : 1), link_};
    return w;
  }

  /** @brief Writes UTF-8 @p text from @p p rightwards (invalid bytes show as U+FFFD). Returns the columns used. */
  int text(point p, string_view text, const style &st) noexcept {
    int x = p.x;
    std::size_t i = 0;
    while (i < text.size()) {
      const reloco::utf_decoded d = reloco::decode_utf8(text, i);
      x += put({x, p.y}, d.valid ? d.code_point : U'�', st);
      i += d.length;
    }
    return x - p.x;
  }

  void fill(rect r, char32_t ch, const style &st) noexcept {
    const int w = char_width(ch) > 1 ? 2 : 1;
    for (int y = r.y; y < r.bottom(); ++y) {
      for (int x = r.x; x + w <= r.right(); x += w) {
        (void)put({x, y}, ch, st);
      }
    }
  }

  /** @brief Gives the cells of @p r style @p st, keeping their characters: the shadow of a window or menu. */
  void shade(rect r, const style &st) noexcept {
    const rect area = r.moved(origin_).intersect(clip_);
    for (int y = area.y; y < area.bottom(); ++y) {
      for (int x = area.x; x < area.right(); ++x) {
        buffer_.at({x, y}).st = st;
      }
    }
  }

  /** @brief Lays @p over on the cells of @p r (`theme::overlay`: its `fg`, unless default, and `attrs`). */
  void tint(rect r, const style &over) noexcept {
    const rect area = r.moved(origin_).intersect(clip_);
    for (int y = area.y; y < area.bottom(); ++y) {
      for (int x = area.x; x < area.right(); ++x) {
        cell &c = buffer_.at({x, y});
        c.st = theme::overlay(c.st, over);
      }
    }
  }

  /** @brief Draws a frame along the edge of @p r. */
  void frame(rect r, const style &st, frame_kind kind = frame_kind::single_line) noexcept {
    if (r.width < 2 || r.height < 2) {
      return;
    }
    const frame_chars f = frame_chars::of(kind);
    for (int x = r.x + 1; x < r.right() - 1; ++x) {
      (void)put({x, r.y}, f.horizontal, st);
      (void)put({x, r.bottom() - 1}, f.horizontal, st);
    }
    for (int y = r.y + 1; y < r.bottom() - 1; ++y) {
      (void)put({r.x, y}, f.vertical, st);
      (void)put({r.right() - 1, y}, f.vertical, st);
    }
    (void)put({r.x, r.y}, f.top_left, st);
    (void)put({r.right() - 1, r.y}, f.top_right, st);
    (void)put({r.x, r.bottom() - 1}, f.bottom_left, st);
    (void)put({r.right() - 1, r.bottom() - 1}, f.bottom_right, st);
  }

  /** @brief Writes a `"~O~pen"`-style text: the parts between `~` in @p hot, the rest in @p normal. */
  int hotkey_text(point p, string_view text, const style &normal, const style &hot) noexcept {
    int x = p.x;
    bool highlight = false;
    std::size_t start = 0;
    for (std::size_t i = 0; i <= text.size(); ++i) {
      if (i == text.size() || text[i] == '~') {
        x += this->text({x, p.y}, text.substr(start, i - start), highlight ? hot : normal);
        highlight = !highlight;
        start = i + 1;
      }
    }
    return x - p.x;
  }

  /** @brief Formats with microfmt straight into cells from @p p. Returns the columns used. */
  template <typename... Args> int print(point p, const style &st, string_view fmt, const Args &...args) noexcept {
    print_state s{*this, p, st, {}, 0};
    microfmt::format_to(s.as_sink(), fmt, args...);
    if (s.pending_len > 0) {
      s.emit(U'\uFFFD'); // the text ended inside a sequence
    }
    return s.pos.x - p.x;
  }

private:
  // Writing over half of a wide character blanks its other half.
  void break_wide_at(point abs) noexcept {
    const cell &c = buffer_.at(abs);
    if (c.width == 2 && buffer_.contains({abs.x + 1, abs.y})) {
      buffer_.at({abs.x + 1, abs.y}) = cell{U' ', c.st, 1};
    } else if (c.width == 0 && abs.x > 0) {
      cell &lead = buffer_.at({abs.x - 1, abs.y});
      lead = cell{U' ', lead.st, 1};
    }
  }

  // A sink that writes into cells. microfmt may hand over a code point in two writes: bytes are collected until the
  // sequence its lead byte announces is complete.
  struct RELOCO_POINTER print_state {
    canvas &self;
    point pos{};
    style st{};
    reloco::array<char, 4> pending{};
    std::size_t pending_len{0};

    // the sink is used only inside print(), while this state lives.
    [[nodiscard]] reloco::sink as_sink() & noexcept RELOCO_LIFETIMEBOUND {
      return reloco::sink::to<&print_state::write>(*this);
    }

    void write(string_view sv) noexcept {
      for (std::size_t i = 0; i < sv.size(); ++i) {
        byte(sv[i]);
      }
    }

    void byte(char b) noexcept {
      const bool continuation = (static_cast<unsigned char>(b) & 0xC0U) == 0x80U;
      if (pending_len > 0 && !continuation) { // a sequence cut short
        emit(U'\uFFFD');
        pending_len = 0;
      }
      if (pending_len == 0 && continuation) {
        emit(U'\uFFFD');
        return;
      }
      pending[pending_len++] = b;
      if (pending_len < sequence_length(pending[0])) {
        return;
      }
      const reloco::utf_decoded d =
          reloco::decode_utf8(string_view(reloco::span<const char>(pending).first(pending_len)), 0);
      emit(d.valid ? d.code_point : U'\uFFFD');
      pending_len = 0;
    }

    void emit(char32_t cp) noexcept { pos.x += self.put(pos, cp, st); }

    [[nodiscard]] static constexpr std::size_t sequence_length(char lead) noexcept {
      const auto c = static_cast<unsigned char>(lead);
      if ((c & 0xE0U) == 0xC0U) {
        return 2;
      }
      if ((c & 0xF0U) == 0xE0U) {
        return 3;
      }
      if ((c & 0xF8U) == 0xF0U) {
        return 4;
      }
      return 1;
    }
  };

  screen_buffer &buffer_;
  reloco::optional<const theme &> theme_{};
  reloco::optional<link_table &> links_{};
  point origin_{};
  rect clip_{};
  extent size_{};
  std::uint16_t link_{0};
};

} // namespace microview
