// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

// The demo in an SDL window (built as microview_demo_sdl2 and microview_demo_sdl3).
//
//   gunzip -c /usr/share/consolefonts/Lat2-Terminus16.psf.gz > /tmp/font.psf
//   ./microview_demo_sdl3 /tmp/font.psf
//
// Without one it uses structo's Terminus 8x16 (from structo's examples, when structo is built from source), with
// some 900 characters: Latin, Greek, Cyrillic, box drawing, blocks, arrows, shapes and symbols.

#include "demo_reactor.hpp"
#include "demo_ui.hpp"

#include <microview/backends/psf_font.hpp>

#if MICROVIEW_DEMO_STRUCTO_FONT
#include <fonts/terminus_8x16_font.hpp>
#include <microview/backends/structo_font.hpp>
#endif

#if MICROVIEW_DEMO_SDL == 2
#include <microview/backends/sdl2_backend.hpp>
using sdl_backend = microview::sdl2_backend;
using sdl_options = microview::sdl2_options;
#else
#include <microview/backends/sdl3_backend.hpp>
using sdl_backend = microview::sdl3_backend;
using sdl_options = microview::sdl3_options;
#endif

#include <microfmt/microfmt.hpp>
#include <microfmt/sinks/stdio.hpp>

#include <reloco/c_file.hpp>
#include <reloco/string.hpp>
#include <reloco/vector.hpp>

#include <cstdint>

namespace {

// The whole file at @p path; empty when it cannot be read.
reloco::vector<std::uint8_t> read_file(microview::string_view path) noexcept {
  reloco::vector<std::uint8_t> bytes;
  reloco::string name;
  if (!name.try_assign(path)) {
    return bytes;
  }
  if (const auto f = reloco::owned_c_file::open(name, reloco::c_file_mode::read); !f || !f->borrow().read_to_end(bytes)) {
    bytes.clear();
  }
  return bytes;
}

#if MICROVIEW_DEMO_STRUCTO_FONT
// structo's Terminus 8x16 (SIL OFL 1.1): Latin, Greek, Cyrillic, box drawing, blocks, arrows, shapes and symbols.
constexpr microview::structo_font_data<structo::examples::fonts::terminus_8x16> terminus{};
#endif

} // namespace

int main(int argc, char **argv) {
  reloco::command_line args;
  RELOCO_UNSAFE("main's own argc and argv") { args = reloco::command_line(argc, argv); }
  reloco::vector<std::uint8_t> font_bytes;
  reloco::vector<microview::glyph_map_entry> font_map;
  microview::bitmap_font font; // 8x16, no glyphs
  if (const reloco::optional<microview::string_view> path = args.positional(0)) {
    font_bytes = read_file(*path);
    const reloco::span<const std::uint8_t> bytes(font_bytes);
    auto parsed = microview::parse_psf(bytes);
    if (!parsed) {
      microfmt::println(microfmt::c_file::err(), "{}: not an uncompressed PSF font", *path);
      return 1;
    }
    font = *parsed;
    // Most console fonts order glyphs by a code page: use their Unicode table to find the right ones.
    if (!font_map.try_resize(microview::psf_unicode_entries(bytes))) {
      return 1;
    }
    auto mapped = microview::build_psf_unicode_map(bytes, reloco::span<microview::glyph_map_entry>(font_map));
    if (mapped) {
      font.map = reloco::span<const microview::glyph_map_entry>(font_map).first(*mapped);
    }
  } else {
#if MICROVIEW_DEMO_STRUCTO_FONT
    font = terminus.font();
#else
    microfmt::println(microfmt::c_file::err(),
                      "no font given: pass an uncompressed .psf (see the comment at the top of demo_sdl.cpp)");
#endif
  }
  sdl_options options;
  options.scale = 2;
  sdl_backend window(font, options);
  demo::demo_app app(window);
  if (demo::wants_reactor(args)) {
    return demo::run_on_reactor(app); // SDL has no descriptor: the driver polls it on a timer
  }
  if (auto r = app.run(); !r) {
    microfmt::println(microfmt::c_file::err(), "microview: SDL failed ({})", static_cast<int>(r.error()));
    return 1;
  }
  return 0;
}
