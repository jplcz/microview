// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#pragma once

// Every microview control on one screen, a tab page each: buttons and choices, input lines with validators and a
// combo box, lists and a tree side by side in a splitter, a text editor with line numbers, highlighting and search, a
// table and a dashboard, a form, progress bars, a terminal view, and dialogs, pickers, a toast and menus. F1 shows
// help on the page, Ctrl+P (or Ctrl+Shift+P) the command palette, and the menu bar switches the built-in themes.
// Runs on any backend: see demo_gallery.cpp.

#include <microview/application.hpp>
#include <microview/dialogs.hpp>
#include <microview/file_dialog.hpp>
#include <microview/form.hpp>
#include <microview/help.hpp>
#include <microview/layout.hpp>
#include <microview/message_box.hpp>
#include <microview/pty.hpp>
#include <microview/theme.hpp>
#include <microview/views/combo.hpp>
#include <microview/views/controls.hpp>
#include <microview/views/dashboard.hpp>
#include <microview/views/diff_view.hpp>
#include <microview/views/editor.hpp>
#include <microview/views/hex_view.hpp>
#include <microview/views/list.hpp>
#include <microview/views/masked_input.hpp>
#include <microview/views/menu.hpp>
#include <microview/views/progress.hpp>
#include <microview/views/table.hpp>
#include <microview/views/tabs.hpp>
#include <microview/views/terminal.hpp>
#include <microview/views/tree.hpp>
#include <microview/views/tree_table.hpp>
#include <microview/views/validator.hpp>
#include <microview/views/widgets.hpp>
#include <microview/views/window.hpp>

#include <reloco/array.hpp>
#include <reloco/default_allocator.hpp>

#include <cstddef>

namespace gallery {

using namespace microview;

// The Widgets page's diff.
inline constexpr string_view diff_before = "alpha\nbeta\ngamma\ndelta\nepsilon\n";
inline constexpr string_view diff_after = "alpha\nBETA\ngamma\ndelta\ndelta 2\nepsilon\nzeta\n";

inline constexpr command_id press_command = commands::user_commands + 1;
inline constexpr command_id level_command = commands::user_commands + 2;
inline constexpr command_id notice_command = commands::user_commands + 3;
inline constexpr command_id question_command = commands::user_commands + 4;
inline constexpr command_id toast_command = commands::user_commands + 5;
inline constexpr command_id open_command = commands::user_commands + 6;
inline constexpr command_id popup_command = commands::user_commands + 7;
inline constexpr command_id theme_command = commands::user_commands + 10; // + the theme's index
inline constexpr command_id about_command = commands::user_commands + 20;
inline constexpr command_id choice_command = commands::user_commands + 30; // + the choice's index
inline constexpr command_id date_command = commands::user_commands + 40;
inline constexpr command_id colour_command = commands::user_commands + 41;
inline constexpr command_id apply_command = commands::user_commands + 42;

inline constexpr reloco::array<menu_item, 4> file_items{{
    {"~O~pen...", open_command, "F3"},
    {"~C~ommands...", commands::command_palette, "Ctrl+P"},
    {},
    {"E~x~it", commands::quit, "Alt+X"},
}};
inline constexpr reloco::array<menu_item, 3> edit_items{{
    {"Cu~t~", commands::cut, "Ctrl+X"},
    {"~C~opy", commands::copy, "Ctrl+C"},
    {"~P~aste", commands::paste, "Ctrl+V"},
}};
inline constexpr reloco::array<menu_item, 4> theme_items{{
    {"~C~lassic", theme_command + 0},
    {"~D~ark", theme_command + 1},
    {"~H~igh contrast", theme_command + 2},
    {"~M~onochrome", theme_command + 3},
}};
inline constexpr reloco::array<menu_item, 4> menus{{
    {"~F~ile", 0, {}, file_items.as_span()},
    {"~E~dit", 0, {}, edit_items.as_span()},
    {"T~h~eme", 0, {}, theme_items.as_span()},
    {"~A~bout", about_command},
}};
inline constexpr reloco::array<menu_item, 3> popup_items{{
    {"~F~irst choice", choice_command + 0},
    {"~S~econd choice", choice_command + 1},
    {"~T~hird choice", choice_command + 2},
}};
inline constexpr reloco::array<string_view, 3> choices{{"First choice.", "Second choice.", "Third choice."}};

// The palette's commands besides the menus'.
inline constexpr reloco::array<palette_entry, 6> palette_entries{{
    {"Show a message", notice_command},
    {"Ask a question", question_command},
    {"Pick a date", date_command},
    {"Pick a colour", colour_command},
    {"Show a toast", toast_command},
    {"Help", commands::help, "F1"},
}};

// The default keys, and Ctrl+P for the palette: most terminals send Ctrl+Shift+P as Ctrl+P.
[[nodiscard]] constexpr reloco::array<key_binding, default_key_bindings.size() + 1> make_key_table() noexcept {
  reloco::array<key_binding, default_key_bindings.size() + 1> table{};
  for (std::size_t i = 0; i < default_key_bindings.size(); ++i) {
    table[i] = default_key_bindings[i];
  }
  table[default_key_bindings.size()] = bind_char(U'p', modifiers::ctrl, commands::command_palette);
  return table;
}
inline constexpr reloco::array<key_binding, default_key_bindings.size() + 1> key_table = make_key_table();

enum : std::uint32_t { help_contents = 1, help_lists, help_text, help_data, help_form };
inline constexpr reloco::array<help_topic, 5> help_topics{{
    {help_contents, "Gallery", "",
     "Every control of microview, a tab page each. Ctrl+PgUp and Ctrl+PgDn change pages; F9 the theme.\n\n"
     "See {Lists:2}, {Text:3}, {Data:4} and {Form:5}."},
    {help_lists, "Lists", "Type to jump to an item; Alt+Shift+Left/Right move the divider",
     "Typing finds the next item starting with what was typed. The divider between the list and the tree drags "
     "with the mouse.\n\nBack to {Contents:1}."},
    {help_text, "Text", "Ctrl+F searches as you type; Ctrl+Z undoes",
     "Ctrl+F asks for text at the bottom and selects the matches as you type; Ctrl+F again finds the next, Enter "
     "stops, Esc goes back.\n\nBack to {Contents:1}."},
    {help_data, "Data", "Click a title to sort; drag its edge to resize",
     "The table's rows come from a callback; the gauges, sparkline, bars and log follow a timer.\n\n"
     "Back to {Contents:1}."},
    {help_form, "Form", "Apply checks every field",
     "Apply runs the form's checks: a field that fails shows why under it.\n\nBack to {Contents:1}."},
}};

struct RELOCO_POINTER planet_row {
  string_view name;
  int moons;
  int au_tenths; // the distance from the sun, in tenths of an AU
};
inline constexpr reloco::array<planet_row, 8> planet_rows{{{"Mercury", 0, 4},
                                                           {"Venus", 0, 7},
                                                           {"Earth", 1, 10},
                                                           {"Mars", 2, 15},
                                                           {"Jupiter", 95, 52},
                                                           {"Saturn", 146, 95},
                                                           {"Uranus", 28, 192},
                                                           {"Neptune", 16, 301}}};

inline constexpr reloco::array<string_view, 3> sizes{{"~S~mall", "~M~edium", "~L~arge"}};
inline constexpr reloco::array<string_view, 6> fruits{{"apple", "banana", "cherry", "kiwi", "mango", "plum"}};
inline constexpr reloco::array<string_view, 12> planets{{"Mercury", "Venus", "Earth", "Mars", "Jupiter", "Saturn",
                                                         "Uranus", "Neptune", "Ceres", "Pluto", "Eris", "Haumea"}};

// What the terminal page shows first: colours, attributes, line drawing and wide characters, drawn by structo's
// vt100_terminal from ordinary escape sequences.
inline constexpr string_view terminal_banner =
    "\x1b[1mmicroview terminal_view\x1b[0m (structo vt100_terminal); typing echoes locally.\r\n"
    "16 colours: \x1b[30;47m 0 \x1b[0m\x1b[41m 1 \x1b[42m 2 \x1b[43m 3 \x1b[44m 4 \x1b[45m 5 \x1b[46m 6 "
    "\x1b[30;47m 7 \x1b[0m\x1b[100m 8 \x1b[101m 9 \x1b[102m10 \x1b[103m11 \x1b[104m12 \x1b[105m13 "
    "\x1b[106m14 \x1b[30;107m15 \x1b[0m\r\n"
    "256 colours: \x1b[48;5;196m  \x1b[48;5;202m  \x1b[48;5;208m  \x1b[48;5;214m  \x1b[48;5;220m  "
    "\x1b[48;5;46m  \x1b[48;5;51m  \x1b[48;5;21m  \x1b[48;5;93m  \x1b[48;5;201m  \x1b[48;5;240m  "
    "\x1b[48;5;250m  \x1b[0m\r\n"
    "RGB: \x1b[38;2;255;100;0mor\x1b[38;2;200;150;0man\x1b[38;2;150;200;0mge \x1b[38;2;0;200;150mto "
    "\x1b[38;2;0;100;255mblue\x1b[0m\r\n"
    "Attributes: \x1b[1mbold\x1b[0m \x1b[2mdim\x1b[0m \x1b[3mitalic\x1b[0m \x1b[4munderline\x1b[0m "
    "\x1b[7mreverse\x1b[0m \x1b[9mstrike\x1b[0m\r\n"
    "Lines: \x1b(0lqqwqqk x x mqqvqqj\x1b(B  Unicode: \xe2\x94\x8c\xe2\x94\x80\xe2\x94\x90 "
    "\xe2\x96\x91\xe2\x96\x92\xe2\x96\x93  wide: \xe4\xb8\xad\xe6\x96\x87\r\n"
    "\r\n$ ";

/** @brief The gallery: one window with a tab page per kind of control. */
class gallery_app : public application {
public:
  explicit gallery_app(backend &out RELOCO_LIFETIMEBOUND) noexcept : application(out) {
    set_menu_bar(bar);
    set_key_bindings(key_table.as_span());
    set_palette(palette_entries.as_span());
    status().set_text("~Alt+X~ Exit ~F1~ Help ~F10~ Menu ~Ctrl+P~ Commands ~Ctrl+G~ Jump ~Ctrl+PgUp/PgDn~ Pages "
                      "~F9~ Theme");

    // Buttons and choices.
    buttons.insert(press);
    buttons.insert(presses);
    buttons.insert(bold);
    buttons.insert(italic);
    buttons.insert(size_label);
    buttons.insert(size);
    buttons.insert(about_text);
    buttons.focus(press);
    // Input.
    name.set_undo_buffer(name_undo_.as_span());
    name_label.set_link(name); // Alt with a label's letter focuses its field
    phone_label.set_link(phone);
    age_label.set_link(age);
    fruit_label.set_link(fruit);
    count_label.set_link(count);
    size_label.set_link(size);
    level_label.set_link(level);
    input.insert(name_label);
    input.insert(name);
    input.insert(phone_label);
    phone.set_validator(phone_picture);
    input.insert(phone);
    input.insert(age_label);
    age.set_validator(age_range);
    input.insert(age);
    input.insert(fruit_label);
    fruit.set_items(fruits.as_span());
    input.insert(fruit);
    input.insert(count_label);
    input.insert(count);
    input.insert(input_hint);
    // Lists, side by side in a splitter.
    lists.set_help_context(help_lists);
    lists.insert(lists_hint);
    planet_list.set_items(planets.as_span());
    lists_split.set_panes(planet_list, tree);
    lists_split.set_position(24);
    lists.insert(lists_split);
    // Text.
    (void)notes.set_text("A text editor: arrows, Home/End, PgUp/PgDn.\n"
                         "Shift+arrows select; Ctrl+X/C/V cut, copy and paste;\n"
                         "a right click opens the clipboard menu. Ctrl+Z undoes a word at a time and Ctrl+Y redoes. "
                         "Long lines like this one wrap at spaces to fit the view instead of scrolling sideways, "
                         "and Up and Down move by row.\n\n"
                         "Box drawing: \xe2\x94\x8c\xe2\x94\x80\xe2\x94\xac\xe2\x94\x80\xe2\x94\x90  "
                         "wide: \xe4\xb8\xad\xe6\x96\x87  Polish: \xc5\xbc\xc3\xb3\xc5\x82w\n");
    notes.set_undo_allocator(reloco::default_allocator(), 64 * 1024);
    notes.set_word_wrap(true);
    notes.set_line_numbers(true);
    notes.set_highlighter(
        [](std::size_t, string_view line, highlight_sink &marks) noexcept { mark_keys(line, marks); });
    text.set_help_context(help_text);
    notes.set_scroll_bars(reloco::nullopt, notes_bar);
    text.insert(notes);
    text.insert(notes_bar);
    // Data: a table and a dashboard.
    data.set_help_context(help_data);
    for (std::size_t i = 0; i < order_.size(); ++i) {
      order_[i] = i;
    }
    planet_table.set_row_count(planet_rows.size());
    data.insert(planet_table);
    cpu.set_range(0, 100);
    cpu.set_thresholds(70, 90);
    cpu.set_unit("%");
    disk.set_range(0, 100);
    disk.set_thresholds(80, 95);
    disk.set_unit("%");
    disk.set_value(83);
    load.set_range(0, 100);
    data.insert(cpu);
    data.insert(disk);
    data.insert(load_label);
    data.insert(load);
    data.insert(traffic);
    data.insert(events_log);
    events_log.append("gallery started");
    // Form.
    settings.set_help_context(help_form);
    port.set_validator(port_range);
    settings_form.add(host_row, host);
    settings_form.add(port_row, port);
    settings_form.add(user_row, user);
    settings.insert(settings_form);
    settings.insert(apply);
    settings.insert(applied);
    // Progress.
    level.set_change_command(level_command);
    progress.insert(level_label);
    progress.insert(level);
    progress.insert(level_bar);
    progress.insert(busy_label);
    busy.set_busy(true);
    progress.insert(busy);
    progress.insert(progress_hint);
    progress.insert(uptime);
    // Terminal.
    term.set_passthrough([](const event &e) noexcept {
      return e.is_key(key::f9) || e.is_key(key::f10) || e.is_key(key::page_up, modifiers::ctrl) ||
             e.is_key(key::page_down, modifiers::ctrl) || e.is_char(U'x', modifiers::alt);
    });
    term.write(terminal_banner);
    terminal.insert(term);
    // Widgets: an outline with columns, shaped inputs, bytes and a diff.
    file_tree.set_tooltip("+ and - open and close; Right and Left too, in the first column");
    for (std::size_t i = 0; i < hex_data_.size(); ++i) {
      hex_data_[i] = i < hex_text.size() ? static_cast<std::uint8_t>(hex_text[i]) : static_cast<std::uint8_t>(i);
    }
    hex_bytes.set_base_address(0x2000'0000);
    hex_bytes.set_tooltip("Type hex digits; Ctrl+T for the text column; Ctrl+Z undoes");
    (void)changes.set_texts(diff_before, diff_after);
    changes.set_tooltip("n and p: the next and previous change");
    date_tag.set_link(date_field);
    phone_tag.set_link(phone_field);
    address_tag.set_link(address_field);
    widgets.insert(file_tree);
    widgets.insert(date_tag);
    widgets.insert(date_field);
    widgets.insert(phone_tag);
    widgets.insert(phone_field);
    widgets.insert(address_tag);
    widgets.insert(address_field);
    widgets.insert(hex_bytes);
    widgets.insert(changes);
    press.set_tooltip("Counts the presses");
    // Dialogs and menus.
    dialogs.insert(notice);
    dialogs.insert(question);
    dialogs.insert(menu_button);
    dialogs.insert(open);
    dialogs.insert(date_button);
    dialogs.insert(colour_button);
    dialogs.insert(toast_button);
    dialogs.insert(outcome);

    tabs.add_page(buttons);
    tabs.add_page(input);
    tabs.add_page(lists);
    tabs.add_page(text);
    tabs.add_page(data);
    tabs.add_page(settings);
    tabs.add_page(progress);
    tabs.add_page(terminal);
    tabs.add_page(widgets);
    tabs.add_page(dialogs);
    main.insert(tabs);
    main.set_help_context(help_contents);
    desktop().insert(main);

    // The handlers reach the gallery through a raw pointer, as its members hold them (Rust: Pin + Drop).
    RELOCO_UNSAFE("the gallery does not move (application deletes its moves), and the views and timer holding these "
                  "handlers are its members, so they die with it") {
      gallery_app *const self = this;
      planet_table.on_cell([self](std::size_t row, std::size_t col, const reloco::sink &cell) noexcept {
        self->write_cell(row, col, cell);
      });
      planet_table.on_sort([self](std::size_t col, bool ascending) noexcept { self->sort_planets(col, ascending); });
      tick_.on_expiry([self]() noexcept { self->tick(); });
      host_row.check([self](string_view &message) noexcept {
        message = self->host.text()->empty() ? string_view("Give a host name.") : string_view{};
      });
      port_row.check([self](string_view &message) noexcept {
        message = self->port.text()->empty() ? string_view("Give a port, 1-65535.") : string_view{};
      });
      term.on_send([self](string_view bytes) noexcept { self->echo(bytes); });
      file_tree.on_cell([self](std::size_t node, std::size_t column, const reloco::sink &cell) noexcept {
        if (column == 1 && self->file_sizes_[node] > 0) {
          microfmt::format_to(cell, "{}", self->file_sizes_[node]);
        } else if (column == 0) {
          cell.write(self->file_nodes_[node].text);
        }
      });
    }
    (void)tick_.start(500, true);
  }

protected:
  void handle_unhandled(event &e) const noexcept override {
    if (e.is_key(key::f9)) {
      e.clear();
      pick_theme((theme_index_.get() + 1) % builtin_themes.size());
      return;
    }
    if (e.kind != event_kind::command) {
      application::handle_unhandled(e);
      return;
    }
    const command_id c = e.command;
    if (c >= theme_command && c < theme_command + builtin_themes.size()) {
      e.clear();
      pick_theme(c - theme_command);
    } else if (c == press_command) {
      e.clear();
      press_count_.set(press_count_.get() + 1);
      presses.set_text(press_count_.get() == 1 ? "Pressed once." : "Pressed again.");
    } else if (c == level_command) {
      e.clear();
      level_bar.set_value(level.value());
    } else if (c == notice_command || c == about_command) {
      e.clear();
      // show, not message_box (which runs a nested loop): under the reactor driver a modal answers by callback.
      box.show(*this, "About", "microview: a small Turbo Vision-style TUI on reloco, microfmt and structo.",
               message_buttons::ok, [](command_id) noexcept {});
    } else if (c == question_command) {
      e.clear();
      box.show(*this, "Question", "Do you like it?", message_buttons::yes_no_cancel,
               [this](command_id answer) noexcept {
                 outcome.set_text(answer == commands::yes  ? "You said yes."
                                  : answer == commands::no ? "You said no."
                                                           : "You cancelled.");
               });
    } else if (c >= choice_command && c < choice_command + choices.size()) {
      e.clear();
      outcome.set_text(choices[c - choice_command]);
    } else if (c == popup_command) {
      e.clear();
      open_popup_menu();
    } else if (c == open_command) {
      e.clear();
      open_file();
    } else if (c == toast_command) {
      e.clear();
      note.show("A toast: it goes by itself.");
    } else if (c == date_command) {
      e.clear();
      application::open(when, [this](command_id answer) noexcept {
        if (answer == commands::ok) {
          const date d = when.picker().date();
          detail::dialogs::fixed_text<32> picked{};
          microfmt::format_to(picked.as_sink(), "Picked {}-{:02}-{:02}.", d.year, d.month, d.day);
          outcome.set_text(picked.view()); // copied
        }
      });
    } else if (c == colour_command) {
      e.clear();
      application::open(shade, [this](command_id answer) noexcept {
        if (answer == commands::ok) {
          outcome.set_text("Picked a colour.");
        }
      });
    } else if (c == apply_command) {
      e.clear();
      applied.set_text(settings_form.validate() ? "Applied." : "");
    } else {
      application::handle_unhandled(e);
    }
  }

#if MICROVIEW_HAS_PTY
public:
  /**
   * @brief Runs @p shell (or `/bin/sh`) on the Terminal page instead of the local echo; false if it cannot start.
   * When the shell exits the page says so and echoes again.
   */
  bool start_shell(string_view shell) noexcept {
    const reloco::array<string_view, 1> argv{{shell.empty() ? string_view("/bin/sh") : shell}}; // the session copies it
    if (!session_.start(argv.as_span())) {
      return false;
    }
    term.reset();
    // Pin + Drop, as in the constructor: the session is a member of the gallery, which does not move.
    RELOCO_UNSAFE("the gallery does not move, and session_ and term, which hold these handlers, die with it") {
      gallery_app *const self = this;
      session_.on_exit([self](int) noexcept {
        self->term.write("\r\n\x1b[1m[the shell exited; typing echoes locally]\x1b[0m\r\n$ ");
        self->term.on_send([self](string_view bytes) noexcept { self->echo(bytes); });
      });
    }
    return true;
  }
#endif

private:
  // Marks key names ("Ctrl+X", "Shift+arrows") in a line of the editor.
  static void mark_keys(string_view line, highlight_sink &out) noexcept {
    for (std::size_t i = 0; i < line.size(); ++i) {
      const string_view rest = line.substr(i);
      if (rest.substr(0, 5) != "Ctrl+" && rest.substr(0, 6) != "Shift+") {
        continue;
      }
      std::size_t end = i;
      while (end < line.size() && line[end] != ' ' && line[end] != ',' && line[end] != ';' && line[end] != '.') {
        ++end;
      }
      (void)out.mark(i, end, color::yellow(), attr::bold);
      i = end;
    }
  }

  void write_cell(std::size_t row, std::size_t col, const reloco::sink &out) const noexcept {
    const planet_row &p = planet_rows[order_[row]];
    if (col == 0) {
      out.write(p.name);
    } else if (col == 1) {
      microfmt::format_to(out, "{}", p.moons);
    } else {
      microfmt::format_to(out, "{}.{}", p.au_tenths / 10, p.au_tenths % 10);
    }
  }

  void sort_planets(std::size_t col, bool ascending) noexcept {
    const auto key = [col](std::size_t i) noexcept {
      const planet_row &p = planet_rows[i];
      return col == 1 ? p.moons : (col == 2 ? p.au_tenths : static_cast<int>(p.name[0]));
    };
    for (std::size_t i = 1; i < order_.size(); ++i) { // insertion sort: eight rows
      for (std::size_t j = i; j > 0; --j) {
        const bool swap = ascending ? key(order_[j - 1]) > key(order_[j]) : key(order_[j - 1]) < key(order_[j]);
        if (!swap) {
          break;
        }
        const std::size_t t = order_[j - 1];
        order_[j - 1] = order_[j];
        order_[j] = t;
      }
    }
    planet_table.invalidate();
  }

  // The dashboard's made-up readings, twice a second.
  void tick() noexcept {
    seed_ = seed_ * 1103515245U + 12345U;
    const std::int64_t now = cpu.value() + next_random(31) - 15;
    cpu.set_value(now < 0 ? 0 : (now > 100 ? 100 : now));
    load.push(cpu.value());
    traffic_bars_[0].value = next_random(200);
    traffic_bars_[1].value = next_random(80);
    traffic_bars_[2].value = next_random(5);
    traffic.invalidate();
    if (cpu.value() >= 90) {
      events_log.append("cpu above 90%", log_level::error);
    } else if (cpu.value() >= 70 && next_random(4) == 0) {
      events_log.append("cpu busy", log_level::warning);
    } else if (next_random(10) == 0) {
      events_log.append("heartbeat", log_level::debug);
    }
  }

  // A made-up reading below @p n (a linear congruential generator).
  [[nodiscard]] std::int64_t next_random(std::uint32_t n) noexcept {
    seed_ = seed_ * 1103515245U + 12345U;
    return static_cast<std::int64_t>((seed_ >> 16U) % n);
  }

  void pick_theme(std::size_t i) const noexcept {
    theme_index_.set(i);
    set_theme(builtin_themes[i].colors);
  }

  // The terminal page has no program behind it: what is typed comes back, as a terminal in local echo would.
  void echo(string_view bytes) const noexcept {
    for (std::size_t i = 0; i < bytes.size(); ++i) {
      const char ch = bytes[i];
      if (ch == '\r') {
        term.write("\r\n$ ");
      } else if (ch == '\x7f' || ch == '\b') {
        term.write("\b \b");
      } else if (ch == '\x1b') {
        return; // keys sent as sequences: not echoed
      } else {
        term.write(string_view(&bytes[i], 1));
      }
    }
  }

  void open_file() const noexcept {
#if MICROVIEW_HAS_FILE_DIALOG
    if (file_picker.set_directory(".")) {
      application::open(file_picker, [this](command_id c) noexcept {
        outcome.set_text(c == commands::ok ? *file_picker.selected_path() : string_view("No file picked."));
      });
    }
#else
    outcome.set_text("No file dialog on this platform.");
#endif
  }

public:
  /** @brief Shows @p status_text on the Progress page (the reactor demo's uptime). */
  void show_status(string_view status_text) const noexcept { uptime.set_text(status_text); }

private:
  // A popup menu below the Menu button; the picked item's command comes back here.
  void open_popup_menu() const noexcept {
    const point at = menu_button.screen_origin();
    (void)open_menu(popup_items.as_span(), {at.x, at.y + 2}, [this](command_id c) noexcept {
      if (c != 0) {
        event picked = event::make_command(c);
        handle_unhandled(picked);
      }
    });
  }

  reloco::cell<std::size_t> theme_index_{0};
  reloco::cell<int> press_count_{0};

  menu_bar bar{{}, menus.as_span()};
  window main{{0, 0, 78, 21}, "microview gallery"};
  tab_view tabs{{1, 1, 76, 19}};

  tab_page buttons{"~B~uttons"};
  button press{{2, 1, 14, 2}, "Pre~s~s me", press_command};
  label presses{{18, 1, 30, 1}, ""};
  check_box bold{{2, 4, 20, 1}, "B~o~ld", true};
  check_box italic{{2, 5, 20, 1}, "Itali~c~"};
  label size_label{{26, 4, 10, 1}, "Si~z~e:"};
  radio_buttons size{{26, 5, 16, 3}, sizes.as_span(), 1};
  static_text about_text{{2, 9, 70, 4},
                         "Buttons send commands; check boxes and radio buttons keep a choice. Space or a click "
                         "toggles them, Alt with the highlighted letter jumps to one, Tab moves on."};

  tab_page input{"~I~nput"};
  label name_label{{2, 1, 12, 1}, "~N~ame:"};
  reloco::array<char, 64> name_storage_{};
  reloco::array<char, 256> name_undo_{};
  input_line name{{16, 1, 30, 1}, name_storage_.as_span()};
  label phone_label{{2, 3, 12, 1}, "Ph~o~ne:"};
  picture_validator phone_picture{"###-###-###"};
  reloco::array<char, 16> phone_storage_{};
  input_line phone{{16, 3, 14, 1}, phone_storage_.as_span()};
  label age_label{{2, 5, 12, 1}, "A~g~e:"};
  range_validator age_range{0, 150};
  reloco::array<char, 8> age_storage_{};
  input_line age{{16, 5, 8, 1}, age_storage_.as_span()};
  label fruit_label{{2, 7, 12, 1}, "Fr~u~it:"};
  reloco::array<char, 32> fruit_storage_{};
  combo_box fruit{{16, 7, 20, 1}, fruit_storage_.as_span()};
  label count_label{{2, 9, 12, 1}, "~C~ount:"};
  spin_box count{{16, 9, 10, 1}, 0, 99, 1};
  static_text input_hint{{2, 11, 70, 3},
                         "Phone takes digits in the shape ###-###-###, Age only 0-150. The combo box opens its "
                         "list with Alt+Down; the spin box steps with Up/Down."};

  tab_page lists{"~L~ists"};
  label lists_hint{{2, 0, 70, 1}, "Type to jump to an item. Drag the divider, or Alt+Shift+Left/Right."};
  splitter lists_split{{2, 1, 70, 12}, box_direction::row};
  list_box planet_list{{}};
  reloco::array<tree_node, 10> tree_nodes_{{{"microview", 0, true},
                                            {"views", 1, true},
                                            {"controls.hpp", 2},
                                            {"terminal.hpp", 2},
                                            {"backends", 1, false},
                                            {"ansi_backend.hpp", 2},
                                            {"structo_console.hpp", 2},
                                            {"structo", 0, true},
                                            {"vt100.hpp", 1},
                                            {"console_ref.hpp", 1}}};
  tree_view tree{{}, tree_nodes_.as_span()};

  tab_page text{"~T~ext"};
  reloco::array<char, 2048> notes_storage_{};
  scroll_bar notes_bar{{71, 0, 1, 14}}; // before notes, which keeps it
  editor notes{{1, 0, 70, 14}, notes_storage_.as_span()};

  tab_page data{"D~a~ta"};
  reloco::array<table_column, 3> planet_columns_{
      {{"Planet", 10}, {"Moons", 7, text_align::right}, {"AU", 7, text_align::right}}};
  table_view planet_table{{1, 0, 30, 14}, planet_columns_.as_span()};
  reloco::array<std::size_t, planet_rows.size()> order_{};
  gauge cpu{{33, 0, 38, 1}, "CPU "};
  gauge disk{{33, 1, 38, 1}, "Disk"};
  label load_label{{33, 3, 38, 1}, "CPU, last minute:"};
  reloco::array<std::int64_t, 38> load_samples_{};
  sparkline load{{33, 4, 38, 2}, load_samples_.as_span()};
  reloco::array<microview::bar, 3> traffic_bars_{{{"rx", 120}, {"tx", 45}, {"drop", 2}}};
  bar_chart traffic{{33, 7, 38, 3}, traffic_bars_.as_span()};
  reloco::array<char, 2048> log_bytes_{};
  log_view events_log{{33, 11, 38, 3}, log_bytes_.as_span()};
  view_timer tick_{data};
  std::uint32_t seed_{1};

  tab_page settings{"For~m~"};
  form settings_form{{2, 1, 50, 8}};
  form_field host_row{"~H~ost:"};
  reloco::array<char, 64> host_storage_{};
  input_line host{{}, host_storage_.as_span()};
  form_field port_row{"P~o~rt:"};
  range_validator port_range{1, 65535};
  reloco::array<char, 8> port_storage_{};
  input_line port{{}, port_storage_.as_span()};
  form_field user_row{"~U~ser name:"};
  reloco::array<char, 32> user_storage_{};
  input_line user{{}, user_storage_.as_span()};
  button apply{{2, 10, 12, 2}, "A~p~ply", apply_command};
  label applied{{16, 10, 30, 1}, ""};

  tab_page progress{"~P~rogress"};
  label level_label{{2, 1, 12, 1}, "Le~v~el:"};
  spin_box level{{14, 1, 10, 1}, 0, 100, 10};
  progress_bar level_bar{{26, 1, 40, 1}};
  label busy_label{{2, 3, 12, 1}, "Busy:"};
  progress_bar busy{{14, 3, 52, 1}};
  copied_text uptime{{2, 8, 40, 1}}; // a copy: the reactor formats each tick in a buffer of its own
  static_text progress_hint{{2, 5, 70, 2}, "The level bar follows the spin box; the busy bar runs on a view timer."};

  tab_page terminal{"Te~r~minal"};
  terminal_view term{{1, 0, 72, 15}};
#if MICROVIEW_HAS_PTY
  terminal_session session_{term};
#endif

  static constexpr string_view hex_text = "microview hex view: bytes as hex and text, edited in place.";
  tab_page widgets{"~W~idgets"};
  reloco::array<tree_node, 7> file_nodes_{{{"include", 0, true},
                                           {"microview", 1, true},
                                           {"view.hpp", 2},
                                           {"view.ipp", 2},
                                           {"tests", 0},
                                           {"test_views.cpp", 1},
                                           {"README.md", 0}}};
  reloco::array<int, 7> file_sizes_{{0, 0, 18432, 12288, 0, 20480, 9216}};
  reloco::array<table_column, 2> file_columns_{{{"Name", 22}, {"Size", 8, text_align::right}}};
  tree_table file_tree{{1, 1, 33, 8}, file_columns_.as_span(), file_nodes_.as_span()};
  reloco::array<char, 10> date_text_{};
  reloco::array<char, 14> phone_text_{};
  reloco::array<char, 15> address_text_{};
  label date_tag{{37, 1, 9, 1}, "D~a~te:"};
  masked_input date_field{{47, 1, 13, 1}, "9999-99-99", date_text_.as_span()};
  label phone_tag{{37, 3, 9, 1}, "P~h~one:"};
  masked_input phone_field{{47, 3, 17, 1}, "(999) 999-9999", phone_text_.as_span()};
  label address_tag{{37, 5, 9, 1}, "~I~P:"};
  masked_input address_field{{47, 5, 18, 1}, "999.999.999.999", address_text_.as_span()};
  reloco::array<std::uint8_t, 96> hex_data_{};
  hex_view hex_bytes{{1, 10, 44, 6}, hex_data_.as_span()};
  diff_view changes{{46, 10, 27, 6}};

  tab_page dialogs{"~D~ialogs"};
  button notice{{2, 1, 16, 2}, "~M~essage...", notice_command};
  button question{{20, 1, 16, 2}, "~Q~uestion...", question_command};
  button menu_button{{38, 1, 14, 2}, "Me~n~u...", popup_command};
  button open{{54, 1, 14, 2}, "~O~pen...", open_command};
  button date_button{{2, 4, 16, 2}, "Dat~e~...", date_command};
  button colour_button{{20, 4, 16, 2}, "Co~l~our...", colour_command};
  button toast_button{{38, 4, 14, 2}, "Toa~s~t", toast_command};
  copied_text outcome{{2, 7, 66, 1}};
  date_dialog when{"Pick a date"};
  color_dialog shade{"Pick a colour"};
  toast note{*this};
  help_system help_{*this, help_topics.as_span()};

  message_box_dialog box; // both message boxes, one at a time
#if MICROVIEW_HAS_FILE_DIALOG
  file_dialog file_picker{"Open a file"};
#endif
};

} // namespace gallery
