// Retry with backoff and a deadline, one function per stage.
// Time and sleeping are passed in, so the tests run instantly and repeatably.
#include <algorithm>
#include <cassert>
#include <chrono>
#include <condition_variable>
#include <expected>
#include <functional>
#include <mutex>
#include <random>
#include <stop_token>
#include <string>
#include <thread>
#include <vector>

using ms = std::chrono::milliseconds;
struct Error {
  bool retryable;
  std::string msg;
};
using Result = std::expected<int, Error>;
using Op = std::function<Result()>;
using Sleep = std::function<void(ms)>;

// ---- Stage A: up to N attempts ---------------------------------------------------
Result RetryA(const Op& op, int attempts) {
  Result r = op();
  for (int i = 1; i < attempts && !r; ++i) {
    r = op();
  }
  return r;  // the last result: success, or the last error
}

// ---- Stage B: exponential backoff with jitter ------------------------------------
struct Backoff {
  ms base{100}, cap{10'000};
  ms delay(int attempt, std::mt19937& rng) const {  // attempt 0, 1, 2, ...
    auto exp = std::min<long long>(cap.count(), base.count() << std::min(attempt, 30));
    std::uniform_int_distribution<long long> d(0, exp);  // "full jitter": anywhere in [0, exp]
    return ms(d(rng));
  }
};
Result RetryB(const Op& op, int attempts, const Backoff& b, std::mt19937& rng, const Sleep& sleep) {
  Result r = op();
  for (int i = 1; i < attempts && !r; ++i) {
    sleep(b.delay(i - 1, rng));
    r = op();
  }
  return r;
}

// ---- Stage C: overall deadline, and only retry errors that can succeed later ----
Result RetryC(const Op& op, const Backoff& b, std::mt19937& rng, const Sleep& sleep,
              const std::function<ms()>& now, ms deadline) {
  for (int attempt = 0;; ++attempt) {
    Result r = op();
    if (r || !r.error().retryable) {
      return r;  // success, or retrying can't help
    }
    ms wait = b.delay(attempt, rng);
    if (now() + wait >= deadline) {
      return r;  // the next try would land past the deadline
    }
    sleep(wait);
  }
}

// ---- Extension: cancellable from another thread -----------------------------------
// The sleep wakes early when stop is requested; the loop then gives up.
Result RetryCancellable(const Op& op, const Backoff& b, std::mt19937& rng, std::stop_token st) {
  std::mutex m;
  std::condition_variable_any cv;
  for (int attempt = 0;; ++attempt) {
    Result r = op();
    if (r || !r.error().retryable || st.stop_requested()) {
      return r;
    }
    std::unique_lock lk(m);
    cv.wait_for(lk, st, b.delay(attempt, rng), [] { return false; });  // returns early on stop
    if (st.stop_requested()) {
      return std::unexpected(Error{false, "cancelled"});
    }
  }
}

int main() {
  {
    auto Retry = RetryA;  // your Retry
    // TEST 1: up to N attempts
    {
      int calls = 0;
      auto flaky = [&]() -> Result {
        if (++calls < 3) {
          return std::unexpected(Error{true, "busy"});
        }
        return 42;
      };
      assert(Retry(flaky, 5) == 42 && calls == 3 &&
             "Retry() should return the value after two retryable failures");
      calls = 0;
      assert(!Retry(flaky, 2) && calls == 2 && "Retry() should give up after max attempts");
    }
    // END TEST 1
  }

  {
    auto Retry = RetryB;  // your Retry
    // TEST 2: backoff with jitter
    {
      // delays grow and stay within [0, base * 2^k], capped
      std::mt19937 rng(1);
      std::vector<ms> slept;
      int calls = 0;
      auto always_busy = [&]() -> Result {
        ++calls;
        return std::unexpected(Error{true, "busy"});
      };
      Backoff b{ms(100), ms(1000)};
      assert(!Retry(always_busy, 6, b, rng, [&](ms d) { slept.push_back(d); }) &&
             "Retry() should fail when every attempt is busy");
      assert(calls == 6 && slept.size() == 5 &&
             "Retry() should try 6 times and sleep only between attempts");
      for (size_t k = 0; k < slept.size(); ++k) {
        assert(slept[k] >= ms(0) && slept[k] <= std::min(ms(100 << k), ms(1000)) &&
               "Retry() should keep each delay within [0, min(base * 2^k, cap)]");
      }
    }
    // END TEST 2
  }

  {
    auto Retry = RetryC;  // your Retry
    // TEST 3: deadline, and errors not worth retrying
    {
      std::mt19937 rng(1);
      int calls = 0;
      auto always_busy = [&]() -> Result {
        ++calls;
        return std::unexpected(Error{true, "busy"});
      };
      Backoff b{ms(100), ms(1000)};
      ms fake_now{0};
      auto now = [&] { return fake_now; };
      auto sleep = [&](ms d) { fake_now += d; };
      assert(!Retry(always_busy, b, rng, sleep, now, ms(3000)) &&
             "Retry() should fail once the deadline is reached");
      assert(fake_now < ms(3000) && calls >= 2 &&
             "Retry() should stop before the deadline after retrying");
      calls = 0;
      auto permanent = [&]() -> Result {
        ++calls;
        return std::unexpected(Error{false, "bad request"});
      };
      assert(!Retry(permanent, b, rng, sleep, now, ms(1'000'000)) && calls == 1 &&
             "Retry() should not retry a permanent error");
    }
    // END TEST 3
  }

  {
    // RetryCancellable is a new name, so nothing to map.
    // TEST EXTRA: cancellation from another thread
    {
      std::mt19937 rng(1);
      auto busy = []() -> Result { return std::unexpected(Error{true, "busy"}); };
      Backoff slow{ms(5000), ms(5000)};
      Result res = 0;
      auto start = std::chrono::steady_clock::now();
      {
        std::jthread t([&](std::stop_token st) { res = RetryCancellable(busy, slow, rng, st); });
        std::this_thread::sleep_for(ms(50));  // let it reach the 5 s backoff
        t.request_stop();
      }  // all joined
      assert(!res && res.error().msg == "cancelled" &&
             "RetryCancellable() should return a cancelled error on stop");
      assert(std::chrono::steady_clock::now() - start < ms(1000) &&
             "RetryCancellable() should wake at once on stop, not after 5 s");
    }
    // END TEST EXTRA
  }
  return 0;
}
