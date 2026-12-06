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
    Queue q1;
    std::thread consumer([&] {
      assert(q1.pop() == 1 && q1.pop() == 2 &&
             "pop() should wait for and return items in push order");
    });
    // consumer is now waiting on an empty queue
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    q1.push(1);
    q1.push(2);
    consumer.join();

    // 4 producers and 4 consumers, 1000 items each way
    Queue q2;
    std::atomic<long> sum{0};
    {
      std::vector<std::jthread> ts;
      for (int t = 0; t < 4; ++t) {
        ts.emplace_back([&] {
          for (int i = 1; i <= 1000; ++i) {
            q2.push(i);
          }
        });
        ts.emplace_back([&] {
          for (int i = 0; i < 1000; ++i) {
            sum += q2.pop();
          }
        });
      }
    }  // all joined
    assert(sum == 4L * 500500 && "pop() should deliver every pushed item exactly once");
  }
  // END TEST 1

  // Paste each later TEST block here, below END TEST 1.
}
