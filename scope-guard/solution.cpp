// Run code when a scope ends, one class per stage.
#include <cassert>
#include <exception>
#include <stdexcept>
#include <type_traits>
#include <utility>

// ---- Stage A + B: run a callable when the scope ends, unless dismissed ------
template <class F>
class ScopeGuard {
 public:
  explicit ScopeGuard(F f) : f_(std::move(f)) {}
  ScopeGuard(ScopeGuard&& o) noexcept
      : f_(std::move(o.f_)), active_(std::exchange(o.active_, false)) {}
  ScopeGuard(const ScopeGuard&) = delete;  // a copy would run the action twice
  ScopeGuard& operator=(const ScopeGuard&) = delete;
  ScopeGuard& operator=(ScopeGuard&&) = delete;
  ~ScopeGuard() {
    if (active_) {
      f_();  // destructors are noexcept: f must not throw
    }
  }
  void dismiss() noexcept {
    active_ = false;  // "commit": skip the rollback
  }

 private:
  F f_;
  bool active_ = true;
};

// ---- Stage C: run only if the scope is left by an exception -----------------
template <class F>
class ScopeFail {
 public:
  explicit ScopeFail(F f) : f_(std::move(f)), entered_(std::uncaught_exceptions()) {}
  ScopeFail(const ScopeFail&) = delete;
  ScopeFail& operator=(const ScopeFail&) = delete;
  ~ScopeFail() {
    if (std::uncaught_exceptions() > entered_) {  // more in flight than when we were made
      f_();
    }
  }

 private:
  F f_;
  int entered_;
};

int main() {
  // TEST 1: run code at scope exit
  {
    int n = 0;
    {
      ScopeGuard g([&] { ++n; });
    }
    assert(n == 1 && "the action should run when the scope ends");
    try {
      ScopeGuard g([&] { ++n; });
      throw std::runtime_error("write failed");
    } catch (const std::runtime_error&) {
    }
    assert(n == 2 && "the action should run when an exception leaves the scope");
  }
  // END TEST 1
  // TEST 2: dismiss, and moving a guard
  {
    int n = 0;
    {
      ScopeGuard g([&] { ++n; });
      g.dismiss();
    }
    assert(n == 0 && "dismiss() should stop the action from running");
    {
      ScopeGuard a([&] { ++n; });
      ScopeGuard b = std::move(a);
    }
    assert(n == 1 && "a moved-from guard should not run the action");
    auto action = [&] { ++n; };
    static_assert(!std::is_copy_constructible_v<ScopeGuard<decltype(action)>> &&
                  "copying a guard should not compile: the action would run twice");
  }
  // END TEST 2
  // TEST 3: roll back only on an exception
  {
    int rollbacks = 0;
    {
      ScopeFail f([&] { ++rollbacks; });
    }
    assert(rollbacks == 0 && "ScopeFail should not run when the scope ends normally");
    try {
      ScopeFail f([&] { ++rollbacks; });
      throw std::runtime_error("write failed");
    } catch (const std::runtime_error&) {
    }
    assert(rollbacks == 1 && "ScopeFail should run when an exception leaves the scope");
    struct Cleanup {
      int* rollbacks;
      ~Cleanup() {
        ScopeFail f([this] { ++*rollbacks; });  // this scope ends normally
      }
    };
    try {
      Cleanup c{&rollbacks};
      throw std::runtime_error("write failed");
    } catch (const std::runtime_error&) {
    }
    assert(rollbacks == 1 &&
           "a ScopeFail made during unwinding should not run when its own scope ends normally");
  }
  // END TEST 3
  return 0;
}
