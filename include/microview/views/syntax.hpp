// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#pragma once

/** @file syntax.hpp
 * @brief Colours for source code: what `editor::set_syntax` draws with, for C and C++, JSON, TOML, shell and Python.
 *
 * @code
 * ed.set_syntax(microview::syntax::language_of("config.toml")); // nothing for a file it does not know
 * ed.set_syntax(microview::syntax::cpp);
 * @endcode
 *
 * The colours are the theme's (`theme::syntax_keyword` and those after it).
 *
 * `syntax_scanner` finds the parts of one line, without memory of its own. What goes on in the next line (a comment, a
 * raw string, a here-document) is in its `syntax_state`:
 * @code
 * microview::syntax_state state{};
 * for (string_view line : lines) {
 *   microview::syntax_scanner parts(microview::syntax::cpp, line, state);
 *   while (const auto part = parts.next()) paint(line.substr(part->from, part->to - part->from), part->kind);
 *   state = parts.state();
 * }
 * @endcode
 *
 * It knows words, numbers, strings and comments, not grammar: a language is a table (`syntax_language`), and programs
 * may have tables of their own. Text that is wrong or unfinished is coloured as far as it makes sense.
 */

#include "../config.hpp"

#include <reloco/array.hpp>
#include <reloco/lifetime.hpp>
#include <reloco/optional.hpp>
#include <reloco/span.hpp>
#include <reloco/string_view.hpp>

#include <cstddef>
#include <cstdint>

namespace microview {

/** @brief What a part of a line is. */
enum class syntax_kind : std::uint8_t {
  keyword,
  type,
  value, ///< Numbers, named constants and a shell's variables.
  string,
  comment,
  directive, ///< `#include`, a decorator, the head of a TOML table.
  key,       ///< The name before `:` or `=`.
};

/** @brief Bytes [from, to) of a line. */
struct syntax_part {
  std::size_t from{0};
  std::size_t to{0};
  syntax_kind kind{};
};

/** @brief How a language looks. Empty text means that it has no such thing. */
struct syntax_language {
  string_view name{};
  reloco::span<const string_view> keywords{};
  reloco::span<const string_view> types{};
  reloco::span<const string_view> constants{};
  string_view line_comment{}; ///< Up to the end of the line.
  string_view block_open{};   ///< A comment over several lines, up to `block_close`.
  string_view block_close{};
  string_view quotes{};          ///< The characters that begin a string.
  string_view plain_quotes{};    ///< Those of them after which `\` is a character like others.
  string_view word_characters{}; ///< What a name may have besides letters, digits and `_`.
  char directive{0};             ///< At the start of a line, with the word after it.
  char key_separator{0};         ///< The word or string before it is a key.
  char variable{0};              ///< `$name` and `${name}`.
  bool blank_before_separator{true};
  bool triple_quotes{false};  ///< Three quotes begin a string over several lines.
  bool long_strings{false};   ///< Every string may go on in the next line.
  bool raw_strings{false};    ///< `R"x(..)x"`.
  bool line_joining{false};   ///< `\` at the end of a line carries a string or `//` on.
  bool digit_quotes{false};   ///< `1'000`.
  bool dates{false};          ///< `1979-05-27T07:32:00Z` is one value.
  bool headers{false};        ///< A line of `[name]` or `[[name]]`.
  bool here_documents{false}; ///< `<<END`.
  bool suffix_t{false};       ///< Words that end in `_t` are types.
};

namespace syntax {

namespace detail {
inline constexpr reloco::array<string_view, 81> cpp_keywords{{"alignas",
                                                              "alignof",
                                                              "asm",
                                                              "auto",
                                                              "break",
                                                              "case",
                                                              "catch",
                                                              "class",
                                                              "co_await",
                                                              "co_return",
                                                              "co_yield",
                                                              "concept",
                                                              "const",
                                                              "consteval",
                                                              "constexpr",
                                                              "constinit",
                                                              "const_cast",
                                                              "continue",
                                                              "decltype",
                                                              "default",
                                                              "delete",
                                                              "do",
                                                              "dynamic_cast",
                                                              "else",
                                                              "enum",
                                                              "explicit",
                                                              "export",
                                                              "extern",
                                                              "final",
                                                              "for",
                                                              "friend",
                                                              "goto",
                                                              "if",
                                                              "import",
                                                              "inline",
                                                              "module",
                                                              "mutable",
                                                              "namespace",
                                                              "new",
                                                              "noexcept",
                                                              "operator",
                                                              "override",
                                                              "private",
                                                              "protected",
                                                              "public",
                                                              "register",
                                                              "reinterpret_cast",
                                                              "requires",
                                                              "restrict",
                                                              "return",
                                                              "sizeof",
                                                              "static",
                                                              "static_assert",
                                                              "static_cast",
                                                              "struct",
                                                              "switch",
                                                              "template",
                                                              "this",
                                                              "thread_local",
                                                              "throw",
                                                              "try",
                                                              "typedef",
                                                              "typeid",
                                                              "typename",
                                                              "union",
                                                              "using",
                                                              "virtual",
                                                              "volatile",
                                                              "while",
                                                              "and",
                                                              "or",
                                                              "not",
                                                              "xor",
                                                              "bitand",
                                                              "bitor",
                                                              "compl",
                                                              "and_eq",
                                                              "or_eq",
                                                              "not_eq",
                                                              "xor_eq",
                                                              "_Atomic"}};
inline constexpr reloco::array<string_view, 17> cpp_types{{"bool", "char", "char8_t", "char16_t", "char32_t", "double",
                                                           "float", "int", "long", "short", "signed", "unsigned",
                                                           "void", "wchar_t", "string", "string_view", "byte"}};
inline constexpr reloco::array<string_view, 5> cpp_constants{{"true", "false", "nullptr", "NULL", "nullopt"}};
inline constexpr reloco::array<string_view, 3> json_constants{{"true", "false", "null"}};
inline constexpr reloco::array<string_view, 4> toml_constants{{"true", "false", "inf", "nan"}};
inline constexpr reloco::array<string_view, 32> shell_keywords{
    {"if",      "then",  "else",     "elif",   "fi",     "for",  "while", "until",    "do",    "done",   "case",
     "esac",    "in",    "function", "select", "return", "exit", "break", "continue", "local", "export", "readonly",
     "declare", "unset", "set",      "shift",  "trap",   "eval", "exec",  "source",   "alias", "time"}};
inline constexpr reloco::array<string_view, 34> python_keywords{
    {"and",    "as",   "assert", "async",  "await",    "break", "class", "continue", "def",
     "del",    "elif", "else",   "except", "finally",  "for",   "from",  "global",   "if",
     "import", "in",   "is",     "lambda", "nonlocal", "not",   "or",    "pass",     "raise",
     "return", "try",  "while",  "with",   "yield",    "match", "case"}};
inline constexpr reloco::array<string_view, 14> python_types{{"bool", "bytearray", "bytes", "complex", "dict", "float",
                                                              "frozenset", "int", "list", "object", "set", "str",
                                                              "tuple", "type"}};
inline constexpr reloco::array<string_view, 5> python_constants{{"True", "False", "None", "self", "NotImplemented"}};

[[nodiscard]] constexpr syntax_language make_cpp() noexcept {
  syntax_language l{};
  l.name = "C++";
  l.keywords = cpp_keywords;
  l.types = cpp_types;
  l.constants = cpp_constants;
  l.line_comment = "//";
  l.block_open = "/*";
  l.block_close = "*/";
  l.quotes = "\"'";
  l.directive = '#';
  l.raw_strings = true;
  l.line_joining = true;
  l.digit_quotes = true;
  l.suffix_t = true;
  return l;
}
[[nodiscard]] constexpr syntax_language make_json() noexcept {
  syntax_language l{};
  l.name = "JSON";
  l.constants = json_constants;
  l.quotes = "\"";
  l.key_separator = ':';
  return l;
}
[[nodiscard]] constexpr syntax_language make_toml() noexcept {
  syntax_language l{};
  l.name = "TOML";
  l.constants = toml_constants;
  l.line_comment = "#";
  l.quotes = "\"'";
  l.plain_quotes = "'";
  l.word_characters = "-";
  l.key_separator = '=';
  l.triple_quotes = true;
  l.dates = true;
  l.headers = true;
  return l;
}
[[nodiscard]] constexpr syntax_language make_shell() noexcept {
  syntax_language l{};
  l.name = "shell";
  l.keywords = shell_keywords;
  l.line_comment = "#";
  l.quotes = "\"'`";
  l.plain_quotes = "'";
  l.word_characters = "-";
  l.key_separator = '=';
  l.variable = '$';
  l.blank_before_separator = false;
  l.long_strings = true;
  l.here_documents = true;
  return l;
}
[[nodiscard]] constexpr syntax_language make_python() noexcept {
  syntax_language l{};
  l.name = "Python";
  l.keywords = python_keywords;
  l.types = python_types;
  l.constants = python_constants;
  l.line_comment = "#";
  l.quotes = "\"'";
  l.directive = '@';
  l.triple_quotes = true;
  l.line_joining = true;
  return l;
}
} // namespace detail

inline constexpr syntax_language cpp = detail::make_cpp(); ///< C too.
inline constexpr syntax_language json = detail::make_json();
inline constexpr syntax_language toml = detail::make_toml();
inline constexpr syntax_language shell = detail::make_shell();
inline constexpr syntax_language python = detail::make_python();

/** @brief The language of the file @p name, by its ending; nothing for one that is not known. */
[[nodiscard]] MICROVIEW_API reloco::optional<const syntax_language &> language_of(string_view name) noexcept;
} // namespace syntax

/** @brief What a line begins inside of, from the lines before it. */
struct syntax_state {
  enum class inside : std::uint8_t { nothing, comment, line_comment, string, here_document };
  inside where{inside::nothing};
  bool escapes{false};           ///< In a string: whether `\` takes the next character along.
  std::uint8_t end_size{0};      ///< How much of `end` is used.
  reloco::array<char, 20> end{}; ///< What a string or a here-document ends with.

  [[nodiscard]] friend bool operator==(const syntax_state &a, const syntax_state &b) noexcept {
    return a.where == b.where && a.escapes == b.escapes && a.ending() == b.ending();
  }
  [[nodiscard]] friend bool operator!=(const syntax_state &a, const syntax_state &b) noexcept { return !(a == b); }
  [[nodiscard]] string_view ending() const noexcept RELOCO_LIFETIMEBOUND {
    return string_view(reloco::span<const char>(end).first(end_size));
  }
};

/** @brief Finds the parts of one line, from left to right. What is between them is plain text. */
class RELOCO_POINTER MICROVIEW_API syntax_scanner {
public:
  /** @brief @p line has no line break. */
  syntax_scanner(const syntax_language &language RELOCO_LIFETIMEBOUND, string_view line RELOCO_LIFETIMEBOUND,
                 const syntax_state &state = {}) noexcept
      : language_(language), line_(line), state_(state) {}

  /** @brief The next part; nothing at the end of the line. */
  [[nodiscard]] reloco::optional<syntax_part> next() noexcept;
  /** @brief What the next line begins inside of: right once `next` gave nothing. */
  [[nodiscard]] const syntax_state &state() const noexcept RELOCO_LIFETIMEBOUND { return state_; }

private:
  [[nodiscard]] bool here(string_view s) const noexcept { return !s.empty() && line_.substr(at_, s.size()) == s; }
  [[nodiscard]] bool in_word(char c) const noexcept;
  [[nodiscard]] std::size_t after_blanks(std::size_t at) const noexcept;
  [[nodiscard]] std::size_t after_word(std::size_t at) const noexcept;
  [[nodiscard]] bool separator_after(std::size_t at) const noexcept;
  [[nodiscard]] bool joined() const noexcept;
  void go_on(string_view ending, bool escapes, syntax_state::inside where) noexcept;
  [[nodiscard]] syntax_part part_to(std::size_t to, syntax_kind kind) noexcept;
  [[nodiscard]] syntax_part comment() noexcept;
  [[nodiscard]] syntax_part string_from(std::size_t body, string_view ending, bool escapes, bool over_lines) noexcept;
  [[nodiscard]] syntax_part quoted() noexcept;
  [[nodiscard]] syntax_part continued() noexcept;
  [[nodiscard]] syntax_part directive() noexcept;
  [[nodiscard]] syntax_part number() noexcept;
  [[nodiscard]] syntax_part variable() noexcept;
  [[nodiscard]] std::size_t header() const noexcept;
  [[nodiscard]] bool raw_string(std::size_t quote, syntax_part &out) noexcept;
  void here_document() noexcept;
  [[nodiscard]] reloco::optional<syntax_part> word() noexcept;

  const syntax_language &language_;
  string_view line_;
  syntax_state state_;
  syntax_state after_{}; // a here-document that begins with the next line
  std::size_t at_{0};
  bool begun_{false};   // something other than blanks came before
  bool include_{false}; // `<name>` is a string
};

} // namespace microview

#if MICROVIEW_SHARED_PROVIDE_DEFINITIONS
#include "syntax.ipp"
#endif
