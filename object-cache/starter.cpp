// Shared object cache: starter file. Code on top, tests in main() below.
#include <cassert>
#include <functional>
#include <memory>
#include <string>

// Loading is expensive (think: parse a file). Many parts of the program ask for
// the same key and only read the result.
class Cache {
 public:
  using Loader = std::function<std::string(const std::string&)>;
  std::shared_ptr<const std::string> get(const std::string& key, const Loader& load) {
    (void)key;
    return std::make_shared<const std::string>(load(key));  // TODO: don't load twice
  }
};

int main() {
  int loads = 0;
  auto load = [&](const std::string& k) { ++loads; return "data:" + k; };
  Cache c;
  auto a = c.get("x", load);
  auto b = c.get("x", load);
  assert(*a == "data:x" && a == b && loads == 1 && "get() should return the same object for a key and load it once");
}
