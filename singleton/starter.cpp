// Singleton. Write your code above main(); the tests are in main() below.
#include <atomic>
#include <cassert>
#include <type_traits>

std::atomic<int> constructed{0};  // lets the tests count how many Registry objects get built

// TODO: write a class Registry with exactly one instance, returned by Registry::instance() and
// built the first time instance() is called. Its constructor adds 1 to `constructed`.
// Nothing else can create or copy a Registry.

int main() {
  // TEST 1: one Registry, built on first use
  {
    assert(constructed == 0 &&
           "the Registry should not be built before instance() is first called");
    Registry& a = Registry::instance();
    Registry& b = Registry::instance();
    assert(&a == &b && constructed == 1 &&
           "instance() should build one Registry and return it every time");
    static_assert(!std::is_copy_constructible_v<Registry>, "a Registry should not be copyable");
    static_assert(!std::is_copy_assignable_v<Registry>, "a Registry should not be copyable");
    static_assert(!std::is_default_constructible_v<Registry>,
                  "only instance() should create a Registry");
  }
  // END TEST 1

  // Paste each later TEST block here, below END TEST 1.
}
