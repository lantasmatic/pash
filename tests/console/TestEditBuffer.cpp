// EditBuffer is internal to the console library; this suite compiles it directly (tests/CMakeLists.txt).
#include "EditBuffer.h"

#include <doctest/doctest.h>

#include <string>

using pash::console::detail::EditBuffer;

TEST_CASE("Inserting moves the cursor past the text")
{
    EditBuffer buffer;
    buffer.Insert("helo");
    CHECK(buffer.Text() == "helo");
    CHECK(buffer.Cursor() == 4);
    buffer.MoveLeft();
    buffer.Insert("l");
    CHECK(buffer.Text() == "hello");
    CHECK(buffer.Cursor() == 4);
}

TEST_CASE("Movement and deletion step over whole characters")
{
    EditBuffer buffer;
    buffer.Reset("e\xCC\x81\xE4\xB8\xAD"); // e + combining acute, then a CJK character
    CHECK(buffer.Cursor() == 6);
    buffer.MoveLeft();
    CHECK(buffer.Cursor() == 3);
    buffer.MoveLeft();
    CHECK(buffer.Cursor() == 0);
    CHECK_FALSE(buffer.MoveLeft());
    buffer.MoveRight();
    CHECK(buffer.Cursor() == 3);
    buffer.DeleteBackward();
    CHECK(buffer.Text() == "\xE4\xB8\xAD");
    buffer.DeleteForward();
    CHECK(buffer.Text().empty());
}

TEST_CASE("SetCursor lands on a character boundary")
{
    EditBuffer buffer;
    buffer.Reset("e\xCC\x81x");
    buffer.SetCursor(2); // inside the accent
    CHECK(buffer.Cursor() == 0);
    buffer.SetCursor(99);
    CHECK(buffer.Cursor() == 4);
}

TEST_CASE("Words are letters and digits")
{
    EditBuffer buffer;
    buffer.Reset("cd /work/git-hub now");
    buffer.MoveWordLeft();
    CHECK(buffer.Cursor() == 17); // before "now"
    buffer.MoveWordLeft();
    CHECK(buffer.Cursor() == 13); // before "hub"
    buffer.MoveWordLeft();
    CHECK(buffer.Cursor() == 9); // before "git"
    buffer.MoveWordRight();
    CHECK(buffer.Cursor() == 12); // after "git"
    buffer.MoveStart();
    buffer.MoveWordRight();
    CHECK(buffer.Cursor() == 2); // after "cd"
}

TEST_CASE("Killing words: Alt-Backspace stops at punctuation, Ctrl-W at whitespace")
{
    EditBuffer buffer;
    buffer.Reset("cd /work/github");
    buffer.KillWordBackward(false);
    CHECK(buffer.Text() == "cd /work/");
    buffer.Reset("cd /work/github");
    buffer.KillWordBackward(true);
    CHECK(buffer.Text() == "cd ");
    CHECK(buffer.KillBuffer() == "/work/github");
}

TEST_CASE("Killing to the ends of the line")
{
    EditBuffer buffer;
    buffer.Reset("hello world");
    buffer.SetCursor(5);
    buffer.KillToLineEnd();
    CHECK(buffer.Text() == "hello");
    CHECK(buffer.KillBuffer() == " world");
    buffer.KillToLineStart();
    CHECK(buffer.Text().empty());
    CHECK(buffer.KillBuffer() == "hello world"); // consecutive kills collect, as in Emacs
}

TEST_CASE("Consecutive kills collect in the kill buffer, and Yank brings them back")
{
    EditBuffer buffer;
    buffer.Reset("one two three");
    buffer.KillWordBackward(true);
    buffer.KillWordBackward(true);
    CHECK(buffer.Text() == "one ");
    CHECK(buffer.KillBuffer() == "two three");
    buffer.Yank();
    CHECK(buffer.Text() == "one two three");

    buffer.EndRun();
    buffer.KillWordBackward(true);
    CHECK(buffer.KillBuffer() == "three"); // a new run replaces the buffer
}

TEST_CASE("Transpose swaps characters")
{
    EditBuffer buffer;
    buffer.Reset("ab");
    buffer.Transpose();
    CHECK(buffer.Text() == "ba");

    buffer.Reset("abc");
    buffer.SetCursor(1);
    buffer.Transpose();
    CHECK(buffer.Text() == "bac");
    CHECK(buffer.Cursor() == 2);

    buffer.Reset("a");
    CHECK_FALSE(buffer.Transpose());
}

TEST_CASE("Undo restores the text and the cursor, a run of typing at once")
{
    EditBuffer buffer;
    buffer.Insert("a");
    buffer.Insert("b");
    buffer.Insert("c");
    buffer.EndRun();
    buffer.Insert(" d");
    CHECK(buffer.Undo());
    CHECK(buffer.Text() == "abc");
    CHECK(buffer.Undo());
    CHECK(buffer.Text().empty());
    CHECK_FALSE(buffer.Undo());

    buffer.Reset("keep this");
    buffer.KillWordBackward(true);
    buffer.Undo();
    CHECK(buffer.Text() == "keep this");
    CHECK(buffer.Cursor() == 9);
}

TEST_CASE("Undo can be turned off")
{
    EditBuffer buffer;
    buffer.SetUndo(false);
    buffer.Insert("secret");
    CHECK_FALSE(buffer.Undo());
}

TEST_CASE("Lines: starts, ends, and joining with Ctrl-K")
{
    EditBuffer buffer;
    buffer.Reset("ab\ncd\nef");
    CHECK(buffer.LineStart(4) == 3);
    CHECK(buffer.LineEnd(4) == 5);
    buffer.SetCursor(4);
    buffer.MoveLineStart();
    CHECK(buffer.Cursor() == 3);
    buffer.MoveLineEnd();
    CHECK(buffer.Cursor() == 5);
    buffer.KillToLineEnd(); // at the end of the line: the line break
    CHECK(buffer.Text() == "ab\ncdef");
}

TEST_CASE("Replace swaps a range, as completion does")
{
    EditBuffer buffer;
    buffer.Reset("cat /wo");
    buffer.Replace(4, 7, "/work/");
    CHECK(buffer.Text() == "cat /work/");
    CHECK(buffer.Cursor() == 10);
}
