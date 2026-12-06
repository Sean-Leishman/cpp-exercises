// write_all / read_full. Write your code above main(); the tests are in main() below.
#include <cassert>
#include <cerrno>
#include <functional>
#include <string>
#include <string_view>
#include <system_error>
#include <unistd.h>

// The system call is passed in, so the test can simulate a slow, interruptible device.
using WriteFn = std::function<ssize_t(int, const void*, size_t)>;

// TODO: write WriteAll(fd, data, write_fn = ::write): write every byte of data to fd,
// returning an error code if it can't. Assume ::write may write fewer bytes than asked.

int main() {
  // TEST 1: write every byte despite short writes
  {
    std::string sink;
    // a fake write that writes at most 3 bytes per call
    WriteFn slow = [&](int, const void* p, size_t n) -> ssize_t {
      size_t k = n < 3 ? n : 3;
      sink.append(static_cast<const char*>(p), k);
      return static_cast<ssize_t>(k);
    };
    assert(!WriteAll(-1, "hello, durable world", slow) &&
           "WriteAll() should succeed despite short writes");
    assert(sink == "hello, durable world" &&
           "WriteAll() should write every byte despite short writes");
  }
  // END TEST 1

  // Paste each later TEST block here, below END TEST 1.
}
