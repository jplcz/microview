// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

// dashboard.hpp: sparkline, gauge, bar_chart and log_view.

#include <gtest/gtest.h>

#include <microview/application.hpp>
#include <microview/backends/memory_backend.hpp>
#include <microview/testing.hpp>
#include <microview/views/dashboard.hpp>
#include <microview/views/window.hpp>

#include <reloco/optional.hpp>

#include <array>
#include <cstdint>
#include <string>

using namespace microview;

namespace {

// Appends what a sink writes to @p out (the sink borrows it).
void append_std(std::string &out, reloco::string_view sv) noexcept { out.append(sv.to_std()); }

std::string row(const memory_backend &m, int y) {
  std::array<char, 512> buf{};
  const std::size_t n = m.row_text(y, buf);
  return std::string(reloco::string_view(reloco::span<const char>(buf).subspan(0, n)).to_std());
}

struct fixture {
  memory_backend screen{{50, 20}};
  application app{screen};
  window w{{0, 0, 50, 19}, "Dash"};
  fixture() { app.desktop().insert(w); }
};

std::string log_line(const log_view &log, std::size_t i, reloco::optional<log_level &> level = reloco::nullopt) {
  std::string out;
  reloco::sink s = reloco::sink::to<&append_std>(out);
  const log_level l = log.write_line(i, s);
  if (level) {
    *level = l;
  }
  return out;
}

} // namespace

TEST(Dashboard, ScaleNeverOverflows) {
  EXPECT_EQ(detail::dashboard::scale(50, 0, 100, 8), 4U);
  EXPECT_EQ(detail::dashboard::scale(-5, 0, 100, 8), 0U);
  EXPECT_EQ(detail::dashboard::scale(500, 0, 100, 8), 8U);
  EXPECT_EQ(detail::dashboard::scale(0, INT64_MIN, INT64_MAX, 16), 8U);
  EXPECT_EQ(detail::dashboard::scale(INT64_MAX, INT64_MIN, INT64_MAX, 16), 16U);
}

TEST(Dashboard, SparklineDrawsTheNewestSamplesAtTheRight) {
  fixture f;
  std::array<std::int64_t, 8> samples{};
  sparkline spark{{1, 1, 6, 1}, samples};
  f.w.insert(spark);
  ASSERT_TRUE(f.app.start());
  for (const std::int64_t v : {0, 0, 0, 1, 2, 3, 4, 5, 6, 7}) { // more than the storage: the first two go
    spark.push(v);
  }
  EXPECT_EQ(spark.size_used(), 8U);
  EXPECT_EQ(spark.sample(0), 0);
  ASSERT_TRUE(f.app.pump());
  EXPECT_EQ(row(f.screen, 1).substr(3, 18), "▁▂▃▅▆█"); // 6 columns: samples 2..7, scaled 1 to 8 eighths
  spark.set_range(0, 14);
  ASSERT_TRUE(f.app.pump());
  EXPECT_EQ(row(f.screen, 1).substr(3, 18), "▂▂▃▃▄▄");
}

TEST(Dashboard, TallSparklineStacksEighths) {
  fixture f;
  std::array<std::int64_t, 4> samples{};
  sparkline spark{{1, 1, 2, 2}, samples};
  f.w.insert(spark);
  ASSERT_TRUE(f.app.start());
  spark.push(0);
  spark.push(15);
  ASSERT_TRUE(f.app.pump());
  EXPECT_EQ(row(f.screen, 1).substr(3, 4), " █");
  EXPECT_EQ(row(f.screen, 2).substr(3, 6), "▁█");
}

TEST(Dashboard, GaugeShowsLabelBarAndValueColouredByThreshold) {
  fixture f;
  gauge disk{{1, 1, 20, 1}, "Disk"};
  disk.set_unit("%");
  disk.set_thresholds(80, 95);
  f.w.insert(disk);
  ASSERT_TRUE(f.app.start());
  disk.set_value(50);
  ASSERT_TRUE(f.app.pump());
  // "Disk " then 11 bar cells, a gap, "50%": half of 88 eighths is 44, five full cells and a half.
  EXPECT_EQ(row(f.screen, 1).substr(3, 5), "Disk ");
  EXPECT_NE(row(f.screen, 1).find("█████▌"), std::string::npos);
  EXPECT_NE(row(f.screen, 1).find("50%"), std::string::npos);
  EXPECT_EQ(disk.level(), 0);
  disk.set_value(97);
  ASSERT_TRUE(f.app.pump());
  EXPECT_EQ(disk.level(), 2);
  const point o = disk.screen_origin();
  EXPECT_EQ(f.screen.frame()->at({o.x + 5, o.y}).st.fg, default_theme.error.fg); // the theme's error colour
}

TEST(Dashboard, BarChartScalesToTheLargestValue) {
  fixture f;
  std::array<bar, 3> bars{{{"rx", 100}, {"tx", 50}, {"drop", 0, color::light_red()}}};
  bar_chart chart{{1, 1, 20, 3}, bars};
  f.w.insert(chart);
  ASSERT_TRUE(f.app.start());
  // Labels 4 wide, values 3 wide: 20 - 5 - 4 = 11 cells of bar.
  EXPECT_EQ(row(f.screen, 1).substr(3, 42), "rx   ███████████ 100");
  EXPECT_EQ(row(f.screen, 2).substr(3, 23), "tx   █████▌");
  EXPECT_EQ(row(f.screen, 3).substr(3, 20), "drop               0");
}

TEST(Dashboard, LogViewKeepsTheNewestLinesAndScrolls) {
  fixture f;
  std::array<char, 64> storage{};
  log_view log{{1, 1, 20, 3}, storage};
  f.w.insert(log);
  ASSERT_TRUE(f.app.start());
  for (int i = 0; i < 10; ++i) {
    log.appendf(i == 9 ? log_level::error : log_level::info, "line {}", i);
  }
  // 11 bytes a line: 5 fit in 64.
  EXPECT_EQ(log.line_count(), 5U);
  log_level level{};
  EXPECT_EQ(log_line(log, 0), "line 5");
  EXPECT_EQ(log_line(log, 4, level), "line 9");
  EXPECT_EQ(level, log_level::error);
  ASSERT_TRUE(f.app.pump());
  EXPECT_EQ(row(f.screen, 1).substr(3, 6), "line 7");
  EXPECT_EQ(row(f.screen, 3).substr(3, 6), "line 9");
  EXPECT_EQ(f.screen.frame()->at({log.screen_origin().x, log.screen_origin().y + 2}).st.fg, default_theme.error.fg);
  f.w.focus(log);
  ASSERT_TRUE(run_input_script(f.app, f.screen, "key home"));
  EXPECT_EQ(log.scrolled_back(), 2U);
  EXPECT_EQ(row(f.screen, 1).substr(3, 6), "line 5");
  log.append("line 10"); // the view stays on its lines while it can
  EXPECT_FALSE(log.following());
  ASSERT_TRUE(run_input_script(f.app, f.screen, "key end"));
  EXPECT_TRUE(log.following());
  EXPECT_EQ(row(f.screen, 3).substr(3, 7), "line 10");
  // A line wrapping round the end of the storage reads back whole.
  for (int i = 0; i < 7; ++i) {
    log.append("abcdefghij");
  }
  EXPECT_EQ(log_line(log, log.line_count() - 1), "abcdefghij");
}
