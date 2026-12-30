# microview design

## Layers

```
application        the loop: poll the backend, dispatch, draw once per batch of events
views              view / group / window / dialog / desktop / label / static_text / status_line / button /
                   check_box / radio_buttons / input_line / scroll_bar / list_box / menu_bar / menu_box /
                   terminal_view ... (Turbo Vision-style tree); message_box on top
canvas             clipped, translated drawing onto a screen_buffer; UTF-8, wide characters, microfmt print
screen_buffer      the grid of cells (character, style, width) for one frame
backend            shows frames, produces events
  ansi_backend         escape sequences over byte_source + reloco::sink   (no OS)
    posix_terminal       termios + fd I/O around ansi_backend               (POSIX)
  framebuffer_surface  cells to XRGB8888 / RGB565 pixels with a bitmap font (no OS)
    sdl2/sdl3_backend    a streaming texture in a window                    (SDL)
  ncurses_backend      ncursesw                                             (ncurses)
  structo_console      cells into a console_ref, input_device_ref events   (structo)
  structo_uart         ansi_backend over a uart_ref                         (structo)
  memory_backend       headless, for tests
```

Views never talk to a backend. They draw into a `screen_buffer` through a `canvas`, and the backend gets the whole
frame. Every backend keeps the previous frame and sends only the cells that changed (`for_each_change`): on a
terminal only the changed bytes go out, and the framebuffer reports at most four dirty pixel rectangles
(`framebuffer_surface::dirty()`), which the SDL backends upload one by one.

## Redrawing

A view that changes calls `invalidate()` (or `invalidate(rect)`). The damage climbs the owner chain, clipped by
each group, to the application, which keeps up to four rectangles (`damage_region`, merging the closest pair when
full). After a batch of events only those rectangles are drawn: each is widened by a column on either side so a
wide character split by its edge is drawn whole, and groups skip children outside the canvas's visible area.
Moving, showing, hiding, inserting, removing, restacking and changing focus invalidate by themselves; a view's
own setters (`set_text`, `set_checked`, ...) do too. A view that draws state changed behind its back must call
`invalidate()` itself.

## Rules

These follow reloco's:

- C++17, `noexcept` throughout, `result<T>` for anything that can fail, no exceptions or RTTI.
- No allocation except the screen buffers and pixel buffers, each through an `allocator_ref`. Event queues and
  output buffers are fixed arrays.
- No recursion and no large locals. View trees are walked with loops over intrusive links.
- Views are linked intrusively and not owned, so `group::insert` never allocates. A view leaves its group when it
  is destroyed.
- Overrides, virtual destructors and long non-template functions go in `*.ipp` files, so the library can also be
  built as one shared object (`microview_compile.hpp`). There each polymorphic class has its key function, and its
  vtable is emitted once. `MICROVIEW_API` marks a whole class (members, vtable, type info) or a free function, never
  one member; `.ipp` definitions are `MICROVIEW_INLINE`. Templates and short accessors stay in the header. The
  `JPLCZ_MICROVIEW_BUILD_SHARED` CMake option builds that object (`jplcz_microview::shared`) and runs the tests
  against it.
- Process-wide state stays the application's. microview installs no signal handlers and does not call
  `setlocale`. Raw mode is the only terminal state it changes, and `close()` restores it.

## Events

`event` is one flat struct (key, mouse, resize, command). Keys and commands go to the focused child, down the tree.
Mouse events go to the topmost view under the pointer, in that view's coordinates. Once a view takes a button press
it gets every mouse event until the release, which makes dragging work. A view that handles an event calls
`clear()`. Whatever comes back up unhandled goes to `application::handle_unhandled`.

Key events that the focused view leaves alone are offered to the other views through `handle_hotkey`, so a
button's Alt+letter works from anywhere in its window. Controls report what happened by turning the event into a
command event and leaving it unhandled. It then travels back up through the window, the dialog and the
application, and any of them can act on it: a dialog ends on `ok`/`cancel`/`yes`/`no`, the application quits on
`quit`.

Tab follows the order in which controls were inserted. On the desktop, focusing a window also raises it, and F6
and Shift+F6 cycle through the windows in stacking order.

`application::open(dialog&, done)` shows a dialog modally and returns at once. Only the dialog gets input, and
`done` gets the command that ended it, after the dialog is off the screen.

The text cursor belongs to the focused view (`view::cursor()`). After each frame the application follows the
focus chain down and shows that view's cursor, or hides the cursor when it has none.

## Lifetimes

Views link to each other without owning: a group to its children, a label to the control it names, a list box to
its scroll bar, the application to its theme and menu bar. Each link either clears itself when either side is
destroyed (a view leaving its group, a list box and its scroll bar) or is a borrow the caller must keep alive. The
latter take their parameter `RELOCO_LIFETIME_CAPTURE_BY_THIS`, so reloco-tidy reports a theme or menu bar declared
after the application that uses it. The whole library passes reloco-tidy's strict profile.

Views are the caller's objects everywhere but one place: `view_set`, which makes views a JSON document describes.
It owns them and everything they borrow (their text, columns, tree nodes, input buffers, validators and painters),
all from its allocator, and destroys the views last made first, so children leave their owners before these go,
then what they borrowed. Views are found by id and their very type (`reloco::type_id`, no RTTI). The document
holds structure and text only: models, callbacks and handlers stay in code. A loader reads every property it
knows and reports any other as a mistake, so a misspelt property fails rather than being ignored; links between
views by id (a label's control, a list's scroll bar) are joined once every view is made. Ids are indexed in a
`reloco::flat_hash_map`, so loading and `find` stay linear and constant as documents grow.

The set keeps the views, and what they borrow, in `reloco::typed_arena`s, which make objects through shared access
as Rust's `typed_arena::Arena::alloc(&self) -> &mut T` does. The builder borrows the arenas shared and the set's
entries and ids exclusively, so what it makes borrows only the arenas: a type's `make` goes on reading the document
and making views while it holds the views it made. Links are joined by the set itself once the builder is done,
when it holds the arenas exclusively again, two views at a time (`at_pair`); a view cannot link to itself.

Controls register their own types: a `view_type_registration` links itself into a registry (`view_types()`, the
application's, unless given another) and out again when destroyed. Registrations run during static initialization,
before any allocator is chosen, in constructors that cannot report a failure, so registering only links a node: it
cannot fail and allocates nothing. Lookups are by name through a `reloco::flat_hash_map` the registry builds, with
its own allocator, on the first lookup after registrations changed (newest first, so a later registration hides an
earlier one of its name); without memory for it, lookups walk the list. The list and the index live in a
`reloco::guarded_mutex`, so registering and looking up are safe from any thread, the lookup that rebuilds the
index included. `view_types()` is a function-local static made by its first use, a registration's, so it
outlives every registration.

Polymorphic classes tell their class without RTTI, which microview does not require: `view`, `item_model`,
`validator` and `cell_painter` derive from `object`, whose one virtual, `of_class()`, returns the class's record: its
`reloco::type_id` and its base's record. Records are constants made at compile time, one per class, so `type()` is
a call and a load, and `is_a` (and `object_cast`, which casts to a base as well) walks a short list. A class
declares its record in its body with `MICROVIEW_OBJECT(cls, base)`, naming its direct base, and defines it out of
line with `MICROVIEW_IMPL(cls)`; one definition, so a template's is one line too. Abstract classes name their base
with `MICROVIEW_ABSTRACT(cls, base)` and have no record of their own objects, so casts reach them but `type()`
never reports them. A record is checked as it is made: its class must have declared itself (not inherited its
base's declaration), so a chain cannot skip a class, and the base named must be a base. So the
definition sits in the .ipp with the class's other virtual functions; the name, `RELOCO_TYPE_ID_NAME`, stays in the
header, where it must be seen wherever the type id is taken (under `RELOCO_TYPE_ID_BY_NAME` it is the identity).
`object` itself reports `object`, so a class that forgets the line is recognisably undeclared rather than taken for
its base; a class derived from a concrete one without the line cannot be told from that one, which is why the
documentation asks every class for it. `type()` is still the very class: saving, and a document type's check that it made what it says, compare it exactly. Templates declare their type but are not named,
since a `RELOCO_TYPE_ID_NAME` names one instantiation; an application names those it uses.

Checking (`view_set::check`) runs the loader with a reporter: where loading stops at a mistake, checking tells it,
drops the scopes the view's object opened, leaves the view out and goes on with its next sibling. A container that
lost a child skips its own checks, which the missing child would fail, so a mistake is told once. Everything made
is then destroyed, as a failed load's views are, so checking is loading without keeping.

A `live_document` keeps two sets, the shown one and a spare, so a new version loads beside the views shown and
replaces them only when it loads: a mistake, or a file saved half way, costs nothing. The swap gives the new views
to the application (`on_loaded`) before they are inserted, since their models and handlers are the application's,
and passes the focus on by id, the one thing two versions share. `document_file` looks at the file's modification
time, size and inode on a timer, which reloco::io has no file events for, and which costs a `stat` a tick.

A view may draw with a theme of its own: `group::draw` hands such a child a canvas with that theme, so it reaches
everything inside the view and nothing outside it, at no cost to views without one. Popups keep the application's
theme, being the application's. In documents a theme is a name or the styles it changes, read through `theme_json`
(the theme's JSON form) so property names and colors are checked as every other property is.

Saving (`view_set::save`) walks a tree without recursion, as loading does, and writes what the document format can
hold. A view the set made is saved by the type that made it, under its id; a view code inserted is saved by the
registered or built-in type whose `view_type::type` is its class, found through a second index of the registry.
Built-in savers read state through getters, so a saved document reflects what the user changed; validators and
painters are identified by `type()`, and a painter the caller supplied by its entry in `view_load_options::painters`.
Whatever the format cannot describe (callbacks, models, a caller's validator) fails the save with its JSON Pointer
rather than being dropped silently, so a document that saves loads back to the same tree.

## Terminal size over a serial line

When `TIOCGWINSZ` reports nothing (a UART, a socket), `ansi_backend::request_size()` moves the cursor to the far
corner and asks for its position (`ESC[6n`). The decoder takes the report out of the input stream in order with
the keys around it and turns it into a resize event. A report of row 1 stays a key: it is also how some terminals
send Shift+F3.

## Inline terminals

With `inline_rows` the ANSI backend is a window onto some of the terminal's rows: everything it writes goes through
one move that adds the rows' first line, and mouse reports have it taken off (those outside the rows are dropped).
Room is made by printing newlines from the cursor's line, which scrolls the screen when needed; then the backend
asks where the cursor is, from the first column so the reply cannot be read as Shift+F3. No frame waits for the
answer: the first is drawn at the bottom rows, the likeliest place, and when the answer differs the backend erases
those, notes the frame it kept is gone, and `backend::take_redraw` has the application draw again — a resize event
would have closed menus and popups for nothing. A resize asks again from the row the cursor was left on, since the
terminal may have reflowed the lines above.

## Integrating with reloco::io

microview has one loop: a `reloco::io` reactor. `io_driver` (`<microview/io.hpp>`) puts an application on one,
beside whatever else runs there, and `application::run()` is an `io_driver` on a reactor of its own (on systems
with a default platform, or one named with `RELOCO_IO_PLATFORM`). Nothing in microview waits in `poll_event`:

- It watches `backend::input_descriptor()` (the POSIX terminal, ncurses), or a source you give it (a driver's wait
  object on a board), or, with neither, polls the backend on a timer (SDL). When input is ready it calls
  `application::pump()`, which handles every event that is ready without waiting and draws once.
- Half a key sequence (a lone ESC) is flushed by a timer: `backend::pending_input_timeout_ms()` says when, and
  `backend::expire_pending_input()` makes keys of it. A poll with a zero timeout never does that by itself, so a
  sequence split across reads stays whole.
- A backend that reports input by interrupt (`backend::notify_input`) has the driver hold a reactor work guard, so
  `run()` sleeps rather than returning while nothing else is armed.
- SIGWINCH is watched only through a `signal_set` the program gives `watch_resize`; the driver then calls
  `backend::refresh_size()`.

The reactor never delivers a watch again while its callback runs, so nothing may run a nested loop from an event
handler under it, and there are no blocking modal calls (`exec`, `popup_menu` and a blocking `message_box` were
removed). Modal UI has callback forms: `application::open(dialog, done)`,
`view_host::open_popup`, `open_menu` and `open_list` (one menu and one list popup the application owns, which the
context menus, combo boxes and the window list use) return at once, and `done` gets the result once the application
takes the finished dialog or popup off the screen, after the event that ended it. `message_box_dialog` is a dialog
you keep and `show` with a title, text and buttons. Tests and superloops without a reactor call
`application::start()`, then `pump()`.

## Popups, the clipboard and the clock

Views reach the application through `view::host()`, a `view_host` the screen provides at the top of the tree; outside
an application there is none, and views do without. It offers three things:

- `open_popup` shows a `popup` on top of everything and returns; its handler gets the result once it finishes.
  `open_menu` and `open_list` do the same with a menu and a list popup the host owns (context menus, combo boxes,
  the window list), and return the popup shown so `close_popup` can take it away early. The popup gets every event
  while it is open; a press outside it or Esc
  finishes it with 0.
- `add_timer` keeps `view_timer`s (below) on a `reloco::pin_list`; a timer disarms itself.
- `copy_to_clipboard` and `clipboard` keep the text in a vector from the application's allocator, and offer it to
  the backend too (`backend::set_clipboard`: OSC 52 on terminals, SDL's clipboard). Where the backend can read the
  system clipboard (`read_clipboard`, SDL), paste takes that.
- `now_ms` is the backend's clock (reloco's `instant` by default), which the application uses to count clicks: a
  press of the same button at the same place within 500 ms has `event::clicks` 2 (then 3).

A `view_timer` belongs to a view (usually as a member, constructed with `*this`) and links itself into the
application's list when started, so arming one allocates nothing, and destroying the timer or the application unlinks
it. `pump` runs the due handlers after the events, and `io_driver` keeps a reactor timer at
`application::next_timer_ms()`. A repeating timer that fell behind
runs once and is then due a period from now: animations skip frames instead of bunching them. Timers need a clock
(`now_ms() != 0`); without one `start` returns false. The busy `progress_bar` and the scroll bar's arrow repeat
(400 ms, then every 50 ms while the pointer stays on the arrow) use them.

When the application stops, popups and dialogs still open end (with 0 and `cancel`) and their handlers run, so
callbacks and coroutines waiting on them are not left behind. `application::close(dialog&)` and
`view_host::close_popup` take one away without calling its handler, which is what a destroyed coroutine needs.

`<microview/coroutine.hpp>` (C++20, empty without coroutine support) wraps the callback forms in awaitables:
`show(app, dialog)`, `show_popup(host, popup, at)`, `show_menu(view, at, items)` and `pick(host, items, ...)`. The
coroutine resumes from inside the application, right after the event that ended the wait, with the dialog or popup
already off the screen, so it may open the next one at once. The awaitables need no reactor; with one,
`reloco::io::spawn` starts the task and `io_driver` delivers the input.

`memory_backend` has a manual clock (0, no double clicks, until `set_now_ms`), and fails instead of blocking when a
poll waits on an empty queue, so a test that forgets an event ends instead of hanging.

## structo consoles and UARTs

structo describes hardware through small type-erased handles, and the two backends take those, not drivers:

- `structo_console_backend` draws with `console_ref::put_char`. A console cell is one byte and 16 VGA colors, so the
  backend maps microview's colors to the nearest of the 16 (VGA order differs from ANSI: red and blue swap), applies
  bold as a bright foreground and reverse as swapped colors, and maps characters to code page 437 with structo's
  `console_cp437_from_unicode` (box drawing, shades, arrows, Latin-1; rounded corners and the like to their nearest)
  or, with `console_glyphs::ascii`, reports no Unicode so views draw ASCII look-alikes. With `show_pointer` (the
  default) the mouse pointer is drawn as a cell in inverted colors, since a text console has no cursor sprite. Input comes from `input_device_ref`s: HID key presses and repeats
  become keys and characters (US layout, with Shift, Ctrl, Alt and Caps Lock tracked from the key events
  themselves), pointer axes are in cells as structo defines them, and a move is reported at the `sync` that closes a
  group, as one event.
- `structo_uart_backend` is an `ansi_backend` whose sink is `uart_ref::put_byte` and whose source drains
  `rx_ready`/`try_get_byte`, asking the terminal for its size since a serial line cannot tell.

Neither has a descriptor, so the driver asks `backend::notify_input` for a wake-up: the console backend registers callbacks with
keyboards and pointers that support them, and the UART backend (with `rx_interrupt` set) is told by a call to
`rx_interrupt()` from the receive interrupt. The callback posts the driver's redraw completion, so the reactor
sleeps until input arrives. When a backend cannot notify, the driver polls it on a timer. On a board the reactor's
platform is structo's `bare_metal_platform`, which sleeps in a wait-for-interrupt with interrupts masked between its
last check and the sleep, so an interrupt that comes in between still wakes it. (`poll_event` with a timeout still
spins on the devices, calling `on_idle` between polls, for a loop of your own.)

## The terminal view

`terminal_view` puts a terminal inside a window. structo's `vt100_terminal` parses the bytes and writes into a
`terminal_screen`, a grid of microview cells that `terminal_view` exposes to structo as a console with rich cells
(`console_traits` with `put_rich_cell`), so Unicode, wide characters, 256 and RGB colors and attributes survive. The
view draws that grid; keys become the bytes a program expects, following the modes it set (application cursor keys,
mouse tracking in X10, normal, button or any-motion form with SGR or legacy encoding, bracketed paste). Replies the
terminal owes the program (cursor and device reports) go to `on_send` with typed input, the title to `on_title`,
the bell to `on_bell`, and a resize of the view to `on_resize` (for `TIOCSWINSZ`). The alternate screen is kept in a
buffer the view owns, resized with it.

### Running a program in it

`terminal_session` (`pty.hpp`, POSIX) connects a `terminal_view` to a program on a pseudo-terminal. Everything the
child needs (the program's path, found on `PATH`, its arguments, and its environment with `TERM` set) is built
before `fork`, through the allocator, so the child calls only async-signal-safe functions. It makes a session of its
own, takes the pseudo-terminal as its controlling terminal, starts with an empty signal mask and runs `execve`. The
parent's signal handling is untouched, as reloco and microview never change it. The session reads the program's
output on a view timer (or from a reactor watch on `process().descriptor()`), reaps it with a non-blocking
`waitpid`, and on `stop()` hangs up (closes the master and sends SIGHUP), then sends SIGKILL after 100 ms.

## Undo and word wrap

The editor and the input line keep undo in a second buffer the caller gives (`set_undo_buffer`). `edit_history`
records each change as the text removed and the text inserted, plus the cursor and selection before it. A record
ends with its own length, so the log can be walked back. Undone records stay after the end of the undo part as the
redo part, until the next edit drops them. Typing merges into one record per word, and Backspace and Delete runs
merge the same way. Moving the cursor or selecting seals the last record. When the buffer is full the oldest records
go; a change bigger than the whole buffer clears the history.

With word wrap the editor breaks rows after the last space that fits. A space that does not fit ends the row unseen,
and a word wider than the view is broken anywhere, with at least one character on each row. A position at a break
belongs to the row after it. Up and Down move by rows, Home and End by lines.

## Terminal input extras

`ansi_backend` turns on bracketed paste (`?2004`) by default: a paste arrives as one `commands::paste` event, with
its text in the application's clipboard, so it goes into the focused input line or editor without the keys being
interpreted. `focus_events` reports when the terminal window gains or loses focus (`event_kind::focus`);
`kitty_keyboard` (on by default where the terminal is known to support it) asks for unambiguous key reports (`CSI u`);
`osc52_read` asks the terminal for its clipboard at start and on each paste, so paste brings what other programs
copied; `synchronized_output` wraps every frame in `?2026h`/`?2026l`, so terminals that support it never show half a
frame.

## Shadows

A view with `set_shadow(true)` (windows, dialogs, menus and popups by default) darkens two columns to its right and a
row below it: the owner draws it after the view, restyling the cells there with `theme::shadow` and keeping their
characters. `view::footprint()` is the bounds plus the shadow, and moving, showing or hiding a view damages its
footprint, so the shadow is redrawn where it was.

## Key bindings

The application's own keys (quit, window cycling, help) and the editing keys of input lines and editors are tables
of `key_binding`s: a key or a character, the modifiers, a command, and a scope. Global bindings are tried before the
desktop sees the key; the others only when nothing took it, which lets a control keep a key for itself. A key the
table maps becomes its command, which goes through the same path a menu command takes. The application handles its
commands in `handle_unhandled`, so a program can override them there.

## Layout

A view's anchors say which of its owner's edges it keeps its distance to. When a group is resized (`resized`, called
by `set_bounds` when the size changes) each child moves or stretches: anchored left and right, it stretches; right
only, it moves; neither, it stays centred. `box` is a group that places its children along a row or a column: fixed
sizes first, then what is left shared by weight, the last weighted child taking the rounding. Hidden children take
no room.

`grid` shares out its width among columns and its height among rows the same way (`layout_cursor`, once per axis
per child: there are few tracks, and nothing is stored). Children are placed by the order they were added: the
cells it is given are indexed by that order, not by view, so it holds no pointer to a child that a removal could
leave dangling, and needs no notice when one goes; children past the cells given flow on from the last. The tracks
and cells are spans the caller keeps, like every other storage in microview; documents keep theirs in the
`view_set` (`keep_array`).

## Pictures

A frame is a grid of cells, and stays one with pictures in it. An `image_view` asks its host for an id for its
pixels (`attach_image`); an output that cannot show pictures answers 0 and the view draws half blocks, each cell two
pixels in its foreground and background. Otherwise it fills its area with `image_cell`s: kitty's placeholder
character, the id in the foreground color and the cell's column and row in the background. Everything that works
on cells keeps working: damage, the ansi backend's diffing, a menu or a window drawn over part of the picture. The
backend writes those cells as blanks, then finds the rectangles of them still in sight, row runs merged down, and
shows the picture there:

- kitty: the pixels go once, when attached (RGBA, base64, in 4096-character chunks); each rectangle is a placement
  cropped to its part of the picture. Placements are over the text, so when a picture's rectangles change, all its
  placements are deleted and placed again; when they do not, nothing is sent.
- sixel: drawn into the cells, so only rectangles that were not drawn last frame are drawn, scaled to
  `ansi_options::cell_pixels` (the terminal's font, which the backend does not ask), in the 216 colors of the xterm
  cube, transparent pixels left alone. Not on the last row, where the band past the picture would scroll the screen.

Outputs that draw pixels themselves (`framebuffer_surface`, so the SDL windows and LCDs) report
`graphics_protocol::pixels`: the surface keeps the pictures in the same table the ANSI backend uses and draws each
image cell from its picture, scaled to the cells it covers, as it draws any other changed cell. No placement to
track: the frame's cells already say where every visible part of every picture goes. A picture released while its
cells are on screen marks them changed, so they are drawn blank rather than left stale.

Which protocol a terminal speaks is asked when the backend opens (`probe_graphics`): kitty's query image, the cell
size, then the primary device attributes. Every terminal answers the last, and answers in order, so its reply means
every answer that will come has come; nothing waits on a timeout. The answers arrive with the input, after the
first frame: the application compares the backend's graphics after each pump and draws everything again when they
changed, and `image_view`, which asks for an id whenever it has none, then gets one.

kitty's Unicode placeholders, which put the picture wherever the cells are with no placements at all, would need
two combining marks a cell; the backend writes blanks instead, so cells stay one character. The pixels stay the
caller's: the backend keeps a view of them (16 pictures, the oldest forgotten first), read only while a cell of the
frame names them.

A picture stays in the output while its view is in the application's tree, hidden or covered too, so it comes back
without being sent again. When the view leaves the tree, on its own or inside a window that is taken out, the group
it leaves calls `view::leaving_host` on it and every view inside it, and the view releases the picture; put back,
it asks for an id again when it draws.

## Hyperlinks

A link is a property of cells, as a picture is: `cell::link` numbers the address in the frame's `link_table`, and
`canvas::linked(uri)` gives a canvas whose cells carry it. The cell keeps a 16-bit number in what was padding, so
cells stay the same size, and damage and diffing need nothing new: a cell whose link changed differs.

The table belongs to the application and copies the addresses (into one growing buffer, from the application's
allocator), so a view can format a URL on its stack while it draws. It holds 64 at once. After each frame is shown,
the application forgets every address no cell of the frame (or of the frame with overlays) names, and moves the
kept text down. Doing it then, and not when the table fills while drawing, means a number freed is not in the frame
the backend last showed, so a new address taking that number always reaches the terminal as a change. A full table
draws text without its link until the next frame frees some.

`ansi_backend` writes `OSC 8 ; id=mvN ; uri ST` when the link changes from one written cell to the next and closes
it at the end of the frame, so nothing else it writes is linked. The id keeps a link wrapped over rows one link for
the terminal's hover. Bytes outside printable ASCII are percent-encoded: an address cannot end the sequence, and a
UTF-8 address becomes the URI form of it. Terminals that do not know OSC 8 mostly skip it, but the Linux console and
real VTs print it, so it is off unless asked for, and `posix_terminal_backend` turns it on from `$TERM`.

The markdown view links addresses with a scheme of two letters or more (a drive letter is not one); relative links
are the program's own pages and go to `on_link` only. The terminal view does not pass on its program's OSC 8 yet:
structo's emulator would need a link in each of its cells.

## Scrollback and selection in the terminal view

structo's `vt100_terminal` reports each row about to scroll off the top of the main screen (`scrolled_off`), and the
view copies it into a ring of rows, allocated once by `set_scrollback`. Rows are numbered from the first one ever
shown, so a selection and a scrolled-back view stay on their text while new output arrives. A width change keeps the
kept rows, cut or padded. Mouse events go to the program when it asked for them; otherwise, or with Shift, the view
selects and scrolls.

## Tables, dashboards and dialogs

`table_view` never holds the data: it asks a callback for each cell it draws, into a 256-byte buffer, so a table of
any length costs only what is on screen. Sorting is the program's: the table reports the column and direction.
`sparkline`, `bar_chart` and `log_view` keep their data in spans the caller provides; the log is a byte ring of
records with their length at both ends, so it can be walked back from the newest line. Scaling works in biased
unsigned arithmetic, so no int64 range overflows. The small dialogs are ordinary `dialog`s, opened with
`application::open`; the find dialog acts on its editor without ending, and `toast` puts itself on the desktop
without taking the focus.

## Help

Views carry a topic number, and a view without one uses its owner's. F1 sends `commands::help`; the application
asks its `help_provider` (a `help_system`) to show the focused view's topic, and each frame it puts that topic's
hint on the status line. Topics are static text with `{label:number}` links, laid out word by word as they are
drawn, so nothing is stored per topic but the history of the last 16 shown.

## Growing editor text, the gutter and highlighting

`text_buffer` holds its text in a caller's span or in a `reloco::vector` from an allocator, doubling up to a limit.
The editor reserves the room an edit needs before recording it for undo, so a failed allocation changes nothing;
the buffer never shrinks, so undo always fits. The text stays contiguous, because the editor and its callers read it
as one `string_view`; a gap buffer would have to close its gap for every redraw. The gutter takes columns from the
text area, and the highlighter is called once per line drawn, its marks kept in a fixed array of 32.

Source code (`set_syntax`) needs neither marks nor memory: a `syntax_scanner` walks along with the characters drawn, and
what a line begins inside of (a comment, a raw string) is a value of 23 bytes. The editor keeps the one of the first line
shown, scans on from there when the view moves down, and from the start of the text when it moves up or text above it
changes. A language is a table of words and marks, not a grammar.

## Saving the desktop

`desktop_state` is plain data with fixed capacities (32 windows, 32-byte ids), described with
`RELOCO_JSON_FIELDS_WITH_DEFAULTS`, so reading and writing it allocates nothing and a missing key keeps its default.
Windows are matched by ids the program gives, and restored bottom to top so that bringing each to the front
rebuilds the order; bounds are fitted to the current desktop.

## Testing

`memory_backend` keeps a frame in memory with a manual clock. `testing.hpp` adds text snapshots of it and a script
language for input, which `run_input_script` feeds through the backend and pumps after each line; a recorded session
(`recording_backend`) replays as the same script.

## Fonts past ASCII

A structo `Font` may have `glyph_bitmap_unicode(char32_t)` besides the byte lookup, and the generated ones carry a
sorted code point table. `structo_font_data` copies such a font's glyphs and table into a `bitmap_font` in a
constexpr constructor, so it costs read-only memory only. On a structo framebuffer console, `console_glyphs::rich`
sends whole cells through `console_ref::put_rich`, and the console finds their glyphs in its font, falling back to
the ASCII look-alike.

## Accessibility

Views say what they are through `view::describe`: a kind, a name and a value, as short phrases ("check box, Sure,
checked"). Labels name the control they link to (`view::names`). Once a frame, before drawing, the application
compares what the focused view says with what it said last, and when the focus or the words changed it hands one
line to the announcer: a new window or dialog first, with a dialog's texts. It keeps the last line in a fixed buffer,
so announcing allocates nothing; a screen reader bridge, a braille driver or a log can sit behind the callback.

## Markdown

`markdown_view` keeps the text and nothing else. One walk lays it out, block by block and word by word, and hands
each character, with its place, its style and its link, to a visitor: drawing paints the lines in sight and stops
past them, counting goes to the end once per text or width, and finding a link's line, the link under the mouse
or a link's URL stop at what they look for. Inline markup is read by a small reader cheap to copy, so the width of
the next word is measured by reading a copy ahead. There is no recursion and nothing allocated; a very long text
costs its length each frame, which help pages and READMEs do not notice.

## Bindings

A control says its value changed (`view::value_changed`) whether the user or code changed it; the host passes that
to the application's `view_watcher`s, so no control has a callback slot taken, and nothing is stored in views.
`data_bindings` is a watcher holding its views and their JSON Pointers. A change from a view is read through its
`binding_kind`, put in the document, and shown by the other views bound where it overlaps; while it shows values,
the changes those views report are its own and ignored, so nothing echoes. Pointers are resolved by walking the
document (RFC 6901, `~0` and `~1`), objects made on the way when setting. Views leaving the screen are unbound, the
application telling watchers as it tells overlays.

## Overlays and the inspector

A `frame_overlay` sees every event before the views and draws after them. It draws into a copy of the frame, which
is what is presented, so what it covers is the views' again next frame without their drawing anew, and an overlay
showing the damaged areas does not damage them itself. Overlays are linked through themselves; each one leaving
takes itself off, and one outliving the application is let go by it. The inspector keeps a link to the view picked
and nothing else: the application tells overlays of every view leaving the screen (`overlay_view_leaving`), and
the pick moves to the owner. It walks the tree with `first_child` and `next_sibling`, without recursion.

## Keyboard and pointer

Tab walks the Tab stops (`group::for_each_focus_stop`: focusable views, inside focusable groups) in insertion order.
Arrow keys a control leaves alone move the focus spatially: the window scores each stop that way by how far apart
the two are sideways (in line first), then along. Ctrl+G marks the same stops with keys. Both walk the tree with
loops, keeping one pending group instead of a stack.

The view under the pointer is found by `group::view_at` on every mouse event; the application flags it `hovered()`
and remembers it, and forgets it when a group takes it (or what holds it) off the screen (`view_host::view_leaving`),
so no pointer outlives its view. Motion with no button pressed stops there: views see moves only as drags, so
hover costs them nothing. Tooltips and focus marks are drawn over the frame after the views, from a `view_timer` on
the screen's root.

## Item models

`model/` separates data from the views that show it, as Qt's model/view does: an `item_model` answers how many rows
and columns a parent has, makes `model_index` handles for cells, and gives each cell's value per `item_role`. The
choices, and why:

- Values are `item_value`s, Rust's `enum Value<'a>`: text borrowed from the model or owned (`Cow<'a, str>`), whole
  numbers, flags, characters, and other types in a `reloco::any` (which, as `dyn Any`, borrows nothing). A value
  borrows the model (`data` is lifetimebound), so reading a cell's text copies and allocates nothing, and the
  borrow checker keeps the model unchanged while the value is read. Text is written by `write_value`; floating point
  only with `RELOCO_ENABLE_FLOAT`, like reloco.
- Listeners sit in an intrusive list (`reloco::pin_list`): following a model allocates nothing, a listener unlinks
  itself when destroyed, and one that outlives its model is told (`model_gone`). Changes to the shape come in two
  steps (`rows_inserting`, then `rows_inserted`), and both carry the range. Models announce a change only once it
  cannot fail: `string_list_model::insert` reserves room before `begin_insert_rows`.
- Indexes are short-lived; `item_key` is what stays: a 64-bit name a model gives a row and never hands to another
  (`string_list_model` counts them). Selections and current rows will be kept by key.
- `find` and the default `key` walk the tree with loops (down with `index`, up with `parent`), never recursion.
- A value's type is checked with `reloco::type_id`, the address of a per-type symbol. In the shared library that
  symbol must be one across the library boundary, so `jplcz_microview::shared` defines `RELOCO_ENABLE_EXPORT` for
  the library and its users. That covers ELF and Mach-O; Windows DLLs never merge such symbols, so there value types
  that cross the boundary would need `RELOCO_TYPE_ID_BY_NAME` and a registered name (not done: the shared target is
  built on Linux).
- Proxies turn every change of their source, values included, into a reset of their own, begun before the source
  changes and ended after. Translating each change is what ftxmodel's proxies got wrong (they passed on the source's
  row numbers, and a changed value could move a sorted row with no notice); with views keeping their row by key, a
  reset costs the user nothing.
- Tree views show a tree model through a `tree_rows_proxy`, which flattens it. ftxmodel's flatten proxy mapped rows
  back by internal pointer (wrong for models that do not use one) and kept expanded nodes by unique ids built from
  addresses; here open nodes are a set of `item_key`s, and rows map by index. Tree models store nodes in slot tables
  linked by number (`node_tree_model`) or laid out breadth first (`json_tree_model`), so `parent` and `index` are
  lookups and nothing recurses.
- Painting and editing cells: ftxmodel's delegates each drew and edited, and routed by column or by value type.
  Here a column names its painter (no routing by type), and editing is the table's: an editor pops up over the cell,
  as a popup, so it gets the keys and the clipboard without the table being a group. Its text goes back as the
  kind of value the cell held (`value_from_text`), and the row is found again by key, since the model may change
  while the editor is open.
- Selection is a set of keys (`key_selection`), not positions or ftxmodel's single current index, so a selection
  means the same rows after a sort or a filter, and one selection can be shared by views of one model. Keys of rows
  that went stay until pruned, so a filter lifted brings its selected rows back selected.
- Paging is the views': they say which rows show, and the link asks the model for more near the end. A model must not
  change while it tells of a change (its notifications read the change's range back), so a view asking from inside
  one is answered from the loop, by a timer.
- Callbacks are `microview::function`, one `inplace_function` size for the library (`MICROVIEW_FUNCTION_CAPACITY`),
  rather than a size picked at each use.
- Views over models (`table_view`, `list_box`) hold a `model_link`, which keeps their row count and current row in
  step; the current row is remembered by key before each change and found again after.
- Virtual functions take no default arguments: a default is bound to the static type, so an override called through
  the base would see the base's. Callers pass the parent (`{}` for the top level) and the role.

## Next steps

- Wide (CJK) glyphs: the fonts are one cell wide, so wide characters show as look-alikes.
