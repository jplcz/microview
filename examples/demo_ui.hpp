// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#pragma once

// The same little UI on every backend: three windows, one with live text drawn through microfmt.

#include <microview/application.hpp>
#include <microview/file_dialog.hpp>
#include <microview/views/controls.hpp>
#include <microview/views/dialog.hpp>
#include <microview/views/editor.hpp>
#include <microview/views/progress.hpp>
#include <microview/views/window.hpp>

namespace demo {

using namespace microview;

/** @brief Shows the last key or mouse event it saw. */
class event_view : public view {
public:
  explicit event_view(rect r) noexcept : view(r) { set_focusable(true); }

  void draw(canvas &c) const noexcept override {
    const style &st = c.colors().window_body;
    c.fill(c.bounds(), U' ', st);
    (void)c.print({0, 0}, st, "events seen: {}", count_.get());
    const event last = last_.get();
    if (last.kind == event_kind::mouse) {
      (void)c.print({0, 1}, st, "mouse at {},{} button {}", last.pos.x, last.pos.y, static_cast<int>(last.button));
    } else if (last.kind == event_kind::key && last.code == key::character) {
      const reloco::utf8_encoded e = reloco::encode_utf8(last.ch);
      (void)c.print({0, 1}, st, "char '{}' mods {}", e.view(), static_cast<int>(last.mods));
    } else if (last.kind == event_kind::key) {
      (void)c.print({0, 1}, st, "key {} mods {}", static_cast<int>(last.code), static_cast<int>(last.mods));
    }
  }

  void handle_event(event &e) const noexcept override {
    if (e.kind == event_kind::key || e.kind == event_kind::mouse) {
      last_.set(e);
      count_.set(count_.get() + 1);
      invalidate();
    }
  }

private:
  reloco::cell<event> last_{};
  reloco::cell<int> count_{0};
};

inline constexpr command_id ask_command = commands::user_commands + 1;
inline constexpr command_id percent_command = commands::user_commands + 2;
inline constexpr command_id open_command = commands::user_commands + 3;

/** @brief The demo: two windows, and a button that opens a modal dialog. */
class demo_app : public application {
public:
  explicit demo_app(backend &out) noexcept : application(out) {
    status().set_text("~Alt+X~ Exit  ~F6~ Next  ~Ctrl+W~ Close  ~F9~ Theme");
    about.insert(line1);
    about.insert(line2);
    about.insert(line3);
    about.insert(line4);
    about.insert(answer);
    about.insert(ask);
    about.insert(clock);
    events.insert(input);
    tools.insert(percent);
    tools.insert(progress);
    tools.insert(notes);
    tools.insert(open);
    tools.insert(picked);
    busy.set_busy(true);
    tools.insert(busy);
    tools.focus(notes);
    percent.set_change_command(percent_command);
    (void)notes.set_text("Notes: Shift+arrows select,\nright-click for the clipboard.");
    desktop().insert(tools); // first, so it starts at the back
    desktop().insert(about);
    desktop().insert(events);

    question.insert(name_label);
    question.insert(name);
    question.insert(remember);
    question.insert(ok);
    question.insert(cancel);
    question.focus(name);
    question.set_default_command(commands::ok);
  }

protected:
  void handle_unhandled(event &e) const noexcept override {
    if (e.is_key(key::f9)) {
      e.clear();
      theme_index_.set((theme_index_.get() + 1) % builtin_themes.size());
      set_theme(builtin_themes[theme_index_.get()].colors);
      return;
    }
    if (e.is_command(ask_command)) {
      e.clear();
      // open, not exec: the answer comes to the callback, so this works under the reactor driver too.
      application::open(question, [this](command_id c) noexcept { answered(c == commands::ok); });
      return;
    }
    if (e.is_command(percent_command)) {
      e.clear();
      progress.set_value(percent.value());
      return;
    }
#if MICROVIEW_HAS_FILE_DIALOG
    if (e.is_command(open_command)) {
      e.clear();
      if (open_dialog.set_directory(".")) {
        application::open(open_dialog, [this](command_id c) noexcept {
          if (c == commands::ok) {
            picked.set_text(*open_dialog.selected_path());
          }
        });
      }
      return;
    }
#endif
    application::handle_unhandled(e);
  }

private:
  reloco::cell<std::size_t> theme_index_{0};

public:
  /** @brief Shows @p text in the About window (the reactor demo's clock). */
  void show_status(string_view text) const noexcept { clock.set_text(text); }

private:
  void answered(bool accepted) const noexcept {
    reloco::array<char, 96> reply{};
    std::size_t len = 0;
    const auto append = [&reply, &len](string_view s) noexcept {
      for (std::size_t i = 0; i < s.size() && len < reply.size(); ++i) {
        reply[len++] = s[i];
      }
    };
    append(accepted ? "Hello, " : "Cancelled");
    if (accepted) {
      append(*name.text());
      append(remember.checked() ? " (remembered)" : "");
    }
    answer.set_text(string_view(reply.data(), len)); // copied
  }

  window about{{3, 2, 44, 12}, "About microview"};
  label line1{{2, 2, 40, 1}, "A small Turbo Vision-style TUI."};
  label line2{{2, 3, 40, 1}, "Drag a title bar; F6 next window;"};
  label line3{{2, 4, 40, 1}, "Ctrl+W closes; Alt+X or Ctrl+Q quits."};
  label line4{{2, 5, 40, 1}, "Box drawing: ┌─┬─┐ ░▒▓█  wide: 中文"};
  copied_text answer{{2, 7, 40, 1}};
  button ask{{2, 9, 12, 2}, "~A~sk...", ask_command};
  copied_text clock{{2, 6, 40, 1}}; // a copy: the reactor formats each tick in a buffer of its own
  window events{{30, 9, 36, 6}, "Events"};
  event_view input{{2, 2, 32, 2}};

  window tools{{48, 1, 32, 8}, "Tools"};
  spin_box percent{{1, 1, 9, 1}, 0, 100, 5};
  progress_bar progress{{11, 1, 19, 1}};
  reloco::array<char, 512> notes_storage_{};
  editor notes{{1, 2, 29, 3}, notes_storage_.as_span()};
  button open{{1, 5, 12, 2}, "~O~pen...", open_command};
  copied_text picked{{14, 5, 16, 1}};
  progress_bar busy{{14, 6, 16, 1}}; // animated by a view_timer, under either loop
#if MICROVIEW_HAS_FILE_DIALOG
  file_dialog open_dialog{"Open a file"};
#endif

  dialog question{{0, 0, 40, 10}, "Who are you?"};
  label name_label{{3, 2, 10, 1}, "~N~ame:"};
  reloco::array<char, 64> name_storage_{};
  input_line name{{10, 2, 26, 1}, name_storage_.as_span()};
  check_box remember{{3, 4, 30, 1}, "~R~emember me"};
  button ok{{8, 7, 10, 2}, "O~K~", commands::ok};
  button cancel{{21, 7, 12, 2}, "~C~ancel", commands::cancel};
};

} // namespace demo
