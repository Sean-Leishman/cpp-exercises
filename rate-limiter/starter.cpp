// Rate limiter. Write your code above main(); the tests are in main() below.
#include <cassert>
#include <cstdint>

// TODO: write a class RateLimiter(rate_per_sec, burst) with allow(now).
// Allow bursts of up to `burst` requests, refilling at `rate_per_sec` per second.
// `now` is in milliseconds and passed in by the tests; there is no real clock.

int main() {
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

  // Paste each later TEST block here, below END TEST 1.
}
