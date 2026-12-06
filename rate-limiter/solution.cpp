// Rate limiter, one class per stage. Times are in milliseconds.
#include <algorithm>
#include <cassert>
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

using Time = int64_t;

// ---- Stage A: one token bucket ----------------------------------------------------
// Holds up to `burst` tokens and refills at `rate` tokens per second. Each request
// spends one token. Refilling lazily on each call means no timer thread is needed.
class TokenBucket {
 public:
  TokenBucket(double rate_per_sec, double burst, Time now = 0)
      : rate_(rate_per_sec / 1000.0), burst_(burst), tokens_(burst), last_(now) {}
  bool allow(Time now) {
    tokens_ = std::min(burst_, tokens_ + (now - last_) * rate_);
    last_ = now;
    if (tokens_ < 1.0) {
      return false;
    }
    tokens_ -= 1.0;
    return true;
  }
  // A bucket idle this long is full again, so forgetting it changes nothing.
  bool idle_and_full(Time now) const {
    return tokens_ + (now - last_) * rate_ >= burst_;
  }

 private:
  double rate_, burst_, tokens_;
  Time last_;
};

// ---- Stage B: one bucket per client, without unbounded memory ----------------------
class PerClientLimiter {
 public:
  PerClientLimiter(double rate, double burst) : rate_(rate), burst_(burst) {}
  bool allow(const std::string& client, Time now) {
    auto it = buckets_.try_emplace(client, rate_, burst_, now).first;  // new client starts full
    return it->second.allow(now);
  }
  // Call now and then (e.g. every few seconds): drops clients whose bucket has refilled.
  size_t evict_idle(Time now) {
    return std::erase_if(buckets_, [&](const auto& kv) { return kv.second.idle_and_full(now); });
  }
  size_t clients() const {
    return buckets_.size();
  }

 private:
  double rate_, burst_;
  std::unordered_map<std::string, TokenBucket> buckets_;
};

// ---- Stage C: compare with an exact sliding window ---------------------------------
// At most `limit` requests in any window of `window` ms. Exact, but stores every
// request time: memory grows with the limit, where a bucket needs two numbers.
class SlidingWindow {
 public:
  SlidingWindow(size_t limit, Time window) : limit_(limit), window_(window) {}
  bool allow(Time now) {
    while (!times_.empty() && times_.front() <= now - window_) {
      times_.pop_front();
    }
    if (times_.size() >= limit_) {
      return false;
    }
    times_.push_back(now);
    return true;
  }

 private:
  size_t limit_;
  Time window_;
  std::deque<Time> times_;
};

// ---- Extension: many threads, many clients ----------------------------------------
// One lock for everything would serialise every request. Split clients over shards,
// each with its own lock, so threads on different clients rarely contend.
class ShardedLimiter {
 public:
  ShardedLimiter(double rate, double burst, size_t shards = 16) : shards_(shards) {
    for (auto& s : shards_) {
      s.limiter = std::make_unique<PerClientLimiter>(rate, burst);
    }
  }
  bool allow(const std::string& client, Time now) {
    Shard& s = shards_[std::hash<std::string>{}(client) % shards_.size()];
    std::lock_guard lk(s.m);
    return s.limiter->allow(client, now);
  }

 private:
  struct Shard {
    std::mutex m;
    std::unique_ptr<PerClientLimiter> limiter;
  };
  std::vector<Shard> shards_;
};

int main() {
  using RateLimiter = TokenBucket;  // your RateLimiter
  // TEST 1: one limiter
  // 10 per second, bursts of 3
  RateLimiter r(10, 3);
  assert(r.allow(0) && r.allow(0) && r.allow(0) &&
         "allow() should permit a burst of 3 requests at once");
  assert(!r.allow(0) && "allow() should refuse once the burst is used up");
  assert(!r.allow(50) && "allow() should refuse while only half a request has refilled");
  assert(r.allow(100) && "allow() should permit again once a request refills after 100 ms");
  assert(r.allow(1000) && r.allow(1000) && r.allow(1000) && !r.allow(1000) &&
         "allow() should cap refilled requests at the burst size of 3");
  // END TEST 1

  // TEST 2: one bucket per client
  {
    PerClientLimiter l(1, 1);
    assert(l.allow("a", 0) && !l.allow("a", 0) && l.allow("b", 0) &&
           "allow() should keep each client's budget separate");
    assert(l.clients() == 2 && "clients() should count both clients seen so far");
    assert(l.evict_idle(500) == 0 &&
           "evict_idle() should keep clients whose buckets have not refilled");
    assert(l.evict_idle(1000) == 2 &&
           "evict_idle() should forget clients whose buckets are full again");
    assert(l.allow("a", 1000) &&
           "allow() should treat an evicted client as new with a full bucket");
  }
  // END TEST 2

  // TEST 3: exact sliding window
  {
    SlidingWindow w(2, 1000);
    assert(w.allow(0) && w.allow(10) && !w.allow(999) &&
           "allow() should refuse a third request inside the 1000 ms window");
    assert(w.allow(1000) && "allow() should permit once the oldest request leaves the window");
  }
  // END TEST 3

  // TEST EXTRA: many threads
  {
    ShardedLimiter l(1000, 100);
    std::vector<std::thread> ts;
    std::vector<int> allowed(4);
    for (int t = 0; t < 4; ++t) {
      ts.emplace_back([&, t] {
        for (int i = 0; i < 1000; ++i) {
          allowed[t] += l.allow("shared", 0) + l.allow("c" + std::to_string(t), 0);
        }
      });
    }
    for (auto& th : ts) {
      th.join();
    }
    int total = 0;
    for (int a : allowed) {
      total += a;
    }
    // "shared" gives 100 in total; each thread's own client gives 100.
    assert(total == 100 + 4 * 100 &&
           "allow() should grant each key exactly its limit across threads");
  }
  // END TEST EXTRA
  return 0;
}
