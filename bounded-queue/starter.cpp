// Bounded blocking queue. Write your code above main(); the tests are in main() below.
#include <cassert>
#include <chrono>
#include <deque>
#include <thread>

// TODO: write a class Queue that producer and consumer threads share.
// push(int) adds an item; pop() waits until there's an item, then returns it.

int main() {
  Queue q;
  std::thread consumer([&] {
    assert(q.pop() == 1 && q.pop() == 2 && "pop() should wait for and return items in push order");
  });
  std::this_thread::sleep_for(
      std::chrono::milliseconds(50));  // consumer is now waiting on an empty queue
  q.push(1);
  q.push(2);
  consumer.join();
}
