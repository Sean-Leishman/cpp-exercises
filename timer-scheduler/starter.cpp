// Timer scheduler: starter file. Code on top, tests in main() below.
#include <cassert>
#include <cstdint>
#include <functional>
#include <vector>

using Time = int64_t;  // milliseconds; tests pass "now" explicitly, no real clock
using Id = uint64_t;

class Scheduler {
 public:
  // Run fn once, at or after time `due`. Returns an id for the timer.
  Id schedule(Time due, std::function<void()> fn) {
    (void)due; (void)fn;
    return 0;  // TODO
  }
  // Run every timer whose due time is <= now, earliest first.
  void run_due(Time now) {
    (void)now;  // TODO
  }
};

int main() {
  Scheduler s;
  std::vector<int> ran;
  s.schedule(10, [&] { ran.push_back(1); });
  s.schedule(5, [&] { ran.push_back(2); });
  s.schedule(10, [&] { ran.push_back(3); });
  s.run_due(4);
  assert(ran.empty() && "run_due() should not run timers that are not yet due");
  s.run_due(10);
  assert((ran == std::vector<int>{2, 1, 3}) && "run_due() should run earliest first, ties in schedule order");
}
