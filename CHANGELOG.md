# Changelog

## Unreleased

- Project scaffold: core types (`geometry`, `style`, `cell`, `screen_buffer`, `canvas`, `event`, `theme`), views
  (`view`, `group`, `window`, `desktop`, `label`, `status_line`) and `application`.
- Backends: `ansi_backend` (any byte stream), `posix_terminal_backend`, `framebuffer_surface` with `parse_psf`,
  `memory_backend`, and optional `ncurses_backend`, `sdl2_backend` and `sdl3_backend`.
- `tools/psf2hpp.py` embeds a PSF console font as a header, with its Unicode map already sorted.
- Controls: `button`, `check_box` and `input_line`, which edits UTF-8 in a caller-provided buffer. Also `~`
  hotkeys (`view::handle_hotkey`) and modal `dialog`s.
- Focus: Tab and Shift+Tab move through a window's controls in insertion order. F6 and Shift+F6 now visit every
  window: before, with three or more windows F6 alternated between the top two.
- The text cursor: `view::cursor()`, shown by the application for the focused view.
- PSF Unicode tables: `bitmap_font::map`, `psf_unicode_entries`, `build_psf_unicode_map`. Characters past ASCII
  now find their glyphs.
- `view::body_style` lets text take the colors of the window or dialog it sits on. `theme::hotkey` styles
  hotkey letters on any background.
- Partial redraw: `view::invalidate()`, `damage_region`, and an application that draws only the damaged
  rectangles.
- Framebuffer: `pixel_format` (XRGB8888, RGB565 and big-endian RGB565), `pixel_buffer`, and `dirty()` rectangles; the
  SDL backends upload only those.
- `ansi_backend::request_size()` and `ansi_options::query_size`: the terminal size from a cursor-position report;
  `posix_terminal_backend` asks when `TIOCGWINSZ` reports nothing.
- Widgets: `radio_buttons`, `scroll_bar` with `scroll_client`, `list_box`, `static_text` with word wrap, `menu_bar`
  and `menu_box` (`application::set_menu_bar`), and message boxes. `label::set_link` makes a label's hotkey or a
  click focus another control.
- A focused control now receives its own Alt+hotkey.
- A list box and its scroll bar unlink each other when either is destroyed; before, destroying the bar first left
  the list writing into it.
- The library passes reloco-tidy's strict profile; links the caller must keep alive are marked
  `RELOCO_LIFETIME_CAPTURE_BY_THIS`.
- `editor`, a multi-line editor over a caller-provided buffer, with selection, auto-indent and linked scroll bars.
- `combo_box` with a drop-down list, and `history`, the entries typed before, in caller-provided storage.
- Popups: `view_host` and `view::host()`, `popup`, `menu_popup` and `popup_menu` for context menus, and
  `list_popup`. The input line and the editor have a right-click menu.
- `scroller`, a view onto a larger one, which follows the focus inside it.
- `progress_bar` and `spin_box`.
- `tab_view` with `tab_page`s, and `tree_view` over a flat array of `tree_node`s.
- `list_box::set_marks`: multiple selection with Space, Shift, Ctrl+click and Ctrl+A. Enter's select command is also
  sent on a double click.
- Windows resize from their bottom-right corner and zoom (F5, the `[↑]` button, a double click on the title);
  Ctrl+F5 moves and resizes them from the keyboard; Alt+0 lists them. Dialogs keep a fixed size.
- The clipboard: cut, copy, paste and select-all commands and keys in input lines and the editor, kept by the
  application and handed to `backend::set_clipboard` (OSC 52 in `ansi_backend`, the SDL clipboard).
- `event::clicks` counts double and triple clicks, with `backend::now_ms` as the clock.
- Validators (`filter_validator`, `range_validator`, `picture_validator`) for input lines; a dialog does not end with
  `ok` until its controls `validate()`.
- `file_dialog` and `directory_listing` (POSIX).
- Shadows under windows, dialogs, menus and popups (`view::set_shadow`, `theme::shadow`).
- The input line selects text (Shift+movement, mouse drag, double click) and moves by word with Ctrl.
- structo backends: `structo_console_backend` draws into
  a structo `console_ref` (code page 437 or ASCII, 16 colors) and reads `input_device_ref` keyboards and pointers;
  `structo_uart_backend` runs `ansi_backend` over a polled `uart_ref`. Both take an idle hook and an optional
  `clock_reader`. `examples/demo_structo_uart.cpp` drives the demo through it on a Linux terminal.
- `<microview/coroutine.hpp>` (C++20): `co_await show(app, dialog)`, `show_popup`, `show_menu` and `pick` from a
  `reloco::task`. Destroying a waiting coroutine takes its dialog or popup off the screen.
- `view_timer`: timers owned by views, run by `step`, `pump` and `io_driver` (`application::next_timer_ms`,
  `fire_timers`). `progress_bar::set_busy` sweeps a block; held scroll-bar arrows repeat.
- `application::stop()` ends popups and dialogs still open (0 and `cancel`) and calls their handlers;
  `application::close(dialog&)` and `view_host::close_popup` remove one without its handler. `open_menu` and
  `open_list` return the popup they showed (null when they showed none) instead of a bool.
- `step` also draws changes made outside events (with no event pending, it used to draw nothing).
- `examples/demo_serial.cpp`: the generic `ansi_backend` over a serial line with its own read and write functions,
  driven by `io_driver::start(source)` the way a board would; the Tools window shows a busy progress bar.
- `io_driver` (`<microview/io.hpp>`) runs an application from a `reloco::io` reactor: it watches the backend's
  descriptor or a given source, or polls on a timer (SDL); flushes a lone ESC with a timer; and re-reads the size on
  SIGWINCH from a `signal_set` the program provides. `application::pump()` handles what is ready without waiting.
  The demos take `--reactor`.
- Callback forms of modal UI: `application::open(dialog, done)`, `view_host::open_popup`, `open_menu`, `open_list`
  and `open_popup_menu`. Context menus, combo boxes and the window list use them, so they work under a reactor;
  `exec`, `exec_popup` and `popup_menu` remain for the blocking loop. A dialog that ended is now off the screen in
  the frame drawn after its last event.
- `backend::pending_input_timeout_ms`, `expire_pending_input` and `refresh_size`. In `ansi_backend` a zero-timeout
  poll no longer turns a pending ESC into the Escape key at once (it waits for the rest of a sequence, which may
  come in the next read); a poll that waits, or `expire_pending_input`, does.
- ncurses: `refresh_size()` resizes ncurses when a program's own SIGWINCH handler replaced ncurses' one, and the
  backend reports its input descriptor.
- ncurses: quick clicks were reported as mouse moves (ncurses folded them into click events); they now arrive as a
  press and a release.
- structo is now a required dependency of the core library, like reloco and microfmt; the `jplcz_microview::structo`
  target and the `JPLCZ_MICROVIEW_WITH_STRUCTO` option are gone (link `jplcz_microview::microview`).
- `terminal_view` and `terminal_screen` (`views/terminal.hpp`): a terminal emulator view on structo's
  `vt100_terminal`, with Unicode, wide characters, 256 and RGB colors, attributes, the alternate screen, mouse
  reports and bracketed paste. `char_width` now comes from structo.
- `backend::notify_input`: `io_driver` sleeps until a backend without a descriptor reports input. The structo console
  backend registers callbacks with keyboards and pointers; `structo_uart_backend` has `rx_interrupt`.
- The structo console backend draws the mouse pointer as a cell (`show_pointer`).
- `ansi_backend`: bracketed paste (a `commands::paste` event), focus events (`event_kind::focus`), synchronized
  output, the Kitty keyboard protocol and OSC 52 clipboard reads (`ansi_options`).
- Themes: `theme::dark()`, `theme::high_contrast()` and `builtin_themes`; F9 cycles them in the demos.
- `examples/demo_gallery.cpp`: every control on a tab page of its own.
- Mouse events reach the desktop in its own coordinates: under a menu bar, clicks landed one row low.
- `tab_view` takes Ctrl+PgUp/PgDn before the page's controls do, so the keys switch pages from a list or an editor.
- Packaging: `cmake --install` installs the headers, docs and a `jplcz_microview` CMake package; a GitHub Actions
  workflow builds and tests with GCC and Clang.
- microview runs only on a `reloco::io` reactor. `application::run()` makes a reactor and an `io_driver` and runs
  them. `application::exec`, `view_host::exec_popup`, `popup_menu`, the blocking `message_box` and
  `application::step` are gone: use `open`, `open_popup`, `open_popup_menu` and `message_box_dialog::show`, or
  `co_await` them. Without a reactor, call `start()`, then `pump()`.
- `io_driver` holds a reactor work guard while input comes by interrupt, so `run()` sleeps until the application
  quits instead of returning when nothing else is armed.
- structo boards: `structo::io::bare_metal_platform` runs the application on a microcontroller, sleeping in a
  wait-for-interrupt until a device's interrupt or a timer.
- `message_box_dialog`, a message box you keep, which answers by callback (`show`) or from a coroutine
  (`show_message`).
- Undo and redo in the editor and the input line (`set_undo_buffer`, Ctrl+Z, Ctrl+Y or Ctrl+Shift+Z, and the context
  menu), recorded in a caller-provided buffer by `edit_history`.
- Word wrap in the editor (`set_word_wrap`).
- `pty_process` and `terminal_session` (`pty.hpp`, POSIX) run a program in a `terminal_view` on a pseudo-terminal.
  The gallery's Terminal tab runs `$SHELL`.
- Character widths follow Unicode 16.0's tables (structo's `console_width.hpp`), so emoji and joiners are measured
  as terminals do.
- `<microview/testing.hpp>`: `write_screen` and `first_screen_difference` for screen snapshot tests, a small script
  language for input (`type`, `key ctrl+s`, `click 3 4`, `drag`, `wheel`, `command`) run by `run_input_script`, and
  `recording_backend`, which records the events another backend reads as such a script.
- Key bindings (`key_bindings.hpp`): the application's keys and the editing keys are tables of `key_binding`s
  (`application::set_key_bindings`, `set_edit_key_bindings`), global or tried only when nothing else took the key.
  `commands::previous_window` and `commands::help` are new.
- Layout: `view::set_anchors` keeps a view's distance to its owner's edges when the owner is resized (tab pages
  fill their tab view), and `box` with `lay_out` places views in a row or a column by fixed sizes and weights.
- `terminal_view` keeps a scrollback (`set_scrollback`): rows that scroll off the top, shown with Shift+PgUp/PgDn,
  Shift+Home/End and the wheel. Dragging selects text, copied to the clipboard on release or with Ctrl+Shift+C; with
  a program that reads the mouse, hold Shift. structo's `vt100_callbacks::scrolled_off` reports the rows.
- `table_view` (`views/table.hpp`): virtual rows asked of a callback, aligned columns that sort on a click on their
  title and resize by dragging its edge, and sideways scrolling.
- Help (`help.hpp`): `view::set_help_context`, topics with `{label:number}` links in a `help_viewer`, F1 to show the
  focused view's topic in a `help_system` window, and its hint on the status line (`status_line::set_hint`).
- Dashboard views (`views/dashboard.hpp`): `sparkline`, `gauge` with warning and critical thresholds, `bar_chart` and
  `log_view`, which keeps the last lines in a caller-provided byte buffer. Bars and charts draw in eighth-cell steps.
- `dialogs.hpp`: `find_replace_dialog` over an editor (`editor::find_next`, `replace_next`, `replace_all` with
  `find_options`), `date_picker` and `date_dialog` (with `date` arithmetic), `color_picker` and `color_dialog`, and
  `toast`, a note at the bottom right that goes after a time or a click.
- The editor's text can grow from an allocator (`editor(bounds, alloc, limit)`, `text_buffer::reserve`), and it can
  show line numbers in a gutter (`set_line_numbers`) and colour the text with a highlighter (`set_highlighter`).
- `desktop_state.hpp`: `save_desktop` and `load_desktop` write and read the windows' bounds, order, zoom and focus as
  JSON with reloco's `RELOCO_JSON_FIELDS`, without allocating. `window::normal_bounds` gives a zoomed window's
  bounds before the zoom.
- Unicode glyphs past ASCII on framebuffers: `structo_font_data<Font>` (`backends/structo_font.hpp`) makes a
  `bitmap_font` of a structo font with a Unicode table at compile time. structo's Terminus and Spleen fonts now have
  some 900 characters (Latin, Greek, Cyrillic, box drawing, blocks, arrows, shapes, symbols), so the SDL demos show
  them without a .psf.
- `console_glyphs::rich`: the structo console backend writes rich cells (Unicode, RGB colors, attributes), which
  structo's `framebuffer_console` now draws with its font's Unicode glyphs.
- Theme styles `warning`, `error`, `muted` and `chart` (overlays, like `hotkey`): gauges, log levels, charts and the
  editor's line numbers use them instead of fixed colours, so they follow the theme.
- `editor::set_undo_allocator` (and `edit_history::set_allocator`): undo history that grows from an allocator up to a
  limit, the oldest steps making way past it.
- Type-ahead in list boxes and tree views (`list_box::item_text`, `type_ahead`). Incremental search in the editor:
  Ctrl+F (`commands::find`) asks for text at the bottom and selects matches as you type; Ctrl+F or F3 finds the
  next, Esc goes back.
- `splitter` (layout.hpp): two panes with a divider to drag, or move with Alt+Shift and the arrows.
- The command palette (`views/palette.hpp`): Ctrl+Shift+P (`commands::command_palette`) lists the menu bar's commands
  and `application::set_palette`'s, filtered as you type.
- Screen reader output: `application::set_announcer` gets a line whenever the focus moves or the focused view
  changes, from `view::describe` ("Name:, edit, notes.txt"); a new dialog is read with its texts.
- Themes as JSON (`theme_json.hpp`): `save_theme` and `load_theme`, without allocating; colours by name, palette
  index or `#rrggbb`.
- `form` (form.hpp): labelled fields in aligned columns, with each field's check showing its message under it.
- The gallery shows the table, dashboard, form, splitter, pickers, toast, help, palette and the editor's gutter,
  highlighting and search.
- Keyboard navigation: Tab and Shift+Tab walk every control of a window in order, through nested groups (forms,
  splitters, boxes, tab pages), and wrap round. `view::enter_focus` and `view::step_focus` let a group take part.
  The first control inserted keeps the focus. A tab strip is a stop of its own: Left, Right, Home and End pick the
  page there, Down or Enter go into it, and the announcer reads "tab, Title, k of n".
- The status line is clickable: a click on a key hint presses that key (`status_line::key_at`, and `key_event_of`
  for names such as "Alt+X", "F10" or "Ctrl+PgUp"; "PgUp/PgDn" halves are separate keys).
- The gallery's Input page labels are linked to their fields, so their Alt+letters work.
- Out-of-line code: overrides, long functions and virtual destructors moved from the headers into their `.ipp`
  files, so each polymorphic class's vtable is emitted once in a shared build. `MICROVIEW_API` now marks whole
  classes (and free functions), and `.ipp` definitions use the new `MICROVIEW_INLINE`. `microview_compile.hpp`
  lists every header with an `.ipp`; the ncurses backend joins with `MICROVIEW_SHARED_WITH_NCURSES`.
- Arrow keys move the focus to the nearest control that way when the focused control does not use them
  (`window::focus_toward`).
- Ctrl+G (`commands::focus_hints`, `application::show_focus_hints`) marks every control of the window with `1`-`9`
  and `a`-`z` in Tab order; the next key jumps to the control it marks. `group::for_each_focus_stop` walks the Tab
  stops; `view::take_focus` focuses a view through its owners.
- Shift+F10 and the Menu key (`key::menu`, `commands::context_menu`) open the focused view's context menu:
  `view::open_context_menu`, which input lines and editors answer with their edit menu (as a right click does).
- Hover: the view under the mouse pointer is `hovered()` (buttons and status-line hints show it in the new
  `theme::hover` style), and `view::set_tooltip` text shows by the pointer once it rests (`set_tooltip_delay`). The
  ANSI backend reports pointer motion (mode 1003, `ansi_options::pointer_motion`), and the SDL backends too; motion
  with no button reaches no view as a drag. `group::view_at` finds the innermost view at a point; `canvas::tint`
  lays an overlay style on cells.
- `tree_table` (views/tree_table.hpp): a table whose rows are an outline that opens and closes.
- `masked_input` (views/masked_input.hpp): fixed-shape input (`9999-99-99`, `(999) 999-9999`) whose literals stay
  put; it validates empty or complete.
- `hex_view` (views/hex_view.hpp): bytes as hex and text, edited in place, with undo.
- `diff_view` (views/diff_view.hpp): two texts side by side (Myers' algorithm), changes paired up and marked, `n`/`p`
  between them. `theme::success` styles added lines.
- `JPLCZ_MICROVIEW_BUILD_SHARED`: the `jplcz_microview::shared` CMake target builds the library as a shared object,
  and the tests run against it too (a CI job does).
- The gallery has a Widgets page (tree table, masked inputs, hex view, diff), tooltips, and a Ctrl+G hint.
- A tab strip wider than its view scrolls to keep the shown tab in sight, with ◄ and ► where tabs are hidden.
- Item models (`include/microview/model/`): `model_index`, `item_role`, `item_flag`, `item_key`, `item_model`
  with `model_listener`, `table_model`, `list_model`, `string_list_model`, and `write_value` for a cell's text
  (floating point with `RELOCO_ENABLE_FLOAT`). After the concepts of ftxmodel, done the reloco way.
- `table_view::set_model` and `list_box::set_model`: views over a flat `item_model`, following its rows and keeping
  the current row on the same item, by key (`views/model_link.hpp`). A table sorts its model when a title is
  clicked (`item_model::sort`), and takes titles from the model's header for columns without one.
- `proxy_model` and `sort_filter_proxy`: a flat model's rows filtered (a function, or text a column contains) and
  sorted (stable, by `compare_values` or a given order), editable through the proxy.
- `vector_table_model<T>`: owned typed rows, with columns of getters and setters.
- `list_box` draws its items through `item_text`, so a subclass that overrides `count` and `item_text` alone draws
  its own items (it read the item span before).
- `node_tree_model<T>`: owned typed nodes in one slot table (no pointer per node), with the column tables of
  `vector_table_model`; removing a subtree walks it without recursion.
- `tree_rows_proxy`: a tree model's open rows as a flat list with depths. Open nodes are kept by key, so they stay
  open while the model changes or reloads; opening a node the model loads lazily fetches its rows.
- `tree_view::set_model` and `tree_table::set_model`: the outline views over tree models, through their own
  `tree_rows_proxy` (`outline()`), with `current_index()`.
- `json_tree_model`: a `reloco::json` document as name, value and type columns; keys hash each row's path, so open
  nodes stay open when a new copy of the document is shown.
- Cell painters (`views/cell_painter.hpp`), named by `table_column::painter`: `check_painter` (`[x]` from
  `item_role::checked`; Space or a click toggles it), `progress_painter` and `styled_text_painter`.
- Editing a model's cells in a table: F2, Enter or a double click on an editable cell opens a `cell_editor` over it;
  Enter sets the cell (`item_role::edit`) to the text turned into the kind of value the cell holds
  (`value_from_text`), found again by key if rows moved meanwhile; `table_view::last_edit` says whether the model
  took it. Space on a checkable cell toggles it (`toggle_checked`). `vector_column::flags` marks a column checkable.
- `value_as_integer`, `value_from_text` and `toggle_checked` for models' values.
- `microview::function<Signature>`: every callback microview keeps is a `reloco::inplace_function` of
  `MICROVIEW_FUNCTION_CAPACITY` bytes (four pointers unless defined otherwise).
- `table_view::model_cell_indent` and `draw_model_indent`: protected hooks for what a subclass draws before a
  model's cell (`tree_table`'s outline).
- `key_selection`: selected rows by key, the caller's. `list_box::set_selection` and `table_view::set_selection`
  select a model's rows with it (Shift ranges, Ctrl or Space toggles, Ctrl+A), and the rows stay selected while the
  model is sorted, filtered or changed. `list_box`'s `bool`-span marks remain for items.
- `concat_proxy`: several models' top-level rows one after another, joined by caller-owned parts; values pass
  through, keys stay apart across models.
- Rows load as they come into sight: views tell their `model_link` which rows show, and it asks the model to
  `fetch_more` at the top level while those reach within a page of the end (from the application's loop when the
  view asks during a model's notification). `item_model::rows_shown` passes the shown rows on as a hint;
  `tree_rows_proxy` uses it to load more rows under an open node whose last row comes into sight.
- Views from JSON (`view_json.hpp`): `view_set::load` makes the views a document describes (windows, dialogs,
  groups, boxes, splitters, labels, static text, status lines, buttons, check boxes, radio buttons, input lines
  with range, filter or picture validators, lists, scroll bars, tables with columns and painters, trees and tree
  tables with nested nodes) and owns them, with their text copied; `find<T>(id)` returns one. Applications add
  types (`view_type`, made through `view_builder`), command names and painters with `view_load_options`. Loading is
  all or nothing and iterative; `view_load_error` gives the JSON Pointer of the first mistake and what it is.
- Controls register themselves for JSON documents: `view_type::of<T>()` describes a control from its `json_name`,
  `from_json` and optional `adopt_json`, and a `view_type_registration` (typically one line at namespace scope next
  to the control) adds it to `view_types()`, the application's registry, until destroyed. A load looks in
  `view_load_options::types`, then the registry (`view_load_options::registry`, or `view_types()`), then
  microview's own types, so a registration can replace a built-in type. Registering allocates nothing; the
  registry indexes registrations by name in a hash map, with its allocator, on the first lookup after they changed,
  and guards both with a `reloco::guarded_mutex`.
- `view_set` finds views by id through a hash map rather than a scan.
- `object` (`object.hpp`), the base of `view`, `item_model`, `validator` and `cell_painter`: `object::type()` returns
  the object's very class as a `reloco::type_id`, without RTTI, `object::is_a()` whether it is a class or derives
  from it, and `object_cast<T>` returns it as a `T` when it is one or derives from one (a dialog is a window).
  Classes declare their type and their direct base with `MICROVIEW_OBJECT(cls, base)` in the class and define it
  with `MICROVIEW_IMPL(cls)` (`MICROVIEW_INLINE MICROVIEW_IMPL(cls)` in a header); abstract ones declare their base
  with `MICROVIEW_ABSTRACT(cls, base)`. Each class's record (`object_class`) is a constant made at compile time; a
  chain that skips an undeclared class does not compile. Every microview class declares itself, and the concrete
  ones are named `microview::cls` with `RELOCO_TYPE_ID_NAME`; a class that declares nothing reports `object`.
  `view_set::find<T>` and document links accept derived classes too.
- `view::set_theme`, `clear_theme` and `own_theme`: a view, and the views inside it, draw with a theme of their
  own (`canvas::with_colors`). Documents give a view one with `theme`: a name (`view_load_options::themes`, then
  `builtin_themes`), or an object of the styles it changes over `view_load_options::base_theme` or a named `base`,
  checked property by property; saving writes the name, or the styles changed from the base.
- `view_set::check` reports every mistake in a document, not only the first: a view with a mistake is left out and
  checking goes on with the next, its container's own checks are skipped so one mistake is not told twice, and
  every broken link is told. The set is left as it was.
- `live_document` (`view_reload.hpp`) shows a document's views in a group and replaces them with a new version's
  (`apply`): `on_loaded` gets the new views first, to set models and handlers; the focus goes to the view of the
  id that had it; a version with a mistake is told (`on_error`) and the views shown stay. `document_file`, on
  POSIX, loads a file again when its modification time, size or inode changes, on a timer or by `poll`.
- `masked_input`: undo and redo (`set_undo_buffer`), and cut, copy and paste through the application's clipboard
  with its edit key bindings; a paste fills the positions from the cursor with the characters that fit them.
- `accessibility.hpp`: `walk_accessible` hands over every view of a tree, without recursion, with its role (its
  class's name, `role_of`), what it says (`view::describe`), its depth and the focus; `write_accessible_tree`
  writes it as text, for screen readers and tests. `group::first_child` and `view::next_sibling` walk a tree.
- `view_set::id_of` and `get_allocator`; `view_writer::allocator`.
- `inspector` (`inspector.hpp`): F12 shows the tree of views on screen and the one picked (its class, id, what it
  says, bounds, flags, layout hints, theme, tooltip and help), picked with the arrows, `f` (the focused view) or a
  click; `d` shades the areas each frame drew again, and the panel tells how long the views took. It is a
  `frame_overlay`, which the application now offers every event first and draws over a copy of each frame, so the
  views never draw again for it (`application::add_overlay`, `overlay_changed`, `screen_group`).
- `autocomplete` (`views/autocomplete.hpp`): a list of completions under an `input_line`, asked of your source as
  the text is typed (or on Down and Ctrl+Space), kept in caller-provided storage (`completions`). The list moves
  with Up and Down; Enter or Tab puts the completion in as one edit Ctrl+Z takes back; other keys go on to the line,
  whose cursor stays put. `input_line::replace_text` replaces the whole text as an edit.
- `grid` (`layout.hpp`): rows and columns sized like a `box` (`grid_track`: a size and a weight), children in cells
  that may span several (`grid_cell`), the rest flowing on row by row, with gaps between columns and between rows.
  Documents have `"grid"`, with `columns`, `rows`, `cells`, `gap` and `row_gap`, and save it back.
- Pictures (`views/image.hpp`, `pixmap.hpp`): `image_view` shows a `pixmap` of `0xAARRGGBB` pixels, keeping its
  proportions or stretched, with the kitty graphics protocol or sixels where `ansi_options::graphics` says the
  terminal has them, and with half blocks, two pixels a cell, everywhere else. Frames stay cells: the view draws
  `image_cell`s naming the picture and the cell of it each one is, so damage, diffing and windows over the picture
  work as for text, and the backend shows the picture over the cells still in sight (kitty: placed again, cropped,
  only when they change; sixels: scaled to `ansi_options::cell_pixels`, in the 216 colors of the cube, never on the
  last row). `backend::attach_image` and `view_host::attach_image` give a picture its id. `posix_terminal_backend`
  turns kitty graphics on for kitty, ghostty and WezTerm.
- `group::first_child` is a plain const function again (it returns a link, not a part of the group).
- `ansi_options::probe_graphics`: on `open` the terminal is asked whether it shows kitty graphics (a query image),
  its cell size in pixels (`CSI 16 t`) and its device attributes (sixel), whose reply, which every terminal sends,
  settles it: kitty first, then sixels; a cell size said replaces `cell_pixels` (`ansi_backend::cell_pixels`). The
  application draws everything again when the backend's graphics change, so pictures drawn with half blocks before
  the answer are shown with graphics after it. `posix_terminal_backend` asks unless it knows the terminal. The
  decoder reads APC strings only while an answer is awaited, so Alt+_ stays a key.
- `markdown_view` (`views/markdown.hpp`): headings, paragraphs, nested bullet and numbered lists, quotes, fenced
  code, rules, and bold, italic, code and links within text, wrapped to the view and scrolled with the keys, the
  wheel or a scroll bar; Tab goes from link to link and Enter or a click follows one (`on_link`). Nothing is stored
  for the layout. Documents have `"markdown"` (`text`, `scroll_bar`).
- `data_bindings` (`bindings.hpp`): views bound to JSON Pointers into a JSON document, both ways. Binding shows the
  value there, or puts the view's there; what the user does goes into the document (`on_change`), and what `set`
  puts there is shown by the views bound to it, within it or around it. Input lines, masked input, check boxes,
  radio buttons, lists, spin boxes, and, shown only, static texts, labels and progress bars; more with
  `set_kinds`. Documents give views a `"bind"`, which `bind_all` binds and saving writes back. `find_pointer`
  reads a JSON Pointer.
- Pictures on the pixel backends: `graphics_protocol::pixels`. `framebuffer_surface` keeps pictures
  (`attach_image`, `release_image`) and draws their cells as pixels, scaled to the cells and blended over the
  default background; the SDL2 and SDL3 backends report `pixels` and pass the pictures on. `memory_backend` keeps
  pictures while its `caps` say it shows them (`image(id)`), so tests can check them. The picture table is shared
  (`detail::image_table`) with `ansi_backend`, which takes `pixels` for none.
- Inline terminals: `ansi_options::inline_rows` runs a program in that many rows from the cursor down instead of
  the whole screen (no alternate screen, nothing else cleared; the screen scrolls to make room). Their place is
  asked of the terminal (`CSI 6n`) on `open` and after a resize, and taken to be the bottom rows until it answers;
  mouse positions are made the program's. On `close` the last frame stays with the cursor below it, or is erased
  (`inline_erase`). Works for `posix_terminal_backend`, `structo_uart_backend` and any `ansi_backend`; the terminal
  and serial demos take `--inline N`. `backend::take_redraw` lets an output ask the application to draw everything
  again. A cursor report of row 1 is taken as one when its column is 1 (Shift+F3 has a modifier there).
- Fixed with gcc 11 and 12: returning a `result<bool>` declared in a loop or an `if` initializer copied it through
  reloco's converting constructor, which turns false into true and an error into false. The structo console's
  polling and `recording_backend` return values now.
- Hyperlinks (OSC 8): `canvas::linked(uri)` draws text that links to an address, kept in the cell (`cell::link`)
  and numbered in the application's `link_table`, which copies the address and forgets it once no cell shows it.
  `ansi_backend` writes them with `ansi_options::hyperlinks` (off by default; `posix_terminal_backend` turns it on
  for xterm-like terminals, not the Linux console), percent-encoding what an address must not carry raw. The
  markdown view links the addresses with a scheme (`https:`, `mailto:`); its own pages still go to `on_link`.
- Fixed: an `image_view` kept its picture in the output after it was taken out of the application's tree, on its
  own or in a window, until it was destroyed. `view::leaving_host` now tells a view, and those inside a group, that
  they leave; the view sends the picture again when put back.
- `view::value_changed`: controls tell their host when their value changes (`view_host::view_value_changed`), and
  the application tells its `view_watcher`s (`add_watcher`), which also hear of views leaving the screen.
- Views to JSON: `view_set::save(root, error)` writes the tree under `root` as a document `load` reads back, with
  the views' current state (input text, checked boxes, chosen radio buttons, splitter positions, tree nodes),
  columns and their painters, validators, commands and links by id. A view the set made keeps its id and the type
  it was made by; one code put in is saved by the type that makes its class (`view_type::type`, which
  `view_type::of<T>()` fills), with no id. A control saves its own properties with a static `to_json(view_writer&,
  view&)`. Saving fails, naming the place, for what a document cannot hold: a view of a class no type makes, a link
  to a view without an id, a validator of the caller's, a painter not named in `view_load_options::painters`.
- Getters for what saving reads: `button::title`, `check_box::text`, `radio_buttons::items`,
  `input_line::capacity` and `current_validator`, `list_box::items` and `attached_scroll_bar`,
  `table_view::attached_scroll_bar`, `tree_view::nodes`, `tree_table::nodes`, `box::gap`,
  `splitter::first_minimum` and `second_minimum`, `status_line::text`, `range_validator::minimum` and `maximum`,
  `filter_validator::allowed`, `picture_validator::picture`, `progress_painter::maximum`.
- `view_builder::make<T>` fails for a class that declares no type of its own, so `find<T>` and saving can trust
  `type()`.
- Fixed: a container with an empty `children` array made `view_set::load` read an empty vector's data.
- `examples/baremetal_qemu_arm64`: the widget gallery as a bare-metal kernel for QEMU's arm64 `virt` board, over the
  PL011, on structo's `bare_metal_platform` with its GIC and generic timer drivers. The CPU sleeps in WFI between
  events. `smoke_test.py` boots it on a pseudo-terminal and checks drawing, input latency, idle CPU and power-off.
- `MICROVIEW_HAS_PTY`, `MICROVIEW_HAS_FILE_DIALOG` and `MICROVIEW_HAS_DOCUMENT_FILE` may be defined to 0 to leave
  those features out, for a cross build whose toolchain has the POSIX headers but whose target has no OS.
  `MICROVIEW_HAS_PTY` now also needs `MICROVIEW_HAS_POSIX`.
- Fixed: `io_driver` used `reloco::io::signal_set` where reloco has none (no POSIX), so `<microview/io.hpp>` did not
  compile there; `watch_resize` is now POSIX only. `file_dialog`'s type name and out-of-line definitions are now left
  out with the rest of it, so `<microview/file_dialog.hpp>` compiles where there is no file dialog.
- Ported to reloco-tidy v2:
  - Back links are `reloco::optional<T &>` accessors (`owner()`, `next_sibling()`, `current()`, `host()`, ...);
    `set_scroll_bars` takes `optional<scroll_bar &>`.
  - `scroll_bar::set_client(scroll_client &)` and `clear_client()`, `application::set_help(help_provider &)` and
    `clear_help()`.
  - The link table is lent per call: `canvas::with_links`, `backend::present(frame, links)` and
    `application::links()`; `screen_buffer` no longer holds one.
  - Back links that are declared borrows are `reloco::optional<T &>` members.
  - Registries, `object_cast` and `find` return `reloco::optional<T &>` or `result<T &>`.
  - `view_set` keeps its views in a `reloco::typed_arena`: `view_type::adopt` gets
    `span<const reloco::optional<view &>>`, `on_loaded` gets only the set (`view_set::root()` is the new root), and
    links are joined once all views are made. A view linking to itself is a mistake in the document.
  - Load options and table columns hold `reloco::optional<T &>`: `registry`, `base_theme`, `theme_name::colors`,
    `painter_name::painter`, `table_column::painter`. `view_types()` returns a `const` registry.
  - C calls of the backends, the pty, `document_file`, the directory listing and the terminal's callbacks sit in
    single `RELOCO_UNSAFE` blocks with their reasons.
  - `view_link`: a link a view clears when it is destroyed. Labels (`set_link`) and form rows link to their
    controls through it, so a control may go first; `set_link` and `form::add` no longer require the control to
    outlive them.
  - `find_pointer` and `data_bindings::get` return `reloco::optional<const json &>`; `tracked_window::target` is
    `reloco::optional<window &>`; model listeners are a `reloco::pin_list`.
  - `directory_listing` cannot be copied or moved: its entries view its names.
  - Image caches' `find` and `help_viewer::find` return `reloco::optional<const T &>`; sinks are built with
    `reloco::sink::to`; pixels are loaded and stored with reloco's checked byte-order helpers.
  - `text_buffer` and `edit_history` no longer keep a span into their own vector: the storage is picked on access.
  - Breaking: `byte_source` is built with `byte_source::from<&read>(obj)`, its fields private; the backends read and
    write through typed member functions.
  - Breaking: model values are `item_value`s (Rust's `enum Value<'a>`: borrowed or owned text, numbers, flags,
    characters, or a `'static` `reloco::any`); `data`/`header_data` borrow the model; `value_from_text` lends the
    text it reads and takes no allocator; `value_as_integer` is `item_value::integer()`; `key_of` is a plain function.
  - Breaking: `layout_item::item` and the structo backends' `clock` option are `reloco::optional<T &>`;
    `object_class::base_class()` reads the base record.
- Linked lists (view children, timers, overlays, watchers, popup and dialog stacks, form rows, concat_proxy parts,
  view type registrations) are `reloco::pin_list`s: nodes unlink themselves as they go. `view_host::remove_timer`
  is gone: a `view_timer` stops itself.
- Fixed: destroying an open dialog or popup left the application pointing at it (`view_host::close_dialog`).
- Fixed: `terminal_view` destroyed the alternate screen's storage before the terminal that uses it.
