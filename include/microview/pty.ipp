// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#pragma once

#include "pty.hpp"

#if MICROVIEW_HAS_PTY

#include <reloco/int_ops.hpp>

#include <cerrno>
#include <csignal>
#include <cstdlib>

#include <fcntl.h>
#include <poll.h>
#include <sys/ioctl.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <termios.h>
#include <unistd.h>

// POSIX: the application declares it (unistd.h does only with some feature macros).
// the C environment, for execve.
extern char **environ;

namespace microview {

namespace detail::pty {

// Appends @p s to @p out.
[[nodiscard]] inline bool append(reloco::vector<char> &out, string_view s) noexcept {
  return out.try_append(reloco::span<const char>(s)).has_value();
}

[[nodiscard]] inline ::winsize winsize_of(extent size) noexcept {
  ::winsize ws{};
  ws.ws_row = reloco::checked_cast<unsigned short>(size.height > 0 ? size.height : 1).unwrap_or(1);
  ws.ws_col = reloco::checked_cast<unsigned short>(size.width > 0 ? size.width : 1).unwrap_or(1);
  return ws;
}

// execve's arrays are of `char *const`, though it changes neither the pointers nor the strings.
// the C array execve takes.
[[nodiscard]] inline char *const *unsafe_exec_array(const char *const *strings RELOCO_LIFETIMEBOUND) noexcept {
  RELOCO_UNSAFE("execve takes char *const[] but changes neither the pointers nor the strings") {
    return const_cast<char *const *>(strings);
  }
}

} // namespace detail::pty

MICROVIEW_INLINE result<void> pty_process::find_program(string_view name) noexcept {
  RELOCO_UNSAFE("getenv's string is read at once, before anything can change the environment; path_ is NUL-terminated "
                "for access") {
    path_.clear();
    const string_view program = name;
    if (program.find('/') != string_view::npos) {
      if (!detail::pty::append(path_, program) || !path_.try_push_back('\0')) {
        return reloco::unexpected(error::allocation_failed);
      }
      return {};
    }
    const char *env_path = std::getenv("PATH");
    const string_view dirs = env_path != nullptr ? string_view(env_path) : string_view("/usr/local/bin:/usr/bin:/bin");
    std::size_t from = 0;
    while (from <= dirs.size()) {
      std::size_t to = dirs.find(':', from);
      to = to == string_view::npos ? dirs.size() : to;
      const string_view dir = dirs.substr(from, to - from);
      path_.clear();
      if (!detail::pty::append(path_, dir.empty() ? string_view(".") : dir) || !path_.try_push_back('/') ||
          !detail::pty::append(path_, program) || !path_.try_push_back('\0')) {
        return reloco::unexpected(error::allocation_failed);
      }
      if (::access(path_.data(), X_OK) == 0) {
        return {};
      }
      from = to + 1;
    }
    path_.clear();
    return reloco::unexpected(error::not_found);
  }
}

MICROVIEW_INLINE result<void> pty_process::build_environment(string_view term) noexcept {
  RELOCO_UNSAFE("environ is a NUL-terminated array of NUL-terminated strings, read before anything can change it") {
    env_.clear();
    term_entry_.clear();
    if (!term.empty() && (!detail::pty::append(term_entry_, "TERM=") || !detail::pty::append(term_entry_, term) ||
                          !term_entry_.try_push_back('\0'))) {
      return reloco::unexpected(error::allocation_failed);
    }
    // walking the C environment.
    for (char **e = environ; e != nullptr && *e != nullptr; ++e) {
      if (!term.empty() && string_view(*e).substr(0, 5) == "TERM=") {
        continue;
      }
      if (!env_.try_push_back(*e)) {
        return reloco::unexpected(error::allocation_failed);
      }
    }
    if ((!term.empty() && !env_.try_push_back(term_entry_.data())) || !env_.try_push_back(nullptr)) {
      return reloco::unexpected(error::allocation_failed);
    }
    return {};
  }
}

MICROVIEW_INLINE result<void> pty_process::start(reloco::span<const string_view> argv, extent size,
                                                 const pty_options &options) noexcept {
  RELOCO_UNSAFE("posix_openpt/fork/execve on descriptors this process opened; the child only calls async-signal-safe "
                "functions before execve, with NUL-terminated arrays built beforehand") {
    if (master_ >= 0) {
      return reloco::unexpected(error::invalid_state);
    }
    if (argv.empty() || argv[0].empty() || options.directory.find('\0') != string_view::npos) {
      return reloco::unexpected(error::invalid_argument);
    }
    // Copied, each NUL-terminated (Rust's `Command`: a NUL inside one is refused), then pointed at once complete.
    arg_text_.clear();
    for (const string_view a : argv) {
      if (a.find('\0') != string_view::npos) {
        return reloco::unexpected(error::invalid_argument);
      }
      if (!detail::pty::append(arg_text_, a) || !arg_text_.try_push_back('\0')) {
        return reloco::unexpected(error::allocation_failed);
      }
    }
    if (const auto r = find_program(argv[0]); !r) {
      return r;
    }
    args_.clear();
    std::size_t at = 0;
    for (const string_view a : argv) {
      if (!args_.try_push_back(arg_text_.data() + at)) {
        return reloco::unexpected(error::allocation_failed);
      }
      at += a.size() + 1;
    }
    if (!args_.try_push_back(nullptr)) {
      return reloco::unexpected(error::allocation_failed);
    }
    directory_.clear();
    if (!options.directory.empty() &&
        (!detail::pty::append(directory_, options.directory) || !directory_.try_push_back('\0'))) {
      return reloco::unexpected(error::allocation_failed);
    }
    if (const auto r = build_environment(options.term); !r) {
      return r;
    }

    const int master = ::posix_openpt(O_RDWR | O_NOCTTY);
    if (master < 0) {
      return reloco::unexpected(error::io_error);
    }
    const char *slave_name = ::grantpt(master) == 0 && ::unlockpt(master) == 0 ? ::ptsname(master) : nullptr;
    const int slave = slave_name != nullptr ? ::open(slave_name, O_RDWR | O_NOCTTY) : -1;
    if (slave < 0) {
      (void)::close(master);
      return reloco::unexpected(error::io_error);
    }
    (void)::fcntl(master, F_SETFD, FD_CLOEXEC);
    (void)::fcntl(slave, F_SETFD, FD_CLOEXEC);
    (void)::fcntl(master, F_SETFL, ::fcntl(master, F_GETFL) | O_NONBLOCK);
    const ::winsize ws = detail::pty::winsize_of(size);
    (void)::ioctl(slave, TIOCSWINSZ, &ws);

    const char *const directory = directory_.empty() ? nullptr : directory_.data();
    const char *const path = path_.data();
    char *const *args = nullptr;
    char *const *env = nullptr;
    RELOCO_UNSAFE("execve takes C arrays; the vectors stay unchanged until it runs") {
      args = detail::pty::unsafe_exec_array(args_.data());
      env = detail::pty::unsafe_exec_array(env_.data());
    }
    const ::pid_t pid = ::fork();
    if (pid < 0) {
      (void)::close(slave);
      (void)::close(master);
      return reloco::unexpected(error::io_error);
    }
    if (pid == 0) {
      // The child: async-signal-safe calls only, up to execve.
      (void)::setsid();
      (void)::ioctl(slave, TIOCSCTTY, 0);
      (void)::dup2(slave, STDIN_FILENO);
      (void)::dup2(slave, STDOUT_FILENO);
      (void)::dup2(slave, STDERR_FILENO);
      ::sigset_t none{};
      (void)::sigemptyset(&none);
      (void)::sigprocmask(SIG_SETMASK, &none, nullptr);
      if (directory != nullptr && ::chdir(directory) != 0) {
        ::_exit(127);
      }
      (void)::execve(path, args, env);
      ::_exit(127);
    }
    (void)::close(slave);
    master_ = master;
    pid_ = static_cast<int>(pid);
    exited_ = false;
    ended_ = false;
    exit_ = 0;
    return {};
  }
}

MICROVIEW_INLINE result<std::size_t> pty_process::read(reloco::span<char> out) noexcept {
  RELOCO_UNSAFE("read writes at most out.size() bytes into out") {
    if (master_ < 0 || ended_ || out.empty()) {
      return std::size_t{0};
    }
    for (;;) {
      const ::ssize_t n = ::read(master_, out.data(), out.size());
      if (n > 0) {
        return reloco::checked_cast<std::size_t>(n).unwrap_or(0);
      }
      if (n == 0 || errno == EIO) { // EIO: Linux's word for "no program on the other side any more"
        ended_ = true;
        return std::size_t{0};
      }
      if (errno == EINTR) {
        continue;
      }
      if (errno == EAGAIN || errno == EWOULDBLOCK) {
        return std::size_t{0};
      }
      return reloco::unexpected(error::io_error);
    }
  }
}

MICROVIEW_INLINE result<void> pty_process::write(string_view bytes) noexcept {
  RELOCO_UNSAFE("write reads at most bytes.size() bytes of bytes") {
    if (master_ < 0) {
      return reloco::unexpected(error::invalid_state);
    }
    int waits = 0;
    while (!bytes.empty()) {
      const ::ssize_t n = ::write(master_, bytes.data(), bytes.size());
      if (n > 0) {
        bytes = bytes.substr(reloco::checked_cast<std::size_t>(n).unwrap_or(bytes.size()));
        continue;
      }
      if (n < 0 && errno == EINTR) {
        continue;
      }
      if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK) && waits < 10) {
        ::pollfd p{master_, POLLOUT, 0};
        (void)::poll(&p, 1, 100);
        ++waits;
        continue;
      }
      return reloco::unexpected(n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK) ? error::timed_out
                                                                                   : error::io_error);
    }
    return {};
  }
}

MICROVIEW_INLINE void pty_process::resize(extent size) noexcept {
  if (master_ >= 0) {
    const ::winsize ws = detail::pty::winsize_of(size);
    (void)::ioctl(master_, TIOCSWINSZ, &ws);
  }
}

MICROVIEW_INLINE bool pty_process::reap(bool wait) noexcept {
  RELOCO_UNSAFE("waitpid writes the local status for the child this process started") {
    if (pid_ <= 0) {
      return exited_;
    }
    int status = 0;
    ::pid_t r = 0;
    do {
      r = ::waitpid(static_cast<::pid_t>(pid_), &status, wait ? 0 : WNOHANG);
    } while (r < 0 && errno == EINTR);
    if (r == 0) {
      return false; // still running
    }
    exited_ = true;
    pid_ = -1;
    if (r < 0) {
      exit_ = -1; // reaped by someone else: the code is lost
    } else if (WIFEXITED(status)) {
      exit_ = WEXITSTATUS(status);
    } else if (WIFSIGNALED(status)) {
      exit_ = 128 + WTERMSIG(status);
    }
    return true;
  }
}

MICROVIEW_INLINE reloco::optional<int> pty_process::exit_code() noexcept {
  if (exited_ || reap(false)) {
    return exit_;
  }
  return {};
}

MICROVIEW_INLINE void pty_process::stop() noexcept {
  RELOCO_UNSAFE("poll with no descriptors only sleeps") {
    if (master_ >= 0) {
      (void)::close(master_); // the terminal hangs up: its session gets SIGHUP
      master_ = -1;
    }
    if (pid_ > 0 && !exited_) {
      (void)::kill(static_cast<::pid_t>(pid_), SIGHUP);
      for (int i = 0; i < 20 && !reap(false); ++i) {
        (void)::poll(nullptr, 0, 5);
      }
      if (!exited_) {
        (void)::kill(static_cast<::pid_t>(pid_), SIGKILL);
        (void)reap(true);
      }
    }
  }
}

// ---- terminal_session -----------------------------------------------------------------------------------------

MICROVIEW_INLINE result<void> terminal_session::start(reloco::span<const string_view> argv,
                                                      const pty_options &options) noexcept {
  if (const auto r = process_.start(argv, view_.size(), options); !r) {
    return r;
  }
  // The view's handlers reach this session through a raw pointer (Rust: Pin + Drop).
  RELOCO_UNSAFE("the session does not move (moves are deleted), and it takes these handlers off the view when the "
                "program ends or as it goes (detach), before it dies") {
    terminal_session *const self = this;
    view_.on_send([self](string_view bytes) noexcept { (void)self->process_.write(bytes); });
    view_.on_resize([self](extent size) noexcept { self->process_.resize(size); });
  }
  reported_ = false;
  if (interval_ms_ > 0) {
    (void)timer_.start(interval_ms_, true);
  }
  return {};
}

MICROVIEW_INLINE void terminal_session::set_poll_interval(int ms) noexcept {
  interval_ms_ = ms > 0 ? ms : 0;
  timer_.stop();
  if (interval_ms_ > 0 && !reported_) {
    (void)timer_.start(interval_ms_, true);
  }
}

MICROVIEW_INLINE bool terminal_session::pump() noexcept {
  if (reported_) {
    return false;
  }
  constexpr std::size_t most = 64 * 1024;
  for (std::size_t total = 0; total < most;) {
    const result<std::size_t> n = process_.read(buffer_.as_span());
    if (!n || *n == 0) {
      break;
    }
    view_.write(string_view(reloco::span<const char>(buffer_).first(*n)));
    total += *n;
  }
  if (!process_.ended()) {
    return true;
  }
  const reloco::optional<int> code = process_.exit_code();
  if (!code) {
    return true; // the terminal closed; the program has yet to exit
  }
  reported_ = true;
  timer_.stop();
  process_.stop();
  detach(); // before the handler, which may give the view handlers of its own
  if (exit_) {
    exit_(*code);
  }
  return false;
}

MICROVIEW_INLINE void terminal_session::stop() noexcept {
  timer_.stop();
  process_.stop();
  if (!reported_) {
    detach(); // still the session's handlers: a view that outlives it must not call into it
  }
  reported_ = true;
}

MICROVIEW_INLINE void terminal_session::detach() noexcept {
  view_.on_send(terminal_view::send_fn{});
  view_.on_resize(terminal_view::resize_fn{});
}

} // namespace microview

#endif // MICROVIEW_HAS_PTY
