// Timer scheduler. Write your code above main(); the tests are in main() below.
#include <cassert>
#include <cstdint>
#include <functional>
#include <vector>

// TODO: write a class Scheduler.
// schedule(due, fn) runs fn once, at or after time `due`, and returns an id for the timer.
// run_due(now) runs every timer whose due time is <= now, earliest first.
// Times are milliseconds passed in by the tests; there is no real clock.

int main() {
  // TEST 1: schedule and run_due
  {
    Scheduler s;
    std::vector<int> ran;
    s.schedule(10, [&] { ran.push_back(1); });
    s.schedule(5, [&] { ran.push_back(2); });
    s.schedule(10, [&] { ran.push_back(3); });
    s.run_due(4);
    assert(ran.empty() && "run_due() should not run timers that are not yet due");
    s.run_due(10);
    assert((ran == std::vector<int>{2, 1, 3}) &&
           "run_due() should run earliest first, ties in schedule order");
  }
  // END TEST 1

  // Paste each later TEST block here, below END TEST 1.
}
