// test006.cpp - Vim compose motions
//
// Copyright (c) 2026 Kristofer Berggren
// All rights reserved.
//
// nchat is distributed under the MIT license, see LICENSE for details.

#include <iostream>
#include <string>

#include "uivimmotion.h"

#include "unittest.h"

static void TestHjklAreComposeMotions()
{
  unittest::ExpectTrue(UiVimMotion::IsMotionKey(L'h'));
  unittest::ExpectTrue(UiVimMotion::IsMotionKey(L'j'));
  unittest::ExpectTrue(UiVimMotion::IsMotionKey(L'k'));
  unittest::ExpectTrue(UiVimMotion::IsMotionKey(L'l'));
}

static void TestVerticalMotionsPreserveColumn()
{
  const std::wstring text = L"first\nsecond\nthird";

  unittest::ExpectEqual(int, UiVimMotion::LineDown(text, 2, 1), 8);
  unittest::ExpectEqual(int, UiVimMotion::LineUp(text, 8, 1), 2);
  unittest::ExpectEqual(int, UiVimMotion::LineDown(text, 2, 2), 15);
}

static void TestVerticalMotionsClampToShorterLines()
{
  const std::wstring text = L"long line\nx\nlast";

  unittest::ExpectEqual(int, UiVimMotion::LineDown(text, 7, 1), 11);
  unittest::ExpectEqual(int, UiVimMotion::LineDown(text, 7, 2), 16);
}

static void TestUnavailableVerticalMotionsAreInvalid()
{
  const std::wstring text = L"first\nsecond";

  unittest::ExpectEqual(int, UiVimMotion::LineUp(text, 2, 1), -1);
  unittest::ExpectEqual(int, UiVimMotion::LineDown(text, 8, 1), -1);
  unittest::ExpectEqual(int, UiVimMotion::LineDown(text, 2, 2), 8);
}

static void TestVerticalMotionsNeverLandOnEmojiPadding()
{
  const wchar_t pad = 1;
  const std::wstring text = std::wstring(L"ab\n") + L'\U0001f600' + pad + L'c';

  unittest::ExpectEqual(int, UiVimMotion::LineDown(text, 1, 1, pad), 3);
}

static void TestHorizontalMotionsSkipEmojiPadding()
{
  const wchar_t pad = 1;
  const std::wstring text = std::wstring(1, L'\U0001f600') + pad + L'x';

  unittest::ExpectEqual(int, UiVimMotion::Left(text, 2, 1, pad), 0);
  unittest::ExpectEqual(int, UiVimMotion::Right(text, 0, 1, pad), 2);
}

static void TestBufferLineMotionsSupportCounts()
{
  const std::wstring text = L"one\ntwo\nthree";

  unittest::ExpectEqual(int, UiVimMotion::FirstLine(text, 1), 0);
  unittest::ExpectEqual(int, UiVimMotion::FirstLine(text, 2), 4);
  unittest::ExpectEqual(int, UiVimMotion::FirstLine(text, 99), 8);
  unittest::ExpectEqual(int, UiVimMotion::LastLine(text, 0), 8);
  unittest::ExpectEqual(int, UiVimMotion::LastLine(text, 2), 4);
}

static void TestBufferLineMotionsHandleEmptyText()
{
  unittest::ExpectEqual(int, UiVimMotion::FirstLine(L"", 1), 0);
  unittest::ExpectEqual(int, UiVimMotion::LastLine(L"", 0), 0);
}

static void TestOperatorAndMotionCountsMultiply()
{
  unittest::ExpectEqual(int, UiVimMotion::CombineCounts(2, 3), 6);
  unittest::ExpectEqual(int, UiVimMotion::CombineCounts(1000, 1000), 100000);
}

int main()
{
  int rv = 0;
  try
  {
    TestHjklAreComposeMotions();
    TestVerticalMotionsPreserveColumn();
    TestVerticalMotionsClampToShorterLines();
    TestUnavailableVerticalMotionsAreInvalid();
    TestVerticalMotionsNeverLandOnEmojiPadding();
    TestHorizontalMotionsSkipEmojiPadding();
    TestBufferLineMotionsSupportCounts();
    TestBufferLineMotionsHandleEmptyText();
    TestOperatorAndMotionCountsMultiply();
  }
  catch (const std::exception& ex)
  {
    std::cout << "exception: " << ex.what() << std::endl;
    rv = 1;
  }
  return rv;
}
