// TypeId<T>(): a number per type, one version per step.
#include <atomic>
#include <cassert>
#include <cstddef>
#include <thread>
#include <vector>

// ---- Step 1: one function-local static per type, filled from a shared counter ----
namespace step1 {
inline std::size_t NextTypeId() {
  static std::size_t next = 0;  // fine on one thread; step 2 makes it atomic
  return next++;
}

template <class T>
std::size_t TypeId() {
  static const std::size_t id = NextTypeId();  // one static per instantiation
  return id;
}
}  // namespace step1

// ---- Step 2: safe from many threads ----
namespace step2 {
// A small dense integer per type, assigned on first use.
inline std::size_t NextTypeId() {
  static std::atomic<std::size_t> next{0};
  return next.fetch_add(1, std::memory_order_relaxed);
}

template <class T>
std::size_t TypeId() {
  static const std::size_t id = NextTypeId();  // one static per instantiation; init is thread-safe
  return id;
}
}  // namespace step2

int main() {
  {
    using namespace step1;  // your TypeId
    // TEST 1: a number per type
    {
      struct Price {};
      struct Volume {};
      std::size_t price = TypeId<Price>();
      std::size_t volume = TypeId<Volume>();
      assert(price == 0 && volume == 1 &&
             "TypeId<T>() should number types 0, 1, 2... in order of first use");
      assert(TypeId<Price>() == price && TypeId<Volume>() == volume &&
             "TypeId<T>() should return the same number for the same type every time");
      assert(TypeId<int>() == 2 && TypeId<const int>() == 3 &&
             "int and const int are different types and should get different numbers");
    }
    // END TEST 1
  }
  {
    using namespace step2;  // your TypeId
    // TEST 2: many threads
    {
      struct Bid {};
      struct Ask {};
      // 8 threads ask for two new types at the same time, half of them in each order
      std::vector<std::size_t> bid(8), ask(8);
      {
        std::vector<std::jthread> ts;
        for (int i = 0; i < 8; ++i) {
          ts.emplace_back([&, i] {
            if (i % 2 == 0) {
              bid[i] = TypeId<Bid>();
              ask[i] = TypeId<Ask>();
            } else {
              ask[i] = TypeId<Ask>();
              bid[i] = TypeId<Bid>();
            }
          });
        }
      }  // all joined
      for (int i = 0; i < 8; ++i) {
        assert(bid[i] == bid[0] && ask[i] == ask[0] &&
               "every thread should get the same number for a type");
      }
      assert(bid[0] != ask[0] &&
             "two types first asked for at the same time should get different numbers");
    }
    // END TEST 2
  }
  return 0;
}
