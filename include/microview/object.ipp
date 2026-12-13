// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#pragma once

#include "object.hpp"

namespace microview {

MICROVIEW_INLINE const object_class &object::of_class() const noexcept {
  return detail::object_class_of<object>::value;
}

} // namespace microview
