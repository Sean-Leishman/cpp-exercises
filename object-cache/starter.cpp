// Shared object cache. Write your code above main(); the tests are in main() below.
#include <cassert>
#include <functional>
#include <memory>
#include <string>

// TODO: write a class Cache with get(key, load).
// Loading is expensive (think: parse a file). Many parts of the program ask for the same key
// and only read the result: load each key once and hand everyone the same object.
// What get() returns is your choice.

int main() {
  // TEST 1: load once
  int loads = 0;
  auto load = [&](const std::string& k) {
    ++loads;
    return "data:" + k;
  };
  Cache c;
  c.get("x", load);
  c.get("x", load);
  assert(loads == 1 && "get() should load a key only once");
  // TODO: once you have chosen what get() returns, check it holds "data:x"
  // and that both calls give you the same object.
  // END TEST 1

  // Paste each later TEST block here, below END TEST 1.
}
