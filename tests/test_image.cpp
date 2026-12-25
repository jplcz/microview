// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

// Pictures: half blocks, and the kitty and sixel protocols.

#include <gtest/gtest.h>

#include <microview/application.hpp>
#include <microview/backends/ansi_backend.hpp>
#include <microview/backends/memory_backend.hpp>
#include <microview/views/image.hpp>
#include <microview/views/widgets.hpp>
#include <microview/views/window.hpp>

#include <reloco/array.hpp>
#include <reloco/cell.hpp>
#include <reloco/unique_ptr.hpp>

#include <memory>
#include <string>

using namespace microview;

namespace {

// 4 x 2: red, green, blue, transparent over white, black, yellow, cyan.
constexpr reloco::array<std::uint32_t, 8> pixels{
    {0xFFFF0000U, 0xFF00FF00U, 0xFF0000FFU, 0x00000000U, 0xFFFFFFFFU, 0xFF000000U, 0xFFFFFF00U, 0xFF00FFFFU}};
constexpr pixmap picture{4, 2, pixels.as_span()};

// A terminal stand-in: collects output, and serves scripted input. Shared (`&self`): the backend writes and reads
// through it while the test feeds and inspects it, as a Rust test would through a `RefCell`.
struct fake_terminal {
  reloco::ref_cell<std::string> out_{};
  reloco::ref_cell<std::string> in_{};

  void write(reloco::string_view sv) const noexcept { out_.borrow_mut()->append(sv.to_std()); }
  reloco::sink sink() const RELOCO_LIFETIMEBOUND { return reloco::sink::to<&fake_terminal::write>(*this); }
  result<std::size_t> read(reloco::span<char> buf, int) const noexcept {
    const auto input = in_.borrow_mut();
    const std::size_t n = input->size() < buf.size() ? input->size() : buf.size();
    for (std::size_t i = 0; i < n; ++i) {
      buf[i] = input->at(i);
    }
    input->erase(0, n);
    return n;
  }
  byte_source source() const RELOCO_LIFETIMEBOUND { return byte_source::from<&fake_terminal::read>(*this); }
  // What was written so far, copied.
  [[nodiscard]] std::string output() const { return *out_.borrow(); }
  void clear_output() const { out_.borrow_mut()->clear(); }
  // What was written so far, which is cleared.
  std::string take() const {
    std::string out;
    out.swap(*out_.borrow_mut());
    return out;
  }
  // Input the backend reads next.
  void feed(std::string bytes) const { *in_.borrow_mut() = std::move(bytes); }
};

} // namespace

TEST(Pixmap, ImageCellsSayWhichCellOfWhichPicture) {
  const cell c = image_cell({0x123456, 17, 4000});
  image_spot s;
  ASSERT_TRUE(is_image_cell(c, s));
  EXPECT_EQ(s.id, 0x123456U);
  EXPECT_EQ(s.column, 17);
  EXPECT_EQ(s.row, 4000);
  EXPECT_FALSE(is_image_cell(cell{}, s));
  EXPECT_FALSE(picture.pixels.empty());
  EXPECT_TRUE(picture.valid());
  EXPECT_FALSE((pixmap{4, 3, pixels.as_span()}.valid())); // too few pixels
  EXPECT_EQ(picture.sample(3, 4, 1, 2), 0xFF00FFFFU);
}

TEST(ImageView, DrawsHalfBlocksWithoutGraphics) {
  memory_backend screen({10, 4});
  application app(screen);
  image_view v({1, 1, 4, 1}, picture);
  v.set_stretch(true);
  app.desktop().insert(v);
  ASSERT_TRUE(app.start());
  ASSERT_TRUE(app.pump());
  EXPECT_EQ(v.image_id(), 0U);
  const cell first = screen.frame()->at(v.screen_origin());
  EXPECT_EQ(first.ch, U'▀');
  EXPECT_EQ(first.st.fg, color::rgb(255, 0, 0));
  EXPECT_EQ(first.st.bg, color::rgb(255, 255, 255));
  const cell last = screen.frame()->at(v.screen_origin() + point{3, 0});
  EXPECT_EQ(last.st.fg, v.body_style(default_theme).bg); // transparent: the background
  EXPECT_EQ(last.st.bg, color::rgb(0, 255, 255));
  app.stop();
}

TEST(ImageView, KeepsProportionsUnlessStretched) {
  constexpr reloco::array<std::uint32_t, 1> one{{0xFF000000U}};
  image_view square({0, 0, 20, 20}, {1, 1, one.as_span()});
  EXPECT_EQ(square.picture_area(), (rect{0, 5, 20, 10})); // square pixels: a cell is two of them tall
  image_view v({0, 0, 20, 20}, picture);
  EXPECT_EQ(v.picture_area(), (rect{0, 7, 20, 5}));
  v.set_stretch(true);
  EXPECT_EQ(v.picture_area(), (rect{0, 0, 20, 20}));
}

TEST(ImageView, KittyPlacesWhatIsInSight) {
  fake_terminal t;
  ansi_options o;
  o.graphics = graphics_protocol::kitty;
  o.synchronized_output = false;
  ansi_backend b(t.sink(), t.source(), {20, 6}, o);
  application app(b);
  auto v = reloco::unique_ptr<image_view>::try_create(rect{2, 1, 2, 1}, picture).value();
  v->set_stretch(true);
  app.desktop().insert(*v);
  ASSERT_TRUE(app.start());
  ASSERT_TRUE(app.pump());
  ASSERT_NE(v->image_id(), 0U);
  std::string out = t.take();
  EXPECT_NE(out.find("\x1b_Ga=t,f=32,s=4,v=2,i=1,q=2,m=0;/wAA/wD/AP8AAP//AAAAAP////8AAAD///8A/wD///8=\x1b\\"),
            std::string::npos)
      << out;
  EXPECT_NE(out.find("\x1b[2;3H\x1b_Ga=p,i=1,p=1,x=0,y=0,w=4,h=2,c=2,r=1,C=1,q=2\x1b\\"), std::string::npos) << out;

  ASSERT_TRUE(app.pump()); // nothing changed: nothing placed again
  EXPECT_EQ(t.take().find("\x1b_G"), std::string::npos);

  static_text cover({3, 1, 1, 1}, "x"); // over its right half
  app.desktop().insert(cover);
  ASSERT_TRUE(app.pump());
  out = t.take();
  EXPECT_NE(out.find("\x1b_Ga=d,d=i,i=1,q=2\x1b\\\x1b[2;3H\x1b_Ga=p,i=1,p=1,x=0,y=0,w=2,h=2,c=1,r=1,C=1,q=2"),
            std::string::npos)
      << out;

  v.reset(); // forgets the picture
  ASSERT_TRUE(app.pump());
  EXPECT_NE(t.take().find("\x1b_Ga=d,d=I,i=1,q=2\x1b\\"), std::string::npos);
  app.stop();
}

TEST(ImageView, SixelsDrawScaledToTheCells) {
  fake_terminal t;
  ansi_options o;
  o.graphics = graphics_protocol::sixel;
  o.synchronized_output = false;
  o.cell_pixels = {4, 6};
  ansi_backend b(t.sink(), t.source(), {20, 6}, o);
  application app(b);
  image_view v({2, 1, 2, 1}, picture);
  v.set_stretch(true);
  app.desktop().insert(v);
  ASSERT_TRUE(app.start());
  ASSERT_TRUE(app.pump());
  const std::string out = t.take();
  // 8 x 6 pixels, one band: red over the first two columns' top half, white below, ...
  const std::size_t at = out.find("\x1b[2;3H\x1bP0;1;0q\"1;1;8;6");
  ASSERT_NE(at, std::string::npos) << out;
  EXPECT_NE(out.find("#180;2;100;0;0", at), std::string::npos); // red, in the cube
  EXPECT_NE(out.find("#180FF!6?$", at), std::string::npos);     // its top half (3 rows) of the first 2 columns
  EXPECT_NE(out.find("\x1b\\", at), std::string::npos);
  ASSERT_TRUE(app.pump());
  EXPECT_EQ(t.take().find("\x1bP"), std::string::npos); // drawn already
  app.stop();
}

namespace {

// What a terminal answering @p replies to probe_graphics's questions ends up with.
struct probed {
  graphics_protocol graphics;
  extent cell;
  std::uint32_t image_id;
  std::string asked;
};

probed probe(const std::string &replies, graphics_protocol configured = graphics_protocol::none) {
  fake_terminal t;
  ansi_options o;
  o.probe_graphics = true;
  o.graphics = configured;
  o.synchronized_output = false;
  ansi_backend b(t.sink(), t.source(), {20, 6}, o);
  application app(b);
  image_view v({2, 1, 2, 1}, picture);
  app.desktop().insert(v);
  EXPECT_TRUE(app.start());
  EXPECT_TRUE(app.pump());
  const std::uint32_t before = v.image_id();
  t.feed(replies);
  EXPECT_TRUE(app.pump()); // the answers, and the picture drawn again
  probed out{b.caps().graphics, b.cell_pixels(), v.image_id(), t.take()};
  EXPECT_TRUE(configured != graphics_protocol::none || before == 0);
  app.stop();
  return out;
}

} // namespace

TEST(GraphicsProbe, KittyAnswersAndTheCellSize) {
  const probed p = probe("\x1b_Gi=31;OK\x1b\\\x1b[6;18;9t\x1b[?62;4;22c");
  EXPECT_EQ(p.graphics, graphics_protocol::kitty); // before sixel
  EXPECT_EQ(p.cell, (extent{9, 18}));
  EXPECT_NE(p.image_id, 0U); // shown with graphics now
}

TEST(GraphicsProbe, AskedOnOpen) {
  fake_terminal t;
  ansi_options o;
  o.probe_graphics = true;
  ansi_backend b(t.sink(), t.source(), {20, 6}, o);
  ASSERT_TRUE(b.open());
  EXPECT_NE(t.output().find("\x1b_Gi=31,s=1,v=1,a=q,t=d,f=24;AAAA\x1b\\\x1b[16t\x1b[c"), std::string::npos);
  b.close();
}

TEST(GraphicsProbe, SixelFromTheDeviceAttributes) {
  EXPECT_EQ(probe("\x1b[?62;4;22c").graphics, graphics_protocol::sixel);
  EXPECT_EQ(probe("\x1b[?4;6c").graphics, graphics_protocol::none); // 4 first: a VT132, not sixels
  const probed none = probe("\x1b[?62;22c");
  EXPECT_EQ(none.graphics, graphics_protocol::none);
  EXPECT_EQ(none.image_id, 0U);
  EXPECT_EQ(none.cell, (extent{10, 20})); // the default kept
}

TEST(GraphicsProbe, TheProtocolSetStays) {
  EXPECT_EQ(probe("\x1b_Gi=31;OK\x1b\\\x1b[?62c", graphics_protocol::sixel).graphics, graphics_protocol::sixel);
}

TEST(GraphicsProbe, AltUnderscoreIsAKeyWhenNothingIsAsked) {
  ansi_input_decoder d;
  input_queue q;
  for (const char c : std::string("\x1b_x")) {
    d.feed(c, q);
  }
  event e;
  ASSERT_TRUE(q.pop(e));
  EXPECT_TRUE(e.is_char(U'_', modifiers::alt));
  ASSERT_TRUE(q.pop(e));
  EXPECT_TRUE(e.is_char(U'x'));
}

TEST(Image, MemoryBackendKeepsPicturesWhenItShowsThem) {
  memory_backend screen({20, 5});
  screen.set_caps({color_depth::true_color, true, true, graphics_protocol::pixels});
  application app(screen);
  auto v = reloco::unique_ptr<image_view>::try_create(rect{1, 1, 4, 2}, picture).value();
  app.desktop().insert(*v);
  ASSERT_TRUE(app.start());
  ASSERT_TRUE(app.pump());
  ASSERT_NE(v->image_id(), 0U);
  ASSERT_TRUE(screen.image(v->image_id())->has_value());
  EXPECT_EQ((*screen.image(v->image_id()))->width, picture.width);
  image_spot spot;
  ASSERT_TRUE(is_image_cell(screen.frame()->at({4, 1}), spot)); // 4 x 1 cells: cells are twice as tall as wide
  EXPECT_EQ(spot.id, v->image_id());
  EXPECT_EQ(spot.column, 3);
  EXPECT_EQ(spot.row, 0);
  const std::uint32_t id = v->image_id();
  v.reset(); // released as it goes
  EXPECT_FALSE(screen.image(id)->has_value());
  app.stop();
}

TEST(Image, ReleasesThePictureWhenTakenOutOfTheTree) {
  memory_backend screen({20, 8});
  screen.set_caps({color_depth::true_color, true, true, graphics_protocol::pixels});
  application app(screen);
  window w({0, 0, 12, 6}, "w");
  image_view v({1, 1, 4, 2}, picture);
  w.insert(v);
  app.desktop().insert(w);
  ASSERT_TRUE(app.start());
  ASSERT_TRUE(app.pump());
  const std::uint32_t first = v.image_id();
  ASSERT_NE(first, 0U);
  ASSERT_TRUE(screen.image(first)->has_value());

  app.desktop().remove(w); // the window goes, and the picture inside it
  EXPECT_EQ(v.image_id(), 0U);
  EXPECT_FALSE(screen.image(first)->has_value());

  app.desktop().insert(w); // back: sent again
  ASSERT_TRUE(app.pump());
  ASSERT_NE(v.image_id(), 0U);
  EXPECT_TRUE(screen.image(v.image_id())->has_value());

  const std::uint32_t second = v.image_id();
  w.remove(v); // on its own
  EXPECT_EQ(v.image_id(), 0U);
  EXPECT_FALSE(screen.image(second)->has_value());
  app.stop();
}
