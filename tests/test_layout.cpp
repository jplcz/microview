// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

// Anchors (view.hpp) and box layouts (layout.hpp).

#include <gtest/gtest.h>

#include <microview/application.hpp>
#include <microview/backends/memory_backend.hpp>
#include <microview/layout.hpp>
#include <microview/testing.hpp>
#include <microview/views/controls.hpp>
#include <microview/views/tabs.hpp>
#include <microview/views/window.hpp>

#include <array>

using namespace microview;

TEST(Layout, AnchorsFollowTheOwnersEdges) {
  window w({0, 0, 40, 12}, "Anchors");
  button stays({2, 2, 10, 2}, "Stays", commands::ok);
  button right({28, 2, 10, 2}, "Right", commands::ok);
  button stretch({2, 5, 36, 2}, "Stretch", commands::ok);
  button corner({28, 8, 10, 2}, "Corner", commands::ok);
  button centre({15, 8, 10, 2}, "Centre", commands::ok);
  right.set_anchors(anchor::top | anchor::right);
  stretch.set_anchors(anchor::left | anchor::right | anchor::top);
  corner.set_anchors(anchor::right | anchor::bottom);
  centre.set_anchors(anchor::none);
  for (view *v : {static_cast<view *>(&stays), static_cast<view *>(&right), static_cast<view *>(&stretch),
                  static_cast<view *>(&corner), static_cast<view *>(&centre)}) {
    w.insert(*v);
  }
  w.set_bounds({0, 0, 50, 16}); // 10 wider, 4 taller
  EXPECT_EQ(stays.bounds(), (rect{2, 2, 10, 2}));
  EXPECT_EQ(right.bounds(), (rect{38, 2, 10, 2}));
  EXPECT_EQ(stretch.bounds(), (rect{2, 5, 46, 2}));
  EXPECT_EQ(corner.bounds(), (rect{38, 12, 10, 2}));
  EXPECT_EQ(centre.bounds(), (rect{20, 10, 10, 2}));
  w.set_bounds({0, 0, 40, 12}); // and back
  EXPECT_EQ(right.bounds(), (rect{28, 2, 10, 2}));
  EXPECT_EQ(stretch.bounds(), (rect{2, 5, 36, 2}));
  EXPECT_EQ(centre.bounds(), (rect{15, 8, 10, 2}));
  w.set_bounds({0, 0, 4, 12}); // narrower than the stretched view: it shrinks to nothing, not below
  EXPECT_EQ(stretch.bounds().width, 0);
}

TEST(Layout, ABoxSharesItsLengthBySizeAndWeight) {
  box row({0, 0, 40, 2}, box_direction::row, 2);
  button a({}, "A", commands::ok);
  button b({}, "B", commands::ok);
  button c({}, "C", commands::ok);
  a.set_layout_hint(10);
  b.set_layout_hint(0, 1);
  c.set_layout_hint(4, 2);
  row.add(a);
  row.add(b);
  row.add(c);
  // 40 - (10 + 4 + 2 gaps of 2) = 22 spare: b gets a third, c two thirds.
  EXPECT_EQ(a.bounds(), (rect{0, 0, 10, 2}));
  EXPECT_EQ(b.bounds(), (rect{12, 0, 7, 2}));
  EXPECT_EQ(c.bounds(), (rect{21, 0, 19, 2}));
  row.set_bounds({0, 0, 20, 2}); // 2 spare cells: b's third rounds to 0, c takes both
  EXPECT_EQ(b.bounds().width, 0);
  EXPECT_EQ(c.bounds(), (rect{14, 0, 6, 2}));
  row.set_bounds({0, 0, 15, 2}); // too narrow: the last ones get less, down to nothing
  EXPECT_EQ(a.bounds().width, 10);
  EXPECT_EQ(c.bounds(), (rect{14, 0, 1, 2}));
  b.set_visible(false);
  row.set_bounds({0, 0, 30, 2});
  EXPECT_EQ(c.bounds(), (rect{12, 0, 18, 2})); // hidden b takes no room
}

TEST(Layout, LayOutPlacesViewsInAColumn) {
  button a({}, "A", commands::ok);
  button b({}, "B", commands::ok);
  const std::array<layout_item, 3> items{{{a, 2, 0}, {reloco::nullopt, 1, 0}, {b, 0, 1}}};
  lay_out({5, 3, 20, 10}, box_direction::column, items);
  EXPECT_EQ(a.bounds(), (rect{5, 3, 20, 2}));
  EXPECT_EQ(b.bounds(), (rect{5, 6, 20, 7})); // after a gap of one empty item
}

TEST(Layout, TabPagesAndBoxesFollowAZoomedWindow) {
  memory_backend screen({60, 20});
  application app(screen);
  window w({0, 0, 30, 10}, "Zoom");
  tab_view tabs({1, 1, 28, 8});
  tabs.set_anchors(anchor::all);
  tab_page page("Page");
  tabs.add_page(page);
  box buttons({0, 5, 28, 2}, box_direction::row, 1);
  buttons.set_anchors(anchor::left | anchor::right | anchor::bottom);
  button ok({}, "OK", commands::ok);
  ok.set_layout_hint(0, 1);
  buttons.add(ok);
  page.insert(buttons);
  w.insert(tabs);
  app.desktop().insert(w);
  ASSERT_TRUE(app.start());
  ASSERT_TRUE(run_input_script(app, screen, "command 12")); // zoom
  EXPECT_EQ(w.size(), app.desktop().size());
  EXPECT_EQ(tabs.size().width, app.desktop().size().width - 2);
  EXPECT_EQ(page.size().width, tabs.size().width);
  EXPECT_EQ(ok.size().width, page.size().width);
  EXPECT_EQ(buttons.bounds().bottom(), page.size().height); // still on the page's bottom edge
}
