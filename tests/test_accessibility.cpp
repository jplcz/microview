// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

// A tree of views as a screen reader reads it.

#include <gtest/gtest.h>

#include <microview/accessibility.hpp>
#include <microview/views/controls.hpp>
#include <microview/views/widgets.hpp>
#include <microview/views/window.hpp>

#include <memory>
#include <string>
#include <vector>

using namespace microview;

namespace {

std::string tree(const view &root, bool hidden_too = false) {
  std::string out;
  reloco::sink s;
  s.ctx = &out;
  s.write_fn = [](void *ctx, reloco::string_view sv) noexcept {
    static_cast<std::string *>(ctx)->append(sv.data(), sv.size());
  };
  write_accessible_tree(root, s, hidden_too);
  return out;
}

struct plain final : view {
  using view::view;
  void draw(canvas & /*c*/) const noexcept override {}
};

} // namespace

TEST(Accessibility, ReadsATreeWithRolesAndTheFocus) {
  window w{{0, 0, 30, 8}, "Find"};
  label l{{1, 1, 6, 1}, "~T~ext:"};
  reloco::array<char, 16> storage{};
  input_line in{{8, 1, 12, 1}, storage};
  group inner{{1, 3, 20, 2}};
  button ok{{0, 0, 8, 1}, "OK", commands::ok};
  plain p{{0, 1, 1, 1}};
  w.insert(l);
  w.insert(in);
  w.insert(inner);
  inner.insert(ok);
  inner.insert(p);
  ASSERT_TRUE(in.set_text("plum"));
  w.focus(in);
  EXPECT_EQ(tree(w), "window: window, Find\n"
                     "  label: Text:\n"
                     "  input_line: edit, plum, focused\n"
                     "  group\n"
                     "    button: button, OK\n"
                     "    view\n"); // a class with no name
}

TEST(Accessibility, LeavesHiddenViewsOutUnlessAsked) {
  window w{{0, 0, 30, 8}, "W"};
  group hidden{{1, 1, 10, 3}};
  button inside{{0, 0, 6, 1}, "In", commands::ok};
  button after{{1, 5, 6, 1}, "After", commands::cancel};
  w.insert(hidden);
  hidden.insert(inside);
  w.insert(after);
  hidden.set_visible(false);
  EXPECT_EQ(tree(w), "window: window, W\n"
                     "  button: button, After, focused\n"); // inserted last, it took the focus
  EXPECT_EQ(tree(w, true), "window: window, W\n"
                           "  group\n"
                           "    button: button, In\n"
                           "  button: button, After, focused\n"); // inserted last, it took the focus
}

TEST(Accessibility, WalksADeepTreeAndTellsRolesAndDepths) {
  // Deeper than any recursion would comfortably go: the walk keeps no stack of its own.
  std::vector<std::unique_ptr<group>> chain;
  for (std::size_t i = 0; i < 200; ++i) {
    chain.push_back(std::make_unique<group>(rect{0, 0, 10, 10}));
    if (i > 0) {
      chain[i - 1]->insert(*chain[i]);
    }
  }
  std::size_t visits = 0;
  std::size_t deepest = 0;
  walk_accessible(*chain[0], [&visits, &deepest](const accessible_node &n) noexcept {
    ++visits;
    deepest = n.depth > deepest ? n.depth : deepest;
    EXPECT_EQ(n.role, "group");
  });
  EXPECT_EQ(visits, chain.size());
  EXPECT_EQ(deepest, chain.size() - 1);
  EXPECT_EQ(role_of(*chain[0]), "group");
  while (!chain.empty()) {
    chain.pop_back(); // innermost first, as they were put in
  }
}
