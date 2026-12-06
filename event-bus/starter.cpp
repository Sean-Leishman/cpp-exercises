// Event bus: starter file. Code on top, tests in main() below.
#include <cassert>
#include <functional>
#include <string>
#include <vector>

class EventBus {
 public:
  using Handler = std::function<void(const std::string&)>;
  // Every handler subscribed so far is called on each publish.
  void subscribe(Handler h) { (void)h; }        // TODO
  void publish(const std::string& e) { (void)e; }  // TODO
};

int main() {
  EventBus b;
  std::vector<std::string> got;
  b.subscribe([&](const std::string& e) { got.push_back("1:" + e); });
  b.subscribe([&](const std::string& e) { got.push_back("2:" + e); });
  b.publish("tick");
  assert((got == std::vector<std::string>{"1:tick", "2:tick"}) && "publish() should call every handler in subscribe order");
}
