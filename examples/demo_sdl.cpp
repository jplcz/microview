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

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

namespace {

std::vector<std::uint8_t> read_file(const char *path) {
  std::vector<std::uint8_t> bytes;
  if (std::FILE *f = std::fopen(path, "rb")) {
    std::uint8_t buf[4096];
    for (std::size_t n; (n = std::fread(buf, 1, sizeof buf, f)) > 0;) {
      bytes.insert(bytes.end(), buf, buf + n);
    }
    std::fclose(f);
  }
  return bytes;
}

reloco::span<const std::uint8_t> bytes_span(const std::vector<std::uint8_t> &v) {
  return reloco::span<const std::uint8_t>(v.data(), v.size());
}

#if MICROVIEW_DEMO_STRUCTO_FONT
// structo's Terminus 8x16 (SIL OFL 1.1): Latin, Greek, Cyrillic, box drawing, blocks, arrows, shapes and symbols.
constexpr microview::structo_font_data<structo::examples::fonts::terminus_8x16> terminus{};
#endif

} // namespace

int main(int argc, char **argv) {
  std::vector<std::uint8_t> font_bytes;
  std::vector<microview::glyph_map_entry> font_map;
  microview::bitmap_font font; // 8x16, no glyphs
  if (argc > 1 && std::strcmp(argv[1], "--reactor") != 0) {
    font_bytes = read_file(argv[1]);
    auto parsed = microview::parse_psf(bytes_span(font_bytes));
    if (!parsed) {
      std::fprintf(stderr, "%s: not an uncompressed PSF font\n", argv[1]);
      return 1;
    }
    font = *parsed;
    // Most console fonts order glyphs by a code page: use their Unicode table to find the right ones.
    font_map.resize(microview::psf_unicode_entries(bytes_span(font_bytes)));
    auto mapped = microview::build_psf_unicode_map(
        bytes_span(font_bytes), reloco::span<microview::glyph_map_entry>(font_map.data(), font_map.size()));
    if (mapped) {
      font.map = reloco::span<const microview::glyph_map_entry>(font_map.data(), *mapped);
    }
  } else {
#if MICROVIEW_DEMO_STRUCTO_FONT
    font = terminus.font();
#else
    std::fprintf(stderr, "no font given: pass an uncompressed .psf (see the comment at the top of demo_sdl.cpp)\n");
#endif
  }
  sdl_options options;
  options.scale = 2;
  sdl_backend window(font, options);
  demo::demo_app app(window);
  if (demo::wants_reactor(argc, argv)) {
    return demo::run_on_reactor(app); // SDL has no descriptor: the driver polls it on a timer
  }
  if (auto r = app.run(); !r) {
    std::fprintf(stderr, "microview: SDL failed (%d)\n", static_cast<int>(r.error()));
    return 1;
  }
  return 0;
}
