// Bounded blocking queue: starter file. Code on top, tests in main() below.
#include <cassert>
#include <chrono>
#include <deque>
#include <thread>

// A queue shared by producer and consumer threads. pop() waits until there's an item.
class Queue {
 public:
  void push(int v) { q_.push_back(v); }  // TODO: make it safe from many threads
  int pop() {                            // TODO: wait until there's an item
    int v = q_.front();
    q_.pop_front();
    return v;
  }
 private:
  std::deque<int> q_;
};

int main() {
  Queue q;
  std::thread consumer([&] { assert(q.pop() == 1 && q.pop() == 2 && "pop() should wait for and return items in push order"); });
  std::this_thread::sleep_for(std::chrono::milliseconds(50));  // consumer is now waiting on an empty queue
  q.push(1);
  q.push(2);
  consumer.join();
}
