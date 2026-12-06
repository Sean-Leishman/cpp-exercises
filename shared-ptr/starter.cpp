// Mini shared_ptr. Write your code above main(); the tests are in main() below.
#include <atomic>
#include <cassert>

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

// TODO: write a class template SharedPtr<T> that owns a T* made with new.
// Copying a SharedPtr shares the object; the object is deleted when the last copy goes away.
// get(), operator*, operator-> and use_count() (how many SharedPtrs share it; 0 when empty).

int main() {
  // TEST 1: copying shares ownership
  {
    SharedPtr<Tracked> empty;
    assert(!empty.get() && empty.use_count() == 0 && "a default SharedPtr should be empty");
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
  }
  // END TEST 1

  // Paste each later TEST block here, below END TEST 1.
}
