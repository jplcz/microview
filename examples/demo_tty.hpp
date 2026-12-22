// SPDX-FileCopyrightText: 2026 Jarosław Pelczar
//
// SPDX-License-Identifier: BSD-2-Clause

#pragma once

// The serial demos' line on Linux: a terminal device (or the controlling terminal) in raw, non-blocking mode,
// put back as it was when the object goes. Every system call is here, each in its own unsafe block; the demos use
// the safe methods.

#include <microview/config.hpp>

#include <reloco/c_fd.hpp>
#include <reloco/inline_string.hpp>
#include <reloco/optional.hpp>
#include <reloco/span.hpp>

#include <cerrno>
#include <cstddef>
#include <fcntl.h>
#include <poll.h>
#include <termios.h>
#include <unistd.h>

namespace demo {

class raw_line {
public:
  raw_line() noexcept = default;
  raw_line(const raw_line &) = delete;
  raw_line &operator=(const raw_line &) = delete;
  raw_line(raw_line &&) = delete;
  raw_line &operator=(raw_line &&) = delete;
  ~raw_line() { close(); }

  /**
   * @brief Opens @p device (standard input when none) and makes it raw and non-blocking. False when it cannot; the
   * line is then closed again.
   */
  [[nodiscard]] bool open(reloco::optional<microview::string_view> device) noexcept {
    close();
    if (device) {
      reloco::inline_string<256> path;
      if (!path.try_assign(*device) || path.size() != device->size()) {
        return false; // too long to open
      }
      int fd = -1;
      RELOCO_UNSAFE("path is NUL-terminated and outlives the call") {
        fd = ::open(path.unsafe_c_str(), O_RDWR | O_NOCTTY | O_NONBLOCK | O_CLOEXEC);
      }
      if (fd < 0) {
        return false;
      }
      RELOCO_UNSAFE("fd was just opened, and only this object closes it") { owned_ = reloco::owned_c_fd::from_raw(fd); }
      fd_ = fd;
    } else {
      fd_ = STDIN_FILENO;
    }
    bool ok = false;
    RELOCO_UNSAFE("fd_ is open; saved_ and raw are termios objects of this frame and this object") {
      if (::tcgetattr(fd_, &saved_) == 0) {
        ::termios raw = saved_;
        ::cfmakeraw(&raw);
        ok = ::tcsetattr(fd_, TCSANOW, &raw) == 0;
      }
    }
    if (!ok) {
      close();
      return false;
    }
    raw_ = true;
    flags_ = ::fcntl(fd_, F_GETFL);
    if (flags_ < 0 || ::fcntl(fd_, F_SETFL, flags_ | O_NONBLOCK) != 0) {
      close();
      return false;
    }
    return true;
  }

  /** @brief Whether the line is open. */
  [[nodiscard]] bool is_open() const noexcept { return fd_ >= 0; }
  /** @brief The descriptor, for a reactor to watch; -1 when closed. */
  [[nodiscard]] int as_raw() const noexcept { return fd_; }

  /** @brief Writes all of @p bytes, waiting for room when the line is full; false on an error. */
  [[nodiscard]] bool write_all(microview::string_view bytes) const noexcept {
    std::size_t done = 0;
    while (done < bytes.size()) {
      const microview::string_view rest = bytes.substr(done);
      ssize_t n = -1;
      RELOCO_UNSAFE("rest is a live view: write reads at most rest.size() bytes of it") {
        n = ::write(fd_, rest.data(), rest.size());
      }
      if (n > 0) {
        done += static_cast<std::size_t>(n);
      } else if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
        wait(POLLOUT, -1); // a board would wait for room in its transmit queue
      } else if (!(n < 0 && errno == EINTR)) {
        return false;
      }
    }
    return true;
  }

  /** @brief Reads what the line holds into @p buf without waiting: 0 when nothing is there. */
  [[nodiscard]] microview::result<std::size_t> read_some(reloco::span<char> buf) const noexcept {
    ssize_t n = -1;
    RELOCO_UNSAFE("buf is a live span: read writes at most buf.size() bytes into it") {
      n = ::read(fd_, buf.data(), buf.size());
    }
    if (n < 0) {
      return errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR
                 ? microview::result<std::size_t>(std::size_t{0})
                 : microview::result<std::size_t>(reloco::unexpected(reloco::error::io_error));
    }
    return static_cast<std::size_t>(n);
  }

  /** @brief Waits up to @p timeout_ms (-1: no limit) for input. */
  void wait_readable(int timeout_ms) const noexcept { wait(POLLIN, timeout_ms); }

private:
  void wait(short events, int timeout_ms) const noexcept {
    ::pollfd p{fd_, events, 0};
    RELOCO_UNSAFE("p is one pollfd of this frame") { (void)::poll(&p, 1, timeout_ms); }
  }

  // Puts the line back as it was and closes a device it opened.
  void close() noexcept {
    if (fd_ < 0) {
      return;
    }
    if (flags_ >= 0) {
      (void)::fcntl(fd_, F_SETFL, flags_);
    }
    if (raw_) {
      RELOCO_UNSAFE("saved_ is a termios of this object") { (void)::tcsetattr(fd_, TCSANOW, &saved_); }
    }
    owned_.reset(); // closes a device; standard input stays open
    fd_ = -1;
    flags_ = -1;
    raw_ = false;
  }

  reloco::optional<reloco::owned_c_fd> owned_{};
  int fd_ = -1;
  int flags_ = -1;
  ::termios saved_{};
  bool raw_ = false;
};

} // namespace demo
