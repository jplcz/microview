# Changelog

## Unreleased

## v0.2.1

Needs reloco 0.16.0, microfmt 0.11.0 and structo 0.13.0 or newer.

### Fixed

- Saving a theme as JSON takes temporary memory from the given allocator only.

## v0.2.0

Needs reloco 0.15.0, microfmt 0.11.0 and structo 0.12.0 or newer.

### Added

- `editor::set_syntax` colours source code: C++, JSON, TOML, shell and Python, or a language of your own (`views/syntax.hpp`), in the theme's colours.
- `line_chart`: values over time as lines that the user zooms, scrolls and reads, also counters of `reloco::metrics`.
- What microview reads from terminals, files and users is fuzzed (`docs/fuzzing.md`).

### Fixed

- `view_json.hpp`: the ids in a document are hashed with a random key: nobody can choose ids that make loading slow.

## v0.1.1

- Needs reloco 0.12.0, microfmt 0.10.0 and structo 0.9.0 or newer.
- `tree_rows_proxy.hpp`: a lifetime hint for the source of the rows.

## v0.1.0

First release: a text-mode UI library on reloco, microfmt and structo, from terminals and framebuffers to
bare-metal boards. Needs reloco 0.11.0, microfmt 0.9.0 and structo 0.8.0 or newer.

### Application

- Core types (`geometry`, `style`, `cell`, `screen_buffer`, `canvas`, `event`, `theme`), views (`view`, `group`,
  `window`, `desktop`, `label`, `status_line`) and `application`.
- Runs on a `reloco::io` reactor: `application::run()` makes one with an `io_driver`. Without a reactor, call
  `start()`, then `pump()`. `io_driver` watches a descriptor or a source, or polls, and re-reads the size on
  SIGWINCH (POSIX). It sleeps until interrupt-driven input arrives (`backend::notify_input`).
- Modal UI never blocks: take results by callback (`application::open`, `view_host::open_popup`, `open_menu`,
  `open_list`, `open_popup_menu`) or with `co_await` from a `reloco::task` (`<microview/coroutine.hpp>`).
- Drawing: only damaged areas are redrawn (`view::invalidate`). Also `view_timer`s, frame overlays
  (`add_overlay`), `view_watcher`s, `view::value_changed`, shadows, OSC 8 hyperlinks (`canvas::linked`) and
  pictures (`pixmap`, `image_view`).
- Focus and input:
  - Navigation: Tab order through nested groups, F6 between windows, arrow keys (`focus_toward`), and Ctrl+G hints.
  - Keys: hotkeys, linked labels, a context-menu key, key-binding tables (`key_bindings.hpp`), and a clickable
    status line.
  - Mouse and clipboard: clipboard, multi-click counts, hover and tooltips.
- Windows move, resize and zoom; Alt+0 lists them. `desktop_state.hpp` saves and restores their layout as JSON.
- Themes: built-in (`dark`, `high_contrast`), per view (`view::set_theme`), as JSON (`theme_json.hpp`); overlay
  styles for hotkeys, hover, warnings, errors, charts and more.
- Layout: anchors, `box`, `grid`, `splitter`.
- `object`: class identity without RTTI (`type()`, `is_a()`, `object_cast<T>`), declared with `MICROVIEW_OBJECT`,
  `MICROVIEW_ABSTRACT` and `MICROVIEW_IMPL`.
- Callbacks are `microview::function<Signature>`, an inplace function of `MICROVIEW_FUNCTION_CAPACITY` bytes.

### Backends

- `ansi_backend` over any byte stream: size queries, bracketed paste, focus events, synchronized output, Kitty
  keyboard, OSC 52 clipboard, pointer motion, kitty graphics or sixels (probed), hyperlinks, and inline mode
  (`inline_rows`).
- `posix_terminal_backend`, `memory_backend`; optional `ncurses_backend`, `sdl2_backend`, `sdl3_backend`.
- `framebuffer_surface`: pixel formats (XRGB8888, RGB565), dirty rectangles, pictures, PSF fonts (`parse_psf`,
  `tools/psf2hpp.py`) and structo fonts with Unicode glyphs (`structo_font_data`).
- structo (a required dependency): `structo_console_backend` draws CP437, ASCII or rich cells;
  `structo_uart_backend` runs over a polled UART. On bare-metal boards the CPU sleeps until an interrupt
  (`structo::io::bare_metal_platform`).
- Character widths follow Unicode 16.0.

### Views

- Controls: `button`, `check_box`, `radio_buttons`, `input_line` (validators, history, selection, undo,
  `autocomplete`), `masked_input`, `combo_box`, `spin_box`, `list_box` (marks, type-ahead), `scroll_bar`,
  `scroller`, `progress_bar`, `static_text`, menus and context menus, dialogs, message boxes, `toast`.
- `editor`: selection, auto-indent, undo, word wrap, search, find and replace, a line-number gutter, highlighting,
  growth from an allocator.
- `tab_view`, `tree_view`, `table_view` (sorting, column resizing, cell editing, cell painters), `tree_table`,
  `hex_view`, `diff_view`, `markdown_view`.
- `terminal_view`: a vt100 terminal with scrollback and selection. `pty_process` and `terminal_session` run a
  program in it.
- Dashboard views: `sparkline`, `gauge`, `bar_chart`, `log_view`.
- `file_dialog`, `find_replace_dialog`, date and color pickers, `form`, help (`help.hpp`), a command palette and a
  view inspector (F12).

### Models

- `item_model`: table, list and string-list models, `vector_table_model<T>`, `node_tree_model<T>`,
  `json_tree_model`.
- Proxies: `proxy_model`, `sort_filter_proxy`, `tree_rows_proxy`, `concat_proxy`.
- Selection by key (`key_selection`) and rows loaded as they come into sight. Values are `item_value`s, borrowed or
  owned.
- List, table, tree and tree-table views show models (`set_model`) and keep the current row and open nodes by key.

### Documents

- `view_json.hpp`: `view_set` loads views from a JSON document, checks one for every mistake, and saves views
  back. Applications add their own types (`view_type`, `view_type_registration`).
- `live_document` and `document_file` reload a document when it changes.
- `data_bindings` binds views to JSON Pointers into a document, both ways.

### Testing and accessibility

- `<microview/testing.hpp>`: screen snapshots, input scripts, and `recording_backend` to record them.
- `accessibility.hpp` walks and writes the view tree; `application::set_announcer` feeds a screen reader.

### Memory safety

- Checked with reloco-tidy v2.
- Back links are `reloco::optional<T &>`.
- Intrusive lists are `reloco::pin_list`s whose nodes unlink themselves; `view_link` clears a label's link when its
  target goes.
- The link table is lent per call. `view_set` keeps its views in a `reloco::typed_arena`.
- C calls sit in `RELOCO_UNSAFE` blocks with their reasons.

### Build

- `cmake --install` installs a `jplcz_microview` CMake package. `JPLCZ_MICROVIEW_BUILD_SHARED` builds a shared
  library (`MICROVIEW_API`, `MICROVIEW_INLINE`).
- `MICROVIEW_HAS_PTY`, `MICROVIEW_HAS_FILE_DIALOG` and `MICROVIEW_HAS_DOCUMENT_FILE` leave out OS features.
- Examples: terminal, SDL, serial and structo UART demos, a widget gallery, and a bare-metal QEMU arm64 kernel.
