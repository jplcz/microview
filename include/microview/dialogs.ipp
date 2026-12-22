// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#pragma once

#include "dialogs.hpp"

#include <microfmt/microfmt.hpp>

namespace microview {

namespace detail::dialogs {

// Rows of the find dialog: with or without the replace field.
[[nodiscard]] constexpr int options_row(bool with_replace) noexcept { return with_replace ? 6 : 4; }

} // namespace detail::dialogs

MICROVIEW_INLINE find_replace_dialog::find_replace_dialog(const editor &target, bool with_replace) noexcept
    : dialog({0, 0, 56, detail::dialogs::options_row(with_replace) + 7}, with_replace ? "Replace" : "Find"),
      target_(target), find_label_({2, 2, 10, 1}, "~F~ind:"),
      find_({12, 2, 41, 1}, reloco::span<char>(find_bytes_.data(), find_bytes_.size())),
      replace_label_({2, 4, 10, 1}, "~R~eplace:"),
      replace_({12, 4, 41, 1}, reloco::span<char>(replace_bytes_.data(), replace_bytes_.size())),
      match_case_({2, detail::dialogs::options_row(with_replace), 24, 1}, "~C~ase sensitive"),
      whole_words_({28, detail::dialogs::options_row(with_replace), 24, 1}, "~W~hole words"),
      backwards_({2, detail::dialogs::options_row(with_replace) + 1, 24, 1}, "~B~ackwards"),
      status_({2, detail::dialogs::options_row(with_replace) + 2, 50, 1}, {}),
      find_next_({2, detail::dialogs::options_row(with_replace) + 4, 12, 2}, "Find ~n~ext",
                 detail::dialogs::find_next_command),
      replace_one_({15, detail::dialogs::options_row(with_replace) + 4, 12, 2}, "Re~p~lace",
                   detail::dialogs::replace_command),
      replace_all_({28, detail::dialogs::options_row(with_replace) + 4, 13, 2}, "Replace ~a~ll",
                   detail::dialogs::replace_all_command),
      close_({42, detail::dialogs::options_row(with_replace) + 4, 11, 2}, "Close", commands::cancel) {
  find_label_.set_link(find_);
  replace_label_.set_link(replace_);
  insert(find_label_);
  insert(find_);
  if (with_replace) {
    insert(replace_label_);
    insert(replace_);
  }
  insert(match_case_);
  insert(whole_words_);
  insert(backwards_);
  insert(status_);
  insert(find_next_);
  if (with_replace) {
    insert(replace_one_);
    insert(replace_all_);
  } else {
    close_.set_bounds({15, detail::dialogs::options_row(with_replace) + 4, 11, 2});
  }
  insert(close_);
  focus(find_);
  set_default_command(detail::dialogs::find_next_command);
}

MICROVIEW_INLINE find_options find_replace_dialog::options() const noexcept {
  find_options o;
  o.match_case = match_case_.checked();
  o.whole_words = whole_words_.checked();
  o.backwards = backwards_.checked();
  return o;
}

MICROVIEW_INLINE void find_replace_dialog::say(string_view text) const noexcept {
  {
    const auto message = message_.borrow_mut();
    message->assign(text);
  }
  status_.set_text(text); // a copy: message_ changes in its cell
}

MICROVIEW_INLINE void find_replace_dialog::handle_event(event &e) const noexcept {
  dialog::handle_event(e);
  if (e.kind != event_kind::command) {
    return;
  }
  if (e.command == detail::dialogs::find_next_command) {
    e.clear();
    const bool found = find_.text()->empty() || target_.find_next(*find_.text(), options());
    say(found ? string_view() : string_view("Not found"));
  } else if (e.command == detail::dialogs::replace_command) {
    e.clear();
    const bool found = find_.text()->empty() || target_.replace_next(*find_.text(), *replace_.text(), options());
    say(found ? string_view() : string_view("No more found"));
  } else if (e.command == detail::dialogs::replace_all_command) {
    e.clear();
    const std::size_t n = find_.text()->empty() ? 0 : target_.replace_all(*find_.text(), *replace_.text(), options());
    detail::dialogs::fixed_text<40> text;
    microfmt::format_to(text.as_sink(), "{} replaced", n);
    say(text.view());
  }
}

MICROVIEW_INLINE void date_picker::set_date(microview::date d) const noexcept {
  d.month = d.month < 1 ? 1 : (d.month > 12 ? 12 : d.month);
  const int last = days_in_month(d.year, d.month);
  d.day = d.day < 1 ? 1 : (d.day > last ? last : d.day);
  if (d != date_.get()) {
    date_.set(d);
    invalidate();
  }
}

MICROVIEW_INLINE void date_picker::move_days(int days) const noexcept {
  set_date(civil_from_days(days_from_civil(date_.get()) + days));
}

MICROVIEW_INLINE void date_picker::draw(canvas &c) const noexcept {
  constexpr reloco::array<string_view, 12> months{{"January", "February", "March", "April", "May", "June", "July",
                                                   "August", "September", "October", "November", "December"}};
  const theme &t = c.colors();
  const style &body = t.list;
  const style &head = t.status;
  c.fill(c.bounds(), U' ', body);
  c.fill({0, 0, 20, 1}, U' ', head);
  detail::dialogs::fixed_text<24> title;
  microfmt::format_to(title.as_sink(), "{} {}", months[reloco::checked_cast<std::size_t>(date_.get().month - 1).unwrap_or(0)],
                      date_.get().year);
  (void)c.put({0, 0}, U'◄', head);
  (void)c.put({19, 0}, U'►', head);
  (void)c.text({(20 - text_width(title.view())) / 2, 0}, title.view(), head);
  const string_view names = sunday_first_.get() ? string_view("Su Mo Tu We Th Fr Sa") : string_view("Mo Tu We Th Fr Sa Su");
  (void)c.text({0, 1}, names, t.hot(body));
  const int first_column = column_of(weekday({date_.get().year, date_.get().month, 1}));
  const int last = days_in_month(date_.get().year, date_.get().month);
  const bool has_focus = focused();
  for (int day = 1; day <= last; ++day) {
    const int cell = first_column + day - 1;
    const int x = (cell % 7) * 3;
    const int y = 2 + cell / 7;
    const bool current = day == date_.get().day;
    const style &st = current ? (has_focus ? t.list_focused : t.list_selected) : body;
    detail::dialogs::fixed_text<4> number;
    microfmt::format_to(number.as_sink(), "{}", day);
    (void)c.text({x + 2 - to_int(number.size), y}, number.view(), st);
    if (current && day < 10) {
      (void)c.put({x, y}, U' ', st);
    }
  }
}

MICROVIEW_INLINE reloco::optional<int> date_picker::day_at(point p) const noexcept {
  if (p.y < 2 || p.x < 0 || p.x >= 20 || p.x % 3 == 2) {
    return reloco::nullopt;
  }
  const int cell = (p.y - 2) * 7 + p.x / 3;
  const int day = cell - column_of(weekday({date_.get().year, date_.get().month, 1})) + 1;
  if (day < 1 || day > days_in_month(date_.get().year, date_.get().month)) {
    return reloco::nullopt;
  }
  return day;
}

MICROVIEW_INLINE void date_picker::handle_event(event &e) const noexcept {
  if (e.kind == event_kind::mouse) {
    if (e.button == mouse_button::wheel_up || e.button == mouse_button::wheel_down) {
      set_date(add_months(date_.get(), e.button == mouse_button::wheel_up ? -1 : 1));
      e.clear();
      return;
    }
    if (e.button != mouse_button::left || e.action != mouse_action::press) {
      return;
    }
    if (e.pos.y == 0 && (e.pos.x == 0 || e.pos.x == 19)) {
      set_date(add_months(date_.get(), e.pos.x == 0 ? -1 : 1));
    } else if (const reloco::optional<int> day = day_at(e.pos); day.has_value()) {
      set_date({date_.get().year, date_.get().month, *day});
      if (e.clicks == 2 && select_command_.get() != 0) {
        e = event::make_command(select_command_.get());
        return;
      }
    }
    e.clear();
    return;
  }
  if (e.kind != event_kind::key) {
    return;
  }
  const bool ctrl = e.mods == modifiers::ctrl;
  if (e.mods != modifiers::none && !ctrl) {
    return;
  }
  if (e.code == key::left) {
    move_days(-1);
  } else if (e.code == key::right) {
    move_days(1);
  } else if (e.code == key::up) {
    move_days(-7);
  } else if (e.code == key::down) {
    move_days(7);
  } else if (e.code == key::page_up) {
    set_date(add_months(date_.get(), ctrl ? -12 : -1));
  } else if (e.code == key::page_down) {
    set_date(add_months(date_.get(), ctrl ? 12 : 1));
  } else if (e.code == key::home) {
    set_date({date_.get().year, date_.get().month, 1});
  } else if (e.code == key::end) {
    set_date({date_.get().year, date_.get().month, days_in_month(date_.get().year, date_.get().month)});
  } else if (e.code == key::enter) {
    if (select_command_.get() == 0 || ctrl) {
      return;
    }
    e = event::make_command(select_command_.get());
    return;
  } else {
    return;
  }
  e.clear();
}

MICROVIEW_INLINE string_view color_picker::name_of(std::uint8_t index) noexcept {
  constexpr reloco::array<string_view, 16> names{{"black", "red", "green", "brown", "blue", "magenta", "cyan",
                                                  "light gray", "dark gray", "light red", "light green", "yellow",
                                                  "light blue", "light magenta", "light cyan", "white"}};
  return index < 16 ? names[index] : string_view();
}

MICROVIEW_INLINE void color_picker::draw(canvas &c) const noexcept {
  const theme &t = c.colors();
  const style &body = body_style(t);
  c.fill(c.bounds(), U' ', body);
  const bool has_focus = focused();
  for (std::uint8_t i = 0; i < 16; ++i) {
    const int x = (i % 8) * 3;
    const int y = i / 8;
    const color swatch = color::indexed(i);
    const color mark = i == 0 || i == 1 || i == 4 || i == 5 || i == 8 ? color::white() : color::black();
    const style st{mark, swatch, attr::none};
    (void)c.text({x, y}, i == index_.get() ? (has_focus ? string_view("[■]") : string_view(" ■ ")) : string_view("   "), st);
  }
  (void)c.text({0, 2}, name_of(index_.get()), body);
}

MICROVIEW_INLINE void color_picker::handle_event(event &e) const noexcept {
  if (e.kind == event_kind::mouse) {
    if (e.button != mouse_button::left || e.action != mouse_action::press) {
      return;
    }
    if (e.pos.y >= 0 && e.pos.y < 2 && e.pos.x >= 0 && e.pos.x < 24) {
      set_index(e.pos.y * 8 + e.pos.x / 3);
      if (e.clicks == 2 && select_command_.get() != 0) {
        e = event::make_command(select_command_.get());
        return;
      }
    }
    e.clear();
    return;
  }
  if (e.kind != event_kind::key || e.mods != modifiers::none) {
    return;
  }
  const int i = index_.get();
  if (e.code == key::left) {
    set_index(i % 8 > 0 ? i - 1 : i);
  } else if (e.code == key::right) {
    set_index(i % 8 < 7 ? i + 1 : i);
  } else if (e.code == key::up) {
    set_index(i >= 8 ? i - 8 : i);
  } else if (e.code == key::down) {
    set_index(i < 8 ? i + 8 : i);
  } else if (e.code == key::home) {
    set_index(0);
  } else if (e.code == key::end) {
    set_index(15);
  } else if (e.code == key::enter) {
    if (select_command_.get() == 0) {
      return;
    }
    e = event::make_command(select_command_.get());
    return;
  } else {
    return;
  }
  e.clear();
}

MICROVIEW_INLINE void toast::show(string_view text, int ms) const noexcept {
  const auto text_ref = text_.borrow_mut();
  text_ref->assign(text);
  const class desktop &d = app_.desktop();
  const extent area = d.size();
  int width = text_width(text_ref->view()) + 4;
  width = width > area.width - 2 ? area.width - 2 : width;
  width = width < 5 ? 5 : width;
  set_bounds({area.width - width - 1, area.height - 4, width, 3});
  if (owner().as_ptr() == &d) {
    d.bring_to_front(*this);
  } else {
    d.insert(*this);
  }
  invalidate();
  (void)timer_.start(ms > 0 ? ms : 1, false);
}

MICROVIEW_INLINE void toast::dismiss() const noexcept {
  timer_.stop();
  if (const reloco::optional<const group &> o = owner()) {
    o->remove(*this);
  }
}

MICROVIEW_INLINE void toast::draw(canvas &c) const noexcept {
  const auto text_ref = text_.borrow();
  const theme &t = c.colors();
  c.fill(c.bounds(), U' ', t.dialog_body);
  c.frame(c.bounds(), t.dialog_frame);
  canvas inside = c.sub({2, 1, size().width - 4, 1});
  (void)inside.text({0, 0}, text_ref->view(), t.dialog_body);
}

MICROVIEW_INLINE void toast::handle_event(event &e) const noexcept {
  if (e.kind == event_kind::mouse && e.action == mouse_action::press) {
    e.clear();
    dismiss();
  }
}

MICROVIEW_INLINE toast::~toast() { dismiss(); }

MICROVIEW_INLINE date_dialog::~date_dialog() = default;

MICROVIEW_INLINE color_dialog::~color_dialog() = default;

MICROVIEW_INLINE MICROVIEW_IMPL(find_replace_dialog) MICROVIEW_INLINE MICROVIEW_IMPL(date_picker) MICROVIEW_INLINE
    MICROVIEW_IMPL(date_dialog) MICROVIEW_INLINE MICROVIEW_IMPL(color_picker) MICROVIEW_INLINE
    MICROVIEW_IMPL(color_dialog) MICROVIEW_INLINE MICROVIEW_IMPL(toast)

} // namespace microview
