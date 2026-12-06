// Bounded blocking queue. Write your code above main(); the tests are in main() below.
#include <atomic>
#include <cassert>
#include <chrono>
#include <deque>
#include <thread>
#include <vector>

// TODO: write a class Queue that producer and consumer threads share.
// push(int) adds an item; pop() waits until there's an item, then returns it.

int main() {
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

  // Paste each later TEST block here, below END TEST 1.
}
