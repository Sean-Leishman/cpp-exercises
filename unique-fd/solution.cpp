// Own a file descriptor, one class per stage.
#include <cassert>
#include <fcntl.h>
#include <type_traits>
#include <unistd.h>
#include <utility>

// ---- Stage A: close in the destructor; no copies ----------------------------
class UniqueFdA {
 public:
  explicit UniqueFdA(int fd) noexcept : fd_(fd) {}
  ~UniqueFdA() {
    if (fd_ >= 0) {
      ::close(fd_);
    }
  }
  UniqueFdA(const UniqueFdA&) = delete;  // two owners -> double close
  UniqueFdA& operator=(const UniqueFdA&) = delete;
  int get() const noexcept {
    return fd_;
  }

 private:
  int fd_;
};

// ---- Stage B: moves transfer ownership --------------------------------------
class UniqueFdB {
 public:
  UniqueFdB() = default;
  explicit UniqueFdB(int fd) noexcept : fd_(fd) {}
  ~UniqueFdB() {
    if (fd_ >= 0) {
      ::close(fd_);
    }
  }
  UniqueFdB(const UniqueFdB&) = delete;
  UniqueFdB& operator=(const UniqueFdB&) = delete;
  UniqueFdB(UniqueFdB&& o) noexcept : fd_(std::exchange(o.fd_, -1)) {}
  UniqueFdB& operator=(UniqueFdB&& o) noexcept {
    if (this != &o) {  // self-move must not close our own fd
      if (fd_ >= 0) {
        ::close(fd_);
      }
      fd_ = std::exchange(o.fd_, -1);
    }
    return *this;
  }
  int get() const noexcept {
    return fd_;
  }
  explicit operator bool() const noexcept {
    return fd_ >= 0;
  }

 private:
  int fd_ = -1;
};

// ---- Stage C: release() and reset() -----------------------------------------
class UniqueFd {
 public:
  UniqueFd() = default;
  explicit UniqueFd(int fd) noexcept : fd_(fd) {}
  ~UniqueFd() {
    reset();
  }

  UniqueFd(const UniqueFd&) = delete;
  UniqueFd& operator=(const UniqueFd&) = delete;
  UniqueFd(UniqueFd&& o) noexcept : fd_(o.release()) {}
  UniqueFd& operator=(UniqueFd&& o) noexcept {
    if (this != &o) {
      reset(o.release());
    }
    return *this;
  }

  int get() const noexcept {
    return fd_;
  }
  explicit operator bool() const noexcept {
    return fd_ >= 0;
  }
  int release() noexcept {
    return std::exchange(fd_, -1);
  }
  void reset(int fd = -1) noexcept {
    if (fd_ >= 0) {
      ::close(fd_);  // close() errors are ignored here
    }
    fd_ = fd;
  }

 private:
  int fd_ = -1;
};

// test helper: true while fd refers to an open file
static bool IsOpen(int fd) {
  return ::fcntl(fd, F_GETFD) != -1;
}

int main() {
  {
    using UniqueFd = UniqueFdA;  // your UniqueFd
    // TEST 1: close exactly once
    {
      int p[2];
      if (::pipe(p) != 0) {
        return 1;
      }
      {
        UniqueFd r(p[0]), w(p[1]);
        assert(r.get() == p[0] && IsOpen(p[0]) && "get() should return the owned descriptor");
      }
      assert(!IsOpen(p[0]) && !IsOpen(p[1]) && "the destructor should close the descriptor");
      static_assert(!std::is_copy_constructible_v<UniqueFd> &&
                    !std::is_copy_assignable_v<UniqueFd> &&
                    "copying should not compile: both copies would close the same descriptor");
    }
    // END TEST 1
  }
  {
    using UniqueFd = UniqueFdB;  // your UniqueFd
    // TEST 2: moves
    {
      int p[2];
      if (::pipe(p) != 0) {
        return 1;
      }
      int r = p[0], w = p[1];
      {
        UniqueFd a(r), b(w);
        UniqueFd c = std::move(a);
        assert(!a && c.get() == r && "a move should transfer ownership and leave the source empty");
        UniqueFd& alias = c;
        c = std::move(alias);
        assert(c.get() == r && IsOpen(r) && "self-move assignment should keep the descriptor open");
        b = std::move(c);
        assert(!IsOpen(w) && IsOpen(r) && b.get() == r &&
               "move assignment should close the old descriptor and take the new one");
      }
      assert(!IsOpen(r) && "the descriptor should be closed once, when its last owner goes");
      UniqueFd empty;
      assert(!empty && "a default-constructed UniqueFd should own nothing");
      static_assert(std::is_nothrow_move_constructible_v<UniqueFd> &&
                    std::is_nothrow_move_assignable_v<UniqueFd> && "moves should be noexcept");
    }
    // END TEST 2
  }
  // TEST 3: release() and reset()
  {
    int p[2];
    if (::pipe(p) != 0) {
      return 1;
    }
    int r = p[0], w = p[1];
    UniqueFd a(r);
    int raw = a.release();
    assert(raw == r && !a && IsOpen(r) && "release() should hand back the fd without closing it");
    a.reset(raw);
    assert(a.get() == r && "reset(fd) should take ownership of fd");
    a.reset(w);
    assert(!IsOpen(r) && a.get() == w && "reset(fd) should close the old descriptor first");
    a.reset();
    assert(!a && !IsOpen(w) && "reset() should close the descriptor and leave nothing owned");
  }
  // END TEST 3
  return 0;
}
