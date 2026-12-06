// Scheduling callables that take parameters.
#include <cassert>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <utility>

using Time = int64_t;
using Id = uint64_t;

class Scheduler {
 public:
  // 1. Arguments bound when scheduling: schedule(t, f, a, b) later runs f(a, b).
  //    Args are moved or copied into the task, so they outlive the caller's variables.
  template <class F, class... Args>
  Id schedule(Time due, F&& f, Args&&... args) {
    return add(due, [f = std::forward<F>(f), ... args = std::forward<Args>(args)](Time) mutable {
      std::invoke(std::move(f), std::move(args)...);  // runs once, so it may move the args out
    });
  }
  // 2. Arguments supplied when it fires: the callback learns when it actually ran.
  Id schedule_with_time(Time due, std::move_only_function<void(Time fired_at)> f) {
    return add(due, std::move(f));
  }
  void run_due(Time now) {
    while (!q_.empty() && q_.begin()->first.first <= now) {
      auto node = q_.extract(q_.begin());
      node.mapped()(now);
    }
  }

 private:
  using Task = std::move_only_function<void(Time)>;  // C++23: holds move-only captures
  Id add(Time due, Task t) {
    q_.emplace(std::pair{due, next_}, std::move(t));
    return next_++;
  }
  std::map<std::pair<Time, Id>, Task> q_;
  Id next_ = 0;
};

struct Order {
  int expired = 0;
  void expire(int reason) {
    expired = reason;
  }
};

int main() {
  Scheduler s;
  int sum = 0;
  s.schedule(1, [&](int a, int b) { sum = a + b; }, 2, 3);

  std::string msg = "hello";
  std::string seen;
  s.schedule(1, [&](const std::string& m) { seen = m; }, msg);  // copied now
  msg = "changed";                                              // doesn't affect the task

  auto owned = std::make_unique<int>(7);  // move-only argument: std::function couldn't hold it
  int got = 0;
  s.schedule(1, [&](std::unique_ptr<int> p) { got = *p; }, std::move(owned));

  Order o;
  s.schedule(1, &Order::expire, &o, 42);  // member function: std::invoke handles it

  Time when = -1;
  s.schedule_with_time(1, [&](Time t) { when = t; });

  s.run_due(5);
  assert(sum == 5 && seen == "hello" && got == 7 && o.expired == 42 && when == 5 &&
         "schedule() and schedule_with_time() should pass args to the callback");
  return 0;
}
