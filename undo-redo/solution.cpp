// Text editor with undo and redo, one class per stage.
#include <cassert>
#include <deque>
#include <memory>
#include <string>
#include <utility>
#include <variant>
#include <vector>

// ---- Stage A: undo/redo with two stacks of edits -------------------------------
// Each edit records enough to apply it and to reverse it.
class EditorA {
 public:
  void insert(size_t pos, const std::string& s) {
    apply({true, pos, s});
    push_undo({true, pos, s});
  }
  void erase(size_t pos, size_t len) {
    Edit e{false, pos, text_.substr(pos, len)};  // remember the erased text, to put it back
    apply(e);
    push_undo(e);
  }
  bool undo() {
    if (undo_.empty()) {
      return false;
    }
    Edit e = undo_.back();
    undo_.pop_back();
    apply(inverse(e));
    redo_.push_back(e);
    return true;
  }
  bool redo() {
    if (redo_.empty()) {
      return false;
    }
    Edit e = redo_.back();
    redo_.pop_back();
    apply(e);
    undo_.push_back(e);
    return true;
  }
  const std::string& text() const {
    return text_;
  }

 private:
  struct Edit {
    bool is_insert;
    size_t pos;
    std::string s;
  };
  static Edit inverse(const Edit& e) {
    return {!e.is_insert, e.pos, e.s};
  }
  void apply(const Edit& e) {
    if (e.is_insert) {
      text_.insert(e.pos, e.s);
    } else {
      text_.erase(e.pos, e.s.size());
    }
  }
  void push_undo(Edit e) {
    undo_.push_back(std::move(e));
    redo_.clear();  // a new edit makes the old redo history meaningless
  }
  std::string text_;
  std::vector<Edit> undo_, redo_;
};

// ---- Stage B + C: merge typing into one step; variant edits; capped history ----
struct Insert {
  size_t pos;
  std::string s;
};
struct Erase {
  size_t pos;
  std::string s;
};  // s = the text that was removed
using Edit = std::variant<Insert, Erase>;

class Editor {
 public:
  explicit Editor(size_t max_history = 1000) : max_(max_history) {}
  void insert(size_t pos, const std::string& s) {
    text_.insert(pos, s);
    // Stage B: typing right after the previous insert extends it, so one undo removes the word.
    if (!undo_.empty() && merge_open_) {
      if (auto* last = std::get_if<Insert>(&undo_.back());
          last && last->pos + last->s.size() == pos && s != " ") {
        last->s += s;
        redo_.clear();
        return;
      }
    }
    record(Insert{pos, s});
    merge_open_ = (s != " ");  // a space ends the word: the next letter starts a new undo step
  }
  void erase(size_t pos, size_t len) {
    std::string removed = text_.substr(pos, len);
    text_.erase(pos, len);
    record(Erase{pos, std::move(removed)});
    merge_open_ = false;
  }
  bool undo() {
    return step(undo_, redo_, /*reverse=*/true);
  }
  bool redo() {
    return step(redo_, undo_, /*reverse=*/false);
  }
  const std::string& text() const {
    return text_;
  }
  size_t history() const {
    return undo_.size();
  }

 private:
  void record(Edit e) {
    undo_.push_back(std::move(e));
    if (undo_.size() > max_) {
      undo_.pop_front();  // Stage C: cap memory by dropping the oldest step
    }
    redo_.clear();
  }
  bool step(std::deque<Edit>& from, std::deque<Edit>& to, bool reverse) {
    if (from.empty()) {
      return false;
    }
    Edit e = std::move(from.back());
    from.pop_back();
    std::visit(
        [&](const auto& op) {
          using T = std::decay_t<decltype(op)>;
          // undoing an insert erases, and so on
          bool insert_now = std::is_same_v<T, Insert> != reverse;
          if (insert_now) {
            text_.insert(op.pos, op.s);
          } else {
            text_.erase(op.pos, op.s.size());
          }
        },
        e);
    to.push_back(std::move(e));
    merge_open_ = false;
    return true;
  }
  std::string text_;
  std::deque<Edit> undo_, redo_;
  size_t max_;
  bool merge_open_ = false;
};

int main() {
  {
    using Editor = EditorA;  // your Editor
    // TEST 1: undo and redo
    {
      Editor ed;
      ed.insert(0, "world");
      ed.insert(0, "hello ");
      ed.erase(0, 1);
      assert(ed.text() == "ello world" && "insert() and erase() should apply edits to the text");
      assert(ed.undo() && ed.text() == "hello world" &&
             "undo() should revert the most recent edit");
      assert(ed.undo() && ed.text() == "world" && "undo() should revert the most recent edit");
      assert(ed.redo() && ed.text() == "hello world" &&
             "redo() should reapply the last undone edit");
      ed.insert(0, ">");  // a new edit clears redo
      assert(!ed.redo() && ed.text() == ">hello world" && "insert() should clear the redo history");
      while (ed.undo()) {
      }
      assert(ed.text() == "" && !ed.undo() &&
             "undo() should return false once all edits are undone");
    }
    // END TEST 1
  }
  // TEST 2: one undo step per word
  {
    Editor ed;
    for (char c : std::string("hello")) {
      ed.insert(ed.text().size(), std::string(1, c));  // typing
    }
    ed.insert(ed.text().size(), " ");
    for (char c : std::string("you")) {
      ed.insert(ed.text().size(), std::string(1, c));
    }
    // three steps: "hello", " ", "you"
    assert(ed.text() == "hello you" && ed.history() == 3 &&
           "insert() should merge consecutive typing into one history step");
    assert(ed.undo() && ed.text() == "hello " &&
           "undo() should revert a merged run of typing as one step");
    assert(ed.undo() && ed.undo() && ed.text().empty() &&
           "undo() should revert each merged step back to empty text");
    assert(ed.redo() && ed.text() == "hello" &&
           "redo() should reapply a merged run of typing as one step");
    ed.erase(0, 1);
    assert(ed.text() == "ello" && !ed.redo() && "erase() should apply and clear the redo history");
    assert(ed.undo() && ed.text() == "hello" && "undo() should revert the most recent edit");
  }
  // END TEST 2
  // TEST 3: a memory cap on history
  {
    Editor ed(2);  // history capped at 2 steps
    ed.insert(0, "a");
    ed.insert(0, "b");
    ed.insert(0, "c");  // each at the front: no merging
    assert(ed.text() == "cba" && ed.history() == 2 &&
           "history() should be capped at the configured limit");
    assert(ed.undo() && ed.undo() && !ed.undo() && ed.text() == "a" &&
           "undo() should stop once the oldest step was dropped by the cap");
  }
  // END TEST 3
  return 0;
}
