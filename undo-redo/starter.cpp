// Text editor with undo/redo: starter file. Code on top, tests in main() below.
#include <cassert>
#include <string>

class Editor {
 public:
  void insert(size_t pos, const std::string& s) { text_.insert(pos, s); }
  void erase(size_t pos, size_t len) { text_.erase(pos, len); }
  bool undo() { return false; }  // TODO: reverse the last edit; false if there's nothing to undo
  bool redo() { return false; }  // TODO: re-apply the last undone edit
  const std::string& text() const { return text_; }
 private:
  std::string text_;
};

int main() {
  Editor ed;
  ed.insert(0, "hello");
  ed.insert(5, " world");
  ed.erase(0, 1);
  assert(ed.text() == "ello world" && "insert() and erase() should apply edits to the text");
  assert(ed.undo() && ed.text() == "hello world" && "undo() should revert the most recent edit");
  assert(ed.undo() && ed.text() == "hello" && "undo() should revert the most recent edit");
  assert(ed.redo() && ed.text() == "hello world" && "redo() should reapply the last undone edit");
}
