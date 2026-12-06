// Shared object cache, one class per stage.
#include <atomic>
#include <cassert>
#include <chrono>
#include <functional>
#include <future>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

// ---- Stage A: load once, keep forever ----------------------------------------
template <class K, class V>
class CacheA {
 public:
  std::shared_ptr<const V> get(const K& k, const std::function<V(const K&)>& load) {
    if (auto it = m_.find(k); it != m_.end()) {
      return it->second;
    }
    auto p = std::make_shared<const V>(load(k));
    m_.emplace(k, p);
    return p;  // problem to discuss: nothing is ever freed
  }

 private:
  std::unordered_map<K, std::shared_ptr<const V>> m_;
};

// ---- Stage B: share while in use, free when nobody needs it --------------------
template <class K, class V>
class CacheB {
 public:
  std::shared_ptr<const V> get(const K& k, const std::function<V(const K&)>& load) {
    if (auto it = m_.find(k); it != m_.end()) {
      if (auto p = it->second.lock()) {
        return p;  // someone still holds it: share it
      }
      m_.erase(it);  // expired: drop the stale entry
    }
    auto p = std::make_shared<const V>(load(k));
    m_.emplace(k, p);  // weak_ptr: the cache itself doesn't keep the object alive
    return p;
  }
  size_t entries() const {
    return m_.size();
  }

 private:
  std::unordered_map<K, std::weak_ptr<const V>> m_;
};

// ---- Stage C: many threads, simplest: one lock around all of get() ------------
// Correct and loads each key once, but a slow load makes every other caller wait.
template <class K, class V>
class LockedCache {
 public:
  std::shared_ptr<const V> get(const K& k, const std::function<V(const K&)>& load) {
    std::lock_guard lk(mu_);
    if (auto it = m_.find(k); it != m_.end()) {
      if (auto p = it->second.lock()) {
        return p;
      }
      m_.erase(it);
    }
    auto p = std::make_shared<const V>(load(k));
    m_.emplace(k, p);
    return p;
  }
  size_t entries() const {
    std::lock_guard lk(mu_);
    return m_.size();
  }

 private:
  // mutable: the const entries() must lock it
  mutable std::mutex mu_;
  std::unordered_map<K, std::weak_ptr<const V>> m_;
};

// ---- Extra: don't block other keys while one is loading -------------------------
// The first thread to miss puts a "loading" marker (a shared_future) in the map and
// loads WITHOUT holding the lock. Threads that miss the same key wait on that future.
template <class K, class V>
class ConcurrentCache {
 public:
  using Ptr = std::shared_ptr<const V>;
  Ptr get(const K& k, const std::function<V(const K&)>& load) {
    std::unique_lock lk(m_);
    if (auto it = ready_.find(k); it != ready_.end()) {
      if (auto p = it->second.lock()) {
        return p;
      }
      ready_.erase(it);
    }
    if (auto it = loading_.find(k); it != loading_.end()) {
      auto f = it->second;  // copy the future before unlocking
      lk.unlock();
      return f.get();  // waits for the loader; rethrows if it failed
    }
    std::promise<Ptr> promise;
    loading_.emplace(k, promise.get_future().share());
    lk.unlock();  // never hold the lock during the slow load
    try {
      Ptr v = std::make_shared<const V>(load(k));
      lk.lock();
      ready_[k] = v;
      loading_.erase(k);
      lk.unlock();
      promise.set_value(v);
      return v;
    } catch (...) {
      lk.lock();
      loading_.erase(k);  // let a later call try again
      lk.unlock();
      promise.set_exception(std::current_exception());
      throw;
    }
  }
  size_t entries() const {
    std::lock_guard lk(m_);
    return ready_.size();
  }

 private:
  mutable std::mutex m_;
  std::unordered_map<K, std::weak_ptr<const V>> ready_;
  std::unordered_map<K, std::shared_future<Ptr>> loading_;
};

int main() {
  using Cache = CacheA<std::string, std::string>;  // your Cache
  // TEST 1: load once
  int loads = 0;
  auto load = [&](const std::string& k) {
    ++loads;
    return "data:" + k;
  };
  Cache c;
  c.get("x", load);
  c.get("x", load);
  assert(loads == 1 && "get() should load a key only once");
  // TODO: once you have chosen what get() returns, check it holds "data:x"
  // and that both calls give you the same object.
  // END TEST 1

  {
    using Cache = CacheB<std::string, std::string>;  // your Cache
    // TEST 2: free what nobody uses
    {
      loads = 0;
      Cache c;
      {
        auto a = c.get("x", load);
        auto b = c.get("x", load);
        assert(&*a == &*b && loads == 1 &&
               "get() should share one object while a caller still holds it");
      }
      auto again = c.get("x", load);  // everyone let go: loaded again
      assert(loads == 2 && *again == "data:x" && c.entries() == 1 &&
             "get() should reload once every holder has released the object");
    }
    // END TEST 2
  }

  {
    using Cache = LockedCache<std::string, std::string>;  // your Cache
    // TEST 3: many threads, load once
    {
      Cache c;
      std::atomic<int> n{0};
      auto slow = [&](const std::string& k) {
        ++n;
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
        return "data:" + k;
      };
      std::vector<decltype(c.get("x", slow))> got(8);
      std::vector<std::thread> ts;
      for (int i = 0; i < 8; ++i) {
        ts.emplace_back([&, i] { got[i] = c.get("x", slow); });
      }
      for (auto& t : ts) {
        t.join();
      }
      assert(n == 1 && "get() should run the loader once for concurrent callers of a key");
      for (auto& g : got) {
        assert(&*g == &*got[0] && "get() should hand every concurrent caller the same object");
      }
    }
    // END TEST 3
  }

  {
    using Cache = ConcurrentCache<std::string, std::string>;  // your Cache
    // TEST EXTRA: don't block other keys while one is loading
    {
      Cache c;
      auto y = c.get("y", load);
      auto very_slow = [&](const std::string& k) {
        std::this_thread::sleep_for(std::chrono::milliseconds(300));
        return "data:" + k;
      };
      std::thread loader([&] { c.get("x", very_slow); });
      // give the slow load time to start
      std::this_thread::sleep_for(std::chrono::milliseconds(50));
      auto start = std::chrono::steady_clock::now();
      auto again = c.get("y", load);
      auto waited = std::chrono::steady_clock::now() - start;
      loader.join();
      assert(&*again == &*y && waited < std::chrono::milliseconds(150) &&
             "get() of a cached key should not wait for another key's load");

      std::vector<std::thread> ts;
      std::atomic<int> attempts{0};
      auto failing = [&](const std::string&) -> std::string {
        ++attempts;
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
        throw std::runtime_error("disk error");
      };
      std::atomic<int> errors{0};
      ts.clear();
      for (int i = 0; i < 4; ++i) {
        ts.emplace_back([&] {
          try {
            c.get("bad", failing);
          } catch (const std::runtime_error&) {
            ++errors;
          }
        });
      }
      for (auto& t : ts) {
        t.join();
      }
      assert(errors == 4 && "get() should rethrow the loader's error to every waiting caller");
      assert(*c.get("bad", load) == "data:bad" &&
             "get() should retry the load after a failed attempt");
    }
    // END TEST EXTRA
  }
  return 0;
}
