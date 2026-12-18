// test007.cpp - Vim compose undo and selection
//
// Copyright (c) 2026 Kristofer Berggren
// All rights reserved.
//
// nchat is distributed under the MIT license, see LICENSE for details.

#include <iostream>
#include <string>

#include "uivimedit.h"

#include "unittest.h"

static void TestInsertSessionIsOneUndoStep() {
  UiVimEditHistory history;
  std::wstring text = L"hello";
  int pos = 5;

  history.Begin("profile", "chat", text, pos);
  text += L" world";
  pos = 11;
  history.Begin("profile", "chat", text, pos);
  text += L"!";
  pos = 12;
  history.Commit("profile", "chat", text);

  unittest::ExpectTrue(history.Undo("profile", "chat", text, pos));
  unittest::ExpectEqual(std::wstring, text, L"hello");
  unittest::ExpectEqual(int, pos, 5);
  unittest::ExpectFalse(history.Undo("profile", "chat", text, pos));
}

static void TestRepeatedUndoWalksHistory() {
  UiVimEditHistory history;
  std::wstring text = L"one";
  int pos = 3;

  history.Begin("profile", "chat", text, pos);
  text = L"two";
  history.Commit("profile", "chat", text);
  history.Begin("profile", "chat", text, pos);
  text = L"three";
  history.Commit("profile", "chat", text);

  unittest::ExpectTrue(history.Undo("profile", "chat", text, pos));
  unittest::ExpectEqual(std::wstring, text, L"two");
  unittest::ExpectTrue(history.Undo("profile", "chat", text, pos));
  unittest::ExpectEqual(std::wstring, text, L"one");
}

static void TestUndoHistoryIsPerChat() {
  UiVimEditHistory history;
  std::wstring chatA = L"a";
  std::wstring chatB = L"b";
  int posA = 1;
  int posB = 1;

  history.Begin("profile", "a", chatA, posA);
  chatA = L"aa";
  history.Commit("profile", "a", chatA);
  history.Begin("profile", "b", chatB, posB);
  chatB = L"bb";
  history.Commit("profile", "b", chatB);

  unittest::ExpectTrue(history.Undo("profile", "a", chatA, posA));
  unittest::ExpectEqual(std::wstring, chatA, L"a");
  unittest::ExpectEqual(std::wstring, chatB, L"bb");
  unittest::ExpectTrue(history.Undo("profile", "b", chatB, posB));
  unittest::ExpectEqual(std::wstring, chatB, L"b");
}

static void TestNoOpDoesNotCreateUndoStep() {
  UiVimEditHistory history;
  std::wstring text = L"same";
  int pos = 2;

  history.Begin("profile", "chat", text, pos);
  history.Commit("profile", "chat", text);

  unittest::ExpectFalse(history.Undo("profile", "chat", text, pos));
}

static void TestWholeBufferSelectionIgnoresCursor() {
  const std::wstring text = L"\nfirst\nsecond\n";
  const UiVimSelectionRange range = UiVimWholeBufferRange(text);

  unittest::ExpectTrue(range.valid);
  unittest::ExpectEqual(int, range.first, 0);
  unittest::ExpectEqual(int, range.last, (int)text.size() - 1);
}

static void TestEmptyBufferHasNoSelectionRange() {
  const UiVimSelectionRange range = UiVimWholeBufferRange(L"");

  unittest::ExpectFalse(range.valid);
  unittest::ExpectEqual(int, range.first, 0);
  unittest::ExpectEqual(int, range.last, 0);
}

static void TestMovedDraftKeepsUndoHistory() {
  UiVimEditHistory history;
  std::wstring text = L"draft";
  int pos = 5;

  history.Begin("profile", "old", text, pos);
  text = L"changed";
  history.Commit("profile", "old", text);
  history.Move("profile", "old", "new");

  unittest::ExpectFalse(history.Undo("profile", "old", text, pos));
  unittest::ExpectTrue(history.Undo("profile", "new", text, pos));
  unittest::ExpectEqual(std::wstring, text, L"draft");
}

static void TestMovedDraftClearsStaleDestinationHistory() {
  UiVimEditHistory history;
  std::wstring text = L"destination";
  int pos = 11;

  history.Begin("profile", "new", text, pos);
  text = L"changed";
  history.Commit("profile", "new", text);
  history.Move("profile", "old", "new");

  unittest::ExpectFalse(history.Undo("profile", "new", text, pos));
}

static void TestClipboardTextOmitsEmojiPadding() {
  const wchar_t pad = 1;
  const std::wstring text = std::wstring(L"a") + L'\U0001f600' + pad + L'b';

  unittest::ExpectEqual(std::wstring, UiVimClipboardText(text, pad),
                        std::wstring(L"a\U0001f600b"));
}

int main() {
  int rv = 0;
  try {
    TestInsertSessionIsOneUndoStep();
    TestRepeatedUndoWalksHistory();
    TestUndoHistoryIsPerChat();
    TestNoOpDoesNotCreateUndoStep();
    TestWholeBufferSelectionIgnoresCursor();
    TestEmptyBufferHasNoSelectionRange();
    TestMovedDraftKeepsUndoHistory();
    TestMovedDraftClearsStaleDestinationHistory();
    TestClipboardTextOmitsEmojiPadding();
  } catch (const std::exception &ex) {
    std::cout << "exception: " << ex.what() << std::endl;
    rv = 1;
  }
  return rv;
}
