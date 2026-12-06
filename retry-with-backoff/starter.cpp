// Retry with backoff. Write your code above main(); the tests are in main() below.
#include <cassert>
#include <expected>
#include <functional>
#include <string>

struct Error {
  bool retryable;
  std::string msg;
};
using Result = std::expected<int, Error>;  // a value, or an error

// TODO: write Retry(op, attempts): call op until it succeeds, at most `attempts` times,
// and return the last result.

int main() {
  // TEST 1: up to N attempts
  {
    int calls = 0;
    auto flaky = [&]() -> Result {
      if (++calls < 3) {
        return std::unexpected(Error{true, "busy"});
      }
      return 42;
    };
    assert(Retry(flaky, 5) == 42 && calls == 3 &&
           "Retry() should return the value after two retryable failures");
    calls = 0;
    assert(!Retry(flaky, 2) && calls == 2 && "Retry() should give up after max attempts");
  }
  // END TEST 1

  // Paste each later TEST block here, below END TEST 1.
}
