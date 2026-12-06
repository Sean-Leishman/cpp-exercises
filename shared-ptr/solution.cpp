// Mini shared_ptr, one version per step.
#include <atomic>
#include <cassert>
#include <thread>
#include <utility>
#include <vector>

struct Tracked {  // counts live objects, so the tests can see when one is deleted
  static inline std::atomic<int> alive{0};
  int v;
  explicit Tracked(int x) : v(x) {
    ++alive;
  }
  ~Tracked() {
    --alive;
  }
};

// ---- Step 1: a shared count on the heap ----
namespace step1 {
template <class T>
class SharedPtr {
 public:
  SharedPtr() = default;
  explicit SharedPtr(T* p) : ptr_(p), cnt_(p ? new long(1) : nullptr) {}
  SharedPtr(const SharedPtr& o) : ptr_(o.ptr_), cnt_(o.cnt_) {
    if (cnt_) {
      ++*cnt_;
    }
  }
  SharedPtr& operator=(const SharedPtr&) = delete;  // assignment comes in step 2
  ~SharedPtr() {
    if (cnt_ && --*cnt_ == 0) {
      delete ptr_;
      delete cnt_;  // the count is shared too: the last owner frees it
    }
  }
  T* get() const {
    return ptr_;
  }
  T& operator*() const {
    return *ptr_;
  }
  T* operator->() const {
    return ptr_;
  }
  long use_count() const {
    return cnt_ ? *cnt_ : 0;
  }

 private:
  T* ptr_ = nullptr;
  long* cnt_ = nullptr;
};
}  // namespace step1

// ---- Step 2: assignment and moves ----
namespace step2 {
template <class T>
class SharedPtr {
 public:
  SharedPtr() = default;
  explicit SharedPtr(T* p) : ptr_(p), cnt_(p ? new long(1) : nullptr) {}
  SharedPtr(const SharedPtr& o) noexcept : ptr_(o.ptr_), cnt_(o.cnt_) {
    if (cnt_) {
      ++*cnt_;
    }
  }
  SharedPtr(SharedPtr&& o) noexcept
      : ptr_(std::exchange(o.ptr_, nullptr)), cnt_(std::exchange(o.cnt_, nullptr)) {}
  SharedPtr& operator=(SharedPtr o) noexcept {  // copy-and-swap: handles self-assignment
    swap(o);
    return *this;
  }
  ~SharedPtr() {
    if (cnt_ && --*cnt_ == 0) {
      delete ptr_;
      delete cnt_;
    }
  }
  void swap(SharedPtr& o) noexcept {
    std::swap(ptr_, o.ptr_);
    std::swap(cnt_, o.cnt_);
  }
  T* get() const noexcept {
    return ptr_;
  }
  T& operator*() const noexcept {
    return *ptr_;
  }
  T* operator->() const noexcept {
    return ptr_;
  }
  long use_count() const noexcept {
    return cnt_ ? *cnt_ : 0;
  }

 private:
  T* ptr_ = nullptr;
  long* cnt_ = nullptr;
};
}  // namespace step2

// ---- Step 3: copies from many threads ----
namespace step3 {
template <class T>
class SharedPtr {
 public:
  SharedPtr() = default;
  explicit SharedPtr(T* p) : ptr_(p), cnt_(p ? new std::atomic<long>(1) : nullptr) {}
  SharedPtr(const SharedPtr& o) noexcept : ptr_(o.ptr_), cnt_(o.cnt_) {
    if (cnt_) {
      cnt_->fetch_add(1, std::memory_order_relaxed);  // relaxed is enough to increment
    }
  }
  SharedPtr(SharedPtr&& o) noexcept
      : ptr_(std::exchange(o.ptr_, nullptr)), cnt_(std::exchange(o.cnt_, nullptr)) {}
  SharedPtr& operator=(SharedPtr o) noexcept {  // copy-and-swap: handles self-assignment
    swap(o);
    return *this;
  }
  ~SharedPtr() {
    // acq_rel: the last owner must see every other owner's writes before deleting.
    if (cnt_ && cnt_->fetch_sub(1, std::memory_order_acq_rel) == 1) {
      delete ptr_;
      delete cnt_;
    }
  }
  void swap(SharedPtr& o) noexcept {
    std::swap(ptr_, o.ptr_);
    std::swap(cnt_, o.cnt_);
  }
  T* get() const noexcept {
    return ptr_;
  }
  T& operator*() const noexcept {
    return *ptr_;
  }
  T* operator->() const noexcept {
    return ptr_;
  }
  long use_count() const noexcept {
    return cnt_ ? cnt_->load(std::memory_order_relaxed) : 0;
  }

 private:
  T* ptr_ = nullptr;
  std::atomic<long>* cnt_ = nullptr;
};
}  // namespace step3

int main() {
  {
    using namespace step1;  // your SharedPtr
    // TEST 1: copying shares ownership
    {
      {
        SharedPtr<Tracked> a(new Tracked(7));
        assert(a.use_count() == 1 && a->v == 7 && (*a).v == 7 &&
               "a new SharedPtr should own its object alone");
        {
          SharedPtr<Tracked> b = a;
          assert(a.use_count() == 2 && b.use_count() == 2 && b.get() == a.get() &&
                 "copying should share the object");
        }
        assert(a.use_count() == 1 && Tracked::alive == 1 &&
               "destroying a copy should not delete the object");
      }
      assert(Tracked::alive == 0 && "the last copy going away should delete the object");
      SharedPtr<Tracked> empty;
      assert(!empty.get() && empty.use_count() == 0 && "a default SharedPtr should be empty");
    }
    // END TEST 1
  }
  {
    using namespace step2;  // your SharedPtr
    // TEST 2: assignment and moves
    {
      {
        SharedPtr<Tracked> a(new Tracked(7));
        SharedPtr<Tracked> b(new Tracked(8));
        b = a;
        assert(Tracked::alive == 1 && a.use_count() == 2 && b->v == 7 &&
               "assignment should release the old object and share the new one");
        SharedPtr<Tracked>& alias = b;
        b = alias;  // self-assignment
        assert(a.use_count() == 2 && b->v == 7 && "self-assignment should change nothing");
        SharedPtr<Tracked> c = std::move(b);
        assert(!b.get() && c->v == 7 && a.use_count() == 2 &&
               "a move should transfer ownership without changing the count");
        c = SharedPtr<Tracked>();
        assert(a.use_count() == 1 && "assigning an empty SharedPtr should release ownership");
      }
      assert(Tracked::alive == 0 && "the last copy going away should delete the object");
    }
    // END TEST 2
  }
  {
    using namespace step3;  // your SharedPtr
    // TEST 3: many threads
    {
      {
        SharedPtr<Tracked> a(new Tracked(7));
        std::vector<std::thread> ts;  // copies and destroys from many threads
        for (int i = 0; i < 8; ++i) {
          ts.emplace_back([a] {
            for (int j = 0; j < 10000; ++j) {
              SharedPtr<Tracked> t = a;
              (void)t;
            }
          });
        }
        for (auto& t : ts) {
          t.join();
        }
        assert(a.use_count() == 1 && Tracked::alive == 1 &&
               "copies made and destroyed on other threads should leave the count exact");
      }
      assert(Tracked::alive == 0 && "the last copy going away should delete the object");
    }
    // END TEST 3
  }
  return 0;
}
