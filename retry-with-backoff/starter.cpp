// Retry with backoff: starter file. Code on top, tests in main() below.
#include <cassert>
#include <chrono>
#include <expected>
#include <functional>
#include <string>

using ms = std::chrono::milliseconds;
struct Error { bool retryable; std::string msg; };
using Result = std::expected<int, Error>;  // a value, or an error

// Call op until it succeeds, at most `attempts` times. Return the last result.
// (Later stages add sleeping between attempts; sleep is passed in so tests don't wait.)
Result Retry(const std::function<Result()>& op, int attempts) {
  (void)attempts;
  return op();  // TODO
}

int main() {
  int calls = 0;
  auto flaky = [&]() -> Result {
    if (++calls < 3) return std::unexpected(Error{true, "busy"});
    return 42;
  };
  assert(Retry(flaky, 5) == 42 && calls == 3 && "Retry() should return the value after two retryable failures");
}
