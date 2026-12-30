// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

// The languages an editor colours, and that it does.

#include <gtest/gtest.h>

#include <microview/application.hpp>
#include <microview/backends/memory_backend.hpp>
#include <microview/theme.hpp>
#include <microview/views/editor.hpp>
#include <microview/views/syntax.hpp>
#include <microview/views/window.hpp>

#include <reloco/array.hpp>
#include <reloco/default_allocator.hpp>

#include <string>

using namespace microview;

namespace {

// The parts of @p text, each as the letter of its kind (k t v s c d n), ':' and its text; '~' between two lines.
std::string parts(const syntax_language &language, string_view text) {
  constexpr reloco::array<char, 7> letters{{'k', 't', 'v', 's', 'c', 'd', 'n'}};
  std::string out;
  syntax_state state{};
  for (;;) {
    const std::size_t end = text.find('\n');
    const string_view line = end == string_view::npos ? text : text.substr(0, end);
    syntax_scanner scanner(language, line, state);
    std::size_t last = 0;
    while (const auto p = scanner.next()) {
      EXPECT_LE(last, p->from);
      EXPECT_LT(p->from, p->to);
      EXPECT_LE(p->to, line.size());
      last = p->to;
      if (!string_view(out).ends_with("~") && !out.empty()) {
        out += ' ';
      }
      out += letters[static_cast<std::size_t>(p->kind)];
      out += ':';
      out += std::string(line.substr(p->from, p->to - p->from).to_std());
    }
    EXPECT_FALSE(scanner.next().has_value());
    state = scanner.state();
    if (end == string_view::npos) {
      return out;
    }
    out += '~';
    text = text.substr(end + 1);
  }
}

} // namespace

TEST(Syntax, Cpp) {
  using syntax::cpp;
  EXPECT_EQ(parts(cpp, "const int x = 1'000u;  // a"), "k:const t:int v:1'000u c:// a");
  EXPECT_EQ(parts(cpp, "#include <vector>"), "d:#include s:<vector>");
  EXPECT_EQ(parts(cpp, "  # if x < y && 0x1p+3 > .5e-7+2"), "d:# if v:0x1p+3 v:.5e-7 v:2");
  EXPECT_EQ(parts(cpp, "std::uint8_t a = b.if + true"), "t:uint8_t v:true");
  EXPECT_EQ(parts(cpp, R"("a\"b" + '\'' + "un)"), R"(s:"a\"b" s:'\'' s:"un)");
}

TEST(Syntax, CppOverSeveralLines) {
  using syntax::cpp;
  EXPECT_EQ(parts(cpp, "a /* b\n if\n */ if"), "c:/* b~c: if~c: */ k:if");
  EXPECT_EQ(parts(cpp, "a /**/ if /*/ if"), "c:/**/ k:if c:/*/ if");
  EXPECT_EQ(parts(cpp, "// a \\\nif\nif"), "c:// a \\~c:if~k:if");
  EXPECT_EQ(parts(cpp, "\"a\\\nif\" if"), "s:\"a\\~s:if\" k:if");
  EXPECT_EQ(parts(cpp, "\"a\nif"), "s:\"a~k:if"); // a string nobody closed ends with its line
}

TEST(Syntax, RawStrings) {
  using syntax::cpp;
  EXPECT_EQ(parts(cpp, "R\"y(a\")\n\\)x\"b\n)y\" if"), "s:R\"y(a\")~s:\\)x\"b~s:)y\" k:if");
  EXPECT_EQ(parts(cpp, "u8R\"(a)\" LR\"(\\)\""), "s:u8R\"(a)\" s:LR\"(\\)\"");
  EXPECT_EQ(parts(cpp, "R\"0123456789abcdef(\"\n)0123456789abcdef\" if"),
            "s:R\"0123456789abcdef(\"~s:)0123456789abcdef\" k:if");
  EXPECT_EQ(parts(cpp, "R\"0123456789abcdefg(x"), "s:\"0123456789abcdefg(x"); // too long for C++
}

TEST(Syntax, Json) {
  using syntax::json;
  EXPECT_EQ(parts(json, R"({"a" : "b", "c\"": -1.5e3, "d": [true, null]})"),
            R"(n:"a" s:"b" n:"c\"" v:1.5e3 n:"d" v:true v:null)");
}

TEST(Syntax, Toml) {
  using syntax::toml;
  EXPECT_EQ(parts(toml, "[a.\"b]\"] # x"), "d:[a.\"b]\"] c:# x");
  EXPECT_EQ(parts(toml, "[[x]]"), "d:[[x]]");
  EXPECT_EQ(parts(toml, "ab.\"q\".c-d = 1979-05-27T07:32:00Z"), "n:ab n:\"q\" n:c-d v:1979-05-27T07:32:00Z");
  EXPECT_EQ(parts(toml, "7 = [ 1, 2]\n[3, 4],"), "n:7 v:1 v:2~v:3 v:4");
  EXPECT_EQ(parts(toml, "a = \"\"\"b\n x=1\n\\\"\"\"\"\"\" # c"), "n:a s:\"\"\"b~s: x=1~s:\\\"\"\"\" s:\"\" c:# c");
  EXPECT_EQ(parts(toml, "a = 'b\\' # c"), "n:a s:'b\\' c:# c");
}

TEST(Syntax, Shell) {
  using syntax::shell;
  EXPECT_EQ(parts(shell, "if [ $a = \"$b\" ]; then ls --if; fi"), "k:if v:$a s:\"$b\" k:then k:fi");
  EXPECT_EQ(parts(shell, "XY=${a#b} x#y $? #c"), "n:XY v:${a#b} v:$? c:#c");
  EXPECT_EQ(parts(shell, "echo \\\" 'if\n\\' if"), "s:'if~s:\\' k:if");
  EXPECT_EQ(parts(shell, "cat <<-'E ND' | if\n$a\n E ND\n\tE ND\nif"), "s:'E ND' k:if~s:$a~s: E ND~s:\tE ND~k:if");
  EXPECT_EQ(parts(shell, "cat <<END >x\n\nEND\nif"), "~~s:END~k:if");
  EXPECT_EQ(parts(shell, "cat <<<END\nif"), "~k:if");
}

TEST(Syntax, Python) {
  using syntax::python;
  EXPECT_EQ(parts(python, "@a.b\ndef f(x: list = None): # y"), "d:@a.b~k:def t:list v:None c:# y");
  EXPECT_EQ(parts(python, "a = '''if\n\"\"\"\n''' if"), "s:'''if~s:\"\"\"~s:''' k:if");
}

TEST(Syntax, AnyTextIsScannedToItsEnd) {
  const string_view hard = "R\"abc(x)\" <<A <<- <<' ${ $ 0x 1e+ /* \" ' ''' \"\"\" [ [[ ]] a. = \xff\x80 \\";
  for (const syntax_language &l : {syntax::cpp, syntax::json, syntax::toml, syntax::shell, syntax::python}) {
    for (std::size_t from = 0; from < hard.size(); ++from) {
      for (std::size_t n = 0; from + n <= hard.size(); ++n) {
        (void)parts(l, hard.substr(from, n));
      }
    }
  }
}

TEST(Syntax, TheLanguageOfAFile) {
  const auto name = [](string_view file) {
    const auto l = syntax::language_of(file);
    return l ? std::string(l->name.to_std()) : std::string();
  };
  EXPECT_EQ(name("src/a.ipp"), "C++");
  EXPECT_EQ(name("a.json"), "JSON");
  EXPECT_EQ(name("Cargo.toml"), "TOML");
  EXPECT_EQ(name("x.sh"), "shell");
  EXPECT_EQ(name("x.py"), "Python");
  EXPECT_EQ(name("notes.txt"), "");
}

TEST(Syntax, TheEditorColoursWhatItShows) {
  memory_backend screen{{40, 6}};
  application app{screen};
  window w{{0, 0, 40, 6}, "a.cpp"};
  editor ed{{1, 1, 38, 4}, reloco::default_allocator(), 64 * 1024};
  w.insert(ed);
  app.desktop().insert(w);
  ed.set_undo_allocator(reloco::default_allocator(), 4096);
  ASSERT_TRUE(ed.set_text("/* a\nif\n*/ if\nx\nif\ny\nz\nint"));
  ed.set_syntax(syntax::cpp);
  ASSERT_TRUE(app.start());
  ASSERT_TRUE(app.pump());
  const auto fg = [&](int x, int y) {
    const point o = ed.screen_origin();
    return screen.frame()->at({o.x + x, o.y + y}).st.fg;
  };
  const theme &t = default_theme;
  EXPECT_EQ(fg(0, 0), t.syntax_comment.fg);
  EXPECT_EQ(fg(0, 1), t.syntax_comment.fg); // inside of the comment that the line above began
  EXPECT_EQ(fg(1, 2), t.syntax_comment.fg);
  EXPECT_EQ(fg(3, 2), t.syntax_keyword.fg);

  // Scrolled down, the comment is above the view.
  ed.select(ed.text()->size(), ed.text()->size());
  ASSERT_TRUE(app.pump());
  EXPECT_EQ(fg(0, 0), t.syntax_keyword.fg);
  EXPECT_EQ(fg(0, 3), t.syntax_type.fg);
  // Its end goes, and all that follows is in it.
  ed.select(8, 10);
  ASSERT_TRUE(ed.insert_text("  "));
  ed.select(ed.text()->size(), ed.text()->size());
  ASSERT_TRUE(app.pump());
  EXPECT_EQ(fg(0, 0), t.syntax_comment.fg);
  EXPECT_EQ(fg(0, 3), t.syntax_comment.fg);
  ASSERT_TRUE(ed.undo());
  ed.select(ed.text()->size(), ed.text()->size());
  ASSERT_TRUE(app.pump());
  EXPECT_EQ(fg(0, 3), t.syntax_type.fg);

  ed.set_syntax(reloco::nullopt);
  ASSERT_TRUE(app.pump());
  EXPECT_EQ(fg(0, 3), t.input_focused.fg);
}
