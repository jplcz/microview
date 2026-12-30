# microview

A small Turbo Vision-style text UI framework for C++17, built on [reloco](https://github.com/jplcz/reloco),
[microfmt](https://github.com/jplcz/microfmt) and [structo](https://github.com/jplcz/structo).

- **Header-only**, no exceptions, no RTTI, nothing allocated except the screen buffers (through the
  `reloco::allocator_ref` you pass).
- **Its own backends, no libraries needed**: VT100/xterm escape sequences over any byte stream (a POSIX tty, a UART
  on a microcontroller, a socket; the size is asked from the terminal when the line cannot tell), and a framebuffer
  renderer for LCDs (32-bit XRGB or 16-bit RGB565, reporting the dirty rectangles a display driver must upload).
- **Fonts**: PSF console fonts with their Unicode tables, or structo's Terminus and Spleen (some 900 characters each,
  `backends/structo_font.hpp`) for framebuffers and SDL.
- **structo consoles and UARTs** (VGA text, framebuffer consoles, input devices, serial lines), with no OS needed,
  and **optional backends** for ncurses and SDL2/SDL3, each behind its own CMake target, so nothing links a library
  you did not ask for.
- **Turbo Vision-style views**: a desktop of windows that move, resize, zoom and cast shadows, modal dialogs, a menu
  bar with pull-down menus, context menus, message boxes and a file dialog (POSIX).
- **Controls**: buttons, check boxes, radio buttons, input lines with selection and validators, a multi-line editor
  with word wrap (both editing UTF-8 in a buffer you provide, with undo and redo in a second one), combo boxes with a history, list boxes with multiple selection, a
  tree view, tab views, a scroller, scroll bars, progress bars, spin boxes, labels whose `~` hotkey focuses the
  control they name, wrapped static text and a status line. Text can be formatted straight into cells with microfmt.
- **A terminal view** (`views/terminal.hpp`): a VT100/xterm emulator in a window, driven by structo's
  `vt100_terminal`, with Unicode, 256 and RGB colors, attributes, the alternate screen, mouse reports and bracketed
  paste; you connect its input and output to a program, a serial line or a socket, or run a program in it on a
  pseudo-terminal (`terminal_session`, POSIX).
- **Themes**: classic, dark, high contrast and monochrome (`builtin_themes`), switched at run time, and saved to or
  loaded from JSON (`theme_json.hpp`).
- **Input**: Tab focus order, arrow keys between controls, Ctrl+G marks to jump to any control, a context-menu key,
  hover and tooltips (`view::set_tooltip`), a clickable status line, mouse capture, the wheel, double and triple
  clicks, and cut, copy and paste through the
  application's clipboard, handed to the terminal with OSC 52 or to SDL's clipboard. On terminals: bracketed paste,
  focus events, the Kitty keyboard protocol, OSC 52 clipboard reads (opt-in) and synchronized output.
- **Runs on a reloco::io reactor**, and never blocks in a loop of its own: `app.run()` makes one for you, or put the
  application on yours (`<microview/io.hpp>`) beside sockets, timers and signals. Dialogs, popups and message boxes
  answer by callback, and with C++20 you can `co_await` them (`<microview/coroutine.hpp>`). On a microcontroller
  the reactor is structo's `bare_metal_platform`: it sleeps in a wait-for-interrupt until input or a timer.
- **More views**: a table with sortable, resizable columns over virtual rows; dashboard views (sparklines, gauges,
  bar charts, line charts that zoom, a log view); find and replace, date and colour pickers, and toasts (`dialogs.hpp`); context help with
  linked topics, F1 and status-line hints (`help.hpp`). The editor can number its lines, colour source code
  (C++, JSON, TOML, shell, Python) or its text through a highlighter, grow its text and undo history from an allocator and search as you type; list boxes and trees jump to
  what is typed; the terminal view keeps a scrollback and selects text. Also a tree table (`views/tree_table.hpp`),
  masked input for dates, phone numbers and addresses (`views/masked_input.hpp`), a hex view and editor
  (`views/hex_view.hpp`) and a side-by-side diff view (`views/diff_view.hpp`).
- **A command palette** (`views/palette.hpp`): Ctrl+Shift+P lists every menu command and your own, filtered as you
  type.
- **Screen reader output** (`application::set_announcer`): a line of text whenever the focus moves or the focused view
  changes, for a speech synthesizer, a braille display or a log.
- **Layout**: anchors keep views to their owner's edges as it resizes, `box` lays views out in a row or a column
  by sizes and weights, `splitter` shares room between two panes with a divider to drag, and `form` lines labelled
  fields up with validation messages under them (`form.hpp`). The desktop's layout saves to and loads from JSON
  (`desktop_state.hpp`).
- **Views from JSON** (`view_json.hpp`): a document describes a tree of windows, dialogs, boxes, splitters and
  controls (labels, buttons, check boxes, radio buttons, input lines with validators, lists, tables, trees); a
  `view_set` makes and owns the views, copying their text, and `find<T>("id")` hands them to code that sets models
  and handlers. Loading is all or nothing, without recursion, and a mistake is reported by its JSON Pointer
  (`/children/2/command: unknown command: launch`). Controls register themselves for documents to name
  (`view_type_registration`, one line next to the control); applications add commands and painters.
  `view_set::save` writes a tree of views back as a document, as they are now (text typed, boxes checked), the
  views code put in included.
- **Types without RTTI** (`object.hpp`): views, item models, validators and cell painters derive from `object`,
  whose `type()` names their very class (`reloco::type_id`) and `is_a()` the classes it derives from;
  `object_cast<T>` gets a `T` back, a dialog as a window too. A class declares its type and its base with
  `MICROVIEW_OBJECT(cls, base)` in its body and defines it with `MICROVIEW_IMPL(cls)` beside its functions.
- **Documents while the application runs** (`view_reload.hpp`): `live_document` loads a new version of a document
  in place of the views shown, keeping the focus by id and the old views on a mistake; `document_file` loads a file
  again whenever it is saved. `view_set::check` reports every mistake in a document, not only the first.
- **Themes per view**: `view::set_theme` colors a view and what is inside it; documents give views themes by name
  or by the styles they change.
- **Accessibility** (`accessibility.hpp`): `walk_accessible` and `write_accessible_tree` read a tree of views as a
  screen reader would, with each view's role, what it says, its depth and the focus.
- **An inspector** (`inspector.hpp`): F12 shows the tree of views over the running application, the one picked
  with its class, id, bounds, flags and theme, and the areas each frame drew.
- **Completions** (`views/autocomplete.hpp`): a list under an input line that follows what is typed.
- **Grids** (`layout.hpp`): `grid` puts views in rows and columns sized like a `box`, cells spanning several.
- **Pictures** (`views/image.hpp`): `image_view` shows pixels with the kitty graphics protocol or sixels where the
  terminal has them (asked on start, `probe_graphics`), as pixels in the SDL windows and on framebuffers, and half
  blocks everywhere else.
- **Markdown** (`views/markdown.hpp`): help pages and READMEs, wrapped and scrolled, with links to follow.
- **Hyperlinks** (`canvas::linked`): text that links to an address, which terminals open when it is clicked (OSC 8,
  `ansi_options::hyperlinks`); the markdown view links its web addresses.
- **Inline programs**: `ansi_options::inline_rows` runs in a few rows below the cursor, leaving the terminal's
  other lines alone, on a local terminal or a serial line (`--inline 12` in the demos).
- **Data bindings** (`bindings.hpp`): views kept in step with values in a JSON document, both ways; documents bind
  views with `"bind": "/user/name"`.
- **Item models** (`model/`): data described apart from the views that show it. An `item_model` has rows and
  columns under each parent, values per role (`item_value`: borrowed or owned text, numbers, flags, or a `'static` `reloco::any`), stable keys for rows, and listeners told of each change
  in two steps. Ready-made: an editable `string_list_model`, a typed `vector_table_model<T>` and
  `node_tree_model<T>`, a read-only `json_tree_model` over `reloco::json`, and a `sort_filter_proxy` that sorts
  and filters any flat model. `table_view` and `list_box` show a model (`set_model`): a click on a title sorts it,
  and the cursor stays on its item while rows come, go or move. `tree_view` and `tree_table` show tree models,
  keeping open nodes open by key, and loading lazy nodes when opened. A table column can paint its cells (check
  boxes, progress bars, styled text), and a model's editable cells edit in place: F2, Enter or a double click, with
  the text turned back into the cell's own kind of value. Several rows can be selected, by key (`key_selection`),
  so they stay selected through sorting and filtering; `concat_proxy` shows several models one after another; and
  rows load as they come into sight (`item_model::fetch_more`), in flat views and under a tree's open nodes.
- **Rebindable keys**: the application's and the editing keys are tables you can replace (`key_bindings.hpp`).
- **Testing helpers** (`testing.hpp`): screen snapshots as text, input scripts (`type hello`, `key ctrl+s`,
  `click 3 4`), and a backend wrapper that records a session as such a script.
- **Timers for views** (`view_timer`): a busy progress bar sweeps, held scroll arrows repeat.
- **Interrupt-driven input** where the backend has it (`backend::notify_input`): under a reactor, a structo keyboard,
  pointer or UART receive interrupt wakes the loop instead of a polling timer.
- **Redraws only what changed**: views invalidate the area they change, and only those rectangles are drawn again.
- **Passes reloco's strict safety checker** (reloco-tidy), like reloco itself.

```cpp
#include <microview/microview.hpp>

int main() {
  microview::posix_terminal_backend terminal;
  microview::application app(terminal);
  microview::window w({5, 3, 40, 8}, "Hello");
  microview::label text({2, 2, 30, 1}, "Alt+X quits");
  w.insert(text);
  app.desktop().insert(w);
  return app.run() ? 0 : 1;
}
```

## Backends

| Backend | Header | Needs | CMake target |
|---|---|---|---|
| ANSI over any byte stream | `backends/ansi_backend.hpp` | nothing | `jplcz_microview::microview` |
| POSIX terminal | `backends/posix_terminal.hpp` | POSIX termios | `jplcz_microview::microview` |
| Framebuffer (LCDs) | `backends/framebuffer.hpp`, `backends/psf_font.hpp` | a bitmap font | `jplcz_microview::microview` |
| Headless (tests) | `backends/memory_backend.hpp` | nothing | `jplcz_microview::microview` |
| ncurses | `backends/ncurses_backend.hpp` | ncursesw | `jplcz_microview::ncurses` |
| SDL2 window | `backends/sdl2_backend.hpp` | SDL2 | `jplcz_microview::sdl2` |
| SDL3 window | `backends/sdl3_backend.hpp` | SDL3 | `jplcz_microview::sdl3` |
| structo text console (VGA, framebuffer console) | `backends/structo_console.hpp` | structo | `jplcz_microview::microview` |
| structo UART | `backends/structo_uart.hpp` | structo | `jplcz_microview::microview` |

The optional targets are `AUTO` by default: they are built when the library is found. Set
`JPLCZ_MICROVIEW_WITH_NCURSES`, `_SDL2` or `_SDL3` to `ON` (required) or `OFF`. structo is a dependency of the core
library, like reloco and microfmt: the structo backends need nothing more.

On a structo system, `structo_console_backend` writes cells straight into a `console_ref` (code page 437 by default,
or ASCII) and turns `input_device_ref` key, button and axis events into microview events, with no escape sequences in
between; it draws the mouse pointer as a highlighted cell. `structo_uart_backend` is `ansi_backend` over a `uart_ref`.
Both take an idle hook (`on_idle`, to halt until an interrupt) and an optional `clock_reader` for timers and double
clicks; with keyboards and pointers that support callbacks, or with `rx_interrupt()` called from a UART's receive
interrupt, `io_driver` sleeps until input arrives. `examples/demo_structo_uart.cpp` runs the demo through
`structo_uart_backend` on a Linux terminal.

On a board with no OS, `ansi_backend` needs only a write function and a read function:

```cpp
void uart_write(my_uart &u, microview::string_view bytes) noexcept;
microview::result<std::size_t> uart_read(my_uart &u, reloco::span<char> buf, int timeout_ms) noexcept;

microview::ansi_backend term(reloco::sink::to<&uart_write>(uart), microview::byte_source::from<&uart_read>(uart),
                             {80, 24});
```

## Keys

| Key | Does |
|---|---|
| Alt+X, Ctrl+Q | Quit |
| F6, Shift+F6 | Next, previous window |
| Alt+0 | List the windows to pick one |
| F1 | Help on the focused view (with `help_system`) |
| Ctrl+Shift+P | The command palette (terminals without the Kitty keyboard protocol send Ctrl+P: bind that too) |
| Ctrl+F, F3 | Search as you type in an editor, find the next match |
| Alt+Shift+arrows | Move a splitter's divider |
| F5 | Zoom the window (or double-click its title) |
| Ctrl+F5 | Move the window with the arrows, resize with Shift+arrows; Enter keeps, Esc goes back |
| Ctrl+W | Close the window |
| Ctrl+X, Ctrl+C, Ctrl+V, Ctrl+A | Cut, copy, paste, select all (also Shift+Del, Ctrl+Ins, Shift+Ins, right-click) |
| F10, Alt+letter | Open the menu bar, or press a hotkey |
| Tab, Shift+Tab | Next, previous control in the window, into and out of nested groups, round again at the end |
| Arrows | Move to the nearest control that way, when the focused one has no use for them (buttons, check boxes) |
| Ctrl+G | Mark every control of the window with a key (`1`-`9`, `a`-`z`); press one to jump there |
| Shift+F10, Menu | The focused view's context menu (cut, copy, paste in editors and input lines) |
| Ctrl+PgUp, Ctrl+PgDn | Previous, next tab page |
| Left, Right, Home, End (on a tab strip) | Pick a page; Down or Enter goes into it. Tab stops on the strip after a page's last control |
| F9 | Next theme (in the demos) |
| Shift+PgUp, Shift+PgDn | Scroll back in a terminal view (with a scrollback); Ctrl+Shift+C copies its selection |

The status line's key hints can be clicked: a click on "~F10~ Menu" presses F10. The hint under the mouse pointer
is highlighted, and so is a button; a view's tooltip shows once the pointer rests on it.

These are the defaults: `application::set_key_bindings` and `set_edit_key_bindings` take tables of your own.

## Running from a reactor

```cpp
reloco::io::reactor r;
(void)r.open();
microview::posix_terminal_backend terminal;
microview::application app(terminal);
microview::io_driver<reloco::io::reactor> ui(app, r);
(void)ui.start();   // watches the terminal; ncurses too; SDL is polled on a timer
(void)r.run();      // with your sockets and timers; returns once the application quits and nothing else is armed
```

`app.run()` is the same with a reactor of its own and nothing else on it. Show dialogs with
`app.open(dialog, [](command_id c) noexcept { ... })`, and questions with a `message_box_dialog`'s `show`: the answer
comes to the callback, and the reactor's other work goes on meanwhile. After changing views from another callback, call
`ui.request_redraw()`. On a board, `ui.start(source)` watches a driver's wait object (a UART's receive queue) instead
of a descriptor: `examples/demo_serial.cpp` shows that shape on Linux, with the generic `ansi_backend` over a serial
line and read and write functions of its own. The other demos take `--reactor`.

With C++20, a `reloco::task` can wait for a dialog, popup, menu or list in line:

```cpp
reloco::task<void> confirm_quit(microview::application &app, microview::dialog &ask) {
  if (co_await microview::show(app, ask) == microview::commands::yes) {
    app.quit();
  }
  co_return;
}
(void)reloco::io::spawn(r, confirm_quit(app, ask));
```

A dialog still open when the application stops ends with `cancel`, so no task waits forever; destroying a waiting
task takes its dialog off the screen.

### On a microcontroller

structo's `structo::io::bare_metal_platform<board_os>` is a reactor platform for a board with no OS. You describe
the board in one struct: the time, masking and unmasking interrupts, a wait-for-interrupt and, optionally, a
one-shot wakeup timer. Build with `-DRELOCO_IO_PLATFORM=structo::io::bare_metal_platform<board_os>` and `app.run()`
runs on it. A structo keyboard's or UART's interrupt wakes the loop. Devices without interrupts are polled from a
timer.

[`examples/baremetal_qemu_arm64`](examples/baremetal_qemu_arm64/README.md) does this on QEMU's arm64 `virt` board.
It runs the widget gallery as a freestanding kernel over the PL011 serial port, with structo's GIC and generic timer
drivers for the interrupts and the wakeup timer: `./run.sh` shows it in your terminal.

## Signals

microview never installs a signal handler or changes a signal's action by itself. The POSIX terminal backend reads
the window size on every poll instead of catching SIGWINCH. For an instant redraw, add SIGWINCH to a
`reloco::io::signal_set` and pass it to `io_driver::watch_resize` (POSIX only), or call the backend's
`refresh_size()` from it.
(ncurses installs its own handler when its backend opens; a `signal_set` replaces it, and `refresh_size()` then does
its work.)

## Building

```sh
cmake -S . -B build -G Ninja -DJPLCZ_MICROVIEW_RELOCO_SOURCE_DIR=../reloco \
  -DJPLCZ_MICROVIEW_MICROFMT_SOURCE_DIR=../microfmt -DJPLCZ_MICROVIEW_STRUCTO_SOURCE_DIR=../structo
cmake --build build && ctest --test-dir build
./build/microview_demo_terminal
./build/microview_demo_gallery     # every control, a tab page each
```

Without the `*_SOURCE_DIR` variables (also read from the environment) reloco, microfmt and structo are fetched from
GitHub.

`cmake --install build` installs the headers, the docs and a CMake package (with reloco's, microfmt's and structo's
beside it, when they were built here); a project then uses `find_package(jplcz_microview CONFIG REQUIRED)` and links
`jplcz_microview::microview`. `JPLCZ_MICROVIEW_INSTALL_HEADERS_ONLY` installs only the headers, for a parent build
that exports its own package.
The SDL demos take an uncompressed PSF console font:
`gunzip -c /usr/share/consolefonts/Lat2-Terminus16.psf.gz > font.psf && ./build/microview_demo_sdl3 font.psf`.

See [docs/design.md](docs/design.md) for the architecture and what comes next. [docs/fuzzing.md](docs/fuzzing.md) says how
the parsers are fuzzed.
