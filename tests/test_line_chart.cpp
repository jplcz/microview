// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

// line_chart: samples, scales, zoom, scrolling and the marker.

#include <gtest/gtest.h>

#include <microview/application.hpp>
#include <microview/backends/memory_backend.hpp>
#include <microview/views/line_chart.hpp>
#include <microview/views/window.hpp>

#include <reloco/array.hpp>

#include <cstdint>
#include <string>

using namespace microview;

namespace {

struct fixture {
  memory_backend screen{{30, 12}};
  application app{screen};
  window w{{0, 0, 30, 12}, "Chart"};

  explicit fixture(const view &v) {
    w.insert(v);
    app.desktop().insert(w);
    EXPECT_TRUE(app.start());
  }
  // Row @p y of the chart, inside the frame, without the blanks at its end.
  std::string row(int y) {
    EXPECT_TRUE(app.pump());
    reloco::array<char, 512> buf{};
    const std::size_t n = screen.row_text(y + 1, buf.as_span());
    std::string s(string_view(reloco::span<const char>(buf).first(n)).to_std());
    const std::string frame = "║";
    const std::size_t from = s.find(frame);
    const std::size_t to = s.rfind(frame);
    if (from != std::string::npos && to > from) {
      s = s.substr(from + frame.size(), to - from - frame.size());
    }
    s.erase(s.find_last_not_of(' ') + 1);
    return s;
  }
  void key_press(key k, modifiers m = modifiers::none) {
    screen.push(event::key_press(k, m));
    EXPECT_TRUE(app.pump());
  }
  void type(char32_t c) {
    screen.push(event::character(c));
    EXPECT_TRUE(app.pump());
  }
};

bool app_focus(fixture &f, const view &v) {
  f.w.focus(v);
  return f.app.pump().has_value() && v.focused();
}

} // namespace

TEST(ChartSeries, KeepsTheNewestSamples) {
  reloco::array<std::int64_t, 3> store{};
  const chart_series s("a", store.as_span());
  EXPECT_FALSE(s.ago(0).has_value());
  for (std::int64_t v = 1; v <= 5; ++v) {
    s.push(v);
    EXPECT_EQ(s.ago(0).value(), v);
  }
  EXPECT_EQ(s.size(), 3U);
  EXPECT_EQ(s.ago(1).value(), 4);
  EXPECT_EQ(s.ago(2).value(), 3);
  EXPECT_FALSE(s.ago(3).has_value());
  EXPECT_FALSE(s.ago(SIZE_MAX).has_value());

  const chart_series none("b", {});
  none.push(1);
  EXPECT_EQ(none.size(), 0U);
}

TEST(ChartSeries, CountersShowHowMuchTheyGrew) {
  reloco::array<std::int64_t, 4> store{};
  const chart_series s("a", store.as_span());
  s.push_total(UINT64_MAX - 1);
  EXPECT_EQ(s.size(), 0U);
  s.push_total(UINT64_MAX);
  EXPECT_EQ(s.ago(0).value(), 1);
  s.push_total(4); // it wrapped around
  EXPECT_EQ(s.ago(0).value(), 5);
}

TEST(LineChart, DrawsLinesScalesAndNames) {
  reloco::array<std::int64_t, 100> store{};
  const reloco::array<chart_series, 1> lines{{{"cpu", store.as_span()}}};
  line_chart chart({1, 1, 14, 5}, lines);
  chart.set_unit("%");
  chart.set_interval(1000);
  fixture f(chart);
  for (int i = 0; i < 40; ++i) {
    chart.push(0, i < 30 ? 0 : 100);
  }
  EXPECT_EQ(f.row(0), "● cpu 100%");
  EXPECT_EQ(f.row(1), "100%     ⡏⠉⠉⠉⠉"); // the last ten seconds are high, and a cell has two samples
  EXPECT_EQ(f.row(2), "         ⡇");
  EXPECT_EQ(f.row(3), "  0% ⣀⣀⣀⣀⡇");
  EXPECT_EQ(f.row(4), "     -18s  now");
}

TEST(LineChart, ZoomsScrollsAndStandsStill) {
  reloco::array<std::int64_t, 1000> store{};
  const reloco::array<chart_series, 1> lines{{{"a", store.as_span()}}};
  line_chart chart({1, 1, 20, 6}, lines);
  chart.set_range(0, 9);
  fixture f(chart);
  for (int i = 0; i < 500; ++i) {
    chart.push(0, i % 10);
  }
  ASSERT_TRUE(app_focus(f, chart));
  EXPECT_EQ(chart.zoom(), 0);
  f.type(U'-');
  EXPECT_EQ(chart.zoom(), 1);
  f.type(U'+');
  f.type(U'+');
  EXPECT_EQ(chart.zoom(), -1);
  for (int i = 0; i < 9; ++i) {
    f.type(U'+');
  }
  EXPECT_EQ(chart.zoom(), line_chart::min_zoom);
  for (int i = 0; i < 60; ++i) {
    f.type(U'-');
  }
  EXPECT_EQ(chart.zoom(), 9); // 512 samples in each dot: all there are
  chart.set_zoom(0);

  f.key_press(key::left);
  EXPECT_EQ(chart.scrolled_back(), 2U); // a cell is two samples
  chart.push(0, 0);
  EXPECT_EQ(chart.scrolled_back(), 3U);
  f.key_press(key::right);
  f.key_press(key::right);
  EXPECT_EQ(chart.scrolled_back(), 0U);
  chart.push(0, 0);
  EXPECT_EQ(chart.scrolled_back(), 0U);
  f.key_press(key::home);
  EXPECT_GT(chart.scrolled_back(), 450U);
  f.key_press(key::left);
  chart.scroll_to(SIZE_MAX);
  EXPECT_EQ(chart.scrolled_back(), 501U);
  f.key_press(key::end);
  EXPECT_EQ(chart.scrolled_back(), 0U);
  chart.clear();
  EXPECT_EQ(chart.scrolled_back(), 0U);
  f.key_press(key::left);
  EXPECT_EQ(chart.scrolled_back(), 0U);
}

TEST(LineChart, TheWheelKeepsWhatIsUnderThePointer) {
  reloco::array<std::int64_t, 1000> store{};
  const reloco::array<chart_series, 1> lines{{{"a", store.as_span()}}};
  line_chart chart({1, 1, 20, 6}, lines);
  fixture f(chart);
  for (int i = 0; i < 1000; ++i) {
    chart.push(0, i);
  }
  ASSERT_TRUE(app_focus(f, chart));
  const point at{chart.screen_origin().x + 10, chart.screen_origin().y + 2}; // 9 cells from the right edge
  f.screen.push(event::mouse(mouse_action::press, mouse_button::wheel_down, at));
  ASSERT_TRUE(f.app.pump());
  EXPECT_EQ(chart.zoom(), 1);
  EXPECT_EQ(chart.scrolled_back(), 0U); // there is nothing newer to show
  f.screen.push(event::mouse(mouse_action::press, mouse_button::wheel_up, at));
  ASSERT_TRUE(f.app.pump());
  EXPECT_EQ(chart.zoom(), 0);
  EXPECT_EQ(chart.scrolled_back(), 18U); // sample 36 was there, and still is
}

TEST(LineChart, TheMarkerStaysOnItsSample) {
  reloco::array<std::int64_t, 8> a_store{};
  reloco::array<std::int64_t, 8> b_store{};
  const reloco::array<chart_series, 2> lines{{{"a", a_store.as_span()}, {"b", b_store.as_span()}}};
  line_chart chart({1, 1, 26, 6}, lines);
  fixture f(chart);
  for (int i = 0; i < 6; ++i) {
    chart.push(0, i);
    chart.push(1, 10 * i);
  }
  ASSERT_TRUE(app_focus(f, chart));
  EXPECT_EQ(f.row(0), "● a 5  ● b 50");
  f.key_press(key::left, modifiers::shift);
  f.key_press(key::left, modifiers::shift);
  EXPECT_EQ(chart.marker().value(), 2U);
  EXPECT_EQ(f.row(0), "● a 3  ● b 30           -2");
  chart.push(0, 6);
  chart.push(1, 60);
  EXPECT_EQ(chart.marker().value(), 3U);
  EXPECT_EQ(f.row(0), "● a 3  ● b 30           -3");
  f.key_press(key::right, modifiers::shift);
  EXPECT_EQ(chart.marker().value(), 2U);
  f.key_press(key::escape);
  EXPECT_FALSE(chart.marker().has_value());

  // It goes when its sample does.
  chart.set_marker(6U);
  chart.push(0, 7);
  EXPECT_EQ(chart.marker().value(), 7U);
  chart.push(0, 8);
  EXPECT_FALSE(chart.marker().has_value());
  chart.set_marker(SIZE_MAX);
  f.key_press(key::left, modifiers::shift);
  EXPECT_EQ(chart.marker().value(), 7U);
  chart.set_marker(SIZE_MAX);
  f.key_press(key::right, modifiers::shift);
  EXPECT_FALSE(chart.marker().value() < 7U);
  // A click where there is no sample removes it, too.
  chart.set_marker(1U);
  f.screen.push(event::mouse(mouse_action::press, mouse_button::left,
                             {chart.screen_origin().x + 4, chart.screen_origin().y + 2}));
  ASSERT_TRUE(f.app.pump());
  EXPECT_FALSE(chart.marker().has_value());
}

TEST(LineChart, OddSizesAndValues) {
  reloco::array<std::int64_t, 16> store{};
  const reloco::array<chart_series, 1> lines{{{"a", store.as_span()}}};
  for (int width = 0; width < 28; width += 3) {
    for (int height = 0; height < 10; ++height) {
      line_chart chart({1, 1, width, height}, lines);
      fixture f(chart);
      for (const std::int64_t v : {INT64_MIN, INT64_MAX, std::int64_t{0}, std::int64_t{-1}}) {
        chart.push(0, v);
        for (const int zoom : {line_chart::min_zoom, 0, line_chart::max_zoom}) {
          chart.set_zoom(zoom);
          ASSERT_TRUE(f.app.pump());
        }
      }
      chart.clear();
      ASSERT_TRUE(f.app.pump());
    }
  }
  const line_chart empty({1, 1, 10, 5}, {});
  empty.push(0, 1);
  fixture f(empty);
  EXPECT_EQ(f.row(0), "");
}
