// Run code at scope exit. Write your code above main(); the tests are in main() below.
#include <cassert>
#include <stdexcept>

// TODO: write a class ScopeGuard that takes a piece of code (a lambda) and runs it when the
// current scope ends, however it ends.

int main() {
  // TEST 1: run code at scope exit
  {
    int n = 0;
    {
      ScopeGuard g([&] { ++n; });
    }
    assert(n == 1 && "the action should run when the scope ends");
    try {
      ScopeGuard g([&] { ++n; });
      throw std::runtime_error("write failed");
    } catch (const std::runtime_error&) {
    }
    assert(n == 2 && "the action should run when an exception leaves the scope");
  }
  // END TEST 1

  // Paste each later TEST block here, below END TEST 1.
}
