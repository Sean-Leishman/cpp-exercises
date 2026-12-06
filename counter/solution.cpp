// Count live objects, one class per stage.
#include <atomic>
#include <cassert>
#include <thread>
#include <utility>
#include <vector>

// ---- Stage A: count live objects of one class -------------------------------
class CounterA {
 public:
  CounterA() {
    ++count_;
  }
  CounterA(const CounterA&) {
    ++count_;  // forget this constructor and copies are never counted
  }
  CounterA& operator=(const CounterA&) = default;  // assignment creates no new object
  ~CounterA() {
    --count_;
  }
  static int count() {
    return count_;
  }

 private:
  inline static int count_ = 0;  // C++17; before that, define it in one .cpp
};

// ---- Stage B: thread-safe ---------------------------------------------------
class CounterB {
 public:
  CounterB() {
    count_.fetch_add(1, std::memory_order_relaxed);
  }
  CounterB(const CounterB&) : CounterB() {}
  CounterB& operator=(const CounterB&) = default;
  ~CounterB() {
    count_.fetch_sub(1, std::memory_order_relaxed);
  }
  static int count() {
    return count_.load(std::memory_order_relaxed);
  }

 private:
  inline static std::atomic<int> count_{0};  // relaxed: only the count itself matters
};

// ---- Stage C: a separate count per type (CRTP) ------------------------------
template <class T>
class Counted {
 public:
  static int alive() {
    return alive_.load(std::memory_order_relaxed);
  }

 protected:  // only usable as a base class
  Counted() {
    alive_.fetch_add(1, std::memory_order_relaxed);
  }
  Counted(const Counted&) : Counted() {}
  Counted(Counted&&) noexcept : Counted() {}  // a moved-from object still exists
  Counted& operator=(const Counted&) = default;
  Counted& operator=(Counted&&) = default;
  ~Counted() {
    alive_.fetch_sub(1, std::memory_order_relaxed);
  }

 private:
  inline static std::atomic<int> alive_{0};  // one per T: Counted<Order> and Counted<Trade> differ
};

int main() {
  {
    using Counter = CounterA;  // your Counter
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
  }
  {
    using Counter = CounterB;  // your Counter
    // TEST 2: thread-safe
    {
      std::vector<std::vector<Counter>> kept(4);
      std::vector<std::thread> threads;
      for (int t = 0; t < 4; ++t) {
        threads.emplace_back([&kept, t] {
          for (int i = 0; i < 100000; ++i) {
            Counter a;
            Counter b = a;
          }
          kept[t].resize(1000);
        });
      }
      for (auto& th : threads) {
        th.join();
      }
      assert(Counter::count() == 4000 &&
             "count() should be exact when threads create and destroy objects at once");
      kept.clear();
      assert(Counter::count() == 0 && "count() should return to 0 once every object is destroyed");
    }
    // END TEST 2
  }
  // TEST 3: a separate count per type
  {
    struct Order : Counted<Order> {};
    struct Trade : Counted<Trade> {};
    {
      Order o1, o2;
      Trade t;
      Order o3 = std::move(o1);  // o1 still exists until its destructor runs
      assert(Order::alive() == 3 && Trade::alive() == 1 &&
             "each type should have its own count, and a moved-from object still counts");
    }
    assert(Order::alive() == 0 && Trade::alive() == 0 &&
           "alive() should return to 0 once every object is destroyed");
  }
  // END TEST 3
  return 0;
}
