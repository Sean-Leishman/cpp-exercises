// Shared object cache. Write your code above main(); the tests are in main() below.
#include <cassert>
#include <functional>
#include <memory>
#include <string>

// TODO: write a class Cache with get(key, load).
// Loading is expensive (think: parse a file). Many parts of the program ask for the same key
// and only read the result: load each key once and hand everyone the same object.

int main() {
  int loads = 0;
  auto load = [&](const std::string& k) {
    ++loads;
    return "data:" + k;
  };
  Cache c;
  auto a = c.get("x", load);
  auto b = c.get("x", load);
  assert(*a == "data:x" && a == b && loads == 1 &&
         "get() should return the same object for a key and load it once");
}
