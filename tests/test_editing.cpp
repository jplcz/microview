// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

// Undo and redo (edit_history, the editor, the input line) and the editor's word wrap.

#include <gtest/gtest.h>

#include <microview/application.hpp>
#include <microview/backends/memory_backend.hpp>
#include <microview/views/controls.hpp>
#include <microview/views/editor.hpp>
#include <microview/views/validator.hpp>
#include <microview/views/window.hpp>

#include <array>
#include <string>

using namespace microview;

namespace {

std::string str(string_view s) { return std::string(s.to_std()); }
std::string str(const reloco::cell_ref<string_view> &s) { return str(*s); }

std::string row(const memory_backend &m, int y) {
  std::array<char, 512> buf{};
  const std::size_t n = m.row_text(y, buf);
  return std::string(reloco::string_view(reloco::span<const char>(buf).subspan(0, n)).to_std());
}

void send(const application &app, const memory_backend &screen, const event &e) {
  ASSERT_TRUE(screen.push(e));
  ASSERT_TRUE(app.pump());
}

void type(const application &app, const memory_backend &screen, std::string_view text) {
  for (const char c : text) {
    send(app, screen, c == '\n' ? event::key_press(key::enter) : event::character(static_cast<char32_t>(c)));
  }
}

template <std::size_t N> reloco::span<char> span_of(std::array<char, N> &a RELOCO_LIFETIMEBOUND) {
  return reloco::span<char>(a.data(), a.size());
}

const event undo_key = event::character(U'z', modifiers::ctrl);
const event redo_key = event::character(U'y', modifiers::ctrl);

// A window holding one editor, its text and undo storage, started on a memory backend.
struct editor_fixture {
  explicit editor_fixture(extent size = {20, 6})
      : screen({40, 12}), app(screen), ed({1, 1, size.width, size.height}, span_of(text)) {
    ed.set_undo_buffer(span_of(undo));
    w.insert(ed);
    app.desktop().insert(w);
  }
  std::array<char, 256> text{};
  std::array<char, 256> undo{};
  memory_backend screen;
  application app;
  window w{{0, 0, 40, 10}, "Edit"};
  editor ed;
};

} // namespace

TEST(EditHistory, GroupsTypingByWordAndDeletionsByRun) {
  std::array<char, 256> storage{};
  edit_history h;
  EXPECT_FALSE(h.enabled());
  h.set_storage(span_of(storage));
  EXPECT_TRUE(h.enabled());
  h.record(0, "", "a", 0, 0, edit_kind::typing);
  h.record(1, "", "b", 1, 1, edit_kind::typing);
  h.record(2, "", " ", 2, 2, edit_kind::typing); // a space continues the word before it
  h.record(3, "", "c", 3, 3, edit_kind::typing); // a new word: a new step
  edit_history::change c;
  ASSERT_TRUE(h.undo(c));
  EXPECT_EQ(c.at, 3U);
  EXPECT_EQ(str(c.inserted), "c");
  ASSERT_TRUE(h.undo(c));
  EXPECT_EQ(c.at, 0U);
  EXPECT_EQ(str(c.inserted), "ab ");
  EXPECT_EQ(c.cursor, 0U);
  EXPECT_FALSE(h.undo(c));
  ASSERT_TRUE(h.redo(c));
  EXPECT_EQ(str(c.inserted), "ab ");

  h.clear();
  h.record(4, "d", "", 5, 5, edit_kind::deleting); // Backspace, Backspace: "cd" from "abcd"
  h.record(3, "c", "", 4, 4, edit_kind::deleting);
  h.record(3, "x", "", 3, 3, edit_kind::deleting); // then Delete at the same place
  ASSERT_TRUE(h.undo(c));
  EXPECT_EQ(c.at, 3U);
  EXPECT_EQ(str(c.removed), "cdx");
  EXPECT_EQ(c.cursor, 5U);
  EXPECT_FALSE(h.can_undo());
}

TEST(EditHistory, ANewEditDropsTheRedoAndFullStorageDropsTheOldest) {
  std::array<char, 64> storage{}; // room for two small records (21 + 4 bytes each, plus the text)
  edit_history h;
  h.set_storage(span_of(storage));
  h.record(0, "", "one", 0, 0, edit_kind::other);
  h.record(3, "", "two", 3, 3, edit_kind::other);
  edit_history::change c;
  ASSERT_TRUE(h.undo(c));
  EXPECT_TRUE(h.can_redo());
  h.record(3, "", "new", 3, 3, edit_kind::other);
  EXPECT_FALSE(h.can_redo());
  h.record(6, "", "more", 6, 6, edit_kind::other); // no room for three: "one" goes
  ASSERT_TRUE(h.undo(c));
  EXPECT_EQ(str(c.inserted), "more");
  ASSERT_TRUE(h.undo(c));
  EXPECT_EQ(str(c.inserted), "new");
  EXPECT_FALSE(h.undo(c));

  const std::string huge(100, 'x'); // bigger than the storage: the history cannot hold it
  h.record(0, "", string_view(huge.data(), huge.size()), 0, 0, edit_kind::other);
  EXPECT_FALSE(h.can_undo());
  EXPECT_FALSE(h.can_redo());
}

TEST(EditorUndo, TakesBackWordsLinesAndPastes) {
  editor_fixture f;
  ASSERT_TRUE(f.app.start());
  f.w.focus(f.ed);
  type(f.app, f.screen, "hello world");
  send(f.app, f.screen, undo_key);
  EXPECT_EQ(str(f.ed.text()), "hello ");
  EXPECT_EQ(f.ed.cursor_offset(), 6U);
  send(f.app, f.screen, undo_key);
  EXPECT_EQ(str(f.ed.text()), "");
  EXPECT_FALSE(f.ed.can_undo());
  send(f.app, f.screen, redo_key);
  send(f.app, f.screen, event::character(U'z', modifiers::ctrl | modifiers::shift));
  EXPECT_EQ(str(f.ed.text()), "hello world");
  EXPECT_EQ(f.ed.cursor_offset(), 11U);

  ASSERT_TRUE(f.ed.set_text("  indented"));
  EXPECT_FALSE(f.ed.can_undo()); // set_text starts over
  send(f.app, f.screen, event::key_press(key::end));
  send(f.app, f.screen, event::key_press(key::enter)); // a line break and the indentation: one step
  EXPECT_EQ(str(f.ed.text()), "  indented\n  ");
  send(f.app, f.screen, undo_key);
  EXPECT_EQ(str(f.ed.text()), "  indented");

  f.app.copy_to_clipboard("PASTE");
  send(f.app, f.screen, event::character(U'v', modifiers::ctrl));
  send(f.app, f.screen, event::key_press(key::backspace));
  send(f.app, f.screen, event::key_press(key::backspace));
  EXPECT_EQ(str(f.ed.text()), "  indentedPAS");
  send(f.app, f.screen, undo_key); // both Backspaces
  EXPECT_EQ(str(f.ed.text()), "  indentedPASTE");
  send(f.app, f.screen, undo_key); // the paste
  EXPECT_EQ(str(f.ed.text()), "  indented");
  send(f.app, f.screen, event::make_command(commands::redo));
  EXPECT_EQ(str(f.ed.text()), "  indentedPASTE");
}

TEST(EditorUndo, RestoresTheSelectionAndStaysOffWithoutStorage) {
  editor_fixture f;
  ASSERT_TRUE(f.app.start());
  f.w.focus(f.ed);
  ASSERT_TRUE(f.ed.set_text("one two three"));
  f.ed.select(4, 7);
  send(f.app, f.screen, event::character(U'X'));
  EXPECT_EQ(str(f.ed.text()), "one X three");
  send(f.app, f.screen, undo_key);
  EXPECT_EQ(str(f.ed.text()), "one two three");
  EXPECT_EQ(str(f.ed.selected_text()), "two");

  f.ed.set_undo_buffer({});
  send(f.app, f.screen, event::character(U'Y'));
  send(f.app, f.screen, undo_key);
  EXPECT_EQ(str(f.ed.text()), "one Y three");
  f.ed.set_read_only(true);
  EXPECT_FALSE(f.ed.undo());
}

TEST(InputLineUndo, TakesBackTypingWithTheValidatorsLiterals) {
  memory_backend screen({40, 8});
  application app(screen);
  window w({0, 0, 40, 6}, "Form");
  std::array<char, 16> buf{};
  std::array<char, 128> undo{};
  const picture_validator phone("###-###"); // before the line, which keeps it
  input_line line({2, 2, 20, 1}, span_of(buf));
  line.set_validator(phone);
  line.set_undo_buffer(span_of(undo));
  w.insert(line);
  app.desktop().insert(w);
  ASSERT_TRUE(app.start());
  type(app, screen, "123");
  EXPECT_EQ(str(line.text()), "123-"); // the literal came with the third digit
  type(app, screen, "45");
  send(app, screen, undo_key); // "45" and "123-" are one word
  EXPECT_EQ(str(line.text()), "");
  send(app, screen, redo_key);
  EXPECT_EQ(str(line.text()), "123-45");
  send(app, screen, event::key_press(key::backspace));
  send(app, screen, event::key_press(key::left));
  send(app, screen, event::key_press(key::right));
  send(app, screen, event::key_press(key::backspace));
  EXPECT_EQ(str(line.text()), "123-");
  send(app, screen, undo_key); // moving between them made two steps
  EXPECT_EQ(str(line.text()), "123-4");
  send(app, screen, undo_key);
  EXPECT_EQ(str(line.text()), "123-45");
}

TEST(EditorWrap, BreaksAtSpacesAndInsideLongWords) {
  editor_fixture f({10, 6});
  ASSERT_TRUE(f.ed.set_text("aaaa bbbb cccc\nxxxxxxxxxxxxx\nend"));
  f.ed.set_word_wrap(true);
  ASSERT_TRUE(f.app.start());
  // Rows: "aaaa bbbb " (the space fits), "cccc", "xxxxxxxxxx", "xxx", "end".
  EXPECT_EQ(f.ed.row_count(), 5U);
  EXPECT_EQ(f.ed.line_count(), 3U);
  EXPECT_EQ(row(f.screen, 1).substr(3, 10), "aaaa bbbb ");
  EXPECT_EQ(row(f.screen, 2).substr(3, 10), "cccc      ");
  EXPECT_EQ(row(f.screen, 3).substr(3, 10), "xxxxxxxxxx");
  EXPECT_EQ(row(f.screen, 4).substr(3, 10), "xxx       ");
  EXPECT_EQ(row(f.screen, 5).substr(3, 10), "end       ");

  f.w.focus(f.ed);
  send(f.app, f.screen, event::key_press(key::right));
  send(f.app, f.screen, event::key_press(key::right));
  send(f.app, f.screen, event::key_press(key::down)); // the next row, same column
  EXPECT_EQ(f.ed.cursor_offset(), 12U);               // "cc|cc"
  EXPECT_EQ(f.ed.cursor_line(), 0U);                  // still the first line
  ASSERT_TRUE(f.ed.cursor());
  EXPECT_EQ(*f.ed.cursor(), (point{2, 1}));
  send(f.app, f.screen, event::key_press(key::down));
  EXPECT_EQ(f.ed.cursor_offset(), 17U);              // the long word's first row
  send(f.app, f.screen, event::key_press(key::end)); // End: the end of the line, not of the row
  EXPECT_EQ(f.ed.cursor_offset(), 28U);
  ASSERT_TRUE(f.ed.cursor());
  EXPECT_EQ(*f.ed.cursor(), (point{3, 3}));
  send(f.app, f.screen, event::key_press(key::up));
  send(f.app, f.screen, event::key_press(key::up)); // past the long word's first row
  EXPECT_EQ(f.ed.cursor_offset(), 13U);             // "cccc|": the end of the row
  ASSERT_TRUE(f.ed.cursor());
  EXPECT_EQ(*f.ed.cursor(), (point{3, 1}));
}

TEST(EditorWrap, ClicksAndTypingFollowTheRows) {
  editor_fixture f({10, 3});
  ASSERT_TRUE(f.ed.set_text("one two three four five six"));
  f.ed.set_word_wrap(true);
  ASSERT_TRUE(f.app.start());
  f.w.focus(f.ed);
  // Rows: "one two ", "three four" (the space after it ends the row, unseen), "five six".
  EXPECT_EQ(row(f.screen, 1).substr(3, 10), "one two   ");
  EXPECT_EQ(row(f.screen, 2).substr(3, 10), "three four");
  EXPECT_EQ(row(f.screen, 3).substr(3, 10), "five six  ");
  send(f.app, f.screen, event::mouse(mouse_action::press, mouse_button::left, {3, 2}));
  send(f.app, f.screen, event::mouse(mouse_action::release, mouse_button::left, {3, 2}));
  EXPECT_EQ(f.ed.cursor_offset(), 10U); // "th|ree" on the second row
  send(f.app, f.screen, event::mouse(mouse_action::press, mouse_button::left, {9, 1}));
  send(f.app, f.screen, event::mouse(mouse_action::release, mouse_button::left, {9, 1}));
  EXPECT_EQ(f.ed.cursor_offset(), 7U); // past the end of "one two ": before its last space
  send(f.app, f.screen, event::character(U'!'));
  EXPECT_EQ(str(f.ed.text()), "one two! three four five six");
  EXPECT_EQ(row(f.screen, 1).substr(3, 10), "one two!  ");
  f.ed.set_word_wrap(false);
  EXPECT_EQ(f.ed.row_count(), 1U);
}
