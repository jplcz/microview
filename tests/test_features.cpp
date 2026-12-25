// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#include <gtest/gtest.h>

#include <microview/application.hpp>
#include <microview/backends/memory_backend.hpp>
#include <microview/file_dialog.hpp>
#include <microview/views/combo.hpp>
#include <microview/views/controls.hpp>
#include <microview/views/editor.hpp>
#include <microview/views/list.hpp>
#include <microview/views/progress.hpp>
#include <microview/views/scroller.hpp>
#include <microview/views/tabs.hpp>
#include <microview/views/tree.hpp>
#include <microview/views/validator.hpp>
#include <microview/views/window.hpp>

#include <reloco/cell.hpp>
#include <reloco/posix/filesystem.hpp>
#include <reloco/rc.hpp>

#include <array>
#include <string>
#include <vector>

#include <unistd.h>

using namespace microview;

namespace {

std::string row(const memory_backend &m, int y) {
  std::array<char, 512> buf{};
  const std::size_t n = m.row_text(y, buf);
  return std::string(reloco::string_view(reloco::span<const char>(buf).subspan(0, n)).to_std());
}

bool contains(const std::string &s, const std::string &part) { return s.find(part) != std::string::npos; }

std::string str(string_view s) { return std::string(s.to_std()); }
std::string str(const reloco::cell_ref<string_view> &s) { return str(*s); }

string_view at(reloco::span<const string_view> s, std::size_t i) { return s[i]; }

void send(const application &app, const memory_backend &screen, const event &e) {
  ASSERT_TRUE(screen.push(e));
  ASSERT_TRUE(app.pump());
}

void type(const application &app, const memory_backend &screen, std::string_view text) {
  for (const char c : text) {
    send(app, screen, c == '\n' ? event::key_press(key::enter) : event::character(static_cast<char32_t>(c)));
  }
}

event press(point p, mouse_button b = mouse_button::left, modifiers m = modifiers::none) {
  return event::mouse(mouse_action::press, b, p, m);
}
event release(point p, mouse_button b = mouse_button::left) { return event::mouse(mouse_action::release, b, p); }

template <std::size_t N> reloco::span<char> span_of(std::array<char, N> &a RELOCO_LIFETIMEBOUND) {
  return reloco::span<char>(a);
}

class recording_app : public application {
public:
  using application::application;
  reloco::ref_cell<std::vector<command_id>> commands_seen{};

protected:
  void handle_unhandled(event &e) const noexcept override {
    if (e.kind == event_kind::command && e.command >= commands::user_commands) {
      commands_seen.borrow_mut()->push_back(e.command);
      e.clear();
      return;
    }
    application::handle_unhandled(e);
  }
};

// Opens @p d, handles the queued input and gives the command that ended it (0 while it is still open).
command_id run_dialog(const application &app, const dialog &d) {
  // The handler co-owns where it puts the command, as it may outlive this call (Rust: `Rc<Cell<_>>`).
  const reloco::rc<reloco::cell<command_id>> ended = reloco::try_create_rc<reloco::cell<command_id>>(0U).value();
  app.open(d, [ended](command_id c) noexcept { ended->set(c); });
  EXPECT_TRUE(app.pump());
  return ended->get();
}

} // namespace

// ---- 1. editor ----

TEST(Editor, TypesLinesKeepsIndentationAndMovesByColumn) {
  memory_backend screen({40, 12});
  application app(screen);
  window w({0, 0, 40, 10}, "Edit");
  std::array<char, 256> buf{};
  editor ed({1, 1, 30, 6}, span_of(buf));
  w.insert(ed);
  app.desktop().insert(w);
  ASSERT_TRUE(app.start());
  type(app, screen, "  first\nsecond");
  EXPECT_EQ(str(ed.text()), "  first\n  second"); // Enter kept the two spaces
  EXPECT_EQ(ed.line_count(), 2U);
  EXPECT_EQ(ed.cursor_line(), 1U);
  EXPECT_EQ(ed.cursor_column(), 8);
  EXPECT_TRUE(contains(row(screen, 1), "  first"));
  EXPECT_TRUE(contains(row(screen, 2), "  second"));
  send(app, screen, event::key_press(key::up));
  EXPECT_EQ(ed.cursor_line(), 0U);
  EXPECT_EQ(ed.cursor_column(), 7); // the end of the shorter line
  send(app, screen, event::key_press(key::down));
  EXPECT_EQ(ed.cursor_column(), 8); // and back to where it aimed
  send(app, screen, event::key_press(key::home));
  send(app, screen, event::key_press(key::backspace)); // joins the lines
  EXPECT_EQ(str(ed.text()), "  first  second");
  EXPECT_TRUE(ed.modified());
  EXPECT_EQ(screen.cursor(), (point{1 + 7, 1}));
}

TEST(Editor, SelectsCopiesAndPastesThroughTheApplication) {
  memory_backend screen({40, 12});
  application app(screen);
  window w({0, 0, 40, 10}, "Edit");
  std::array<char, 256> buf{};
  editor ed({1, 1, 30, 6}, span_of(buf));
  w.insert(ed);
  app.desktop().insert(w);
  ASSERT_TRUE(ed.set_text("hello world"));
  ASSERT_TRUE(app.start());
  send(app, screen, event::key_press(key::right, modifiers::shift | modifiers::ctrl)); // "hello "
  EXPECT_EQ(str(ed.selected_text()), "hello ");
  send(app, screen, event::character(U'c', modifiers::ctrl));
  EXPECT_EQ(str(app.clipboard()), "hello ");
  EXPECT_EQ(screen.clipboard_sets(), 1);
  send(app, screen, event::key_press(key::end, modifiers::ctrl));
  send(app, screen, event::character(U'v', modifiers::ctrl));
  EXPECT_EQ(str(ed.text()), "hello worldhello ");
  send(app, screen, event::character(U'a', modifiers::ctrl));
  send(app, screen, event::character(U'x', modifiers::ctrl));
  EXPECT_EQ(str(ed.text()), "");
  EXPECT_EQ(str(app.clipboard()), "hello worldhello ");
}

TEST(Editor, ScrollsWithTheWheelAndALinkedBar) {
  memory_backend screen({40, 12});
  application app(screen);
  window w({0, 0, 40, 10}, "Edit");
  std::array<char, 256> buf{};
  scroll_bar vbar({31, 1, 1, 3}); // before the editor, which it is linked to
  editor ed({1, 1, 30, 3}, span_of(buf));
  ed.set_scroll_bars(reloco::nullopt, vbar);
  w.insert(ed);
  w.insert(vbar);
  app.desktop().insert(w);
  ASSERT_TRUE(ed.set_text("1\n2\n3\n4\n5\n6\n7\n8"));
  ASSERT_TRUE(app.start());
  send(app, screen, event::mouse(mouse_action::press, mouse_button::wheel_down, {2, 2}));
  EXPECT_EQ(vbar.value(), 3);
  EXPECT_TRUE(contains(row(screen, 1), "4"));
  send(app, screen, event::key_press(key::end, modifiers::ctrl));
  EXPECT_EQ(vbar.value(), 5);
  EXPECT_TRUE(contains(row(screen, 3), "8"));
}

// ---- 2. combo box and history ----

TEST(History, KeepsNewestFirstWithoutDuplicatesAndDropsTheOldest) {
  std::array<char, 12> text{};
  std::array<string_view, 3> entries{};
  history h(span_of(text), reloco::span<string_view>(entries.data(), entries.size()));
  h.add("one");
  h.add("two");
  h.add("three");
  ASSERT_EQ(h.entries().size(), 3U);
  EXPECT_EQ(str(at(h.entries(), 0)), "three");
  h.add("one"); // moves to the front
  EXPECT_EQ(str(at(h.entries(), 0)), "one");
  EXPECT_EQ(str(at(h.entries(), 2)), "two");
  h.add("four"); // no room for a fourth entry: "two" goes
  ASSERT_EQ(h.entries().size(), 3U);
  EXPECT_EQ(str(at(h.entries(), 0)), "four");
  EXPECT_EQ(str(at(h.entries(), 1)), "one");
  EXPECT_EQ(str(at(h.entries(), 2)), "three");
  h.add("abcdefgh"); // 12 bytes of text: only one more may stay
  EXPECT_EQ(str(at(h.entries(), 0)), "abcdefgh");
  EXPECT_EQ(str(at(h.entries(), 1)), "four");
  EXPECT_EQ(h.entries().size(), 2U);
}

TEST(ComboBox, DropsDownAListAndPicksAnItem) {
  memory_backend screen({40, 14});
  application app(screen);
  window w({0, 0, 40, 12}, "Find");
  std::array<char, 32> buf{};
  combo_box combo({2, 2, 20, 1}, span_of(buf));
  static constexpr reloco::array<string_view, 3> items{{"alpha", "beta", "gamma"}};
  combo.set_items(items.as_span());
  w.insert(combo);
  app.desktop().insert(w);
  ASSERT_TRUE(app.start());
  EXPECT_TRUE(contains(row(screen, 2), "▼"));
  ASSERT_TRUE(screen.push(event::key_press(key::f4)));
  ASSERT_TRUE(screen.push(event::key_press(key::down)));
  ASSERT_TRUE(screen.push(event::key_press(key::enter)));
  ASSERT_TRUE(app.pump());
  EXPECT_EQ(str(combo.text()), "beta");
  // The list is gone and what it covered is back.
  EXPECT_FALSE(contains(row(screen, 4), "gamma"));
  // A click on the arrow opens it too; Esc closes it unchanged.
  ASSERT_TRUE(screen.push(press({21, 2})));
  ASSERT_TRUE(screen.push(event::key_press(key::escape)));
  ASSERT_TRUE(app.pump());
  EXPECT_EQ(str(combo.text()), "beta");
}

TEST(ComboBox, EnterAddsToItsHistory) {
  memory_backend screen({40, 14});
  application app(screen);
  window w({0, 0, 40, 12}, "Find");
  std::array<char, 32> buf{};
  std::array<char, 64> htext{};
  std::array<string_view, 4> hentries{};
  history h(span_of(htext), reloco::span<string_view>(hentries.data(), hentries.size()));
  combo_box combo({2, 2, 20, 1}, span_of(buf));
  combo.set_history(h);
  w.insert(combo);
  app.desktop().insert(w);
  ASSERT_TRUE(app.start());
  type(app, screen, "first\n");
  ASSERT_TRUE(combo.set_text("second"));
  send(app, screen, event::key_press(key::enter));
  ASSERT_EQ(h.entries().size(), 2U);
  EXPECT_EQ(str(at(h.entries(), 0)), "second");
  ASSERT_TRUE(screen.push(event::key_press(key::down, modifiers::alt)));
  ASSERT_TRUE(screen.push(event::key_press(key::down)));
  ASSERT_TRUE(screen.push(event::key_press(key::enter)));
  ASSERT_TRUE(app.pump());
  EXPECT_EQ(str(combo.text()), "first");
}

// ---- 3. context menus ----

TEST(ContextMenu, RightClickOffersTheClipboardCommands) {
  memory_backend screen({40, 14});
  application app(screen);
  window w({0, 0, 40, 12}, "Form");
  std::array<char, 32> buf{};
  input_line line({2, 2, 20, 1}, span_of(buf));
  w.insert(line);
  app.desktop().insert(w);
  ASSERT_TRUE(line.set_text("hello"));
  ASSERT_TRUE(app.start());
  ASSERT_TRUE(screen.push(press({4, 2}, mouse_button::right)));
  ASSERT_TRUE(screen.push(event::character(U'a'))); // "Select all"
  ASSERT_TRUE(app.pump());
  EXPECT_EQ(str(line.selected_text()), "hello");
  ASSERT_TRUE(screen.push(press({4, 2}, mouse_button::right)));
  ASSERT_TRUE(screen.push(event::key_press(key::down))); // Copy (Cut is highlighted first)
  ASSERT_TRUE(screen.push(event::key_press(key::enter)));
  ASSERT_TRUE(app.pump());
  EXPECT_EQ(str(app.clipboard()), "hello");
  EXPECT_EQ(str(line.text()), "hello");
}

TEST(ContextMenu, PopupMenuGivesThePickAndZeroOnAClickOutside) {
  memory_backend screen({40, 14});
  application app(screen);
  static constexpr reloco::array<menu_item, 2> items{{{"~O~ne", 2001}, {"~T~wo", 2002}}};
  const reloco::rc<reloco::cell<command_id>> picked = reloco::try_create_rc<reloco::cell<command_id>>(99U).value();
  class opener : public view {
  public:
    explicit opener(reloco::rc<reloco::cell<command_id>> out) noexcept : view({0, 0, 40, 12}), out_(std::move(out)) {
      set_focusable(true);
    }
    void draw(canvas &) const noexcept override {}
    void handle_event(event &e) const noexcept override {
      if (e.is_char(U'm')) {
        e.clear();
        // near the corner: moved to fit
        EXPECT_TRUE(
            open_popup_menu(*this, {30, 10}, items.as_span(), [out = out_](command_id c) noexcept { out->set(c); }));
      }
    }

  private:
    reloco::rc<reloco::cell<command_id>> out_;
  } o(picked);
  app.desktop().insert(o);
  app.desktop().focus(o);
  ASSERT_TRUE(app.start());
  ASSERT_TRUE(screen.push(event::character(U'm')));
  ASSERT_TRUE(screen.push(event::character(U't')));
  ASSERT_TRUE(app.pump());
  EXPECT_EQ(picked->get(), 2002U);
  ASSERT_TRUE(screen.push(event::character(U'm')));
  ASSERT_TRUE(screen.push(press({0, 0})));
  ASSERT_TRUE(app.pump());
  EXPECT_EQ(picked->get(), 0U);
}

// ---- 4. scroller ----

TEST(Scroller, MovesItsContentAndFollowsTheFocus) {
  memory_backend screen({40, 14});
  application app(screen);
  window w({0, 0, 40, 12}, "Scroll");
  scroll_bar vbar({21, 1, 1, 5}); // before the scroller, which it is linked to
  scroller sc({1, 1, 20, 5});
  group content({0, 0, 20, 30});
  label top({0, 0, 10, 1}, "top");
  std::array<char, 8> buf{};
  input_line far({0, 20, 10, 1}, span_of(buf));
  check_box first({0, 1, 10, 1}, "first");
  content.insert(first);
  content.insert(top);
  content.insert(far);
  sc.set_content(content);
  sc.set_scroll_bars(reloco::nullopt, vbar);
  w.insert(sc);
  w.insert(vbar);
  app.desktop().insert(w);
  content.focus(first);
  ASSERT_TRUE(app.start());
  EXPECT_TRUE(contains(row(screen, 1), "top"));
  send(app, screen, event::mouse(mouse_action::press, mouse_button::wheel_down, {3, 3}));
  EXPECT_EQ(sc.offset(), (point{0, 3}));
  EXPECT_EQ(vbar.value(), 3);
  EXPECT_FALSE(contains(row(screen, 1), "top"));
  sc.scroll_to({0, 100});
  EXPECT_EQ(sc.offset(), (point{0, 25})); // clamped: no space past the end
  sc.scroll_to({0, 0});
  content.focus(far);
  send(app, screen, event::character(U'x')); // typing into the far line scrolls it into sight
  EXPECT_EQ(sc.offset().y, 16);
  EXPECT_EQ(str(far.text()), "x");
}

// ---- 5. progress bar and spin box ----

TEST(ProgressBar, FillsInProportionAndShowsThePercentage) {
  memory_backend screen({20, 3});
  application app(screen);
  progress_bar bar({0, 0, 10, 1});
  bar.set_range(0, 200);
  bar.set_value(100);
  app.desktop().insert(bar);
  ASSERT_TRUE(app.start());
  EXPECT_EQ(bar.permille(), 500);
  EXPECT_EQ(row(screen, 0).substr(0, 3 * 3 + 3 + 4 * 3), "███50%░░░░"); // 5 of 10 cells filled, the label over them
  bar.set_value(1000);
  EXPECT_EQ(bar.value(), 200);
  bar.set_range(INT64_MIN, INT64_MAX);
  bar.set_value(0);
  EXPECT_EQ(bar.permille(), 500); // no overflow on the widest range
}

TEST(SpinBox, StepsTypesAndClamps) {
  memory_backend screen({30, 6});
  recording_app app(screen);
  window w({0, 0, 30, 5}, "Spin");
  spin_box port({2, 2, 10, 1}, 1, 65535);
  port.set_change_command(2100);
  w.insert(port);
  app.desktop().insert(w);
  ASSERT_TRUE(app.start());
  EXPECT_EQ(port.value(), 1);
  send(app, screen, event::key_press(key::down)); // at the minimum already
  EXPECT_EQ(port.value(), 1);
  EXPECT_TRUE(app.commands_seen.borrow()->empty());
  send(app, screen, event::key_press(key::page_up));
  EXPECT_EQ(port.value(), 11);
  EXPECT_EQ(app.commands_seen.borrow()->size(), 1U);
  type(app, screen, "8080");
  EXPECT_EQ(port.value(), 8080);
  EXPECT_TRUE(contains(row(screen, 2), "8080▲▼"));
  type(app, screen, "9"); // 80809 is past the maximum: refused
  EXPECT_EQ(port.value(), 8080);
  send(app, screen, event::key_press(key::backspace));
  EXPECT_EQ(port.value(), 808);
  send(app, screen, event::key_press(key::end));
  EXPECT_EQ(port.value(), 65535);
  send(app, screen, press({11, 2})); // the ▼
  EXPECT_EQ(port.value(), 65534);
  spin_box wide({0, 0, 24, 1}, INT64_MIN, INT64_MAX, 10);
  wide.set_value(INT64_MAX - 3);
  event e = event::key_press(key::up);
  wide.handle_event(e);
  EXPECT_EQ(wide.value(), INT64_MAX); // clamped, no overflow
}

// ---- 6. tab view and tree view ----

TEST(TabView, SwitchesPagesByClickKeysAndHotkeys) {
  memory_backend screen({40, 14});
  application app(screen);
  window w({0, 0, 40, 12}, "Options");
  tab_view tabs({1, 1, 36, 8});
  tab_page general("~G~eneral");
  tab_page advanced("~A~dvanced");
  check_box a({1, 1, 20, 1}, "General A");
  check_box b({1, 2, 20, 1}, "General B");
  check_box c({1, 1, 20, 1}, "Advanced C");
  general.insert(a);
  general.insert(b);
  advanced.insert(c);
  tabs.add_page(general);
  tabs.add_page(advanced);
  check_box after({1, 10, 20, 1}, "After");
  w.insert(tabs);
  w.insert(after);
  app.desktop().insert(w);
  w.focus(tabs);
  general.focus(a);
  ASSERT_TRUE(app.start());
  EXPECT_TRUE(contains(row(screen, 1), " General   Advanced "));
  EXPECT_TRUE(contains(row(screen, 3), "General A"));
  send(app, screen, event::key_press(key::tab));
  EXPECT_TRUE(b.focused());
  send(app, screen, event::key_press(key::tab)); // past the page's last control: on to the window's next one
  EXPECT_TRUE(after.focused());
  send(app, screen, press({13, 1})); // the "Advanced" tab
  EXPECT_EQ(tabs.current_page(), 1U);
  EXPECT_TRUE(contains(row(screen, 3), "Advanced C"));
  EXPECT_FALSE(contains(row(screen, 3), "General A"));
  w.focus(tabs);
  send(app, screen, event::key_press(key::page_down, modifiers::ctrl));
  EXPECT_EQ(tabs.current_page(), 0U);
  send(app, screen, event::character(U'a', modifiers::alt));
  EXPECT_EQ(tabs.current_page(), 1U);
}

TEST(TreeView, OpensClosesAndWalksTheOutline) {
  memory_backend screen({40, 14});
  application app(screen);
  window w({0, 0, 40, 12}, "Tree");
  std::array<tree_node, 6> nodes{{
      {"src", 0, false},
      {"ui", 1, false},
      {"button.cpp", 2, false},
      {"main.cpp", 1, false},
      {"README", 0, false},
      {"LICENSE", 0, false},
  }};
  tree_view tree({1, 1, 30, 8}, reloco::span<tree_node>(nodes.data(), nodes.size()));
  w.insert(tree);
  app.desktop().insert(w);
  ASSERT_TRUE(app.start());
  EXPECT_EQ(tree.count(), 3U); // src, README, LICENSE
  EXPECT_TRUE(contains(row(screen, 1), "► src"));
  send(app, screen, event::key_press(key::right));
  EXPECT_EQ(tree.count(), 5U);
  EXPECT_TRUE(contains(row(screen, 1), "▼ src"));
  EXPECT_TRUE(contains(row(screen, 2), "  ► ui"));
  send(app, screen, event::key_press(key::right)); // into the first child
  EXPECT_EQ(tree.current_node(), 1U);
  send(app, screen, event::character(U'+'));
  EXPECT_EQ(tree.count(), 6U);
  EXPECT_TRUE(contains(row(screen, 3), "button.cpp"));
  send(app, screen, event::key_press(key::down));
  EXPECT_EQ(tree.current_node(), 2U);
  send(app, screen, event::key_press(key::left)); // a leaf: to the parent
  EXPECT_EQ(tree.current_node(), 1U);
  send(app, screen, event::key_press(key::left)); // close ui
  EXPECT_EQ(tree.count(), 5U);
  send(app, screen, press({2, 1})); // the marker of src closes it
  EXPECT_EQ(tree.count(), 3U);
  EXPECT_EQ(tree.current_node(), 0U); // ui was hidden: the current row went to src
  EXPECT_EQ(tree.parent_of(2), 1U);
  EXPECT_EQ(tree.parent_of(4), tree_view::none);
}

// ---- 7. multiple selection ----

TEST(ListBox, MarksSeveralItems) {
  memory_backend screen({40, 14});
  application app(screen);
  window w({0, 0, 40, 12}, "Pick");
  static constexpr reloco::array<string_view, 5> items{{"a", "b", "c", "d", "e"}};
  std::array<bool, 5> marks{}; // before the list, which keeps them
  list_box list({1, 1, 20, 5}, items.as_span());
  list.set_marks(reloco::span<bool>(marks));
  w.insert(list);
  app.desktop().insert(w);
  ASSERT_TRUE(app.start());
  send(app, screen, event::character(U' '));
  EXPECT_TRUE(marks.at(0));
  EXPECT_TRUE(contains(row(screen, 1), "■a"));
  send(app, screen, event::key_press(key::down, modifiers::shift));
  send(app, screen, event::key_press(key::down, modifiers::shift));
  EXPECT_EQ(marks, (std::array<bool, 5>{true, true, true, false, false}));
  send(app, screen, press({3, 5}, mouse_button::left, modifiers::ctrl)); // toggles e
  EXPECT_TRUE(marks.at(4));
  EXPECT_TRUE(marks.at(0));
  send(app, screen, release({3, 5}));
  send(app, screen, press({3, 2})); // a plain click: only b
  send(app, screen, release({3, 2}));
  EXPECT_EQ(marks, (std::array<bool, 5>{false, true, false, false, false}));
  send(app, screen, event::character(U'a', modifiers::ctrl));
  EXPECT_EQ(marks, (std::array<bool, 5>{true, true, true, true, true}));
}

// ---- 8. windows ----

TEST(Window, ResizesFromTheCornerAndZooms) {
  memory_backend screen({40, 14});
  application app(screen);
  window w({2, 2, 20, 6}, "W");
  app.desktop().insert(w);
  ASSERT_TRUE(app.start());
  EXPECT_TRUE(contains(row(screen, 2), "[↑]"));
  send(app, screen, press({21, 7})); // the bottom-right corner
  send(app, screen, event::mouse(mouse_action::move, mouse_button::left, {25, 9}));
  send(app, screen, release({25, 9}));
  EXPECT_EQ(w.bounds(), (rect{2, 2, 24, 8}));
  send(app, screen, press({2 + 24 - 4, 2})); // the zoom button
  send(app, screen, release({2 + 24 - 4, 2}));
  EXPECT_TRUE(w.zoomed());
  EXPECT_EQ(w.bounds(), (rect{0, 0, 40, 13}));
  EXPECT_TRUE(contains(row(screen, 0), "[↕]"));
  send(app, screen, event::key_press(key::f5));
  EXPECT_FALSE(w.zoomed());
  EXPECT_EQ(w.bounds(), (rect{2, 2, 24, 8}));
}

TEST(Window, MovesAndResizesFromTheKeyboard) {
  memory_backend screen({40, 14});
  application app(screen);
  window w({2, 2, 20, 6}, "W");
  app.desktop().insert(w);
  ASSERT_TRUE(app.start());
  send(app, screen, event::key_press(key::f5, modifiers::ctrl));
  EXPECT_TRUE(w.moving());
  send(app, screen, event::key_press(key::right));
  send(app, screen, event::key_press(key::down));
  send(app, screen, event::key_press(key::right, modifiers::shift));
  EXPECT_EQ(w.bounds(), (rect{3, 3, 21, 6}));
  send(app, screen, event::key_press(key::escape)); // back to where it was
  EXPECT_FALSE(w.moving());
  EXPECT_EQ(w.bounds(), (rect{2, 2, 20, 6}));
  send(app, screen, event::key_press(key::f5, modifiers::ctrl));
  send(app, screen, event::key_press(key::left));
  send(app, screen, event::key_press(key::enter));
  EXPECT_EQ(w.bounds(), (rect{1, 2, 20, 6}));
  send(app, screen, event::key_press(key::left)); // no longer moving
  EXPECT_EQ(w.bounds(), (rect{1, 2, 20, 6}));
}

TEST(Window, AltZeroListsTheWindows) {
  memory_backend screen({40, 14});
  application app(screen);
  window one({0, 0, 20, 6}, "One");
  window two({5, 3, 20, 6}, "Two");
  app.desktop().insert(one);
  app.desktop().insert(two);
  ASSERT_TRUE(app.start());
  EXPECT_TRUE(two.focused());
  ASSERT_TRUE(screen.push(event::character(U'0', modifiers::alt)));
  ASSERT_TRUE(screen.push(event::key_press(key::down))); // "Two" is first (topmost), then "One"
  ASSERT_TRUE(screen.push(event::key_press(key::enter)));
  ASSERT_TRUE(app.pump());
  EXPECT_TRUE(one.focused());
}

// ---- 9. clipboard ----

TEST(Clipboard, CutsAndPastesBetweenInputLines) {
  memory_backend screen({40, 14});
  application app(screen);
  window w({0, 0, 40, 12}, "Form");
  std::array<char, 32> a_buf{};
  std::array<char, 32> b_buf{};
  input_line a({2, 2, 20, 1}, span_of(a_buf));
  input_line b({2, 4, 20, 1}, span_of(b_buf));
  w.insert(a);
  w.insert(b);
  app.desktop().insert(w);
  w.focus(a);
  ASSERT_TRUE(app.start());
  type(app, screen, "hello world");
  send(app, screen, event::key_press(key::left, modifiers::shift | modifiers::ctrl)); // "world"
  send(app, screen, event::key_press(key::del, modifiers::shift));                    // cut
  EXPECT_EQ(str(a.text()), "hello ");
  w.focus(b);
  send(app, screen, event::key_press(key::insert, modifiers::shift)); // paste
  EXPECT_EQ(str(b.text()), "world");
  send(app, screen, event::make_command(commands::paste)); // the command works too
  EXPECT_EQ(str(b.text()), "worldworld");
  // A selection is replaced by typing.
  send(app, screen, event::key_press(key::home, modifiers::shift));
  type(app, screen, "x");
  EXPECT_EQ(str(b.text()), "x");
}

// ---- 10. wheel and double click ----

TEST(Mouse, DoubleClickSendsTheListsSelectCommand) {
  memory_backend screen({40, 14});
  recording_app app(screen);
  window w({0, 0, 40, 12}, "Pick");
  static constexpr reloco::array<string_view, 3> items{{"a", "b", "c"}};
  list_box list({1, 1, 20, 3}, items.as_span());
  list.set_select_command(2200);
  w.insert(list);
  app.desktop().insert(w);
  ASSERT_TRUE(app.start());
  screen.set_now_ms(1000);
  send(app, screen, press({3, 2}));
  send(app, screen, release({3, 2}));
  EXPECT_TRUE(app.commands_seen.borrow()->empty());
  screen.set_now_ms(1200);
  send(app, screen, press({3, 2}));
  EXPECT_EQ(*app.commands_seen.borrow(), (std::vector<command_id>{2200}));
  send(app, screen, release({3, 2}));
  screen.set_now_ms(3000); // too late for a double click
  send(app, screen, press({3, 2}));
  EXPECT_EQ(app.commands_seen.borrow()->size(), 1U);
}

TEST(Mouse, DoubleClickOnATitleBarZooms) {
  memory_backend screen({40, 14});
  application app(screen);
  window w({2, 2, 20, 6}, "W");
  app.desktop().insert(w);
  ASSERT_TRUE(app.start());
  screen.set_now_ms(500);
  send(app, screen, press({12, 2}));
  send(app, screen, release({12, 2}));
  screen.set_now_ms(600);
  send(app, screen, press({12, 2}));
  send(app, screen, release({12, 2}));
  EXPECT_TRUE(w.zoomed());
}

// ---- 11. validators ----

TEST(Validator, RangeFilterAndPicture) {
  const range_validator age(0, 150);
  EXPECT_TRUE(age.accepts("12"));
  EXPECT_FALSE(age.accepts("1a"));
  EXPECT_FALSE(age.accepts("-1"));
  EXPECT_TRUE(age.check("150"));
  EXPECT_FALSE(age.check("151"));
  EXPECT_FALSE(age.check(""));
  EXPECT_FALSE(range_validator::parse("99999999999999999999").has_value());
  EXPECT_EQ(*range_validator::parse("-9223372036854775808"), INT64_MIN);
  const filter_validator hex("0123456789abcdef");
  EXPECT_TRUE(hex.accepts("c0ffee"));
  EXPECT_FALSE(hex.accepts("xyz"));
  const picture_validator date("####-##-##");
  EXPECT_TRUE(date.accepts("2026-1"));
  EXPECT_FALSE(date.accepts("2026/"));
  EXPECT_FALSE(date.check("2026-12"));
  EXPECT_TRUE(date.check("2026-12-13"));
}

TEST(Validator, InputLineRefusesEditsAndFillsInLiterals) {
  memory_backend screen({40, 14});
  application app(screen);
  window w({0, 0, 40, 12}, "Form");
  std::array<char, 32> buf{};
  const picture_validator date("####-##-##"); // before the line, which keeps it
  input_line line({2, 2, 20, 1}, span_of(buf));
  line.set_validator(date);
  w.insert(line);
  app.desktop().insert(w);
  ASSERT_TRUE(app.start());
  type(app, screen, "2026x1213");
  EXPECT_EQ(str(line.text()), "2026-12-13"); // the x was refused; the dashes came by themselves
  type(app, screen, "4");
  EXPECT_EQ(str(line.text()), "2026-12-13"); // full
}

TEST(Validator, DialogStaysOpenUntilTheFieldIsValid) {
  memory_backend screen({60, 20});
  application app(screen);
  dialog d({0, 0, 40, 10}, "Age");
  std::array<char, 8> buf{};
  const range_validator range(18, 99); // before the field, which keeps it
  input_line age({2, 2, 10, 1}, span_of(buf));
  check_box other({2, 4, 10, 1}, "Other");
  age.set_validator(range);
  d.insert(age);
  d.insert(other);
  d.focus(other);
  d.set_default_command(commands::ok);
  ASSERT_TRUE(app.start());
  ASSERT_TRUE(screen.push(event::key_press(key::enter))); // empty: refused, the field gets the focus
  ASSERT_TRUE(screen.push(event::character(U'5')));
  ASSERT_TRUE(screen.push(event::key_press(key::enter))); // 5: still refused
  ASSERT_TRUE(screen.push(event::character(U'0')));
  ASSERT_TRUE(screen.push(event::key_press(key::enter))); // 50
  EXPECT_EQ(run_dialog(app, d), commands::ok);
  EXPECT_EQ(str(age.text()), "50");
}

// ---- 12. file dialog ----

#if MICROVIEW_HAS_FILE_DIALOG

namespace {

// A directory of its own with a few files, made and removed through reloco's checked POSIX calls.
struct temp_tree {
  std::string root = ::testing::TempDir() + "microview_files_" + std::to_string(::getpid());
  temp_tree() {
    EXPECT_TRUE(reloco::posix::create_directory(path("")));
    EXPECT_TRUE(reloco::posix::create_directory(path("/sub"), 0700));
    touch("/b.txt");
    touch("/a.log");
    touch("/.hidden");
    touch("/sub/inner.txt");
  }
  ~temp_tree() {
    EXPECT_TRUE(reloco::posix::remove_file(path("/sub/inner.txt")));
    EXPECT_TRUE(reloco::posix::remove_directory(path("/sub")));
    EXPECT_TRUE(reloco::posix::remove_file(path("/b.txt")));
    EXPECT_TRUE(reloco::posix::remove_file(path("/a.log")));
    EXPECT_TRUE(reloco::posix::remove_file(path("/.hidden")));
    EXPECT_TRUE(reloco::posix::remove_directory(path("")));
  }
  temp_tree(const temp_tree &) = delete;
  temp_tree &operator=(const temp_tree &) = delete;
  [[nodiscard]] reloco::string path(std::string_view name) const {
    const std::string full = root + std::string(name);
    return reloco::string::try_create(string_view(full)).value();
  }
  void touch(std::string_view name) const {
    EXPECT_TRUE(reloco::owned_c_fd::open(path(name), reloco::fd_open_options::create_truncate()));
  }
};

std::vector<std::string> names(const directory_listing &l) {
  std::vector<std::string> out;
  for (const string_view e : l.entries()) {
    out.push_back(str(e));
  }
  return out;
}

} // namespace

TEST(FileDialog, ListsDirectoriesFirstAndFilters) {
  temp_tree t;
  directory_listing l;
  ASSERT_TRUE(l.read(string_view(t.root)));
  EXPECT_EQ(names(l), (std::vector<std::string>{"../", "sub/", "a.log", "b.txt"}));
  ASSERT_TRUE(l.read(string_view(t.root), ".txt"));
  EXPECT_EQ(names(l), (std::vector<std::string>{"../", "sub/", "b.txt"}));
  EXPECT_FALSE(l.read("/no/such/directory"));
  EXPECT_TRUE(l.entries().empty());
}

TEST(FileDialog, OpensDirectoriesAndPicksAFile) {
  temp_tree t;
  memory_backend screen({60, 22});
  application app(screen);
  file_dialog fd("Open");
  ASSERT_TRUE(fd.set_directory(string_view(t.root)));
  ASSERT_TRUE(app.start());
  // Into the list, down to "sub/", open it, then pick "inner.txt" by typing its name.
  ASSERT_TRUE(screen.push(event::key_press(key::tab)));
  ASSERT_TRUE(screen.push(event::key_press(key::down)));
  ASSERT_TRUE(screen.push(event::key_press(key::enter)));
  ASSERT_TRUE(screen.push(event::character(U'n', modifiers::alt)));
  for (const char ch : std::string("inner.txt")) {
    ASSERT_TRUE(screen.push(event::character(static_cast<char32_t>(ch))));
  }
  ASSERT_TRUE(screen.push(event::key_press(key::enter)));
  EXPECT_EQ(run_dialog(app, fd), commands::ok);
  EXPECT_EQ(str(fd.selected_path()), t.root + "/sub/inner.txt");
  EXPECT_EQ(str(fd.directory()), t.root + "/sub");
}

#endif

// ---- 13. shadows ----

TEST(Shadow, WindowsShadeWhatIsBelowAndRightOfThem) {
  memory_backend screen({40, 14});
  application app(screen);
  window w({2, 2, 10, 4}, "W");
  app.desktop().insert(w);
  ASSERT_TRUE(app.start());
  const style &shade = default_theme.shadow;
  EXPECT_EQ(screen.frame()->at({12, 3}).st, shade); // right, from the second row
  EXPECT_EQ(screen.frame()->at({13, 5}).st, shade);
  EXPECT_NE(screen.frame()->at({12, 2}).st, shade); // not beside the title row
  EXPECT_EQ(screen.frame()->at({4, 6}).st, shade);  // below, from the third column
  EXPECT_NE(screen.frame()->at({3, 6}).st, shade);
  EXPECT_EQ(screen.frame()->at({12, 3}).ch, U'░'); // the desktop still shows through
  // Moving the window redraws where the shadow was.
  w.set_bounds({20, 2, 10, 4});
  ASSERT_TRUE(app.render());
  EXPECT_NE(screen.frame()->at({13, 5}).st, shade);
  EXPECT_NE(screen.frame()->at({4, 6}).st, shade);
}
