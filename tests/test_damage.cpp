// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#include <gtest/gtest.h>

#include <microview/application.hpp>
#include <microview/backends/memory_backend.hpp>
#include <microview/damage.hpp>
#include <microview/views/window.hpp>

#include <reloco/cell.hpp>

#include <array>
#include <string>
#include <vector>

using namespace microview;

namespace {

std::vector<std::string> rows(const memory_backend &m) {
  std::vector<std::string> out;
  for (int y = 0; y < m.frame()->size().height; ++y) {
    std::array<char, 512> buf{};
    const std::size_t n = m.row_text(y, buf);
    out.emplace_back(reloco::string_view(reloco::span<const char>(buf).subspan(0, n)).to_std());
  }
  return out;
}

bool starts_with(const std::string &s, const std::string &prefix) { return s.compare(0, prefix.size(), prefix) == 0; }

// The screen after drawing only what was invalidated must match drawing everything.
void expect_same_as_full_redraw(const application &app, const memory_backend &screen) {
  ASSERT_TRUE(app.render());
  const std::vector<std::string> partial = rows(screen);
  app.invalidate();
  ASSERT_TRUE(app.render());
  EXPECT_EQ(partial, rows(screen));
}

template <std::size_t N> rect nth(const damage_region<N> &d, std::size_t i) {
  const reloco::span<const rect> r = d.rects();
  return r[i];
}

class counter : public view {
public:
  counter(rect r, char32_t ch) noexcept : view(r), ch_(ch) {}
  void draw(canvas &c) const noexcept override {
    draws.set(draws.get() + 1);
    c.fill(c.bounds(), ch_, c.colors().window_body);
  }
  void set_char(char32_t ch) noexcept {
    ch_ = ch;
    invalidate();
  }
  reloco::cell<int> draws{0};

private:
  char32_t ch_;
};

} // namespace

TEST(DamageRegion, MergesWithoutWasteAndKeepsDistantAreasApart) {
  damage_region<4> d;
  EXPECT_TRUE(d.empty());
  d.add({0, 0, 2, 1});
  d.add({2, 0, 3, 1}); // touching on the same row: one rectangle
  ASSERT_EQ(d.rects().size(), 1U);
  EXPECT_EQ(nth(d, 0), (rect{0, 0, 5, 1}));
  d.add({1, 0, 2, 1}); // already covered
  EXPECT_EQ(d.rects().size(), 1U);
  d.add({20, 10, 1, 1});
  EXPECT_EQ(d.rects().size(), 2U);
  d.add({});
  EXPECT_EQ(d.rects().size(), 2U);
  EXPECT_EQ(d.bounds(), (rect{0, 0, 21, 11}));
  d.clear();
  EXPECT_TRUE(d.empty());
}

TEST(DamageRegion, MergesTheCheapestPairWhenFull) {
  damage_region<2> d;
  d.add({0, 0, 1, 1});
  d.add({10, 10, 1, 1});
  d.add({0, 2, 1, 1}); // closest to the first
  ASSERT_EQ(d.rects().size(), 2U);
  EXPECT_EQ(nth(d, 0), (rect{10, 10, 1, 1}));
  EXPECT_EQ(nth(d, 1), (rect{0, 0, 1, 3}));
}

TEST(DamageRegion, AMergeThatSwallowsAnotherTakesItIn) {
  damage_region<4> d;
  d.add({0, 0, 1, 1});
  d.add({4, 0, 1, 1});
  d.add({1, 0, 3, 1}); // bridges both: one row of five
  ASSERT_EQ(d.rects().size(), 1U);
  EXPECT_EQ(nth(d, 0), (rect{0, 0, 5, 1}));
}

TEST(Invalidation, DrawsOnlyWhatChanged) {
  memory_backend screen({40, 12});
  application app(screen);
  window left({0, 0, 15, 6}, "L");
  window right({20, 0, 15, 6}, "R");
  counter a({1, 1, 5, 2}, U'a');
  counter b({1, 1, 5, 2}, U'b');
  left.insert(a);
  right.insert(b);
  app.desktop().insert(left);
  app.desktop().insert(right);
  ASSERT_TRUE(app.start());
  EXPECT_EQ(a.draws.get(), 1);
  EXPECT_EQ(b.draws.get(), 1);

  ASSERT_TRUE(app.render()); // nothing changed
  EXPECT_EQ(a.draws.get(), 1);
  EXPECT_EQ(b.draws.get(), 1);

  a.set_char(U'x');
  ASSERT_TRUE(app.render());
  EXPECT_EQ(a.draws.get(), 2);
  EXPECT_EQ(b.draws.get(), 1);
  EXPECT_PRED2(starts_with, rows(screen).at(1), "│xxxxx ");

  app.desktop().focus(left); // both windows change their frames
  ASSERT_TRUE(app.render());
  EXPECT_EQ(a.draws.get(), 3);
  EXPECT_EQ(b.draws.get(), 2);
}

TEST(Invalidation, OverlappingViewsStayInOrder) {
  memory_backend screen({40, 12});
  application app(screen);
  window lower({0, 0, 20, 8}, "Lower");
  window upper({6, 3, 20, 8}, "Upper");
  counter under({1, 1, 18, 6}, U'u');
  counter over({1, 1, 18, 6}, U'o');
  lower.insert(under);
  upper.insert(over);
  app.desktop().insert(lower);
  app.desktop().insert(upper);
  ASSERT_TRUE(app.start());
  under.set_char(U'v'); // partly hidden by the upper window
  expect_same_as_full_redraw(app, screen);
  EXPECT_PRED2(starts_with, rows(screen).at(5), "│vvvvv║o");
}

TEST(Invalidation, MovingAndClosingUncoverWhatWasBehind) {
  memory_backend screen({40, 12});
  application app(screen);
  window w({2, 2, 12, 5}, "W");
  app.desktop().insert(w);
  ASSERT_TRUE(app.start());
  w.set_bounds({10, 4, 12, 5});
  expect_same_as_full_redraw(app, screen);
  std::string desktop_row;
  for (int i = 0; i < 40; ++i) {
    desktop_row += "░";
  }
  EXPECT_EQ(rows(screen).at(2), desktop_row);
  app.desktop().remove(w);
  expect_same_as_full_redraw(app, screen);
  w.set_visible(false);
  app.desktop().insert(w);
  expect_same_as_full_redraw(app, screen);
  w.set_visible(true);
  expect_same_as_full_redraw(app, screen);
}

TEST(Invalidation, WideCharactersAtTheEdgeAreNotCutInHalf) {
  memory_backend screen({30, 8});
  application app(screen);
  window w({0, 0, 30, 6}, "W");
  label wide({1, 1, 20, 1}, "中文中文中文");
  counter narrow({4, 2, 1, 1}, U'n'); // under the third column of the label, one row down
  w.insert(wide);
  w.insert(narrow);
  app.desktop().insert(w);
  ASSERT_TRUE(app.start());
  narrow.set_char(U'm');
  expect_same_as_full_redraw(app, screen);
  EXPECT_PRED2(starts_with, rows(screen).at(1), "║中文中文中文");
  // Damage that starts in the middle of a wide character.
  w.invalidate({4, 1, 1, 1});
  expect_same_as_full_redraw(app, screen);
  EXPECT_PRED2(starts_with, rows(screen).at(1), "║中文中文中文");
}
