// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

// Every public header, compiled together without exceptions or RTTI (SDL3: compile_sdl3_header.cpp).

#include <microview/application.hpp>
#include <microview/backend.hpp>
#include <microview/backends/ansi_backend.hpp>
#include <microview/backends/framebuffer.hpp>
#include <microview/backends/memory_backend.hpp>
#include <microview/backends/posix_terminal.hpp>
#include <microview/backends/psf_font.hpp>
#include <microview/backends/structo_console.hpp>
#include <microview/backends/structo_font.hpp>
#include <microview/backends/structo_uart.hpp>
#include <microview/canvas.hpp>
#include <microview/cell.hpp>
#include <microview/config.hpp>
#include <microview/coroutine.hpp>
#include <microview/damage.hpp>
#include <microview/desktop_state.hpp>
#include <microview/dialogs.hpp>
#include <microview/event.hpp>
#include <microview/file_dialog.hpp>
#include <microview/form.hpp>
#include <microview/geometry.hpp>
#include <microview/help.hpp>
#include <microview/io.hpp>
#include <microview/key_bindings.hpp>
#include <microview/layout.hpp>
#include <microview/message_box.hpp>
#include <microview/microview.hpp>
#include <microview/microview_compile.hpp>
#include <microview/pty.hpp>
#include <microview/screen.hpp>
#include <microview/style.hpp>
#include <microview/testing.hpp>
#include <microview/theme.hpp>
#include <microview/theme_json.hpp>
#include <microview/views/combo.hpp>
#include <microview/views/controls.hpp>
#include <microview/views/dashboard.hpp>
#include <microview/views/dialog.hpp>
#include <microview/views/editor.hpp>
#include <microview/views/line_chart.hpp>
#include <microview/views/list.hpp>
#include <microview/views/menu.hpp>
#include <microview/views/palette.hpp>
#include <microview/views/popup.hpp>
#include <microview/views/progress.hpp>
#include <microview/views/scroller.hpp>
#include <microview/views/syntax.hpp>
#include <microview/views/table.hpp>
#include <microview/views/tabs.hpp>
#include <microview/views/terminal.hpp>
#include <microview/views/text_buffer.hpp>
#include <microview/views/tree.hpp>
#include <microview/views/validator.hpp>
#include <microview/views/view.hpp>
#include <microview/views/widgets.hpp>
#include <microview/views/window.hpp>

#if defined(MICROVIEW_TEST_HAS_NCURSES)
#include <microview/backends/ncurses_backend.hpp>
#endif
#if defined(MICROVIEW_TEST_HAS_SDL2)
#include <microview/backends/sdl2_backend.hpp>
#endif

// Instantiate the backends so their bodies are checked too.
namespace {
[[maybe_unused]] void instantiate() {
  microview::memory_backend memory({80, 25});
  microview::application app(memory);
#if MICROVIEW_HAS_POSIX
  microview::posix_terminal_backend terminal;
#endif
#if defined(MICROVIEW_TEST_HAS_NCURSES)
  microview::ncurses_backend curses;
#endif
#if defined(MICROVIEW_TEST_HAS_SDL2)
  static const microview::bitmap_font font{};
  microview::sdl2_backend sdl2(font);
#endif
}
} // namespace
