# Retry With Backoff

Error handling and time: retries, exponential backoff with jitter, a deadline, retryable errors. About 15–20 minutes.

| Step | Ask for | Minutes |
| --- | --- | --- |
| 1 | Up to N attempts | 0–5 |
| 2 | Exponential backoff with jitter | 5–10 |
| 3 | An overall deadline; only retry retryable errors | 10–16 |
| Extra | Cancellation from another thread | spare time |

---

## 1. Send this

> A call to another service sometimes fails because it's busy. Write a function that retries it. Make the test in `main()` pass, and add tests as you go.

Build and run: `clang++ -std=c++23 -pthread starter.cpp && ./a.out`. No output means every `assert` passed.

```cpp
#include <cassert>
#include <chrono>
#include <expected>
#include <functional>
#include <string>

using ms = std::chrono::milliseconds;
struct Error { bool retryable; std::string msg; };
using Result = std::expected<int, Error>;  // a value, or an error

// Call op until it succeeds, at most `attempts` times. Return the last result.
// (Later stages add sleeping between attempts; sleep is passed in so tests don't wait.)
Result Retry(const std::function<Result()>& op, int attempts) {
  (void)attempts;
  return op();  // TODO
}

// ---- Tests ----
int main() {
  int calls = 0;
  auto flaky = [&]() -> Result {
    if (++calls < 3) return std::unexpected(Error{true, "busy"});
    return 42;
  };
  assert(Retry(flaky, 5) == 42 && calls == 3);
}
```

---

## 2. Then send these, one at a time

### Step 2: backoff with jitter

> The service is overloaded and 1,000 clients each retry instantly. Wait between attempts: exponential backoff with a cap and jitter. Pass the sleep in so tests record the delays instead of waiting.

Expected shape:

```cpp
struct Backoff {
  ms base{100}, cap{10'000};
  ms delay(int attempt, std::mt19937& rng) const;  // attempt 0, 1, 2, ...
};
Result Retry(const std::function<Result()>& op, int attempts, const Backoff& b,
             std::mt19937& rng, const std::function<void(ms)>& sleep);
```

Test to add (the solution calls each step's function `RetryA`, `RetryB`, `RetryC`; here they are all overloads of `Retry`):

```cpp
#include <algorithm>
#include <random>
#include <vector>

// delays grow and stay within [0, base * 2^k], capped
std::mt19937 rng(1);
std::vector<ms> slept;
calls = 0;
auto always_busy = [&]() -> Result { ++calls; return std::unexpected(Error{true, "busy"}); };
Backoff b{ms(100), ms(1000)};
assert(!Retry(always_busy, 6, b, rng, [&](ms d) { slept.push_back(d); }));
assert(calls == 6 && slept.size() == 5);
for (size_t k = 0; k < slept.size(); ++k)
  assert(slept[k] >= ms(0) && slept[k] <= std::min(ms(100 << k), ms(1000)));
```

### Step 3: a deadline, and errors not worth retrying

> Give up after an overall deadline, and don't retry errors that can't succeed.

Expected shape: `Result Retry(op, const Backoff& b, std::mt19937& rng, sleep, const std::function<ms()>& now, ms deadline)`. No attempt count.

Tests to add (after the step 2 test; they reuse `rng`, `b` and `always_busy`):

```cpp
ms fake_now{0};
auto now = [&] { return fake_now; };
auto sleep = [&](ms d) { fake_now += d; };
calls = 0;
assert(!Retry(always_busy, b, rng, sleep, now, ms(3000)));
assert(fake_now < ms(3000) && calls >= 2);
calls = 0;
auto permanent = [&]() -> Result { ++calls; return std::unexpected(Error{false, "bad request"}); };
assert(!Retry(permanent, b, rng, sleep, now, ms(1'000'000)) && calls == 1);
```

---

## 3. Solution

[`solution.cpp`](solution.cpp): one function per step (`RetryA`, `RetryB`, `RetryC`) plus the extra, all tested in its `main()`.

- **Step 1:** call once, then loop `for (int i = 1; i < attempts && !r; ++i) r = op();` and return the last result, so a failure carries the last error.
- **Step 2:** `Backoff::delay` computes `min(cap, base << min(attempt, 30))` and picks uniformly in `[0, that]` ("full jitter"). Sleep `delay(i - 1)` before each retry.
- **Step 3:** return at once on success or a non-retryable error; before sleeping, return if `now() + wait >= deadline` (the next try would land past it).
- **Extra:** `RetryCancellable` takes a `std::stop_token` and sleeps with `condition_variable_any::wait_for(lk, st, wait, pred)`, which returns early on stop; it then returns a "cancelled" error.

---

## 4. What you may run into

**Common mistakes**
- Retrying everything forever.
- No cap, so the delay grows to hours or the shift overflows.
- No jitter, so clients that failed together retry together.
- Calling `std::this_thread::sleep_for` directly, so the tests take minutes.
- Never asking whether the operation is safe to repeat.

**Questions and answers**
- *If every attempt fails, what should it return?* The last error, so the caller sees why it failed. Returning a bare `false` loses that.
- *1,000 clients each retry instantly against an overloaded service. What happens?* They hammer it harder (a retry storm), so wait between attempts.
- *Why the randomness?* Clients that failed at the same moment would otherwise retry at the same moments too, in synchronised waves. Jitter spreads them out. "Full jitter" (uniform between 0 and the backoff) spreads load best.
- *How do you test this without waiting?* Pass the sleep function (and the clock, and the random generator) in; tests record what it would have slept.
- *Which errors should you retry?* Ones that might succeed later: timeouts, "busy" or "unavailable", a dropped connection. Not ones that will fail the same way: bad input, permission denied, not found. Retrying those just wastes time and load.
- *Is it safe to retry a request that timed out?* Only if it's idempotent: the first attempt may have succeeded and only the reply was lost. Retrying "debit £100" could debit twice; fix it with an idempotency key the server deduplicates on.
- *Why a deadline as well as an attempt limit?* The caller cares about total time, not attempt counts; backoff makes later attempts slower. Many systems pass the deadline down to the service so it can give up too.

**Extras, if there's time**
- Cancellation from another thread (in the solution): a sleep that can be woken (a condition variable, `std::stop_token` in C++20), not a plain `sleep_for` that blocks shutdown for seconds. Expected shape: `Result RetryCancellable(op, const Backoff& b, std::mt19937& rng, std::stop_token st)`. Test: request a stop during a 5-second backoff and check it returns at once.

  ```cpp
  #include <stop_token>
  #include <thread>

  std::stop_source src;
  Result res = 0;
  std::thread t([&] { res = RetryCancellable(always_busy, Backoff{ms(5000), ms(5000)}, rng, src.get_token()); });
  std::this_thread::sleep_for(ms(50));
  auto start = std::chrono::steady_clock::now();
  src.request_stop();
  t.join();
  assert(!res && res.error().msg == "cancelled");
  assert(std::chrono::steady_clock::now() - start < ms(1000));  // woke immediately, not after 5 s
  ```
