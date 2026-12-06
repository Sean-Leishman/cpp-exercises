// Count live objects. Write your code above main(); the tests are in main() below.
#include <cassert>
#include <utility>
#include <vector>

// TODO: write a class Counter that always knows how many of its objects currently exist.
// The static count() returns that number.

int main() {
  // TEST 1: count live objects
  {
    {
      Counter a;
      Counter b = a;
      Counter c = std::move(b);
      assert(Counter::count() == 3 && "copies and moves should each count as a live object");
      std::vector<Counter> v(10);
      v.push_back(a);  // reallocation copies, then destroys the old elements
      assert(Counter::count() == 14 && "count() should stay exact when a vector reallocates");
      b = c;
      assert(Counter::count() == 14 && "assignment should not change count()");
    }
    assert(Counter::count() == 0 && "count() should return to 0 once every object is destroyed");
  }
  // END TEST 1

  // Paste each later TEST block here, below END TEST 1.
}
