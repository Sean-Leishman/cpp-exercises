// Event bus. Write your code above main(); the tests are in main() below.
#include <cassert>
#include <functional>
#include <string>
#include <vector>

// TODO: write a class EventBus.
// subscribe(handler) registers a handler; publish(event) calls every handler, in subscribe order.

int main() {
  EventBus b;
  std::vector<std::string> got;
  b.subscribe([&](const std::string& e) { got.push_back("1:" + e); });
  b.subscribe([&](const std::string& e) { got.push_back("2:" + e); });
  b.publish("tick");
  assert((got == std::vector<std::string>{"1:tick", "2:tick"}) &&
         "publish() should call every handler in subscribe order");
}
