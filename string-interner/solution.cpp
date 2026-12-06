// String interner, one class per stage.
#include <cassert>
#include <cstdint>
#include <cstring>
#include <deque>
#include <memory>
#include <mutex>
#include <shared_mutex>
#include <string>
#include <string_view>
#include <thread>
#include <unordered_map>
#include <vector>

using Id = uint32_t;

// ---- Stage A: works, but allocates on every lookup and stores each name twice ----
class InternerA {
 public:
  Id intern(std::string_view s) {
    auto [it, inserted] = ids_.try_emplace(std::string(s), static_cast<Id>(names_.size()));
    if (inserted) {
      names_.push_back(it->first);
    }
    return it->second;
  }
  std::string_view name(Id id) const {
    return names_.at(id);
  }

 private:
  std::unordered_map<std::string, Id> ids_;
  std::vector<std::string> names_;
};

// ---- Stage B trap (a common first attempt) ----------------
// Keys are views into names_. When the vector grows it moves its strings, and a
// short string keeps its characters inside the std::string object (small-string
// optimisation), so the views now point at freed memory.
class InternerBroken {
 public:
  Id intern(std::string_view s) {
    if (auto it = ids_.find(s); it != ids_.end()) {
      return it->second;
    }
    names_.emplace_back(s);
    ids_.emplace(names_.back(), static_cast<Id>(names_.size() - 1));
    return static_cast<Id>(names_.size() - 1);
  }
  std::string_view name(Id id) const {
    return names_.at(id);
  }

 private:
  std::vector<std::string> names_;
  std::unordered_map<std::string_view, Id> ids_;
};

// ---- Stage B fix: stable storage, no allocation on a hit ----------------------
class InternerB {
 public:
  Id intern(std::string_view s) {
    if (auto it = ids_.find(s); it != ids_.end()) {
      return it->second;  // hit: no allocation
    }
    const std::string& stored = names_.emplace_back(s);  // deque never moves existing elements
    Id id = static_cast<Id>(names_.size() - 1);
    ids_.emplace(stored, id);
    return id;
  }
  std::string_view name(Id id) const {
    return names_.at(id);
  }

 private:
  std::deque<std::string> names_;
  std::unordered_map<std::string_view, Id> ids_;  // views into names_
};

// ---- Stage C: one arena of characters instead of one allocation per name ------
class InternerC {
 public:
  Id intern(std::string_view s) {
    if (auto it = ids_.find(s); it != ids_.end()) {
      return it->second;
    }
    std::string_view stored = store(s);
    Id id = static_cast<Id>(names_.size());
    names_.push_back(stored);
    ids_.emplace(stored, id);
    return id;
  }
  // Valid for as long as the interner lives: blocks are never freed or moved.
  std::string_view name(Id id) const {
    return names_.at(id);
  }

 private:
  static constexpr size_t kBlock = 64 * 1024;
  std::string_view store(std::string_view s) {
    if (s.size() > kBlock / 4) {  // big strings get their own allocation
      big_.push_back(std::make_unique<char[]>(s.size()));
      std::memcpy(big_.back().get(), s.data(), s.size());
      return {big_.back().get(), s.size()};
    }
    if (blocks_.empty() || used_ + s.size() > kBlock) {
      blocks_.push_back(std::make_unique<char[]>(kBlock));
      used_ = 0;
    }
    char* p = blocks_.back().get() + used_;
    std::memcpy(p, s.data(), s.size());
    used_ += s.size();
    return {p, s.size()};
  }
  std::vector<std::unique_ptr<char[]>> blocks_, big_;
  size_t used_ = 0;
  std::vector<std::string_view> names_;  // the vector may move its views; the characters stay put
  std::unordered_map<std::string_view, Id> ids_;
};

// ---- Extension: many threads, mostly hits ------------------------------------
class InternerConcurrent {
 public:
  Id intern(std::string_view s) {
    {
      std::shared_lock lk(m_);  // many readers at once
      if (auto it = ids_.find(s); it != ids_.end()) {
        return it->second;
      }
    }
    std::unique_lock lk(m_);
    // Check again: another thread may have added it between the two locks.
    if (auto it = ids_.find(s); it != ids_.end()) {
      return it->second;
    }
    const std::string& stored = names_.emplace_back(s);
    Id id = static_cast<Id>(names_.size() - 1);
    ids_.emplace(stored, id);
    return id;
  }
  std::string_view name(Id id) const {
    std::shared_lock lk(m_);
    return names_.at(id);  // safe to use after unlocking: deque elements never move
  }

 private:
  mutable std::shared_mutex m_;  // mutable: the const name() must lock it
  std::deque<std::string> names_;
  std::unordered_map<std::string_view, Id> ids_;
};

// The step 2 test, as a template so `./a.out trap` can run it on InternerBroken.
template <class I>
void BasicTest() {
  I in;
  auto a = in.intern("apple"), b = in.intern("banana");
  std::string s = "apple";
  assert(in.intern(s) == a && a != b &&
         "intern() should give distinct ids and the same id for a repeat");
  std::vector<decltype(a)> ids;
  for (int i = 0; i < 5000; ++i) {
    ids.push_back(in.intern("k" + std::to_string(i)));  // force growth
  }
  for (int i = 0; i < 5000; ++i) {
    assert(in.intern("k" + std::to_string(i)) == ids[i] &&
           "intern() should find every string again after growth");
  }
  assert(in.name(a) == "apple" && in.name(b) == "banana" && in.intern("k4") == in.intern("k4") &&
         "name() and intern() should stay stable after growth");
}

int main(int argc, char**) {
  if (argc > 1) {  // ./a.out trap: the broken version crashes the step 2 test in a normal build
    BasicTest<InternerBroken>();
    return 0;
  }

  {
    using Interner = InternerA;  // your Interner
    // TEST 1: intern and name
    {
      Interner in;
      auto a = in.intern("AAPL"), m = in.intern("MSFT");
      assert(a != m && in.intern("AAPL") == a &&
             "intern() should give distinct ids and the same id for a repeat");
      for (int i = 0; i < 1000; ++i) {
        in.intern("S" + std::to_string(i));
      }
      assert(in.name(a) == "AAPL" && in.name(m) == "MSFT" &&
             "name() should still return the original strings after growth");
    }
    // END TEST 1
  }

  {
    using Interner = InternerB;  // your Interner
    // TEST 2: no second copy, no allocation on a hit
    {
      Interner in;
      auto a = in.intern("apple"), b = in.intern("banana");
      std::string s = "apple";
      assert(in.intern(s) == a && a != b &&
             "intern() should give distinct ids and the same id for a repeat");
      std::vector<decltype(a)> ids;
      for (int i = 0; i < 5000; ++i) {
        ids.push_back(in.intern("k" + std::to_string(i)));  // force growth
      }
      for (int i = 0; i < 5000; ++i) {
        assert(in.intern("k" + std::to_string(i)) == ids[i] &&
               "intern() should find every string again after growth");
      }
      assert(in.name(a) == "apple" && in.name(b) == "banana" &&
             in.intern("k4") == in.intern("k4") &&
             "name() and intern() should stay stable after growth");
    }
    // END TEST 2
  }

  {
    using Interner = InternerC;  // your Interner
    // TEST 3: one arena of characters
    {
      Interner c;
      std::string big(40000, 'x');
      auto id = c.intern(big);
      for (int i = 0; i < 20000; ++i) {
        c.intern("w" + std::to_string(i));
      }
      assert(c.name(id) == big && c.intern(big) == id &&
             "name() should still return a large string after many interns");
    }
    // END TEST 3
  }

  {
    using Interner = InternerConcurrent;  // your Interner
    // TEST EXTRA: many threads, mostly lookups
    {
      Interner in;
      std::vector<std::thread> ts;
      std::vector<std::vector<decltype(in.intern(""))>> got(4);
      for (int t = 0; t < 4; ++t) {
        ts.emplace_back([&, t] {
          for (int i = 0; i < 2000; ++i) {
            got[t].push_back(in.intern("s" + std::to_string(i % 500)));
          }
        });
      }
      for (auto& th : ts) {
        th.join();
      }
      for (int t = 1; t < 4; ++t) {
        assert(got[t] == got[0] && "intern() should give every thread the same ids");
      }
      assert(in.name(got[0][7]) == "s7" &&
             "name() should return the string interned under concurrency");
    }
    // END TEST EXTRA
  }
  return 0;
}
