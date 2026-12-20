// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#pragma once

#include "posix_terminal.hpp"

#include <reloco/io/posix.hpp>

#include <cerrno>
#include <cstdlib>

#include <poll.h>
#include <sys/ioctl.h>
#include <unistd.h>

namespace microview {

namespace detail::posix_term {

// The value of environment variable @p name, or empty when it is not set.
[[nodiscard]] inline string_view env_value(const char *RELOCO_STATIC_STR name) noexcept {
  RELOCO_UNSAFE("getenv's string is viewed at once and not kept past this call's user, before anything can change the "
                "environment") {
    // getenv's result, viewed at once and not kept past this call's user.
    const char *v = std::getenv(name);
    return v != nullptr ? string_view(v) : string_view();
  }
}

[[nodiscard]] inline bool contains(string_view haystack, string_view needle) noexcept {
  return haystack.find(needle) != string_view::npos;
}

// the sink's context is the backend itself.
[[nodiscard]] inline reloco::sink make_sink(posix_terminal_backend *self RELOCO_LIFETIMEBOUND,
                                            reloco::sink::write_fn_t fn) noexcept {
  RELOCO_UNSAFE(
      "the context is the backend itself, which cannot move and owns the ansi_backend that writes through the sink") {
    reloco::sink s;
    s.ctx = self;
    s.write_fn = fn;
    return s;
  }
}

// the source's context is the backend itself.
[[nodiscard]] inline byte_source make_source(posix_terminal_backend *self RELOCO_LIFETIMEBOUND,
                                             byte_source::read_fn_t fn) noexcept {
  RELOCO_UNSAFE(
      "the context is the backend itself, which cannot move and owns the ansi_backend that reads through the source") {
    return byte_source{self, fn};
  }
}

} // namespace detail::posix_term

MICROVIEW_INLINE ansi_options posix_terminal_backend::detect_options(const ansi_options &base) noexcept {
  ansi_options o = base;
  const string_view term = detail::posix_term::env_value("TERM");
  const string_view colorterm = detail::posix_term::env_value("COLORTERM");
  if (detail::posix_term::contains(colorterm, "truecolor") || detail::posix_term::contains(colorterm, "24bit")) {
    o.colors = color_depth::true_color;
  } else if (detail::posix_term::contains(term, "256color")) {
    o.colors = color_depth::palette256;
  } else if (term == "dumb") {
    o.colors = color_depth::mono;
  } else {
    o.colors = color_depth::ansi16;
  }
  string_view locale = detail::posix_term::env_value("LC_ALL"); // the first one set decides, as in setlocale
  if (locale.empty()) {
    locale = detail::posix_term::env_value("LC_CTYPE");
  }
  if (locale.empty()) {
    locale = detail::posix_term::env_value("LANG");
  }
  o.unicode = detail::posix_term::contains(locale, "UTF-8") || detail::posix_term::contains(locale, "utf8") ||
              detail::posix_term::contains(locale, "UTF8") || detail::posix_term::contains(locale, "utf-8");
  // Terminals known to speak the Kitty keyboard protocol (inside tmux or screen TERM says so, and they do not).
  const string_view program = detail::posix_term::env_value("TERM_PROGRAM");
  o.kitty_keyboard = base.kitty_keyboard || detail::posix_term::contains(term, "kitty") ||
                     detail::posix_term::contains(term, "ghostty") || term.starts_with("foot") ||
                     program == "WezTerm" || program == "ghostty";
  // And the kitty graphics protocol (not foot's: it has sixels, which are left to the caller).
  if (o.graphics == graphics_protocol::none &&
      (detail::posix_term::contains(term, "kitty") || detail::posix_term::contains(term, "ghostty") ||
       program == "WezTerm" || program == "ghostty")) {
    o.graphics = graphics_protocol::kitty;
  }
  // Hyperlinks where the terminal is known to take OSC 8, or to pass it over (xterm ignores it); not on the Linux
  // console or a real VT, which would print it.
  o.hyperlinks =
      base.hyperlinks || (!term.starts_with("linux") && !term.starts_with("vt") && term != "dumb" &&
                          (detail::posix_term::contains(term, "xterm") || detail::posix_term::contains(term, "kitty") ||
                           detail::posix_term::contains(term, "ghostty") || term.starts_with("foot") ||
                           term.starts_with("alacritty") || term.starts_with("wezterm") || term.starts_with("tmux") ||
                           !program.empty() || !detail::posix_term::env_value("VTE_VERSION").empty()));
  // Others are asked (sixels, and the cell size): every terminal answers the device attributes query.
  o.probe_graphics = base.probe_graphics || o.graphics == graphics_protocol::none;
  return o;
}

MICROVIEW_INLINE posix_terminal_backend::posix_terminal_backend(const posix_terminal_options &options,
                                                                reloco::allocator_ref alloc) noexcept
    : ansi_backend(detail::posix_term::make_sink(this, &posix_terminal_backend::write_all),
                   detail::posix_term::make_source(this, &posix_terminal_backend::read_some), {80, 24},
                   options.detect ? detect_options(options.ansi) : options.ansi, alloc),
      options_(options) {}

// the sink callback signature: ctx is this backend.
MICROVIEW_INLINE void posix_terminal_backend::write_all(void *ctx, string_view bytes) noexcept {
  RELOCO_UNSAFE("ctx is the backend make_sink was given (see there); write reads at most rest.size() bytes of rest") {
    const int fd = static_cast<posix_terminal_backend *>(ctx)->options_.output_fd;
    std::size_t done = 0;
    while (done < bytes.size()) {
      const string_view rest = bytes.substr(done);
      const ssize_t n = ::write(fd, rest.data(), rest.size());
      if (n > 0) {
        done += to_size(n);
      } else if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
        ::pollfd p{fd, POLLOUT, 0};
        (void)::poll(&p, 1, -1);
      } else if (!(n < 0 && errno == EINTR)) {
        return; // the terminal went away: nothing sensible to do with the rest
      }
    }
  }
}

// the byte_source callback signature: ctx is this backend.
MICROVIEW_INLINE result<std::size_t> posix_terminal_backend::read_some(void *ctx, reloco::span<char> buf,
                                                                       int timeout_ms) noexcept {
  RELOCO_UNSAFE("ctx is the backend the byte_source was made with, which cannot move and owns its reader; read writes "
                "at most buf.size() bytes into buf") {
    const int fd = static_cast<posix_terminal_backend *>(ctx)->options_.input_fd;
    ::pollfd p{fd, POLLIN, 0};
    int rc = 0;
    do {
      rc = ::poll(&p, 1, timeout_ms);
    } while (rc < 0 && errno == EINTR);
    if (rc < 0) {
      return reloco::unexpected(reloco::io::detail::posix::last_error());
    }
    if (rc == 0) {
      return std::size_t{0};
    }
    ssize_t n = 0;
    do {
      n = ::read(fd, buf.data(), buf.size());
    } while (n < 0 && errno == EINTR);
    if (n < 0) {
      if (errno == EAGAIN || errno == EWOULDBLOCK) {
        return std::size_t{0};
      }
      return reloco::unexpected(reloco::io::detail::posix::last_error());
    }
    if (n == 0) {
      return reloco::unexpected(error::io_error); // the terminal hung up
    }
    return to_size(n);
  }
}

MICROVIEW_INLINE result<void> posix_terminal_backend::open() noexcept {
  RELOCO_UNSAFE("tcgetattr/tcsetattr read and write termios structs this backend owns") {
    if (is_open()) {
      return {};
    }
    if (::isatty(options_.input_fd) == 0 || ::tcgetattr(options_.input_fd, &saved_) != 0) {
      return reloco::unexpected(error::invalid_argument);
    }
    ::termios raw = saved_;
    raw.c_iflag &= ~static_cast<tcflag_t>(IGNBRK | BRKINT | PARMRK | ISTRIP | INLCR | IGNCR | ICRNL | IXON);
    raw.c_oflag &= ~static_cast<tcflag_t>(OPOST);
    raw.c_lflag &= ~static_cast<tcflag_t>(ECHO | ECHONL | ICANON | IEXTEN);
    if (!options_.terminal_signals) {
      raw.c_lflag &= ~static_cast<tcflag_t>(ISIG);
    }
    raw.c_cflag = (raw.c_cflag & ~static_cast<tcflag_t>(CSIZE | PARENB)) | CS8;
    raw.c_cc[VMIN] = 1;
    raw.c_cc[VTIME] = 0;
    if (::tcsetattr(options_.input_fd, TCSAFLUSH, &raw) != 0) {
      return reloco::unexpected(reloco::io::detail::posix::last_error());
    }
    raw_ = true;
    ::winsize ws{};
    const bool known = ::ioctl(options_.output_fd, TIOCGWINSZ, &ws) == 0 && ws.ws_col > 0 && ws.ws_row > 0;
    if (known) {
      set_size_quietly({ws.ws_col, ws.ws_row}); // the application asks for the size after open()
    }
    const auto r = ansi_backend::open();
    if (r && !known) {
      request_size(); // a serial line, typically: ask the terminal
    }
    return r;
  }
}

MICROVIEW_INLINE void posix_terminal_backend::close() noexcept {
  RELOCO_UNSAFE("restores the termios open() saved") {
    ansi_backend::close();
    if (raw_) {
      (void)::tcsetattr(options_.input_fd, TCSAFLUSH, &saved_);
      raw_ = false;
    }
  }
}

MICROVIEW_INLINE void posix_terminal_backend::refresh_size() noexcept {
  ::winsize ws{};
  if (::ioctl(options_.output_fd, TIOCGWINSZ, &ws) == 0 && ws.ws_col > 0 && ws.ws_row > 0) {
    set_size({ws.ws_col, ws.ws_row});
  }
}

MICROVIEW_INLINE result<bool> posix_terminal_backend::poll_event(event &out, int timeout_ms) noexcept {
  refresh_size();
  return ansi_backend::poll_event(out, timeout_ms);
}

MICROVIEW_INLINE posix_terminal_backend::~posix_terminal_backend() { close(); }

} // namespace microview
