// Singleton, one version per step.
#include <atomic>
#include <cassert>
#include <thread>
#include <type_traits>
#include <vector>

// ---- Step 1: built on first use ----
namespace step1 {
std::atomic<int> constructed{0};

class Registry {
 public:
  static Registry& instance() {
    static Registry* r = nullptr;
    if (!r) {
      r = new Registry;  // fine on one thread; two threads can both see nullptr
    }
    return *r;
  }
  Registry(const Registry&) = delete;
  Registry& operator=(const Registry&) = delete;

 private:
  Registry() {
    constructed.fetch_add(1);
  }
};
}  // namespace step1

// ---- Step 2: safe from any thread ----
namespace step2 {
std::atomic<int> constructed{0};

class Registry {
 public:
  static Registry& instance() {
    static Registry r;  // built on first call, thread-safe since C++11
    return r;
  }
  Registry(const Registry&) = delete;
  Registry& operator=(const Registry&) = delete;

 private:
  Registry() {
    constructed.fetch_add(1);
  }
};
}  // namespace step2

int main() {
  {
    using namespace step1;  // your Registry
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
  }
  {
    using namespace step2;  // your Registry
    // TEST 2: many threads
    {
      assert(constructed == 0 &&
             "the Registry should not be built before instance() is first called");
      // 16 threads make the first call at the same time
      std::vector<Registry*> seen(16);
      {
        std::vector<std::jthread> ts;
        for (int i = 0; i < 16; ++i) {
          ts.emplace_back([&seen, i] { seen[i] = &Registry::instance(); });
        }
      }  // all joined
      for (auto* p : seen) {
        assert(p == seen[0] && "every thread should get the same Registry");
      }
      assert(constructed == 1 &&
             "instance() should build one Registry even when many threads call it at once");
      static_assert(!std::is_copy_constructible_v<Registry>, "a Registry should not be copyable");
      static_assert(!std::is_copy_assignable_v<Registry>, "a Registry should not be copyable");
      static_assert(!std::is_default_constructible_v<Registry>,
                    "only instance() should create a Registry");
    }
    // END TEST 2
  }
  return 0;
}
