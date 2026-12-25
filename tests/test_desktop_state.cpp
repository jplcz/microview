// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

// desktop_state.hpp: saving and restoring the desktop's layout as JSON.

#include <gtest/gtest.h>

#include <microview/application.hpp>
#include <microview/backends/memory_backend.hpp>
#include <microview/desktop_state.hpp>
#include <microview/views/window.hpp>

#include <reloco/unique_ptr.hpp>

#include <array>
#include <memory>
#include <string>

using namespace microview;

namespace {

struct fixture {
  memory_backend screen{{80, 25}};
  application app{screen};
  window a{{1, 1, 30, 10}, "A"};
  window b{{10, 5, 30, 10}, "B"};
  window c{{20, 8, 20, 6}, "C"};
  std::array<tracked_window, 3> tracked{{{"a", a}, {"b", b}, {"c", c}}};
  fixture() {
    app.desktop().insert(a);
    app.desktop().insert(b);
    app.desktop().insert(c);
    EXPECT_TRUE(app.start());
  }
};

} // namespace

TEST(DesktopState, SavesAndRestoresBoundsOrderZoomAndFocus) {
  auto state = reloco::unique_ptr<desktop_state>::try_create().value(); // off the stack
  std::array<char, 2048> text{};
  std::size_t length = 0;
  {
    fixture f;
    f.app.desktop().remove(f.c);
    f.b.set_bounds({40, 2, 25, 12});
    f.a.zoom();
    f.app.desktop().bring_to_front(f.b);
    f.app.desktop().focus(f.b);
    const reloco::result<std::size_t> n = save_desktop(f.app, f.tracked, *state, reloco::span<char>(text));
    ASSERT_TRUE(n);
    length = *n;
  }
  const std::string json(reloco::string_view(reloco::span<const char>(text).subspan(0, length)).to_std());
  EXPECT_NE(json.find(R"("id":"a","x":1,"y":1,"width":30,"height":10,"open":true,"zoomed":true,"z":0)"),
            std::string::npos)
      << json;
  EXPECT_NE(json.find(R"("id":"c")"), std::string::npos);
  EXPECT_NE(json.find(R"("focused":"b")"), std::string::npos);

  fixture f; // a fresh run: everything at its default place
  ASSERT_TRUE(load_desktop(f.app, f.tracked, string_view(json.data(), json.size()), *state));
  EXPECT_TRUE(f.a.zoomed());
  EXPECT_EQ(f.a.normal_bounds(), (rect{1, 1, 30, 10}));
  EXPECT_EQ(f.b.bounds(), (rect{40, 2, 25, 12}));
  EXPECT_FALSE(f.c.owner()); // closed
  EXPECT_EQ(f.app.desktop().current().as_ptr(), &f.b);
  // b is above a: the desktop's top child is b.
  const view *top = nullptr;
  f.app.desktop().for_each([&top](const view &v) noexcept { top = &v; });
  EXPECT_EQ(top, &f.b);
}

TEST(DesktopState, FitsWindowsToASmallerDesktopAndRejectsOtherVersions) {
  auto state = reloco::unique_ptr<desktop_state>::try_create().value();
  fixture f;
  const std::string json = R"({"version":1,"windows":[{"id":"a","x":70,"y":20,"width":100,"height":10,"open":true},)"
                           R"({"id":"unknown","x":0,"y":0,"width":5,"height":5,"open":true}],"focused":"a"})";
  ASSERT_TRUE(load_desktop(f.app, f.tracked, string_view(json.data(), json.size()), *state));
  const extent area = f.app.desktop().size();
  EXPECT_EQ(f.a.bounds(), (rect{0, area.height - 10, area.width, 10}));
  EXPECT_EQ(f.b.bounds(), (rect{10, 5, 30, 10})); // not named: left alone

  const std::string v2 = R"({"version":2,"windows":[{"id":"b","x":0,"y":0,"width":5,"height":5,"open":false}]})";
  EXPECT_FALSE(load_desktop(f.app, f.tracked, string_view(v2.data(), v2.size()), *state));
  EXPECT_TRUE(f.b.owner()); // nothing changed
  EXPECT_FALSE(load_desktop(f.app, f.tracked, "{not json", *state));
}
