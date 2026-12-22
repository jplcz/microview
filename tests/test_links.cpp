// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#include <gtest/gtest.h>

#include <microview/application.hpp>
#include <microview/backends/memory_backend.hpp>
#include <microview/canvas.hpp>
#include <microview/links.hpp>

#include <string>

using namespace microview;

TEST(LinkTable, NumbersEachAddressOnce) {
  link_table t;
  EXPECT_TRUE(t.empty());
  const std::uint16_t a = t.intern("https://a.example");
  const std::uint16_t b = t.intern("https://b.example");
  EXPECT_NE(a, 0);
  EXPECT_NE(b, 0);
  EXPECT_NE(a, b);
  const std::string again = "https://a.example"; // other storage, same address
  EXPECT_EQ(t.intern(again), a);
  EXPECT_EQ(t.at(a), "https://a.example");
  EXPECT_EQ(t.at(b), "https://b.example");
  EXPECT_EQ(t.at(0), "");
  EXPECT_EQ(t.intern(""), 0);
  const std::string too_long(link_table::max_length + 1, 'x');
  EXPECT_EQ(t.intern(too_long), 0);
}

TEST(LinkTable, FillsUpAndKeepsOnlyWhatIsShown) {
  link_table t;
  std::uint64_t odd = 0;
  for (std::size_t i = 0; i < link_table::capacity; ++i) {
    const std::string url = "https://example.org/" + std::to_string(i);
    const std::uint16_t id = t.intern(url);
    ASSERT_EQ(id, i + 1);
    odd |= (i % 2 == 1) ? std::uint64_t{1} << i : 0;
  }
  EXPECT_EQ(t.intern("https://one.more"), 0); // full: drawn without a link
  t.keep(odd);
  EXPECT_EQ(t.at(1), "");
  EXPECT_EQ(t.at(2), "https://example.org/1");
  EXPECT_EQ(t.at(64), "https://example.org/63"); // moved down, still whole
  EXPECT_EQ(t.intern("https://one.more"), 1);
  EXPECT_EQ(t.at(1), "https://one.more");
  t.keep(0);
  EXPECT_TRUE(t.empty());
}

TEST(LinkTable, CanvasDrawsLinkedCells) {
  link_table t;
  screen_buffer frame;
  ASSERT_TRUE(frame.resize({10, 1}));
  canvas plain(frame);
  (void)plain.linked("https://x.example").text({0, 0}, "ab", {}); // no table: no link
  EXPECT_EQ(frame.at({0, 0}).link, 0);
  canvas c = canvas(frame).with_links(t);
  (void)c.linked("https://x.example").text({0, 0}, "ab", {});
  (void)c.text({2, 0}, "c", {});
  (void)c.linked("https://x.example").put({3, 0}, U'中', {});
  const std::uint16_t id = frame.at({0, 0}).link;
  EXPECT_NE(id, 0);
  EXPECT_EQ(frame.at({1, 0}).link, id);
  EXPECT_EQ(frame.at({2, 0}).link, 0);
  EXPECT_EQ(frame.at({3, 0}).link, id);
  EXPECT_EQ(frame.at({4, 0}).link, id); // the wide character's other half
  EXPECT_EQ(t.at(id), "https://x.example");
  EXPECT_EQ(link_table::used_in(frame), std::uint64_t{1} << (id - 1U));
}

namespace {

class link_label final : public view {
public:
  using view::view;
  std::string url = "https://example.org";
  void draw(canvas &c) const noexcept override { (void)c.linked(url).text({0, 0}, "site", {}); }
};

} // namespace

TEST(LinkTable, TheApplicationForgetsLinksNoLongerShown) {
  memory_backend screen({20, 4});
  application app(screen);
  link_label label({0, 0, 4, 1});
  app.desktop().insert(label);
  ASSERT_TRUE(app.start());
  ASSERT_TRUE(app.pump());
  // The table is the application's, borrowed for each look (a pump draws into it).
  const auto link = [&app](std::uint16_t n) {
    const auto links = app.links();
    return std::string(links->at(n).data(), links->at(n).size());
  };
  const point at = app.desktop().bounds().origin(); // the label is at the desktop's corner
  const std::uint16_t first = screen.frame().at(at).link;
  ASSERT_NE(first, 0);
  EXPECT_EQ(link(first), "https://example.org");

  label.url = "https://example.com";
  label.invalidate();
  ASSERT_TRUE(app.pump());
  const std::uint16_t second = screen.frame().at(at).link;
  EXPECT_EQ(link(second), "https://example.com");
  EXPECT_EQ(link(first), ""); // no cell shows it now

  app.desktop().remove(label);
  ASSERT_TRUE(app.pump());
  const auto links = app.links();
  EXPECT_TRUE(links->empty());
  app.stop();
}
