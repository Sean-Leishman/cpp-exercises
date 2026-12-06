// Bounded blocking queue with close(), one class per stage.
#include <atomic>
#include <cassert>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <memory>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <thread>
#include <utility>
#include <vector>

// ---- Stage A: unbounded queue, pop blocks until there's an item --------------
template <class T>
class QueueA {
 public:
  void push(T v) {
    {
      std::lock_guard lk(m_);
      q_.push_back(std::move(v));
    }
    not_empty_.notify_one();
  }
  T pop() {
    std::unique_lock lk(m_);
    // predicate: spurious wake-ups, missed notify
    not_empty_.wait(lk, [this] { return !q_.empty(); });
    T v = std::move(q_.front());
    q_.pop_front();
    return v;
  }

 private:
  std::mutex m_;
  std::condition_variable not_empty_;
  std::deque<T> q_;
};

// ---- Stage B: bounded, push waits while full ----------------------------------
template <class T>
class QueueB {
 public:
  explicit QueueB(size_t cap) : cap_(cap) {}
  void push(T v) {
    {
      std::unique_lock lk(m_);
      not_full_.wait(lk, [this] { return q_.size() < cap_; });
      q_.push_back(std::move(v));
    }
    not_empty_.notify_one();
  }
  T pop() {
    T v;
    {
      std::unique_lock lk(m_);
      not_empty_.wait(lk, [this] { return !q_.empty(); });
      v = std::move(q_.front());
      q_.pop_front();
    }
    not_full_.notify_one();  // a slot is free: wake one waiting producer
    return v;
  }

 private:
  std::mutex m_;
  std::condition_variable not_full_, not_empty_;  // two conditions, so we wake the right side
  std::deque<T> q_;
  const size_t cap_;
};

// ---- Stage C: close() --------------------------------------------------------
// After close(): push() returns false; pop() still drains what's queued, then
// returns nullopt. Every waiting thread wakes up.
template <class T>
class BoundedQueue {
 public:
  explicit BoundedQueue(size_t cap) : cap_(cap) {}
  bool push(T v) {
    {
      std::unique_lock lk(m_);
      not_full_.wait(lk, [this] { return closed_ || q_.size() < cap_; });
      if (closed_) {
        return false;  // closed while we waited, or before
      }
      q_.push_back(std::move(v));
    }
    not_empty_.notify_one();
    return true;
  }
  std::optional<T> pop() {
    std::optional<T> v;
    {
      std::unique_lock lk(m_);
      not_empty_.wait(lk, [this] { return closed_ || !q_.empty(); });
      if (q_.empty()) {
        return std::nullopt;  // closed and drained: tell the consumer to stop
      }
      v = std::move(q_.front());
      q_.pop_front();
    }
    not_full_.notify_one();
    return v;
  }
  void close() {
    {
      std::lock_guard lk(m_);
      closed_ = true;
    }
    not_full_.notify_all();   // every blocked producer must see closed_
    not_empty_.notify_all();  // every blocked consumer too
  }
  // ---- Extension: give up after a timeout -------------------------------------
  // Returns nullopt on timeout or when closed and empty; `closed` says which.
  std::optional<T> pop_for(std::chrono::milliseconds d, bool* closed = nullptr) {
    std::optional<T> v;
    {
      std::unique_lock lk(m_);
      bool ready = not_empty_.wait_for(lk, d, [this] { return closed_ || !q_.empty(); });
      if (closed) {
        *closed = closed_ && q_.empty();
      }
      if (!ready || q_.empty()) {
        return std::nullopt;
      }
      v = std::move(q_.front());
      q_.pop_front();
    }
    not_full_.notify_one();
    return v;
  }

 private:
  std::mutex m_;
  std::condition_variable not_full_, not_empty_;
  std::deque<T> q_;
  const size_t cap_;
  bool closed_ = false;
};

// ---- Step 4: RAII producers ------------------------------------------------------
// Copies share one shared_ptr whose "deleter" closes the queue (it never deletes it),
// so the queue closes when the last producer is gone, even if a producer throws.
class Producer {
 public:
  explicit Producer(BoundedQueue<int>& q)
      : q_(&q), closer_(&q, [](BoundedQueue<int>* p) { p->close(); }) {}
  bool push(int v) const {
    return q_->push(v);
  }

 private:
  BoundedQueue<int>* q_;
  std::shared_ptr<BoundedQueue<int>> closer_;
};

int main() {
  {
    using Queue = QueueA<int>;  // your Queue
    // TEST 1: push, and pop waits
    {
      {
        Queue q;
        std::thread consumer([&] {
          assert(q.pop() == 1 && q.pop() == 2 &&
                 "pop() should wait for and return items in push order");
        });
        // consumer is now waiting on an empty queue
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
        q.push(1);
        q.push(2);
        consumer.join();
      }
      {
        // 4 producers and 4 consumers, 1000 items each way
        Queue q;
        std::atomic<long> sum{0};
        std::vector<std::thread> ts;
        for (int p = 0; p < 4; ++p) {
          ts.emplace_back([&] {
            for (int i = 1; i <= 1000; ++i) {
              q.push(i);
            }
          });
        }
        for (int c = 0; c < 4; ++c) {
          ts.emplace_back([&] {
            for (int i = 0; i < 1000; ++i) {
              sum += q.pop();
            }
          });
        }
        for (auto& t : ts) {
          t.join();
        }
        assert(sum == 4L * 500500 && "pop() should deliver every pushed item exactly once");
      }
    }
    // END TEST 1
  }
  {
    using Queue = QueueB<int>;  // your Queue
    // TEST 2: a capacity
    {
      {
        // the step 1 test, with a capacity
        Queue q(2);
        std::thread consumer([&] {
          assert(q.pop() == 1 && q.pop() == 2 &&
                 "pop() should wait for and return items in push order");
        });
        // consumer is now waiting on an empty queue
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
        q.push(1);
        q.push(2);
        consumer.join();
      }
      {
        // the step 1 many-threads test, with a capacity: producers block too
        Queue q(2);
        std::atomic<long> sum{0};
        std::vector<std::thread> ts;
        for (int p = 0; p < 4; ++p) {
          ts.emplace_back([&] {
            for (int i = 1; i <= 1000; ++i) {
              q.push(i);
            }
          });
        }
        for (int c = 0; c < 4; ++c) {
          ts.emplace_back([&] {
            for (int i = 0; i < 1000; ++i) {
              sum += q.pop();
            }
          });
        }
        for (auto& t : ts) {
          t.join();
        }
        assert(sum == 4L * 500500 && "pop() should deliver every pushed item exactly once");
      }
      {
        Queue q(2);
        std::atomic<int> pushed{0};
        std::thread p([&] {
          for (int i = 0; i < 5; ++i) {
            q.push(i);
            ++pushed;
          }
        });
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
        assert(pushed == 2 && "push() should block once the queue holds 2 items");
        for (int i = 0; i < 5; ++i) {
          assert(q.pop() == i && "pop() should return items in FIFO order");
        }
        p.join();
      }
    }
    // END TEST 2
  }
  {
    using Queue = BoundedQueue<int>;  // your Queue
    // TEST 3: close()
    {
      {
        // 4 producers x 1000 items, 3 consumers; close after producers finish
        Queue q(8);
        std::atomic<long> sum{0}, count{0};
        std::vector<std::thread> prod, cons;
        for (int c = 0; c < 3; ++c) {
          cons.emplace_back([&] {
            while (auto v = q.pop()) {
              sum += *v;
              ++count;
            }
          });
        }
        for (int p = 0; p < 4; ++p) {
          prod.emplace_back([&] {
            for (int i = 1; i <= 1000; ++i) {
              assert(q.push(i) && "push() should succeed while the queue is open");
            }
          });
        }
        for (auto& t : prod) {
          t.join();
        }
        q.close();
        for (auto& t : cons) {
          t.join();  // consumers drained everything, then got nullopt
        }
        assert(count == 4000 && sum == 4L * 500500 &&
               "pop() should deliver every pushed item exactly once");
        assert(!q.push(1) && "push() should fail after close()");
      }
      {
        // close() wakes a producer blocked on full and a consumer blocked on empty
        Queue full(1);
        assert(full.push(1) && "push() should succeed on an open queue with room");
        std::thread blocked([&] {
          assert(!full.push(2) && "close() should wake a producer blocked on a full queue");
        });
        Queue empty(1);
        std::thread waiting([&] {
          assert(!empty.pop() && "close() should wake a consumer blocked on an empty queue");
        });
        std::this_thread::sleep_for(std::chrono::milliseconds(30));
        full.close();
        empty.close();
        blocked.join();
        waiting.join();
        assert(full.pop() == 1 && !full.pop() &&
               "pop() should deliver items queued before close(), then nullopt");
      }
    }
    // END TEST 3
  }
  {
    using Queue = BoundedQueue<int>;  // your Queue
    // TEST 4: RAII producers close the queue
    {
      {
        Queue q(4);
        std::atomic<long> sum{0};
        std::vector<std::thread> cons;
        for (int c = 0; c < 2; ++c) {
          cons.emplace_back([&] {
            while (auto v = q.pop()) {
              sum += *v;
            }
          });
        }
        {
          Producer p(q);
          std::vector<std::thread> prod;
          for (int i = 0; i < 3; ++i) {
            // each thread owns a copy of the producer
            prod.emplace_back([p] {
              for (int k = 1; k <= 100; ++k) {
                p.push(k);
              }
            });
          }
          for (auto& t : prod) {
            t.join();
          }
        }
        // the last Producer is gone, so the queue has closed itself and consumers finish
        for (auto& t : cons) {
          t.join();
        }
        assert(sum == 3 * 5050 && "the queue should close once every Producer is destroyed");
      }
      {
        Queue q(4);
        std::thread consumer([&] {
          while (q.pop()) {
          }
        });
        try {
          Producer p(q);
          p.push(1);
          throw std::runtime_error("producer failed");
        } catch (const std::runtime_error&) {
        }
        // would hang here if the throw had left the queue open
        consumer.join();
        assert(!q.push(2) && "a Producer destroyed by an exception should still close the queue");
      }
    }
    // END TEST 4
  }
  {
    using Queue = BoundedQueue<int>;  // your Queue
    // TEST EXTRA: pop with a timeout
    {
      Queue q(1);
      bool closed = true;
      assert(!q.pop_for(std::chrono::milliseconds(20), &closed) && !closed &&
             "pop_for() should time out and report the queue still open");
      q.close();
      assert(!q.pop_for(std::chrono::milliseconds(20), &closed) && closed &&
             "pop_for() should return empty and report closed after close()");
    }
    // END TEST EXTRA
  }
  return 0;
}
