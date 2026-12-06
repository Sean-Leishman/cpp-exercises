// Timer scheduler, one class per stage.
#include <cassert>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <queue>
#include <thread>
#include <tuple>
#include <unordered_map>
#include <utility>
#include <vector>

using Time = int64_t;
using Id = uint64_t;

// ---- Stage A: schedule and run_due with a min-heap -------------------------
class SchedulerA {
 public:
  Id schedule(Time due, std::function<void()> fn) {
    q_.push({due, next_, std::move(fn)});
    return next_++;
  }
  void run_due(Time now) {
    while (!q_.empty() && q_.top().due <= now) {
      auto fn = q_.top().fn;  // top() is const, so this copies the function: worth asking about
      q_.pop();
      fn();
    }
  }

 private:
  struct Timer {
    Time due;
    Id id;
    std::function<void()> fn;
  };
  struct Later {
    bool operator()(const Timer& a, const Timer& b) const {
      return std::tie(a.due, a.id) > std::tie(b.due, b.id);  // equal times run in schedule order
    }
  };
  std::priority_queue<Timer, std::vector<Timer>, Later> q_;
  Id next_ = 0;
};

// ---- Stage B: cheap cancel, and callbacks that change the scheduler --------
class SchedulerB {
 public:
  Id schedule(Time due, std::function<void()> fn) {
    Id id = next_++;
    q_.emplace(std::pair{due, id}, std::move(fn));
    due_.emplace(id, due);
    return id;
  }
  bool cancel(Id id) {
    auto it = due_.find(id);
    if (it == due_.end()) {
      return false;  // already ran or cancelled
    }
    q_.erase({it->second, id});
    due_.erase(it);
    return true;
  }
  void run_due(Time now) {
    while (!q_.empty() && q_.begin()->first.first <= now) {
      // remove BEFORE calling: the callback may cancel or schedule
      auto node = q_.extract(q_.begin());
      due_.erase(node.key().second);
      node.mapped()();
    }
  }
  std::optional<Time> next_due() const {
    if (q_.empty()) {
      return std::nullopt;
    }
    return q_.begin()->first.first;
  }
  // Used by the threaded extension: take what's due, run it outside the lock.
  std::vector<std::function<void()>> take_due(Time now) {
    std::vector<std::function<void()>> out;
    while (!q_.empty() && q_.begin()->first.first <= now) {
      auto node = q_.extract(q_.begin());
      due_.erase(node.key().second);
      out.push_back(std::move(node.mapped()));
    }
    return out;
  }
  size_t size() const {
    return q_.size();
  }

 private:
  std::map<std::pair<Time, Id>, std::function<void()>> q_;  // ordered by (due, id)
  std::unordered_map<Id, Time> due_;  // id -> due, to find the entry to cancel
  Id next_ = 0;
};

// ---- Stage C: an RAII handle that cancels when it goes out of scope --------
// The handle holds a weak_ptr, so it is safe even if the scheduler dies first.
class SchedulerC;
class TimerHandle {
 public:
  TimerHandle() = default;
  TimerHandle(std::weak_ptr<SchedulerB> s, Id id) : s_(std::move(s)), id_(id) {}
  TimerHandle(TimerHandle&& o) noexcept : s_(std::move(o.s_)), id_(o.id_) {
    o.s_.reset();
  }
  TimerHandle& operator=(TimerHandle&& o) noexcept {
    if (this != &o) {
      cancel();
      s_ = std::move(o.s_);
      id_ = o.id_;
      o.s_.reset();
    }
    return *this;
  }
  TimerHandle(const TimerHandle&) = delete;  // two handles would cancel the same timer twice
  TimerHandle& operator=(const TimerHandle&) = delete;
  ~TimerHandle() {
    cancel();
  }
  void cancel() {
    if (auto s = s_.lock()) {
      s->cancel(id_);  // scheduler already gone: nothing to do
    }
    s_.reset();
  }
  void release() {
    s_.reset();
  }  // let the timer fire even after the handle is gone
 private:
  std::weak_ptr<SchedulerB> s_;
  Id id_ = 0;
};

class SchedulerC {
 public:
  [[nodiscard]] TimerHandle schedule(Time due, std::function<void()> fn) {
    return TimerHandle(impl_, impl_->schedule(due, std::move(fn)));
  }
  void run_due(Time now) {
    impl_->run_due(now);
  }
  size_t size() const {
    return impl_->size();
  }

 private:
  std::shared_ptr<SchedulerB> impl_ = std::make_shared<SchedulerB>();
};

// ---- Extension: a worker thread that sleeps until the next deadline --------
class ThreadedScheduler {
 public:
  using Clock = std::chrono::steady_clock;
  ThreadedScheduler() : worker_([this] { run(); }) {}
  ~ThreadedScheduler() {
    {
      std::lock_guard lk(m_);
      stop_ = true;
    }
    cv_.notify_one();
    worker_.join();
  }
  Id schedule_in(std::chrono::milliseconds delay, std::function<void()> fn) {
    Id id;
    {
      std::lock_guard lk(m_);
      id = s_.schedule(Now() + delay.count(), std::move(fn));
    }
    cv_.notify_one();  // the new timer may be sooner than the one the worker is waiting for
    return id;
  }
  bool cancel(Id id) {
    std::lock_guard lk(m_);
    return s_.cancel(id);
  }

 private:
  static Time Now() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now().time_since_epoch())
        .count();
  }
  void run() {
    std::unique_lock lk(m_);
    while (!stop_) {
      if (auto next = s_.next_due()) {
        cv_.wait_until(lk, Clock::time_point(std::chrono::milliseconds(*next)));
      } else {
        cv_.wait(lk);
      }
      auto due = s_.take_due(Now());
      lk.unlock();  // never run user callbacks while holding the lock:
      for (auto& fn : due) {
        fn();  // a callback that calls schedule() would deadlock
      }
      lk.lock();
    }
  }
  std::mutex m_;
  std::condition_variable cv_;
  SchedulerB s_;
  bool stop_ = false;
  std::thread worker_;  // last: starts only after the members it uses exist
};

int main() {
  {
    using Scheduler = SchedulerA;  // your Scheduler
    // TEST 1: schedule and run_due
    {
      Scheduler s;
      std::vector<int> ran;
      s.schedule(10, [&] { ran.push_back(1); });
      s.schedule(5, [&] { ran.push_back(2); });
      s.schedule(10, [&] { ran.push_back(3); });
      s.run_due(4);
      assert(ran.empty() && "run_due() should not run timers that are not yet due");
      s.run_due(10);
      assert((ran == std::vector<int>{2, 1, 3}) &&
             "run_due() should run earliest first, ties in schedule order");
    }
    // END TEST 1
  }

  {
    using Scheduler = SchedulerB;  // your Scheduler
    // TEST 2: cancel, and callbacks that change the scheduler
    {
      Scheduler s;
      std::vector<int> ran;
      decltype(s.schedule(0, [] {})) b = 0;
      s.schedule(1, [&] {
        ran.push_back(1);
        s.cancel(b);
        s.schedule(3, [&] { ran.push_back(9); });
      });
      b = s.schedule(2, [&] { ran.push_back(2); });
      auto c = s.schedule(2, [&] { ran.push_back(3); });
      assert(s.cancel(c) && !s.cancel(c) && "cancel() should succeed once and then return false");
      s.run_due(5);
      assert((ran == std::vector<int>{1, 9}) &&
             "run_due() should honour cancels and schedules made by callbacks");
      assert(s.size() == 0 && "size() should be 0 once every timer has run or been cancelled");
    }
    // END TEST 2
  }

  {
    using Scheduler = SchedulerC;  // your Scheduler
    // TEST 3: an RAII handle
    {
      // handle cancels on destruction; release() keeps the timer
      {
        Scheduler s;
        int fired = 0;
        {
          auto h = s.schedule(1, [&] { ++fired; });
        }  // handle dropped: cancelled
        auto keep = s.schedule(1, [&] { ++fired; });
        auto moved = std::move(keep);  // ownership moves; still one timer
        s.run_due(1);
        assert(fired == 1 && "~TimerHandle() should cancel; a moved handle should keep its timer");
        auto r = s.schedule(2, [&] { ++fired; });
        r.release();
        s.run_due(2);
        assert(fired == 2 && "release() should keep the timer after the handle is gone");
      }
      // the scheduler can die first
      {
        TimerHandle outlives;
        {
          Scheduler s;
          outlives = s.schedule(1, [] {});
        }  // scheduler destroyed first
      }  // handle's destructor is still safe
    }
    // END TEST 3
  }

  {
    // ThreadedScheduler is a new class, so nothing to map.
    // TEST EXTRA: a worker thread on a real clock
    {
      std::mutex m;
      std::vector<int> order;
      {
        ThreadedScheduler s;
        s.schedule_in(std::chrono::milliseconds(60), [&] {
          std::lock_guard lk(m);
          order.push_back(2);
        });
        s.schedule_in(std::chrono::milliseconds(20), [&] {
          std::lock_guard lk(m);
          order.push_back(1);
        });
        auto x = s.schedule_in(std::chrono::milliseconds(40), [&] {
          std::lock_guard lk(m);
          order.push_back(99);
        });
        s.cancel(x);
        std::this_thread::sleep_for(std::chrono::milliseconds(150));
      }
      assert((order == std::vector<int>{1, 2}) &&
             "schedule_in() should fire in time order and skip cancelled timers");
    }
    // END TEST EXTRA
  }
  return 0;
}
