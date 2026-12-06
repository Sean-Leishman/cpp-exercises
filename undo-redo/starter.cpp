// Text editor with undo and redo. Write your code above main(); the tests are in main() below.
#include <cassert>
#include <string>

// TODO: write a class Editor holding a string.
// insert(pos, s) and erase(pos, len) edit it; text() returns it.
// undo() reverses the last edit and redo() re-applies the last undone one;
// both return false when there's nothing to do.

int main() {
  // TEST 1: undo and redo
  {
    Editor ed;
    ed.insert(0, "world");
    ed.insert(0, "hello ");
    ed.erase(0, 1);
    assert(ed.text() == "ello world" && "insert() and erase() should apply edits to the text");
    assert(ed.undo() && ed.text() == "hello world" && "undo() should revert the most recent edit");
    assert(ed.undo() && ed.text() == "world" && "undo() should revert the most recent edit");
    assert(ed.redo() && ed.text() == "hello world" && "redo() should reapply the last undone edit");
    ed.insert(0, ">");  // a new edit clears redo
    assert(!ed.redo() && ed.text() == ">hello world" && "insert() should clear the redo history");
    while (ed.undo()) {
    }
    assert(ed.text() == "" && !ed.undo() && "undo() should return false once all edits are undone");
  }
  // END TEST 1

  // Paste each later TEST block here, below END TEST 1.
}
