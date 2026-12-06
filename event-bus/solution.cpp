// Event bus with RAII subscriptions, one class per stage.
#include <atomic>
#include <cassert>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>

// ---- Stage A: subscribe and publish -------------------------------------------
template <class Event>
class BusA {
 public:
  void subscribe(std::function<void(const Event&)> fn) {
    handlers_.push_back(std::move(fn));
  }
  void publish(const Event& e) {
    for (auto& h : handlers_) {
      h(e);
    }
  }

 private:
  std::vector<std::function<void(const Event&)>> handlers_;
};

// ---- Stage B: unsubscribe, even from inside a handler ---------------------------
template <class Event>
class BusB {
 public:
  using Id = uint64_t;
  Id subscribe(std::function<void(const Event&)> fn) {
    handlers_.emplace(next_, std::move(fn));
    return next_++;
  }
  void unsubscribe(Id id) {
    handlers_.erase(id);
  }
  void publish(const Event& e) {
    // A handler may unsubscribe itself or others, or subscribe new ones. Looping over
    // handlers_ directly would use invalidated iterators, so loop over a copy of the ids.
    std::vector<Id> ids;
    for (auto& [id, h] : handlers_) {
      ids.push_back(id);
    }
    for (Id id : ids) {
      auto it = handlers_.find(id);
      if (it == handlers_.end()) {
        continue;  // removed earlier in this publish: skip it
      }
      auto fn = it->second;  // copy: a handler that unsubscribes itself would otherwise
      fn(e);                 // destroy the std::function it is running inside
    }
  }

 private:
  std::map<Id, std::function<void(const Event&)>> handlers_;
  Id next_ = 0;
};

// ---- Stage C + extension: RAII subscriptions, safe from many threads ------------
// Subscriptions hold a weak_ptr to the bus's state, so they're safe if the bus dies
// first. The handler list is copy-on-write: publish takes a snapshot under the lock
// and calls handlers without it, so a handler can subscribe or publish freely.
template <class Event>
class Bus {
  using Fn = std::function<void(const Event&)>;
  using Map = std::map<uint64_t, std::shared_ptr<Fn>>;
  struct State {
    std::mutex m;
    std::shared_ptr<const Map> handlers = std::make_shared<const Map>();
    uint64_t next = 0;
  };

 public:
  class Subscription {
   public:
    Subscription() = default;
    Subscription(std::weak_ptr<State> s, uint64_t id) : s_(std::move(s)), id_(id) {}
    Subscription(Subscription&& o) noexcept : s_(std::move(o.s_)), id_(o.id_) {
      o.s_.reset();
    }
    Subscription& operator=(Subscription&& o) noexcept {
      if (this != &o) {
        reset();
        s_ = std::move(o.s_);
        id_ = o.id_;
        o.s_.reset();
      }
      return *this;
    }
    Subscription(const Subscription&) = delete;
    Subscription& operator=(const Subscription&) = delete;
    ~Subscription() {
      reset();
    }
    void reset() {
      if (auto s = s_.lock()) {
        std::lock_guard lk(s->m);
        auto next = std::make_shared<Map>(*s->handlers);
        next->erase(id_);
        s->handlers = std::move(next);
      }
      s_.reset();
    }

   private:
    std::weak_ptr<State> s_;
    uint64_t id_ = 0;
  };

  [[nodiscard]] Subscription subscribe(Fn fn) {
    std::lock_guard lk(s_->m);
    auto next = std::make_shared<Map>(*s_->handlers);
    uint64_t id = s_->next++;
    next->emplace(id, std::make_shared<Fn>(std::move(fn)));
    s_->handlers = std::move(next);
    return Subscription(s_, id);
  }
  void publish(const Event& e) {
    std::shared_ptr<const Map> snap;
    {
      std::lock_guard lk(s_->m);
      snap = s_->handlers;
    }
    for (auto& [id, h] : *snap) {
      (*h)(e);  // no lock held while handlers run
    }
  }

 private:
  std::shared_ptr<State> s_ = std::make_shared<State>();
};

int main() {
  {
    using EventBus = BusA<std::string>;  // your EventBus
    // TEST 1: subscribe and publish
    {
      EventBus b;
      std::vector<std::string> got;
      b.subscribe([&](const std::string& e) { got.push_back("1:" + e); });
      b.subscribe([&](const std::string& e) { got.push_back("2:" + e); });
      b.publish("tick");
      assert((got == std::vector<std::string>{"1:tick", "2:tick"}) &&
             "publish() should call every handler in subscribe order");
    }
    // END TEST 1
  }
  {
    using EventBus = BusB<std::string>;  // your EventBus
    // TEST 2: unsubscribe, even from inside a handler
    {
      EventBus b;
      std::vector<std::string> log;
      EventBus::Id self = 0, other = 0;
      self = b.subscribe([&](const std::string&) {
        log.push_back("self");
        b.unsubscribe(self);
        b.unsubscribe(other);
      });
      other = b.subscribe([&](const std::string&) { log.push_back("other"); });
      b.subscribe([&](const std::string&) { log.push_back("third"); });
      b.publish("1");
      b.publish("2");
      assert((log == std::vector<std::string>{"self", "third", "third"}) &&
             "unsubscribe() during publish() should skip removed handlers");
    }
    // END TEST 2
  }
  {
    using EventBus = Bus<std::string>;  // your EventBus
    // TEST 3: an RAII subscription
    {
      {
        // the step 1 test, keeping each Subscription alive
        EventBus b;
        std::vector<std::string> got;
        auto s1 = b.subscribe([&](const std::string& e) { got.push_back("1:" + e); });
        auto s2 = b.subscribe([&](const std::string& e) { got.push_back("2:" + e); });
        b.publish("tick");
        assert((got == std::vector<std::string>{"1:tick", "2:tick"}) &&
               "publish() should call every handler in subscribe order");
      }
      {
        // the step 2 test, unsubscribing by resetting a Subscription
        EventBus b;
        std::vector<std::string> log;
        EventBus::Subscription self, other;
        other = b.subscribe([&](const std::string&) { log.push_back("other"); });
        self = b.subscribe([&](const std::string&) {
          log.push_back("self");
          self.reset();
          other.reset();
        });
        auto third = b.subscribe([&](const std::string&) { log.push_back("third"); });
        b.publish("1");
        b.publish("2");
        assert((log == std::vector<std::string>{"other", "self", "third", "third"}) &&
               "unsubscribing during publish() should be safe and stop later publishes");
      }
      {
        EventBus b;
        std::vector<std::string> got;
        {
          auto s = b.subscribe([&](const std::string& e) { got.push_back(e); });
          b.publish("a");
        }  // subscription dropped
        b.publish("b");
        assert((got == std::vector<std::string>{"a"}) &&
               "dropping the Subscription should unsubscribe its handler");

        EventBus::Subscription outlives;
        {
          EventBus tmp;
          outlives = tmp.subscribe([](const std::string&) {});
        }
      }  // bus destroyed first; subscription's destructor is still safe
    }
    // END TEST 3
  }
  {
    using EventBus = Bus<std::string>;  // your EventBus
    // TEST EXTRA: publish and subscribe from many threads
    {
      EventBus b;
      std::atomic<long> total{0};
      auto keep = b.subscribe([&](const std::string&) { ++total; });
      std::vector<std::thread> ts;
      for (int t = 0; t < 4; ++t) {
        ts.emplace_back([&] {
          for (int i = 0; i < 1000; ++i) {
            b.publish("x");
            // subscribe and unsubscribe while others publish
            auto temp = b.subscribe([](const std::string&) {});
          }
        });
      }
      for (auto& t : ts) {
        t.join();
      }
      assert(total == 4000 && "publish() should reach the handler once per call across threads");
    }
    // END TEST EXTRA
  }
  return 0;
}
