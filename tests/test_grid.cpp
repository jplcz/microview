// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

// The grid layout, in code and in documents.

#include <gtest/gtest.h>

#include <microview/layout.hpp>
#include <microview/view_json.hpp>
#include <microview/views/widgets.hpp>

#include <reloco/array.hpp>

#include <string>

using namespace microview;

namespace {

constexpr reloco::array<grid_track, 2> two_columns{{{10, 0}, {0, 1}}};
constexpr reloco::array<grid_track, 3> three_rows{{{1, 0}, {1, 0}, {0, 1}}};

} // namespace

TEST(Grid, PlacesChildrenInTheirCellsAndFlowsTheRest) {
  grid g({0, 0, 41, 10}, two_columns, three_rows, 1);
  constexpr reloco::array<grid_cell, 1> first{{{0, 0}}};
  g.set_cells(first);
  static_text a({}, "a"), b({}, "b"), c({}, "c"), d({}, "d");
  g.add(a);
  g.add(b);
  g.add(c);
  g.add(d);
  EXPECT_EQ(a.bounds(), (rect{0, 0, 10, 1}));
  EXPECT_EQ(b.bounds(), (rect{11, 0, 30, 1})); // after the gap, the rest of the width
  EXPECT_EQ(c.bounds(), (rect{0, 1, 10, 1}));  // wrapped to the next row
  EXPECT_EQ(d.bounds(), (rect{11, 1, 30, 1}));

  g.set_bounds({0, 0, 51, 12});
  EXPECT_EQ(b.bounds(), (rect{11, 0, 40, 1}));
  g.set_gap(0, 1);
  EXPECT_EQ(c.bounds(), (rect{0, 2, 10, 1})); // a row between rows
}

TEST(Grid, SpansCoverTheGapsAndCellsOutsideGetNothing) {
  grid g({0, 0, 41, 10}, two_columns, three_rows, 1);
  EXPECT_EQ(g.area_of({0, 2, 2, 1}), (rect{0, 2, 41, 8})); // both columns, the last row
  EXPECT_EQ(g.area_of({1, 0, 1, 3}), (rect{11, 0, 30, 10}));
  EXPECT_EQ(g.area_of({1, 1, 5, 9}), (rect{11, 1, 30, 9})); // spans clipped to the tracks there are
  EXPECT_EQ(g.area_of({2, 0}).width, 0);
  EXPECT_EQ(g.area_of({0, 3}).height, 0);
  grid whole({0, 0, 20, 5}, {}, {}); // no tracks: one cell, all of it
  EXPECT_EQ(whole.area_of({}), (rect{0, 0, 20, 5}));
  EXPECT_EQ(whole.cell_of(1).row, 1); // flowing down the one column
}

TEST(Grid, LoadsAndSavesFromDocuments) {
  view_set views;
  view_load_error error;
  const result<std::reference_wrapper<view>> root = views.load(string_view(R"({
    "type": "grid", "bounds": [0, 0, 30, 6], "gap": 2, "row_gap": 1,
    "columns": [{"size": 8}, {"weight": 1}],
    "rows": [{"size": 1}, {"weight": 1}],
    "cells": [{"column": 1}, {"row": 1, "columns": 2}],
    "children": [
      {"type": "text", "id": "top", "text": "top"},
      {"type": "text", "id": "wide", "text": "wide"},
      {"type": "text", "id": "flowed", "text": "flowed"}
    ]})"),
                                                               error);
  ASSERT_TRUE(root);
  EXPECT_EQ(views.find<view>("top")->bounds(), (rect{10, 0, 20, 1}));
  EXPECT_EQ(views.find<view>("wide")->bounds(), (rect{0, 2, 30, 4}));
  EXPECT_EQ(views.find<view>("flowed")->bounds(), (rect{0, 0, 8, 0})); // flowed past the rows: no room

  const result<reloco::json> doc = views.save(root->get(), error);
  ASSERT_TRUE(doc);
  view_set again;
  ASSERT_TRUE(again.load(*doc, error));
  for (const string_view id : {string_view("top"), string_view("wide"), string_view("flowed")}) {
    EXPECT_EQ(again.find<view>(id)->bounds(), views.find<view>(id)->bounds());
  }
  const result<reloco::string> text = doc->dump();
  ASSERT_TRUE(text);
  const std::string out(text->data(), text->size());
  EXPECT_NE(out.find(R"("cells":[{"column":1},{"row":1,"columns":2}])"), std::string::npos) << out;
}

TEST(Grid, RejectsBadCells) {
  view_set views;
  view_load_error error;
  EXPECT_FALSE(views.load(string_view(R"({"type": "grid", "cells": [{"columns": 0}]})"), error));
  EXPECT_FALSE(views.load(string_view(R"({"type": "grid", "columns": [{"size": 1, "width": 2}]})"), error));
}
