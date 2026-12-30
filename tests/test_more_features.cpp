// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

// Theme overlays, growing undo, type-ahead and incremental search, the splitter, the command palette, screen
// reader announcements, themes as JSON and forms.

#include <gtest/gtest.h>

#include <microview/application.hpp>
#include <microview/backends/memory_backend.hpp>
#include <microview/form.hpp>
#include <microview/layout.hpp>
#include <microview/message_box.hpp>
#include <microview/testing.hpp>
#include <microview/theme_json.hpp>
#include <microview/views/controls.hpp>
#include <microview/views/dashboard.hpp>
#include <microview/views/editor.hpp>
#include <microview/views/list.hpp>
#include <microview/views/tabs.hpp>
#include <microview/views/tree.hpp>
#include <microview/views/widgets.hpp>
#include <microview/views/window.hpp>

#include <reloco/cell.hpp>
#include <reloco/default_allocator.hpp>
#include <reloco/unique_ptr.hpp>

#include <array>
#include <functional>
#include <string>
#include <vector>

using namespace microview;

namespace {

// What the announcer said, shared with the test that reads it (Rust: a `RefCell<Vec<String>>` the closure borrows).
struct announcements {
  reloco::ref_cell<std::vector<std::string>> lines{};

  void add(string_view s) const { lines.borrow_mut()->emplace_back(s.to_std()); }
  [[nodiscard]] bool empty() const { return lines.borrow()->empty(); }
  [[nodiscard]] std::size_t size() const { return lines.borrow()->size(); }
  // The last thing said; empty when nothing was.
  [[nodiscard]] std::string back() const {
    const auto l = lines.borrow();
    return l->empty() ? std::string() : l->at(l->size() - 1);
  }
};

std::string row(const memory_backend &m, int y) {
  std::array<char, 512> buf{};
  const std::size_t n = m.row_text(y, buf);
  return std::string(reloco::string_view(reloco::span<const char>(buf).subspan(0, n)).to_std());
}

bool on_screen(const memory_backend &m, const std::string &part) {
  for (int y = 0; y < m.size().height; ++y) {
    if (row(m, y).find(part) != std::string::npos) {
      return true;
    }
  }
  return false;
}

std::string str(string_view s) { return std::string(s.to_std()); }
std::string str(const reloco::cell_ref<string_view> &s) { return str(*s); }

void script(const application &app, const memory_backend &screen, string_view text) {
  ASSERT_TRUE(run_input_script(app, screen, text));
}

constexpr reloco::array<string_view, 6> fruits{{"apple", "banana", "cherry", "Cranberry", "kiwi", "mango"}};

} // namespace

// ---- 6: theme overlays -------------------------------------------------------------------------------------------

TEST(ThemeOverlays, EveryBuiltInThemeHasThem) {
  for (const named_theme &t : builtin_themes) {
    const theme &c = t.colors;
    EXPECT_TRUE(!c.error.fg.is_default() || c.error.attrs != attr::none) << str(t.name);
    EXPECT_TRUE(!c.warning.fg.is_default() || c.warning.attrs != attr::none) << str(t.name);
  }
  EXPECT_EQ(theme::classic().chart_color(), color::blue());
  EXPECT_EQ(theme::monochrome().chart_color(), theme::monochrome().progress.bg); // none set: the progress colour
}

TEST(ThemeOverlays, LogLevelsAndGaugesFollowTheTheme) {
  memory_backend screen{{40, 8}};
  application app{screen};
  app.set_theme(builtin_themes[1].colors); // dark
  window w{{0, 0, 40, 8}, "Log"};
  std::array<char, 512> bytes{};
  log_view log{{1, 1, 38, 3}, reloco::span<char>(bytes.data(), bytes.size())};
  gauge g{{1, 5, 38, 1}, "Disk"};
  g.set_range(0, 100);
  g.set_thresholds(50, 90);
  g.set_value(95);
  w.insert(log);
  w.insert(g);
  app.desktop().insert(w);
  log.append("quiet", log_level::debug);
  log.append("careful", log_level::warning);
  log.append("broken", log_level::error);
  ASSERT_TRUE(app.start());
  const point o = log.screen_origin();
  const theme dark = theme::dark();
  EXPECT_EQ(screen.frame()->at({o.x, o.y}).st.fg, dark.muted.fg);
  EXPECT_EQ(screen.frame()->at({o.x, o.y + 1}).st.fg, dark.warning.fg);
  EXPECT_EQ(screen.frame()->at({o.x, o.y + 2}).st.fg, dark.error.fg);
  EXPECT_TRUE(has(screen.frame()->at({o.x, o.y + 2}).st.attrs, attr::bold));
  const point go = g.screen_origin();
  EXPECT_EQ(screen.frame()->at({go.x + 37, go.y}).st.fg, dark.error.fg); // the value, past critical
  app.stop();
}

// ---- 7: undo storage from an allocator ---------------------------------------------------------------------------

TEST(UndoAllocator, GrowsAsEditsComeAndKeepsEveryStep) {
  edit_history h;
  h.set_allocator(reloco::default_allocator(), 4096);
  EXPECT_TRUE(h.enabled());
  EXPECT_EQ(h.capacity(), 0U); // nothing until the first edit
  std::string text;
  for (int i = 0; i < 100; ++i) {
    const std::string piece = "word" + std::to_string(i) + "\n";
    h.record(text.size(), {}, string_view(piece.data(), piece.size()), text.size(), text.size(), edit_kind::other);
    text += piece;
  }
  EXPECT_GE(h.capacity(), 256U);
  int steps = 0;
  edit_history::change c;
  while (h.undo(c)) {
    text.erase(c.at, c.inserted.size());
    ++steps;
  }
  EXPECT_EQ(steps, 100);
  EXPECT_TRUE(text.empty());
}

TEST(UndoAllocator, TheOldestGoAtTheLimit) {
  edit_history h;
  h.set_allocator(reloco::default_allocator(), 300);
  const std::string piece(40, 'x');
  for (int i = 0; i < 20; ++i) {
    h.record(0, {}, string_view(piece.data(), piece.size()), 0, 0, edit_kind::other);
  }
  EXPECT_EQ(h.capacity(), 300U);
  int steps = 0;
  edit_history::change c;
  while (h.undo(c)) {
    ++steps;
  }
  EXPECT_EQ(steps, 4); // 65 bytes a step: four fit in 300
}

TEST(UndoAllocator, AnEditorUndoesWithIt) {
  memory_backend screen{{40, 8}};
  application app{screen};
  window w{{0, 0, 40, 8}, "Notes"};
  editor ed{{1, 1, 38, 5}, reloco::default_allocator()};
  ed.set_undo_allocator(reloco::default_allocator());
  w.insert(ed);
  app.desktop().insert(w);
  ASSERT_TRUE(app.start());
  script(app, screen, "type hello world\nkey ctrl+z");
  EXPECT_EQ(str(ed.text()), "hello ");
  script(app, screen, "key ctrl+y");
  EXPECT_EQ(str(ed.text()), "hello world");
  app.stop();
}

// ---- 8: type-ahead and incremental search ------------------------------------------------------------------------

TEST(TypeAhead, ListsJumpToWhatIsTyped) {
  memory_backend screen{{40, 10}};
  application app{screen};
  window w{{0, 0, 40, 10}, "Fruit"};
  list_box list{{1, 1, 20, 6}, fruits.as_span()};
  w.insert(list);
  app.desktop().insert(w);
  ASSERT_TRUE(app.start());
  script(app, screen, "type c");
  EXPECT_EQ(list.current(), 2U); // cherry
  script(app, screen, "type c");
  EXPECT_EQ(list.current(), 3U); // "cc" matches nothing: c again, the next one, in either case
  script(app, screen, "wait 1100\ntype ma");
  EXPECT_EQ(list.current(), 5U);
  EXPECT_EQ(str(list.typed()), "ma");
  script(app, screen, "type q");
  EXPECT_EQ(list.current(), 5U); // nothing starts with q: it stays
  script(app, screen, "key home\ntype k");
  EXPECT_EQ(list.current(), 4U);
  app.stop();
}

TEST(TypeAhead, TreesFindShownNodes) {
  memory_backend screen{{40, 10}};
  application app{screen};
  window w{{0, 0, 40, 10}, "Tree"};
  std::array<tree_node, 5> nodes{
      {{"src", 0, true}, {"main.cpp", 1}, {"util.cpp", 1}, {"docs", 0, false}, {"manual", 1}}};
  tree_view tree{{1, 1, 30, 6}, reloco::span<tree_node>(nodes.data(), nodes.size())};
  w.insert(tree);
  app.desktop().insert(w);
  ASSERT_TRUE(app.start());
  script(app, screen, "type u");
  EXPECT_EQ(tree.current_node(), 2U);
  script(app, screen, "wait 1100\ntype m");
  EXPECT_EQ(tree.current_node(), 1U); // "manual" is inside the closed "docs"
  app.stop();
}

TEST(IncrementalSearch, SelectsAsYouTypeAndGoesBackOnEsc) {
  memory_backend screen{{40, 8}};
  application app{screen};
  window w{{0, 0, 40, 8}, "Notes"};
  std::array<char, 256> storage{};
  editor ed{{1, 1, 38, 5}, reloco::span<char>(storage.data(), storage.size())};
  w.insert(ed);
  app.desktop().insert(w);
  ASSERT_TRUE(ed.set_text("one two three two"));
  ASSERT_TRUE(app.start());
  script(app, screen, "key ctrl+f\ntype tw");
  EXPECT_TRUE(ed.searching());
  EXPECT_TRUE(on_screen(screen, "Search: tw"));
  EXPECT_EQ(ed.selection_start(), 4U);
  EXPECT_EQ(ed.selection_end(), 6U);
  script(app, screen, "key ctrl+f");
  EXPECT_EQ(ed.selection_start(), 14U);
  script(app, screen, "key f3");
  EXPECT_EQ(ed.selection_start(), 4U); // round again
  script(app, screen, "type x");
  EXPECT_TRUE(ed.search_failed());
  EXPECT_TRUE(on_screen(screen, "Not found: twx"));
  script(app, screen, "key backspace");
  EXPECT_FALSE(ed.search_failed());
  script(app, screen, "key esc");
  EXPECT_FALSE(ed.searching());
  EXPECT_EQ(ed.selection_start(), 0U); // where it began
  EXPECT_EQ(ed.selection_end(), 0U);
  script(app, screen, "key ctrl+f\ntype three\nkey enter\ntype 3");
  EXPECT_EQ(str(ed.text()), "one two 3 two"); // Enter kept the match: typing replaced it
  script(app, screen, "key ctrl+f\ntype one\nkey home");
  EXPECT_FALSE(ed.searching()); // another key ends it and does what it does
  EXPECT_EQ(ed.cursor_offset(), 0U);
  app.stop();
}

// ---- 9: splitter -------------------------------------------------------------------------------------------------

TEST(Splitter, PanesFollowTheDivider) {
  memory_backend screen{{40, 12}};
  application app{screen};
  window w{{0, 0, 40, 12}, "Split"};
  splitter split{{1, 1, 30, 8}, box_direction::row};
  list_box left{{}, fruits.as_span()};
  list_box right{{}, fruits.as_span()};
  split.set_panes(left, right);
  w.insert(split);
  app.desktop().insert(w);
  ASSERT_TRUE(app.start());
  EXPECT_EQ(split.position(), 15);
  EXPECT_EQ(left.bounds(), (rect{0, 0, 15, 8}));
  EXPECT_EQ(right.bounds(), (rect{16, 0, 14, 8}));
  const point o = split.screen_origin();
  EXPECT_EQ(screen.frame()->at({o.x + 15, o.y + 2}).ch, U'│');
  const std::string drag = "drag " + std::to_string(o.x + 15) + " " + std::to_string(o.y + 3) + " " +
                           std::to_string(o.x + 8) + " " + std::to_string(o.y + 3);
  script(app, screen, drag.c_str());
  EXPECT_EQ(split.position(), 8);
  EXPECT_EQ(right.bounds(), (rect{9, 0, 21, 8}));
  script(app, screen, "key alt+shift+right\nkey alt+shift+right");
  EXPECT_EQ(split.position(), 10);
  split.set_minimums(5, 20);
  EXPECT_EQ(split.position(), 9); // the second pane keeps 20 of 30
  split.set_position(0);
  EXPECT_EQ(split.position(), 5);
  app.stop();
}

TEST(Splitter, StacksPanesInAColumn) {
  splitter split{{0, 0, 20, 10}, box_direction::column};
  label top{{}, "top"};
  label bottom{{}, "bottom"};
  split.set_panes(top, bottom);
  split.set_position(3);
  EXPECT_EQ(top.bounds(), (rect{0, 0, 20, 3}));
  EXPECT_EQ(bottom.bounds(), (rect{0, 4, 20, 6}));
  split.set_bounds({0, 0, 20, 14});
  EXPECT_EQ(bottom.bounds(), (rect{0, 4, 20, 10})); // the first pane keeps its size
}

// ---- 10: the command palette -------------------------------------------------------------------------------------

namespace {

constexpr command_id save_as = commands::user_commands + 1;
constexpr command_id reload = commands::user_commands + 2;
constexpr command_id extra = commands::user_commands + 3;

constexpr reloco::array<menu_item, 3> file_menu{{{"~S~ave as...", save_as, "Ctrl+S"}, {}, {"~R~eload", reload}}};
constexpr reloco::array<menu_item, 1> menus{{{"~F~ile", 0, {}, file_menu.as_span()}}};
constexpr reloco::array<palette_entry, 2> extras{{{"Something extra", extra}, {"Reload again", reload}}};

class palette_app : public application {
public:
  using application::application;
  reloco::ref_cell<std::vector<command_id>> got{};

protected:
  void handle_unhandled(event &e) const noexcept override {
    if (e.kind == event_kind::command && e.command >= commands::user_commands) {
      got.borrow_mut()->push_back(e.command);
      e.clear();
      return;
    }
    application::handle_unhandled(e);
  }
};

} // namespace

TEST(CommandPalette, FiltersAsYouTypeAndRunsThePick) {
  EXPECT_TRUE(detail::palette_matches("~S~ave ~a~s...", "sa"));
  EXPECT_TRUE(detail::palette_matches("Save as...", "SVS"));
  EXPECT_FALSE(detail::palette_matches("Reload", "sa"));
  memory_backend screen{{60, 20}};
  menu_bar bar{{}, menus.as_span()}; // before the application, which keeps it
  palette_app app{screen};
  app.set_menu_bar(bar);
  app.set_palette(extras.as_span());
  window w{{0, 0, 40, 10}, "Doc"};
  app.desktop().insert(w);
  ASSERT_TRUE(app.start());
  script(app, screen, "key ctrl+shift+p");
  EXPECT_TRUE(on_screen(screen, "Commands"));
  EXPECT_TRUE(on_screen(screen, "Something extra"));
  EXPECT_TRUE(on_screen(screen, "Save as..."));
  EXPECT_TRUE(on_screen(screen, "Ctrl+S"));
  script(app, screen, "type sav");
  EXPECT_FALSE(on_screen(screen, "Something extra"));
  script(app, screen, "key enter");
  EXPECT_FALSE(on_screen(screen, "Commands"));
  EXPECT_EQ(*app.got.borrow(), (std::vector<command_id>{save_as}));
  script(app, screen, "command 20\nkey down\nkey enter");
  EXPECT_EQ(*app.got.borrow(), (std::vector<command_id>{save_as, reload}));
  script(app, screen, "command 20\nkey esc");
  EXPECT_EQ(app.got.borrow()->size(), 2U);
  app.stop();
}

// ---- 11: announcements -------------------------------------------------------------------------------------------

TEST(Announcer, SaysWhatTheFocusMovesTo) {
  const announcements said; // before the application, which keeps the announcer
  memory_backend screen{{60, 20}};
  application app{screen};
  app.set_announcer([&said](string_view s) noexcept { said.add(s); });
  window w{{0, 0, 40, 12}, "Settings"};
  std::array<char, 32> storage{};
  label name_label{{1, 1, 8, 1}, "~N~ame:"};
  input_line name{{10, 1, 20, 1}, reloco::span<char>(storage.data(), storage.size())};
  name_label.set_link(name);
  check_box sure{{1, 3, 20, 1}, "~S~ure"};
  list_box list{{1, 5, 20, 4}, fruits.as_span()};
  button ok{{1, 9, 10, 2}, "O~K~", commands::ok};
  w.insert(name_label);
  w.insert(name);
  w.insert(sure);
  w.insert(list);
  w.insert(ok);
  app.desktop().insert(w);
  w.focus(name);
  ASSERT_TRUE(app.start());
  ASSERT_FALSE(said.empty());
  EXPECT_EQ(said.back(), "window, Settings, Name:, edit");
  script(app, screen, "type ab");
  EXPECT_EQ(said.back(), "Name:, edit, ab");
  script(app, screen, "key tab");
  EXPECT_EQ(said.back(), "check box, Sure, not checked");
  script(app, screen, "key space");
  EXPECT_EQ(said.back(), "check box, Sure, checked");
  script(app, screen, "key tab");
  EXPECT_EQ(said.back(), "list, apple, 1 of 6");
  script(app, screen, "key down");
  EXPECT_EQ(said.back(), "list, banana, 2 of 6");
  const std::size_t n = said.size();
  script(app, screen, "wait 10");
  EXPECT_EQ(said.size(), n); // nothing changed: nothing said
  script(app, screen, "key tab");
  EXPECT_EQ(said.back(), "button, OK");
  app.stop();
}

TEST(Announcer, ReadsAMessageBox) {
  const announcements said; // before the application, which keeps the announcer
  memory_backend screen{{60, 20}};
  application app{screen};
  app.set_announcer([&said](string_view s) noexcept { said.add(s); });
  ASSERT_TRUE(app.start());
  message_box_dialog box;
  box.show(app, "Delete", "Delete the file?", message_buttons::yes_no, [](command_id) noexcept {});
  ASSERT_TRUE(app.pump());
  ASSERT_FALSE(said.empty());
  EXPECT_EQ(said.back(), "dialog, Delete, Delete the file?, button, Yes");
  app.stop();
}

// ---- 12: themes as JSON ------------------------------------------------------------------------------------------

TEST(ThemeJson, ColorsAsText) {
  reloco::inline_string<16> t;
  color_to_text(color::terminal_default(), t);
  EXPECT_EQ(t.view(), "default");
  color_to_text(color::light_cyan(), t);
  EXPECT_EQ(t.view(), "light_cyan");
  color_to_text(color::indexed(200), t);
  EXPECT_EQ(t.view(), "200");
  color_to_text(color::indexed(17), t);
  EXPECT_EQ(t.view(), "17");
  color_to_text(color::rgb(0x1e, 0x1e, 0x2e), t);
  EXPECT_EQ(t.view(), "#1e1e2e");
  EXPECT_EQ(color_from_text("#1E1E2E"), result<color>(color::rgb(0x1e, 0x1e, 0x2e)));
  EXPECT_EQ(color_from_text("brown"), result<color>(color::brown()));
  EXPECT_EQ(color_from_text("42"), result<color>(color::indexed(42)));
  EXPECT_FALSE(color_from_text("7")); // a name for the 16
  EXPECT_FALSE(color_from_text("256"));
  EXPECT_FALSE(color_from_text("#12345"));
  EXPECT_FALSE(color_from_text("purple"));
}

TEST(ThemeJson, SavesAndLoadsEveryStyle) {
  reloco::unique_ptr<theme_json> work = reloco::unique_ptr<theme_json>::try_create().value();
  std::vector<char> text(16384);
  const theme hc = theme::high_contrast();
  const result<std::size_t> n = save_theme(hc, *work, reloco::span<char>(text.data(), text.size()));
  ASSERT_TRUE(n);
  const string_view json(reloco::span<const char>(text).first(*n));
  EXPECT_NE(str(json).find(R"("input_focused":{"fg":"yellow","bg":"black","attrs":["bold","underline"]})"),
            std::string::npos);
  theme loaded = theme::monochrome();
  ASSERT_TRUE(load_theme(json, *work, loaded));
  theme_json a;
  theme_json b;
  to_theme_json(hc, a);
  to_theme_json(loaded, b);
  std::vector<char> ta(16384);
  std::vector<char> tb(16384);
  const auto na = reloco::write_json(a, reloco::span<char>(ta.data(), ta.size()));
  const auto nb = reloco::write_json(b, reloco::span<char>(tb.data(), tb.size()));
  ASSERT_TRUE(na && nb);
  EXPECT_EQ(reloco::string_view(reloco::span<const char>(ta).subspan(0, *na)),
            reloco::string_view(reloco::span<const char>(tb).subspan(0, *nb)));
}

TEST(ThemeJson, ReadsOverATheme) {
  reloco::unique_ptr<theme_json> work = reloco::unique_ptr<theme_json>::try_create().value();
  theme t = theme::classic();
  ASSERT_TRUE(load_theme(R"({"desktop":{"bg":"#102030"},"error":{"attrs":["blink"]}})", *work, t));
  EXPECT_EQ(t.desktop.bg, color::rgb(0x10, 0x20, 0x30));
  EXPECT_EQ(t.desktop.fg, theme::classic().desktop.fg); // left out: kept
  EXPECT_EQ(t.error.attrs, attr::blink);
  EXPECT_EQ(t.window_body, theme::classic().window_body);
  const theme before = t;
  EXPECT_FALSE(load_theme(R"({"label":{"fg":"chartreuse"}})", *work, t));
  EXPECT_FALSE(load_theme(R"({"label":{"attrs":["shiny"]}})", *work, t));
  EXPECT_FALSE(load_theme("{", *work, t));
  EXPECT_EQ(t.label, before.label);
}

// ---- 13: forms ---------------------------------------------------------------------------------------------------

TEST(Form, AlignsLabelsAndShowsMessagesUnderFields) {
  memory_backend screen{{60, 14}};
  application app{screen};
  window w{{0, 0, 50, 12}, "Form"};
  form f{{1, 1, 46, 9}};
  std::array<char, 32> host_bytes{};
  std::array<char, 8> port_bytes{};
  input_line host{{}, reloco::span<char>(host_bytes)}; // before its row, whose check borrows it
  input_line port{{}, reloco::span<char>(port_bytes)};
  form_field host_row{"~H~ost:"};
  form_field port_row{"Port number:"};
  host_row.check([&host](string_view &message) noexcept {
    message = host.text()->empty() ? string_view("Needed.") : string_view{};
  });
  f.add(host_row, host);
  f.add(port_row, port);
  w.insert(f);
  app.desktop().insert(w);
  ASSERT_TRUE(app.start());
  EXPECT_EQ(f.label_width(), 12);
  EXPECT_EQ(host.bounds(), (rect{13, 0, 33, 1}));
  EXPECT_EQ(port.bounds(), (rect{13, 1, 33, 1}));
  EXPECT_FALSE(f.validate());
  EXPECT_EQ(str(host_row.message()), "Needed.");
  EXPECT_EQ(port.bounds(), (rect{13, 2, 33, 1})); // under the message
  ASSERT_TRUE(app.pump());
  EXPECT_TRUE(on_screen(screen, "Host:        Needed.") || on_screen(screen, "Needed."));
  EXPECT_EQ(screen.frame()->at(f.screen_origin() + point{13, 1}).st.fg, default_theme.error.fg);
  script(app, screen, "type example.org\nkey alt+h");
  EXPECT_TRUE(host.focused());
  EXPECT_TRUE(f.validate());
  EXPECT_TRUE(host_row.message().empty());
  EXPECT_EQ(port.bounds(), (rect{13, 1, 33, 1}));
  app.stop();
}

TEST(CommandPalette, EachCommandOnce) {
  command_palette p;
  ASSERT_TRUE(p.set_entries(extras.as_span(), menus.as_span()));
  const auto shown_ref = p.shown();
  const reloco::span<const palette_entry> shown = *shown_ref;
  ASSERT_EQ(shown.size(), 3U); // "Reload" is "Reload again"'s command
  EXPECT_EQ(shown[0].command, extra);
  EXPECT_EQ(shown[1].title, "Reload again");
  EXPECT_EQ(shown[2].command, save_as);
}

// ---- keyboard navigation and the status line -------------------------------------------------------------------

namespace {

// Key events compared by what they press.
std::string key_text(const reloco::optional<event> &e) {
  if (!e) {
    return "none";
  }
  return std::to_string(static_cast<int>(e->code)) + "/" + std::to_string(static_cast<int>(e->mods)) + "/" +
         std::to_string(static_cast<std::uint32_t>(e->ch));
}

} // namespace

TEST(KeyNames, NameKeysAsStatusLinesShowThem) {
  EXPECT_EQ(key_text(key_event_of("F10")), key_text(event::key_press(key::f10)));
  EXPECT_EQ(key_text(key_event_of("Alt+X")), key_text(event::character(U'x', modifiers::alt)));
  EXPECT_EQ(key_text(key_event_of("ctrl+pgdn")), key_text(event::key_press(key::page_down, modifiers::ctrl)));
  EXPECT_EQ(key_text(key_event_of("Ctrl+Shift+P")),
            key_text(event::character(U'p', modifiers::ctrl | modifiers::shift)));
  EXPECT_EQ(key_text(key_event_of("Esc")), key_text(event::key_press(key::escape)));
  EXPECT_EQ(key_text(key_event_of("Space")), key_text(event::character(U' ')));
  EXPECT_FALSE(key_event_of("Hyper+X"));
  EXPECT_FALSE(key_event_of("Exit"));
}

namespace {

class key_log_app : public application {
public:
  using application::application;
  reloco::ref_cell<std::vector<event>> keys{};

protected:
  void handle_unhandled(event &e) const noexcept override {
    if (e.kind == event_kind::key) {
      keys.borrow_mut()->push_back(e);
      e.clear();
      return;
    }
    application::handle_unhandled(e);
  }
};

} // namespace

TEST(StatusLine, ClickingAHintPressesItsKey) {
  memory_backend screen{{60, 10}};
  key_log_app app{screen};
  app.status().set_text("~F2~ Save  ~Ctrl+PgUp/PgDn~ Pages  ~F3~ Open");
  ASSERT_TRUE(app.start());
  const int y = 9;
  const std::string row_text = row(screen, y);
  const auto col = [&row_text](std::string_view s) { return static_cast<int>(row_text.find(s)); };
  const auto click_at = [&](int x) {
    const std::string c = "click " + std::to_string(x) + " " + std::to_string(y);
    script(app, screen, c.c_str());
  };
  click_at(col("Save")); // the words
  click_at(col("F2"));   // the key
  click_at(col("PgUp") + 1);
  click_at(col("PgDn") + 1);
  click_at(col("Pages") + 2); // the words: the first alternative
  click_at(col("Open") + 6);  // past the end: nothing
  ASSERT_EQ(app.keys.borrow()->size(), 5U);
  EXPECT_EQ(key_text(app.keys.borrow()->at(0)), key_text(event::key_press(key::f2)));
  EXPECT_EQ(key_text(app.keys.borrow()->at(1)), key_text(event::key_press(key::f2)));
  EXPECT_EQ(key_text(app.keys.borrow()->at(2)), key_text(event::key_press(key::page_up, modifiers::ctrl)));
  EXPECT_EQ(key_text(app.keys.borrow()->at(3)), key_text(event::key_press(key::page_down, modifiers::ctrl)));
  EXPECT_EQ(key_text(app.keys.borrow()->at(4)), key_text(event::key_press(key::page_up, modifiers::ctrl)));
  app.stop();
}

TEST(TabOrder, GoesThroughNestedGroupsAndRoundAgain) {
  const announcements said; // before the application, which keeps the announcer
  memory_backend screen{{60, 20}};
  application app{screen};
  app.set_announcer([&said](string_view s) noexcept { said.add(s); });
  window w{{0, 0, 60, 18}, "Nested"};
  button first{{1, 1, 10, 2}, "~F~irst", commands::ok};
  form f{{1, 4, 40, 3}};
  form_field a_row{"A:"};
  form_field b_row{"B:"};
  std::array<char, 8> a_bytes{};
  std::array<char, 8> b_bytes{};
  input_line a{{}, reloco::span<char>(a_bytes.data(), a_bytes.size())};
  input_line b{{}, reloco::span<char>(b_bytes.data(), b_bytes.size())};
  f.add(a_row, a);
  f.add(b_row, b);
  splitter split{{1, 8, 40, 5}, box_direction::row};
  list_box left{{}, fruits.as_span()};
  list_box right{{}, fruits.as_span()};
  split.set_panes(left, right);
  button last{{1, 14, 10, 2}, "~L~ast", commands::cancel};
  w.insert(first);
  w.insert(f);
  w.insert(split);
  w.insert(last);
  app.desktop().insert(w);
  ASSERT_TRUE(app.start());
  EXPECT_TRUE(first.focused()); // the first control, not the last inserted
  const std::array<std::reference_wrapper<const view>, 7> order{a, b, left, right, last, first, a};
  for (const view &v : order) {
    script(app, screen, "key tab");
    EXPECT_TRUE(v.focused()) << said.back();
  }
  const std::array<std::reference_wrapper<const view>, 3> back{first, last, right};
  for (const view &v : back) {
    script(app, screen, "key shift+tab");
    EXPECT_TRUE(v.focused()) << said.back();
  }
  app.stop();
}

TEST(TabOrder, TheTabStripIsAStop) {
  memory_backend screen{{60, 20}};
  application app{screen};
  window w{{0, 0, 60, 18}, "Tabs"};
  tab_view tabs{{1, 1, 56, 14}};
  tab_page one{"~O~ne"};
  tab_page two{"~T~wo"};
  button a{{1, 1, 10, 2}, "A", commands::ok};
  button b{{1, 4, 10, 2}, "B", commands::ok};
  button c{{1, 1, 10, 2}, "C", commands::ok};
  one.insert(a);
  one.insert(b);
  two.insert(c);
  tabs.add_page(one);
  tabs.add_page(two);
  w.insert(tabs);
  app.desktop().insert(w);
  ASSERT_TRUE(app.start());
  EXPECT_TRUE(a.focused());
  script(app, screen, "key tab\nkey tab");
  EXPECT_TRUE(tabs.on_tab_strip()); // after the page's last control
  EXPECT_TRUE(tabs.focused());
  script(app, screen, "key right");
  EXPECT_EQ(tabs.current_page(), 1U);
  EXPECT_TRUE(tabs.on_tab_strip()); // still on the strip
  script(app, screen, "key down");
  EXPECT_TRUE(c.focused());
  script(app, screen, "key shift+tab");
  EXPECT_TRUE(tabs.on_tab_strip()); // back from the page's first control
  script(app, screen, "key home\nkey enter");
  EXPECT_EQ(tabs.current_page(), 0U);
  EXPECT_TRUE(a.focused());
  app.stop();
}
