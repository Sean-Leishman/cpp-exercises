// Own a file descriptor. Write your code above main(); the tests are in main() below.
#include <cassert>
#include <fcntl.h>
#include <type_traits>
#include <unistd.h>

// test helper: true while fd refers to an open file
static bool IsOpen(int fd) {
  return ::fcntl(fd, F_GETFD) != -1;
}

// TODO: write a class UniqueFd that owns a Linux file descriptor and closes it exactly once.
// get() returns the descriptor.

int main() {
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
    static_assert(!std::is_copy_constructible_v<UniqueFd> && !std::is_copy_assignable_v<UniqueFd> &&
                  "copying should not compile: both copies would close the same descriptor");
  }
  // END TEST 1

  // Paste each later TEST block here, below END TEST 1.
}
