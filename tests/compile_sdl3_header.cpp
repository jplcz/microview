// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

// The SDL3 backend on its own: SDL2's and SDL3's headers cannot share a translation unit.

#include <microview/backends/sdl3_backend.hpp>

namespace {
[[maybe_unused]] void instantiate() {
  static const microview::bitmap_font font{};
  microview::sdl3_backend sdl3(font);
}
} // namespace
