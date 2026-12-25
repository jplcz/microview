// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

// What class an object is, without RTTI.

#include <gtest/gtest.h>

#include <microview/model/string_list_model.hpp>
#include <microview/object.hpp>
#include <microview/views/cell_painter.hpp>
#include <microview/views/controls.hpp>
#include <microview/views/dialog.hpp>
#include <microview/views/validator.hpp>
#include <microview/views/widgets.hpp>

#include <string>

using namespace microview;

namespace {

// A view that declares no type of its own.
struct plain final : view {
  using view::view;
  void draw(canvas & /*c*/) const noexcept override {}
};

// One that does, and a class derived from it that does not.
class meter : public view {
public:
  MICROVIEW_OBJECT(meter, view);
  using view::view;
  void draw(canvas & /*c*/) const noexcept override {}
};

MICROVIEW_IMPL(meter)

struct quiet_meter final : meter {
  using meter::meter;
};

std::string name_of(reloco::type_id t) {
  const char *RELOCO_STATIC_STR n = t.name();
  if (n == nullptr) {
    return "(none)";
  }
  RELOCO_UNSAFE("type names are NUL-terminated string literals or typeid names, which live for the whole program") {
    return std::string(n);
  }
}

} // namespace

TEST(Object, EveryConcreteClassTellsItsOwn) {
  button ok{{0, 0, 10, 2}, "OK", commands::ok};
  dialog d{{0, 0, 20, 10}, "D"};
  string_list_model list;
  range_validator range{0, 9};
  check_painter checks;
  EXPECT_EQ(ok.type(), reloco::type_id::of<button>());
  EXPECT_EQ(name_of(ok.type()), "microview::button");
  EXPECT_EQ(name_of(d.type()), "microview::dialog"); // not its base, window
  EXPECT_EQ(name_of(list.type()), "microview::string_list_model");
  EXPECT_EQ(name_of(range.type()), "microview::range_validator");
  EXPECT_EQ(name_of(checks.type()), "microview::check_painter");
}

TEST(Object, CastsToItsClassAndTheClassesItDerivesFrom) {
  button ok{{0, 0, 10, 2}, "OK", commands::ok};
  dialog d{{0, 0, 20, 10}, "D"};
  object &o = ok;
  EXPECT_TRUE(object_cast<button>(o));
  EXPECT_EQ(object_cast<button>(o)->command(), commands::ok);
  EXPECT_FALSE(object_cast<label>(o));
  EXPECT_EQ(object_cast<window>(d).as_ptr(), &d); // a dialog is a window
  EXPECT_TRUE(object_cast<group>(d));
  EXPECT_TRUE(object_cast<view>(d)); // abstract, and reached all the same
  EXPECT_TRUE(object_cast<object>(d));
  EXPECT_FALSE(object_cast<button>(d));
  window plain_window{{0, 0, 20, 10}, "W"};
  EXPECT_FALSE(object_cast<dialog>(plain_window)); // not every window is a dialog
  const object &c = d;
  EXPECT_TRUE(object_cast<dialog>(c));
  EXPECT_TRUE(d.is_a(reloco::type_id::of<window>()));
  EXPECT_EQ(d.type(), reloco::type_id::of<dialog>()); // its very class is still a dialog
}

TEST(Object, AClassThatDeclaresNoneIsAnObject) {
  plain p{{0, 0, 1, 1}};
  EXPECT_EQ(p.type(), reloco::type_id::of<object>());
  EXPECT_EQ(name_of(p.type()), "microview::object");
  meter m{{0, 0, 1, 1}};
  EXPECT_EQ(m.type(), reloco::type_id::of<meter>());
  EXPECT_TRUE(object_cast<meter>(m));
  quiet_meter q{{0, 0, 1, 1}};
  EXPECT_EQ(q.type(), reloco::type_id::of<meter>()); // derived without declaring: its base's, as documented
  EXPECT_TRUE(object_cast<view>(m));                 // its declared base
  EXPECT_FALSE(object_cast<view>(p));                // undeclared: an object, and nothing more
}
