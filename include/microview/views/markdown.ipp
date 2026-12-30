// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#pragma once

#include "markdown.hpp"

#include <reloco/array.hpp>
#include <reloco/utf.hpp>

namespace microview {

namespace detail::md {

// ---- lines ----------------------------------------------------------------------------------------------------

[[nodiscard]] inline std::size_t line_end(string_view t, std::size_t p) noexcept {
  const std::size_t e = t.find('\n', p);
  return e == string_view::npos ? t.size() : e;
}

[[nodiscard]] inline std::size_t skip_spaces(string_view t, std::size_t p, std::size_t e) noexcept {
  while (p < e && t[p] == ' ') {
    ++p;
  }
  return p;
}

[[nodiscard]] inline bool is_blank(string_view t, std::size_t b, std::size_t e) noexcept {
  for (std::size_t i = b; i < e; ++i) {
    if (t[i] != ' ' && t[i] != '\t' && t[i] != '\r') {
      return false;
    }
  }
  return true;
}

[[nodiscard]] inline bool is_fence(string_view t, std::size_t b, std::size_t e) noexcept {
  const std::size_t s = skip_spaces(t, b, e);
  return e - s >= 3 && t.substr(s, 3) == "```";
}

[[nodiscard]] inline bool is_rule(string_view t, std::size_t b, std::size_t e) noexcept {
  char mark = 0;
  int count = 0;
  for (std::size_t i = b; i < e; ++i) {
    const char c = t[i];
    if (c == ' ' || c == '\r') {
      continue;
    }
    if ((c != '-' && c != '*' && c != '_') || (mark != 0 && c != mark)) {
      return false;
    }
    mark = c;
    ++count;
  }
  return count >= 3;
}

// The level of a heading line (its content from @p content), or 0.
[[nodiscard]] inline int heading_level(string_view t, std::size_t b, std::size_t e, std::size_t &content) noexcept {
  const std::size_t s = skip_spaces(t, b, e);
  std::size_t i = s;
  while (i < e && t[i] == '#') {
    ++i;
  }
  const std::size_t n = i - s;
  if (n == 0 || n > 6 || (i < e && t[i] != ' ')) {
    return 0;
  }
  content = skip_spaces(t, i, e);
  return to_int(n);
}

[[nodiscard]] inline bool is_quote(string_view t, std::size_t b, std::size_t e) noexcept {
  const std::size_t s = skip_spaces(t, b, e);
  return s < e && t[s] == '>';
}

struct RELOCO_POINTER list_marker {
  std::size_t content{0};
  string_view mark{}; // "-" or "12."
  int indent{0};
  bool numbered{false};
};

[[nodiscard]] inline bool is_list_item(string_view t RELOCO_LIFETIME_CAPTURE_BY(out), std::size_t b, std::size_t e,
                                       list_marker &out) noexcept {
  const std::size_t s = skip_spaces(t, b, e);
  if (s >= e) {
    return false;
  }
  std::size_t i = s;
  bool numbered = false;
  if (t[i] == '-' || t[i] == '*' || t[i] == '+') {
    ++i;
  } else {
    while (i < e && i - s < 9 && t[i] >= '0' && t[i] <= '9') {
      ++i;
    }
    if (i == s || i >= e || (t[i] != '.' && t[i] != ')')) {
      return false;
    }
    ++i;
    numbered = true;
  }
  if (i < e && t[i] != ' ') {
    return false;
  }
  out = {skip_spaces(t, i, e), t.substr(s, i - s), to_int(s - b), numbered};
  return true;
}

[[nodiscard]] inline bool starts_block(string_view t, std::size_t b, std::size_t e) noexcept {
  std::size_t content = 0;
  list_marker m;
  return is_fence(t, b, e) || is_rule(t, b, e) || heading_level(t, b, e, content) > 0 || is_quote(t, b, e) ||
         is_list_item(t, b, e, m);
}

// ---- blocks ---------------------------------------------------------------------------------------------------

struct RELOCO_POINTER block {
  role kind{role::text};
  bool empty{false};     // a blank line
  std::size_t begin{0};  // the text, [begin, end)
  std::size_t end{0};    //
  std::size_t next{0};   // where the next block starts
  list_marker marker{};  // for list items
  bool list_item{false}; //
};

// The lines after @p e that continue the block: not blank, not starting another, quotes only if @p quote.
[[nodiscard]] inline std::size_t continued(string_view t, std::size_t e, bool quote) noexcept {
  while (e < t.size()) {
    const std::size_t b = e + 1;
    const std::size_t next_end = line_end(t, b);
    if (b >= t.size() || is_blank(t, b, next_end) ||
        (quote ? !is_quote(t, b, next_end) : starts_block(t, b, next_end))) {
      break;
    }
    e = next_end;
  }
  return e;
}

[[nodiscard]] inline block read_block(string_view t RELOCO_LIFETIMEBOUND, std::size_t pos) noexcept {
  block out;
  const std::size_t e = line_end(t, pos);
  if (is_blank(t, pos, e)) {
    out.empty = true;
    out.next = e + 1;
    return out;
  }
  if (is_fence(t, pos, e)) {
    out.kind = role::code_block;
    out.begin = e < t.size() ? e + 1 : t.size();
    std::size_t b = out.begin;
    while (b < t.size()) {
      const std::size_t le = line_end(t, b);
      if (is_fence(t, b, le)) {
        out.end = b;
        out.next = le + 1;
        return out;
      }
      b = le + 1;
    }
    out.end = t.size(); // unclosed: to the end
    out.next = t.size();
    return out;
  }
  if (is_rule(t, pos, e)) {
    out.kind = role::rule;
    out.next = e + 1;
    return out;
  }
  std::size_t content = 0;
  if (const int level = heading_level(t, pos, e, content); level > 0) {
    out.kind = level == 1 ? role::heading1 : role::heading;
    out.begin = content;
    out.end = e;
    out.next = e + 1;
    return out;
  }
  if (is_quote(t, pos, e)) {
    out.kind = role::quote;
    const std::size_t s = reloco::saturating_sum(skip_spaces(t, pos, e), 1U);
    out.begin = s < e && t[s] == ' ' ? s + 1 : s;
    out.end = continued(t, e, true);
    out.next = out.end + 1;
    return out;
  }
  list_marker m;
  if (is_list_item(t, pos, e, m)) {
    out.list_item = true;
    out.marker = m;
    out.begin = m.content;
  } else {
    out.begin = skip_spaces(t, pos, e);
  }
  out.end = continued(t, e, false);
  out.next = out.end + 1;
  return out;
}

// ---- text within a block --------------------------------------------------------------------------------------

[[nodiscard]] constexpr bool is_word_char(char c) noexcept {
  return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
         (static_cast<unsigned char>(c) >= 0x80U);
}

[[nodiscard]] constexpr bool is_escapable(char c) noexcept {
  constexpr string_view marks = "\\`*_{}[]()#+-.!>|~";
  return marks.find(c) != string_view::npos;
}

// The characters of a block's text, its markup read and dropped. Cheap to copy, to look ahead.
class RELOCO_POINTER reader {
public:
  reader(string_view t RELOCO_LIFETIMEBOUND, std::size_t begin, std::size_t end, bool quote, int links) noexcept
      : t_(t), pos_(begin), end_(end), links_(links), quote_(quote) {}

  [[nodiscard]] int links() const noexcept { return links_; }

  // The next character, as @p g (its style; the block's role is left as it was); false at the end.
  bool next(glyph &g) noexcept {
    while (pos_ < end_) {
      const char c = t_[pos_];
      if (c == '\n') { // a line break inside a block is a space
        ++pos_;
        pos_ = skip_spaces(t_, pos_, end_);
        if (quote_ && pos_ < end_ && t_[pos_] == '>') {
          ++pos_;
          pos_ = pos_ < end_ && t_[pos_] == ' ' ? pos_ + 1 : pos_;
        }
        return emit(g, U' ');
      }
      if (c == '\r') {
        ++pos_;
        continue;
      }
      if (code_) {
        if (c == '`') {
          code_ = false;
          ++pos_;
          continue;
        }
        return decode(g);
      }
      if (link_ >= 0 && pos_ == link_close_) { // past the link's text: its URL is not shown
        pos_ = url_end_ + 1;
        link_ = -1;
        url_ = {};
        continue;
      }
      if (c == '\\' && pos_ + 1 < end_ && is_escapable(t_[pos_ + 1])) {
        ++pos_;
        return decode(g);
      }
      if (c == '`' && t_.find('`', pos_ + 1) < end_) {
        code_ = true;
        ++pos_;
        continue;
      }
      if ((c == '*' || c == '_') && emphasis(c)) {
        continue;
      }
      if (c == '[' && link_ < 0 && open_link()) {
        continue;
      }
      return decode(g);
    }
    return false;
  }

private:
  bool emit(glyph &g, char32_t ch) const noexcept {
    g.ch = ch;
    g.bold = bold_;
    g.italic = italic_;
    g.code = code_;
    g.link = link_;
    g.url = url_;
    return true;
  }

  bool decode(glyph &g) noexcept {
    const reloco::utf_decoded d = reloco::decode_utf8(t_, pos_);
    pos_ += d.length > 0 ? d.length : 1;
    const char32_t ch = d.valid ? d.code_point : U'�';
    return emit(g, ch == U'\t' ? U' ' : ch);
  }

  // Whether the marker at pos_ opens or closes emphasis (and if so, steps over it).
  bool emphasis(char c) noexcept {
    const bool twice = pos_ + 1 < end_ && t_[pos_ + 1] == c;
    const std::size_t n = twice ? std::size_t{2} : std::size_t{1};
    const char before = pos_ > 0 ? t_[pos_ - 1] : ' ';
    const char after = pos_ + n < end_ ? t_[pos_ + n] : ' ';
    if (c == '_' && is_word_char(before) && is_word_char(after)) {
      return false; // snake_case
    }
    bool &on = twice ? bold_ : italic_;
    char &mark = twice ? bold_mark_ : italic_mark_;
    if (on && mark == c) {
      on = false;
      pos_ += n;
      return true;
    }
    const reloco::array<char, 2> pair{{c, c}}; // the marker, to find its closing twin
    const string_view marker(reloco::span<const char>(pair).first(n));
    if (!on && after != ' ' && t_.find(marker, pos_ + n) < end_) {
      on = true;
      mark = c;
      pos_ += n;
      return true;
    }
    return false;
  }

  // Whether `[` at pos_ starts a link, `[text](url)` (and if so, steps into its text).
  bool open_link() noexcept {
    const std::size_t close = t_.find(']', pos_ + 1);
    if (close >= end_ || close + 1 >= end_ || t_[close + 1] != '(') {
      return false;
    }
    const std::size_t paren = t_.find(')', close + 2);
    if (paren >= end_) {
      return false;
    }
    link_ = links_++;
    link_close_ = close;
    url_ = t_.substr(close).substr(2, paren - close - 2);
    url_end_ = paren;
    ++pos_;
    return true;
  }

  string_view t_;
  std::size_t pos_{0};
  std::size_t end_{0};
  std::size_t link_close_{0};
  std::size_t url_end_{0};
  string_view url_{};
  int links_{0};
  int link_{-1};
  bool quote_{false};
  bool code_{false};
  bool bold_{false};
  bool italic_{false};
  char bold_mark_{0};
  char italic_mark_{0};
};

// ---- layout ---------------------------------------------------------------------------------------------------

class RELOCO_POINTER flow {
public:
  flow(layout_visitor &v RELOCO_LIFETIMEBOUND, int width) noexcept : v_(v), width_(width) {}

  [[nodiscard]] bool stopped() const noexcept { return stopped_; }
  [[nodiscard]] int y() const noexcept { return y_; }
  void skip_line() noexcept { ++y_; }

  void rule() noexcept {
    if (!start(role::rule)) {
      return;
    }
    glyph g;
    g.kind = role::rule;
    g.ch = U'─';
    for (int x = 0; x < width_; ++x) {
      v_.put({x, y_}, g);
    }
    ++y_;
  }

  void code(string_view t, std::size_t b, std::size_t e) noexcept {
    while (b < e) {
      const std::size_t le = line_end(t, b) < e ? line_end(t, b) : e;
      if (!start(role::code_block)) {
        return;
      }
      glyph g;
      g.kind = role::code_block;
      g.code = true;
      int x = 2;
      for (std::size_t i = b; i < le && x < width_;) {
        const reloco::utf_decoded d = reloco::decode_utf8(t, i);
        i += d.length > 0 ? d.length : 1;
        g.ch = d.valid ? d.code_point : U'�';
        if (g.ch == U'\r') {
          continue;
        }
        g.ch = g.ch == U'\t' ? U' ' : g.ch;
        v_.put({x, y_}, g);
        x += char_width(g.ch);
      }
      ++y_;
      b = le + 1;
    }
  }

  // Wraps a block's text; returns the links counted after it.
  int text(string_view t, const block &b, int links) noexcept {
    const bool quote = b.kind == role::quote;
    int indent = quote ? 2 : 0;
    string_view mark{};
    int mark_at = 0;
    if (b.list_item) {
      mark_at = (b.marker.indent / 2) * 2;
      mark = b.marker.mark;
      const int mark_width = b.marker.numbered ? to_int(mark.size()) : 1;
      indent = mark_at + mark_width + 1;
    }
    reader r(t, b.begin, b.end, quote, links);
    if (!start_text(b.kind, quote)) {
      return r.links();
    }
    if (b.list_item) {
      glyph g;
      g.kind = role::bullet;
      if (b.marker.numbered) {
        int x = mark_at;
        for (const char c : mark) {
          g.ch = static_cast<unsigned char>(c);
          v_.put({x++, y_}, g);
        }
      } else {
        const int depth = b.marker.indent / 2;
        g.ch = depth == 0 ? U'•' : (depth == 1 ? U'◦' : U'▪');
        v_.put({mark_at, y_}, g);
      }
    }
    int x = indent;
    bool started = false; // a word on this line already
    glyph g;
    for (;;) {
      bool spaced = false;
      for (;;) { // the spaces before the next word
        const reader before = r;
        if (!r.next(g)) {
          ++y_;
          return r.links();
        }
        if (g.ch != U' ') {
          r = before;
          break;
        }
        spaced = true;
      }
      reader ahead = r; // how wide the word is
      int w = 0;
      while (ahead.next(g) && g.ch != U' ') {
        w += char_width(g.ch);
      }
      int gap = started && spaced ? 1 : 0;
      if (started && x + gap + w > width_) {
        if (!new_line(b.kind, quote)) {
          return r.links();
        }
        x = indent;
        gap = 0;
      }
      x += gap;
      for (;;) { // the word, cut where it is longer than a line
        const reader before = r;
        if (!r.next(g) || g.ch == U' ') {
          r = before;
          break;
        }
        const int cw = char_width(g.ch);
        if (x + cw > width_ && x > indent) {
          if (!new_line(b.kind, quote)) {
            return r.links();
          }
          x = indent;
        }
        g.kind = b.kind;
        v_.put({x, y_}, g);
        x += cw;
      }
      started = true;
    }
  }

private:
  bool start(role kind) noexcept {
    if (!v_.wants(y_)) {
      stopped_ = true;
      return false;
    }
    v_.line(y_, kind);
    return true;
  }

  bool start_text(role kind, bool quote) noexcept {
    if (!start(kind)) {
      return false;
    }
    if (quote) {
      glyph bar;
      bar.kind = role::quote;
      bar.ch = U'│';
      v_.put({0, y_}, bar);
    }
    return true;
  }

  bool new_line(role kind, bool quote) noexcept {
    ++y_;
    return start_text(kind, quote);
  }

  layout_visitor &v_;
  int width_{1};
  int y_{0};
  bool stopped_{false};
};

MICROVIEW_INLINE layout_totals lay_out(string_view text, int width, layout_visitor &v) noexcept {
  flow out(v, width > 1 ? width : 1);
  int links = 0;
  bool first = true;
  bool blank_before = false;
  bool list_before = false;
  for (std::size_t pos = 0; pos < text.size() && !out.stopped();) {
    const block b = read_block(text, pos);
    pos = b.next > pos ? b.next : pos + 1;
    if (b.empty) {
      blank_before = true;
      continue;
    }
    // A blank line between blocks, but not between the items of a list written without one.
    if (!first && !(b.list_item && list_before && !blank_before)) {
      out.skip_line();
    }
    first = false;
    blank_before = false;
    list_before = b.list_item;
    if (b.kind == role::rule) {
      out.rule();
    } else if (b.kind == role::code_block) {
      out.code(text, b.begin, b.end);
    } else {
      links = out.text(text, b, links);
    }
  }
  return {out.y(), links};
}

// Lays out only to count.
class counter final : public layout_visitor {
public:
  void line(int y, role kind) noexcept override {
    (void)y;
    (void)kind;
  }
  void put(point at, const glyph &g) noexcept override {
    (void)at;
    (void)g;
  }
};

} // namespace detail::md

MICROVIEW_INLINE markdown_view::markdown_view(rect bounds, string_view text) noexcept : view(bounds), text_(text) {
  set_focusable(true);
  reflow();
}

MICROVIEW_INLINE markdown_view::~markdown_view() {
  if (const reloco::optional<const scroll_bar &> bar = attached_scroll_bar()) {
    bar_.set(nullptr);
    bar->clear_client();
  }
}

MICROVIEW_INLINE void markdown_view::set_text(string_view text) const noexcept {
  text_.set(text);
  top_.set(0);
  link_.set(-1);
  reflow();
  invalidate();
}

MICROVIEW_INLINE void markdown_view::reflow() const noexcept {
  detail::md::counter count;
  const detail::md::layout_totals t = detail::md::lay_out(text_.get(), size().width, count);
  lines_.set(t.lines);
  links_.set(t.links);
  link_.set(link_.get() < links_.get() ? link_.get() : -1);
  scroll_to(top_.get());
}

MICROVIEW_INLINE void markdown_view::resized(extent old_size) const noexcept {
  (void)old_size;
  reflow();
  invalidate();
}

MICROVIEW_INLINE void markdown_view::scroll_to(int line) const noexcept {
  const int most = lines_.get() - size().height;
  line = line > most ? most : line;
  line = line < 0 ? 0 : line;
  if (line != top_.get()) {
    top_.set(line);
    invalidate();
  }
  sync_bar();
}

MICROVIEW_INLINE void markdown_view::sync_bar() const noexcept {
  if (const reloco::optional<const scroll_bar &> bar = attached_scroll_bar()) {
    const int h = size().height;
    const int most = lines_.get() - h;
    bar->set_params(top_.get(), 0, most > 0 ? most : 0, h > 0 ? h : 1);
  }
}

MICROVIEW_INLINE void markdown_view::set_scroll_bar(const scroll_bar &bar) const noexcept {
  if (const reloco::optional<const scroll_bar &> old = attached_scroll_bar(); old && old.as_ptr() != &bar) {
    bar_.set(nullptr);
    old->clear_client();
  }
  RELOCO_UNSAFE("clients and bars cannot move, and a client and its bar unlink each other when either is destroyed") {
    bar_.set(&bar);
  }
  bar.set_client(*this);
  sync_bar();
}

MICROVIEW_INLINE void markdown_view::scrolled(const scroll_bar &bar) const noexcept { scroll_to(bar.value()); }

MICROVIEW_INLINE void markdown_view::scroll_bar_gone(const scroll_bar &bar) const noexcept {
  if (bar_.get().get() == &bar) {
    bar_.set(nullptr);
  }
}

namespace detail::md {

// Finds what a layout puts somewhere: a link's first line, the link at a cell, a link's URL.
class RELOCO_POINTER finder final : public layout_visitor {
public:
  finder(int link, point at) noexcept : link_(link), at_(at) {}

  void line(int y, role kind) noexcept override {
    (void)y;
    (void)kind;
  }
  void put(point p, const glyph &g) noexcept override {
    if (link_ >= 0 && g.link == link_ && line_ < 0) {
      line_ = p.y;
      url_ = g.url;
    }
    if (p == at_ && g.link >= 0) {
      hit_ = g.link;
    }
  }
  [[nodiscard]] bool wants(int y) const noexcept override { return line_ < 0 && hit_ < 0 && (at_.y < 0 || y <= at_.y); }

  [[nodiscard]] int line() const noexcept { return line_; }
  [[nodiscard]] int hit() const noexcept { return hit_; }
  // The URL is in the text laid out, not in the finder.
  // a view of the text, not of this.
  [[nodiscard]] string_view url() const noexcept { return url_; }

private:
  int link_{-1};
  point at_;
  int line_{-1};
  int hit_{-1};
  string_view url_{};
};

} // namespace detail::md

MICROVIEW_INLINE int markdown_view::line_of_link(int i) const noexcept {
  detail::md::finder f(i, {-1, -1});
  (void)detail::md::lay_out(text_.get(), size().width, f);
  return f.line();
}

MICROVIEW_INLINE int markdown_view::link_at(point p) const noexcept {
  detail::md::finder f(-1, {p.x, p.y + top_.get()});
  (void)detail::md::lay_out(text_.get(), size().width, f);
  return f.hit();
}

MICROVIEW_INLINE string_view markdown_view::link_url(int i) const noexcept {
  if (i < 0 || i >= links_.get()) {
    return {};
  }
  detail::md::finder f(i, {-1, -1});
  (void)detail::md::lay_out(text_.get(), size().width, f);
  return f.url();
}

MICROVIEW_INLINE void markdown_view::set_current_link(int i) const noexcept {
  link_.set(i >= 0 && i < links_.get() ? i : -1);
  if (link_.get() >= 0) {
    const int line = line_of_link(link_.get());
    if (line < top_.get()) {
      scroll_to(line);
    } else if (line >= top_.get() + size().height) {
      scroll_to(line - size().height + 1);
    }
  }
  invalidate();
}

MICROVIEW_INLINE void markdown_view::follow_link(int i) const noexcept {
  const auto on_link = on_link_.borrow_mut();
  const string_view url = link_url(i);
  if (i >= 0 && i < links_.get() && (*on_link)) {
    // the URL is in the caller's text, which the handler cannot change here.
    (*on_link)(url);
  }
}

namespace detail::md {

// Whether @p url starts with a scheme (`https:`, `mailto:`): one the terminal can open, not a page of the program's.
// Two letters at least, so a Windows drive (`C:`) is not one.
[[nodiscard]] constexpr bool has_scheme(string_view url) noexcept {
  const auto letter = [](char ch) noexcept { return (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z'); };
  for (std::size_t i = 0; i < url.size(); ++i) {
    const char ch = url[i];
    if (ch == ':') {
      return i >= 2;
    }
    if (!letter(ch) && (i == 0 || !((ch >= '0' && ch <= '9') || ch == '+' || ch == '-' || ch == '.'))) {
      return false;
    }
  }
  return false;
}

} // namespace detail::md

MICROVIEW_INLINE void markdown_view::draw(canvas &c) const noexcept {
  const theme &t = c.colors();
  const style body = body_style(t); // a copy: the painter below changes itself while it lays the text out
  c.fill(rect::at({}, size()), U' ', body);

  class painter final : public detail::md::layout_visitor {
  public:
    painter(canvas &c RELOCO_LIFETIMEBOUND, style body, int top, int link, bool focused) noexcept
        : c_(c), body_(body), top_(top), bottom_(top + c.size().height), link_(link), focused_(focused) {}

    void line(int y, detail::md::role kind) noexcept override {
      if (kind == detail::md::role::code_block && y >= top_.get() && y < bottom_) {
        c_.fill({0, y - top_.get(), c_.size().width, 1}, U' ', c_.colors().input);
      }
    }
    void put(point at, const detail::md::glyph &g) noexcept override {
      if (at.y < top_.get() || at.y >= bottom_) {
        return;
      }
      const point p{at.x, at.y - top_.get()};
      if (g.link < 0 || !detail::md::has_scheme(g.url)) {
        (void)c_.put(p, g.ch, style_of(g));
        return;
      }
      // A web address links for the terminal too; one lookup in the frame's links for each link, not each character.
      if (g.link != linked_link_) {
        linked_.emplace(c_.linked(g.url));
        linked_link_ = g.link;
      }
      (void)linked_->put(p, g.ch, style_of(g));
    }
    [[nodiscard]] bool wants(int y) const noexcept override { return y < bottom_; }

  private:
    [[nodiscard]] style style_of(const detail::md::glyph &g) const noexcept {
      const theme &t = c_.colors();
      if (g.link >= 0 && g.link == link_.get() && focused_) {
        return t.selection;
      }
      style st = g.code || g.kind == detail::md::role::code_block ? t.input : body_;
      switch (g.kind) {
      case detail::md::role::heading1:
        st.attrs = st.attrs | attr::bold | attr::underline;
        break;
      case detail::md::role::heading:
        st.attrs = st.attrs | attr::bold;
        break;
      case detail::md::role::quote:
      case detail::md::role::rule:
        st = theme::overlay(st, t.muted);
        break;
      case detail::md::role::text:
      case detail::md::role::code_block:
      case detail::md::role::bullet:
        break;
      }
      st.attrs = g.bold ? st.attrs | attr::bold : st.attrs;
      st.attrs = g.italic ? st.attrs | attr::italic : st.attrs;
      st.attrs = g.link >= 0 ? st.attrs | attr::underline : st.attrs;
      return st;
    }

    canvas &c_;
    reloco::optional<canvas> linked_; // the canvas drawing link linked_link_, made on its first glyph
    int linked_link_{-1};
    style body_;
    reloco::cell<int> top_{0};
    int bottom_{0};
    reloco::cell<int> link_{-1};
    bool focused_{false};
  };

  painter p(c, body, top_.get(), link_.get(), focused());
  (void)detail::md::lay_out(text_.get(), size().width, p);
}

MICROVIEW_INLINE void markdown_view::handle_event(event &e) const noexcept {
  if (e.kind == event_kind::mouse) {
    if (e.button == mouse_button::wheel_up || e.button == mouse_button::wheel_down) {
      scroll_to(top_.get() + (e.button == mouse_button::wheel_up ? -3 : 3));
      e.clear();
    } else if (e.button == mouse_button::left && e.action == mouse_action::press) {
      if (const int i = link_at(e.pos); i >= 0) {
        set_current_link(i);
        follow_link(i);
        e.clear();
      }
    }
    return;
  }
  if (e.kind != event_kind::key) {
    return;
  }
  const int page = size().height > 1 ? size().height - 1 : 1;
  if (e.is_key(key::up)) {
    scroll_to(top_.get() - 1);
  } else if (e.is_key(key::down)) {
    scroll_to(top_.get() + 1);
  } else if (e.is_key(key::page_up)) {
    scroll_to(top_.get() - page);
  } else if (e.is_key(key::page_down)) {
    scroll_to(top_.get() + page);
  } else if (e.is_key(key::home)) {
    scroll_to(0);
  } else if (e.is_key(key::end)) {
    scroll_to(lines_.get());
  } else if (e.is_key(key::tab) && link_.get() + 1 < links_.get()) {
    set_current_link(link_.get() + 1); // past the last link, Tab moves the focus on
  } else if (e.code == key::back_tab && link_.get() > 0) {
    set_current_link(link_.get() - 1);
  } else if (e.is_key(key::enter) && link_.get() >= 0) {
    follow_link(link_.get());
  } else {
    return;
  }
  e.clear();
}

MICROVIEW_INLINE void markdown_view::describe(description &d) const noexcept {
  d.add("document");
  if (link_.get() >= 0) {
    d.add("link");
    d.add(link_url(link_.get()));
  }
}

MICROVIEW_INLINE MICROVIEW_IMPL(markdown_view)

} // namespace microview
