// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#pragma once

#include "syntax.hpp"

#include <reloco/inline_string.hpp>
#include <reloco/int_ops.hpp>

namespace microview {

namespace detail::syntax_text {

[[nodiscard]] constexpr bool digit(char c) noexcept { return c >= '0' && c <= '9'; }
[[nodiscard]] constexpr bool blank(char c) noexcept { return c == ' ' || c == '\t' || c == '\r'; }
[[nodiscard]] constexpr bool letter(char c) noexcept {
  return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_' || static_cast<unsigned char>(c) >= 0x80U;
}
[[nodiscard]] constexpr bool one_of(string_view set, char c) noexcept { return set.find(c) != string_view::npos; }
[[nodiscard]] constexpr bool listed(reloco::span<const string_view> words, string_view w) noexcept {
  for (const string_view x : words) {
    if (x == w) {
      return true;
    }
  }
  return false;
}
[[nodiscard]] constexpr bool ends_in(string_view s, string_view end) noexcept {
  return s.size() >= end.size() && s.substr(s.size() - end.size()) == end;
}

} // namespace detail::syntax_text

namespace syntax {

MICROVIEW_INLINE reloco::optional<const syntax_language &> language_of(string_view name) noexcept {
  using microview::detail::syntax_text::ends_in;
  constexpr reloco::array<string_view, 13> c_endings{
      {".c", ".h", ".cc", ".hh", ".cpp", ".hpp", ".cxx", ".hxx", ".ipp", ".inl", ".tpp", ".ino", ".cppm"}};
  for (const string_view e : c_endings) {
    if (ends_in(name, e)) {
      return cpp;
    }
  }
  if (ends_in(name, ".json") || ends_in(name, ".jsonl")) {
    return json;
  }
  if (ends_in(name, ".toml")) {
    return toml;
  }
  if (ends_in(name, ".sh") || ends_in(name, ".bash") || ends_in(name, ".zsh")) {
    return shell;
  }
  if (ends_in(name, ".py") || ends_in(name, ".pyi")) {
    return python;
  }
  return reloco::nullopt;
}

} // namespace syntax

MICROVIEW_INLINE bool syntax_scanner::in_word(char c) const noexcept {
  using namespace detail::syntax_text;
  return letter(c) || digit(c) || one_of(language_.word_characters, c);
}

MICROVIEW_INLINE std::size_t syntax_scanner::after_blanks(std::size_t at) const noexcept {
  while (at < line_.size() && detail::syntax_text::blank(line_[at])) {
    ++at;
  }
  return at;
}

MICROVIEW_INLINE std::size_t syntax_scanner::after_word(std::size_t at) const noexcept {
  while (at < line_.size() && in_word(line_[at])) {
    ++at;
  }
  return at;
}

// Whether what ends at @p at is a key: the separator follows, or `.` and more of the key.
MICROVIEW_INLINE bool syntax_scanner::separator_after(std::size_t at) const noexcept {
  if (language_.key_separator == 0) {
    return false;
  }
  for (;;) {
    at = language_.blank_before_separator ? after_blanks(at) : at;
    if (at >= line_.size()) {
      return false;
    }
    if (line_[at] == language_.key_separator) {
      return true;
    }
    if (line_[at] != '.' || !language_.headers) {
      return false;
    }
    at = after_blanks(at + 1);
    if (at < line_.size() && detail::syntax_text::one_of(language_.quotes, line_[at])) {
      const std::size_t close = line_.find(line_[at], at + 1);
      if (close == string_view::npos) {
        return false;
      }
      at = close + 1;
    } else {
      const std::size_t end = after_word(at);
      if (end == at) {
        return false;
      }
      at = end;
    }
  }
}

MICROVIEW_INLINE bool syntax_scanner::joined() const noexcept {
  return language_.line_joining && !line_.empty() && line_.back() == '\\';
}

MICROVIEW_INLINE void syntax_scanner::go_on(string_view ending, bool escapes, syntax_state::inside where) noexcept {
  syntax_state s{};
  if (ending.size() <=
      s.end.size()) { // the longest of a raw string is 18; a longer name of a here-document is not kept
    for (std::size_t i = 0; i < ending.size(); ++i) {
      s.end[i] = ending[i];
    }
    s.end_size = static_cast<std::uint8_t>(ending.size() & 0x1FU);
    s.where = where;
    s.escapes = escapes;
  }
  if (where == syntax_state::inside::here_document) {
    after_ = s;
  } else {
    state_ = s;
  }
}

MICROVIEW_INLINE syntax_part syntax_scanner::part_to(std::size_t to, syntax_kind kind) noexcept {
  const syntax_part p{at_, to < line_.size() ? to : line_.size(), kind};
  at_ = p.to;
  begun_ = true;
  return p;
}

// From where it is to the end of a comment over several lines, or of the line.
MICROVIEW_INLINE syntax_part syntax_scanner::comment() noexcept {
  const bool begins = state_.where != syntax_state::inside::comment;
  const std::size_t close = line_.find(language_.block_close, begins ? at_ + language_.block_open.size() : at_);
  if (close == string_view::npos) {
    go_on({}, false, syntax_state::inside::comment);
    return part_to(line_.size(), syntax_kind::comment);
  }
  state_ = {};
  return part_to(close + language_.block_close.size(), syntax_kind::comment);
}

// The rest of a string: from @p body up to @p ending, which goes on in the next line if it may.
MICROVIEW_INLINE syntax_part syntax_scanner::string_from(std::size_t body, string_view ending, bool escapes,
                                                         bool over_lines) noexcept {
  for (std::size_t i = body; i < line_.size(); ++i) {
    if (escapes && line_[i] == '\\') {
      ++i;
    } else if (line_.substr(i, ending.size()) == ending) {
      const std::size_t end = i + ending.size();
      state_ = {};
      return part_to(end, separator_after(end) ? syntax_kind::key : syntax_kind::string);
    }
  }
  if (over_lines || (escapes && joined())) {
    go_on(ending, escapes, syntax_state::inside::string);
  } else {
    state_ = {};
  }
  return part_to(line_.size(), syntax_kind::string);
}

MICROVIEW_INLINE syntax_part syntax_scanner::quoted() noexcept {
  const char q = line_[at_];
  const bool escapes = !detail::syntax_text::one_of(language_.plain_quotes, q);
  if (language_.triple_quotes && line_.substr(at_ + 1, 1) == line_.substr(at_, 1) &&
      line_.substr(at_ + 2, 1) == line_.substr(at_, 1)) {
    return string_from(at_ + 3, line_.substr(at_, 3), escapes, true);
  }
  return string_from(at_ + 1, line_.substr(at_, 1), escapes, language_.long_strings);
}

// The start of a line that is inside of something.
MICROVIEW_INLINE syntax_part syntax_scanner::continued() noexcept {
  switch (state_.where) {
  case syntax_state::inside::comment:
    return comment();
  case syntax_state::inside::string: {
    const syntax_state s = state_;
    const bool over_lines = language_.long_strings || s.end_size > 1;
    return string_from(0, s.ending(), s.escapes, over_lines);
  }
  case syntax_state::inside::here_document: {
    std::size_t from = 0;
    while (from < line_.size() && line_[from] == '\t') {
      ++from;
    }
    if (line_.substr(from) == state_.ending()) {
      state_ = {};
    }
    return part_to(line_.size(), syntax_kind::string);
  }
  case syntax_state::inside::line_comment:
  case syntax_state::inside::nothing:
    break;
  }
  if (!joined()) {
    state_ = {};
  }
  return part_to(line_.size(), syntax_kind::comment);
}

MICROVIEW_INLINE syntax_part syntax_scanner::directive() noexcept {
  const std::size_t name = after_blanks(at_ + 1);
  std::size_t end = after_word(name);
  while (end < line_.size() && line_[end] == '.') { // a decorator's name may have several parts
    end = after_word(end + 1);
  }
  const string_view word = line_.substr(name, end - name);
  include_ = word == "include" || word == "import" || word == "include_next" || word == "embed";
  return part_to(end, syntax_kind::directive);
}

MICROVIEW_INLINE syntax_part syntax_scanner::number() noexcept {
  using namespace detail::syntax_text;
  std::size_t i = at_;
  const bool hex = line_[i] == '0' && i + 1 < line_.size() && (line_[i + 1] == 'x' || line_[i + 1] == 'X');
  while (i < line_.size()) {
    const char c = line_[i];
    const bool digit_next = i + 1 < line_.size() && (digit(line_[i + 1]) || (hex && letter(line_[i + 1])));
    const char before = i > at_ ? line_[i - 1] : ' ';
    const bool exponent = hex ? before == 'p' || before == 'P' : before == 'e' || before == 'E';
    if (letter(c) || digit(c) || c == '.' || (c == '\'' && language_.digit_quotes && digit_next) ||
        ((c == '+' || c == '-') && exponent && digit_next) ||
        ((c == '-' || c == ':' || c == '+') && language_.dates && digit(before) && digit_next)) {
      ++i;
    } else {
      break;
    }
  }
  return part_to(i, separator_after(i) ? syntax_kind::key : syntax_kind::value);
}

MICROVIEW_INLINE syntax_part syntax_scanner::variable() noexcept {
  using namespace detail::syntax_text;
  std::size_t end = at_ + 1;
  if (end < line_.size() && line_[end] == '{') {
    const std::size_t close = line_.find('}', end);
    end = close == string_view::npos ? line_.size() : close + 1;
  } else if (end < line_.size() && letter(line_[end])) {
    while (end < line_.size() && (letter(line_[end]) || digit(line_[end]))) {
      ++end;
    }
  } else if (end < line_.size() && (digit(line_[end]) || one_of("@*#?!$-", line_[end]))) {
    ++end;
  }
  return part_to(end, syntax_kind::value);
}

// The end of a line's `[name]`, or 0 when it is something else, such as a row of an array.
MICROVIEW_INLINE std::size_t syntax_scanner::header() const noexcept {
  using namespace detail::syntax_text;
  std::size_t i = at_;
  while (i < line_.size() && line_[i] == '[') {
    ++i;
  }
  const std::size_t open = i - at_;
  while (i < line_.size() && line_[i] != ']') {
    if (one_of(language_.quotes, line_[i])) {
      i = line_.find(line_[i], i + 1);
      if (i == string_view::npos) {
        return 0;
      }
    } else if (!in_word(line_[i]) && line_[i] != '.' && !blank(line_[i])) {
      return 0;
    }
    ++i;
  }
  std::size_t closed = 0;
  while (i < line_.size() && line_[i] == ']') {
    ++i;
    ++closed;
  }
  const std::size_t rest = after_blanks(i);
  const bool alone =
      rest >= line_.size() || line_.substr(rest, language_.line_comment.size()) == language_.line_comment;
  return open == closed && open <= 2 && alone ? i : 0;
}

// `R"x(`, whose quote is at @p quote: up to `)x"`.
MICROVIEW_INLINE bool syntax_scanner::raw_string(std::size_t quote, syntax_part &out) noexcept {
  const string_view rest = line_.substr(quote).substr(1);
  const std::size_t name = rest.find('(');
  reloco::inline_string<18> ending; // a name has up to 16 characters
  if (name == string_view::npos || !ending.try_append(")") || !ending.try_append(rest.substr(0, name)) ||
      !ending.try_append("\"")) {
    return false;
  }
  out = string_from(reloco::saturating_sum(quote, name, std::size_t{2}), ending, false, true);
  return true;
}

// `<<END`, `<<-END` or `<<'END'`: the text is what the next line begins with.
MICROVIEW_INLINE void syntax_scanner::here_document() noexcept {
  std::size_t i = at_ + 2;
  i += i < line_.size() && line_[i] == '-' ? 1U : 0U;
  i = after_blanks(i);
  if (i < line_.size() && (line_[i] == '\'' || line_[i] == '"')) {
    const std::size_t close = line_.find(line_[i], i + 1);
    if (close != string_view::npos && close > i + 1) {
      go_on(line_.substr(i + 1, close - i - 1), false, syntax_state::inside::here_document);
    }
  } else if (i < line_.size() && detail::syntax_text::letter(line_[i])) {
    go_on(line_.substr(i, after_word(i) - i), false, syntax_state::inside::here_document);
  }
}

// The word at the cursor; nothing when it is no special one.
MICROVIEW_INLINE reloco::optional<syntax_part> syntax_scanner::word() noexcept {
  using detail::syntax_text::listed;
  const std::size_t end = after_word(at_);
  const string_view w = line_.substr(at_, end - at_);
  if (language_.raw_strings && end < line_.size() && line_[end] == '"' && w.back() == 'R' && w.size() <= 3) {
    if (syntax_part raw; raw_string(end, raw)) {
      return raw;
    }
  }
  // `--if` is no keyword, nor is `x.in`.
  const char before = at_ > 0 ? line_[at_ - 1] : ' ';
  const bool alone = before != '.' && !detail::syntax_text::one_of(language_.word_characters, before);
  if (separator_after(end)) {
    return part_to(end, syntax_kind::key);
  }
  if (alone && listed(language_.keywords, w)) {
    return part_to(end, syntax_kind::keyword);
  }
  if (alone && listed(language_.constants, w)) {
    return part_to(end, syntax_kind::value);
  }
  if (listed(language_.types, w) || (language_.suffix_t && w.size() > 2 && detail::syntax_text::ends_in(w, "_t"))) {
    return part_to(end, syntax_kind::type);
  }
  (void)part_to(end, syntax_kind::keyword); // steps over it
  return reloco::nullopt;
}

MICROVIEW_INLINE reloco::optional<syntax_part> syntax_scanner::next() noexcept {
  using namespace detail::syntax_text;
  if (at_ == 0 && !begun_ && state_.where != syntax_state::inside::nothing) {
    const syntax_part p = continued();
    if (p.from < p.to) {
      return p;
    }
  }
  while (at_ < line_.size()) {
    const char c = line_[at_];
    if (blank(c)) {
      ++at_;
      continue;
    }
    const bool first = !begun_;
    begun_ = true;
    if (here(language_.block_open)) {
      return comment();
    }
    // In a shell `#` begins a comment only at the start of a word.
    if (here(language_.line_comment) &&
        (language_.variable == 0 || at_ == 0 || blank(line_[at_ - 1]) || line_[at_ - 1] == ';')) {
      if (joined()) {
        go_on({}, false, syntax_state::inside::line_comment);
      }
      return part_to(line_.size(), syntax_kind::comment);
    }
    if (first && language_.directive != 0 && c == language_.directive) {
      return directive();
    }
    if (first && language_.headers && c == '[') {
      if (const std::size_t end = header(); end != 0) {
        return part_to(end, syntax_kind::directive);
      }
    }
    if (include_ && c == '<') {
      include_ = false;
      if (const std::size_t close = line_.find('>', at_); close != string_view::npos) {
        return part_to(close + 1, syntax_kind::string);
      }
    }
    if (one_of(language_.quotes, c)) {
      return quoted();
    }
    if (digit(c) || (c == '.' && at_ + 1 < line_.size() && digit(line_[at_ + 1]))) {
      return number();
    }
    if (letter(c)) {
      if (const reloco::optional<syntax_part> w = word()) {
        return w;
      }
      continue;
    }
    if (language_.variable != 0 && c == language_.variable) {
      return variable();
    }
    if (language_.here_documents && line_.substr(at_, 2) == "<<") {
      if (line_.substr(at_, 3) == "<<<") {
        at_ += 3; // a string for the input, not a document
        continue;
      }
      here_document();
      at_ += 2;
      continue;
    }
    at_ += language_.variable != 0 && c == '\\' && at_ + 1 < line_.size() ? 2U : 1U; // `\"` begins no string
  }
  if (state_.where == syntax_state::inside::nothing && after_.where != syntax_state::inside::nothing) {
    state_ = after_;
    after_ = {};
  }
  return reloco::nullopt;
}

} // namespace microview
