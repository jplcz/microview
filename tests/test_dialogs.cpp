// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

// dialogs.hpp and editor search: find/replace, dates, colours, toasts.

#include <gtest/gtest.h>

#include <microview/application.hpp>
#include <microview/backends/memory_backend.hpp>
#include <microview/dialogs.hpp>
#include <microview/testing.hpp>
#include <microview/views/dialog.hpp>
#include <microview/views/editor.hpp>
#include <microview/views/popup.hpp>
#include <microview/views/window.hpp>

#include <reloco/cell.hpp>

#include <array>
#include <string>

using namespace microview;

namespace {

std::string row(const memory_backend &m, int y) {
  std::array<char, 512> buf{};
  const std::size_t n = m.row_text(y, buf);
  return std::string(reloco::string_view(reloco::span<const char>(buf).subspan(0, n)).to_std());
}

bool screen_has(const memory_backend &m, const std::string &text) {
  for (int y = 0; y < m.size().height; ++y) {
    if (row(m, y).find(text) != std::string::npos) {
      return true;
    }
  }
  return false;
}

std::string str(string_view s) { return std::string(s.to_std()); }
std::string str(const reloco::cell_ref<string_view> &s) { return str(*s); }

struct fixture {
  memory_backend screen{{70, 24}};
  application app{screen};
  window w{{0, 0, 60, 10}, "Text"};
  std::array<char, 256> bytes{};
  std::array<char, 512> undo{};
  editor ed{{1, 1, 58, 8}, reloco::span<char>(bytes.data(), bytes.size())};
  fixture() {
    ed.set_undo_buffer(reloco::span<char>(undo.data(), undo.size()));
    w.insert(ed);
    app.desktop().insert(w);
    screen.set_now_ms(1000);
    EXPECT_TRUE(app.start());
  }
};

static_assert(days_in_month(2024, 2) == 29 && days_in_month(1900, 2) == 28 && days_in_month(2000, 2) == 29);
static_assert(days_from_civil({1970, 1, 1}) == 0 && days_from_civil({2000, 3, 1}) == 11017);
static_assert(civil_from_days(11017) == date{2000, 3, 1} && civil_from_days(-1) == date{1969, 12, 31});
static_assert(weekday({2026, 12, 14}) == 0); // a Monday
static_assert(add_months({2024, 1, 31}, 1) == date{2024, 2, 29} && add_months({2024, 1, 15}, -1) == date{2023, 12, 15});

} // namespace

TEST(EditorFind, FindsWithOptionsAndWraps) {
  fixture f;
  ASSERT_TRUE(f.ed.set_text("Cat cat category cat"));
  f.ed.select(0, 0);
  ASSERT_TRUE(f.ed.find_next("cat"));
  EXPECT_EQ(f.ed.selection_start(), 0U); // either case
  ASSERT_TRUE(f.ed.find_next("cat"));
  EXPECT_EQ(f.ed.selection_start(), 4U);
  find_options words;
  words.whole_words = true;
  ASSERT_TRUE(f.ed.find_next("cat", words));
  EXPECT_EQ(f.ed.selection_start(), 17U); // "category" skipped
  ASSERT_TRUE(f.ed.find_next("cat", words));
  EXPECT_EQ(f.ed.selection_start(), 0U); // wrapped
  find_options exact;
  exact.match_case = true;
  exact.backwards = true;
  ASSERT_TRUE(f.ed.find_next("cat", exact));
  EXPECT_EQ(f.ed.selection_start(), 17U); // wrapped backwards from the start
  ASSERT_TRUE(f.ed.find_next("cat", exact));
  EXPECT_EQ(f.ed.selection_start(), 8U);
  exact.wrap = false;
  f.ed.select(0, 0);
  EXPECT_FALSE(f.ed.find_next("cat", exact));
  EXPECT_FALSE(f.ed.find_next("dog"));
}

TEST(EditorFind, ReplacesOneAtATimeOrAll) {
  fixture f;
  ASSERT_TRUE(f.ed.set_text("a-b-a-b"));
  f.ed.select(0, 0);
  ASSERT_TRUE(f.ed.find_next("a"));
  ASSERT_TRUE(f.ed.replace_next("a", "aa"));
  EXPECT_EQ(str(f.ed.text()), "aa-b-a-b");
  EXPECT_EQ(f.ed.selection_start(), 5U); // the next "a"
  EXPECT_EQ(f.ed.replace_all("b", "bb"), 2U);
  EXPECT_EQ(str(f.ed.text()), "aa-bb-a-bb");
  EXPECT_EQ(f.ed.replace_all("a", "a"), 3U); // the replacement holds the needle: no loop
  ASSERT_TRUE(f.ed.undo());
  EXPECT_EQ(str(f.ed.text()), "aa-bb-a-bb");
}

TEST(FindReplaceDialog, DrivesTheEditor) {
  reloco::cell<command_id> ended{0};
  fixture f;
  ASSERT_TRUE(f.ed.set_text("one two one two"));
  f.ed.select(0, 0);
  find_replace_dialog dlg(f.ed, true);
  f.app.open(dlg, [&ended](command_id c) noexcept { ended.set(c); });
  ASSERT_TRUE(f.app.pump());
  ASSERT_TRUE(run_input_script(f.app, f.screen, "type two\nkey enter"));
  EXPECT_EQ(f.ed.selection_start(), 4U);
  EXPECT_TRUE(dlg.is_open()); // finding leaves it open
  ASSERT_TRUE(run_input_script(f.app, f.screen, "key alt+r\ntype 2\nkey alt+a"));
  EXPECT_EQ(str(f.ed.text()), "one 2 one 2");
  EXPECT_EQ(str(dlg.message()), "2 replaced");
  EXPECT_TRUE(screen_has(f.screen, "2 replaced"));
  ASSERT_TRUE(run_input_script(f.app, f.screen, "key alt+f\nkey ctrl+a\ntype zzz\nkey enter"));
  EXPECT_EQ(str(dlg.message()), "Not found");
  ASSERT_TRUE(run_input_script(f.app, f.screen, "key esc"));
  EXPECT_FALSE(dlg.is_open());
  EXPECT_EQ(ended.get(), commands::cancel);
}

TEST(DatePicker, MovesByDayWeekMonthAndYear) {
  reloco::cell<command_id> ended{0};
  fixture f;
  date_dialog dlg("When");
  dlg.picker().set_date({2026, 12, 14});
  f.app.open(dlg, [&ended](command_id c) noexcept { ended.set(c); });
  ASSERT_TRUE(f.app.pump());
  EXPECT_TRUE(screen_has(f.screen, "December 2026"));
  EXPECT_TRUE(screen_has(f.screen, "Mo Tu We Th Fr Sa Su"));
  ASSERT_TRUE(run_input_script(f.app, f.screen, "key right down"));
  EXPECT_EQ(dlg.picker().date(), (date{2026, 12, 22}));
  ASSERT_TRUE(run_input_script(f.app, f.screen, "key down down"));
  EXPECT_EQ(dlg.picker().date(), (date{2027, 1, 5}));
  ASSERT_TRUE(run_input_script(f.app, f.screen, "key ctrl+pgup end pgdn"));
  EXPECT_EQ(dlg.picker().date(), (date{2026, 2, 28})); // Jan 31 2026, one month on, clamped
  // Click the 1st: February 2026 starts on a Sunday, the last column of the first row.
  const point o = dlg.picker().screen_origin();
  const std::string click = "click " + std::to_string(o.x + 18 + 1) + " " + std::to_string(o.y + 2);
  ASSERT_TRUE(run_input_script(f.app, f.screen, click));
  EXPECT_EQ(dlg.picker().date(), (date{2026, 2, 1}));
  ASSERT_TRUE(run_input_script(f.app, f.screen, "key enter"));
  EXPECT_EQ(ended.get(), commands::ok);
}

TEST(ColorPicker, PicksOneOfSixteen) {
  reloco::cell<command_id> ended{0};
  fixture f;
  color_dialog dlg("Colour");
  ASSERT_TRUE(dlg.picker().set_value(color::blue()));
  EXPECT_FALSE(dlg.picker().set_value(color::rgb(1, 2, 3)));
  f.app.open(dlg, [&ended](command_id c) noexcept { ended.set(c); });
  ASSERT_TRUE(f.app.pump());
  EXPECT_TRUE(screen_has(f.screen, "blue"));
  ASSERT_TRUE(run_input_script(f.app, f.screen, "key down right"));
  EXPECT_EQ(dlg.picker().value(), color::light_magenta());
  EXPECT_TRUE(screen_has(f.screen, "light magenta"));
  const point o = dlg.picker().screen_origin();
  const std::string click = "click " + std::to_string(o.x + 4) + " " + std::to_string(o.y);
  ASSERT_TRUE(run_input_script(f.app, f.screen, click));
  EXPECT_EQ(dlg.picker().value(), color::red());
  ASSERT_TRUE(run_input_script(f.app, f.screen, "key enter"));
  EXPECT_EQ(ended.get(), commands::ok);
}

TEST(Toast, ShowsForAWhileAndGoes) {
  fixture f;
  toast note(f.app);
  {
    const std::string temporary = "Saved notes.txt";
    note.show(string_view(temporary.data(), temporary.size()), 2000);
  }
  ASSERT_TRUE(f.app.pump());
  EXPECT_TRUE(note.shown());
  EXPECT_TRUE(screen_has(f.screen, "Saved notes.txt")); // copied
  EXPECT_EQ(note.bounds().bottom(), f.app.desktop().size().height - 1);
  EXPECT_TRUE(f.ed.focused()); // the focus stays
  f.screen.set_now_ms(2999);
  ASSERT_TRUE(f.app.pump());
  EXPECT_TRUE(note.shown());
  f.screen.set_now_ms(3000);
  ASSERT_TRUE(f.app.pump());
  EXPECT_FALSE(note.shown());
  EXPECT_FALSE(screen_has(f.screen, "Saved notes.txt"));
  note.show("Again");
  ASSERT_TRUE(f.app.pump());
  const point o = note.screen_origin();
  const std::string click = "click " + std::to_string(o.x + 1) + " " + std::to_string(o.y + 1);
  ASSERT_TRUE(run_input_script(f.app, f.screen, click));
  EXPECT_FALSE(note.shown());
}

// A dialog or popup destroyed while open takes itself off its application: before, the application kept pointing at
// it and read it on the next event.
TEST(Dialog, DestroyedWhileOpenLeavesItsApplication) {
  memory_backend screen({40, 12});
  application app(screen);
  ASSERT_TRUE(app.start().has_value());
  {
    dialog d({2, 2, 20, 6}, "Gone");
    app.open(d);
    EXPECT_TRUE(d.is_open());
  }
  EXPECT_FALSE(app.desktop().first_child()); // off the desktop
  event e{};
  e.kind = event_kind::mouse;
  e.pos = {1, 1};
  ASSERT_TRUE(screen.push(e));
  EXPECT_TRUE(app.pump(8).has_value());
  dialog next({2, 2, 20, 6}, "Next"); // the stack still works
  app.open(next);
  EXPECT_TRUE(next.is_open());
  app.close(next);
  EXPECT_FALSE(next.is_open());
}

TEST(Popup, DestroyedWhileOpenLeavesItsHost) {
  memory_backend screen({40, 12});
  application app(screen);
  ASSERT_TRUE(app.start().has_value());
  {
    popup p({0, 0, 6, 3});
    app.open_popup(p, {3, 3}, {});
    EXPECT_TRUE(p.is_open());
  }
  event e{};
  e.kind = event_kind::mouse;
  e.pos = {4, 4};
  ASSERT_TRUE(screen.push(e));
  EXPECT_TRUE(app.pump(8).has_value());
  popup next({0, 0, 6, 3});
  app.open_popup(next, {3, 3}, {});
  EXPECT_TRUE(next.is_open());
  app.close_popup(next);
  EXPECT_FALSE(next.is_open());
}
