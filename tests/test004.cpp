// test004.cpp - inline media terminal cursor handling
//
// Copyright (c) 2026 Kristofer Berggren
// All rights reserved.
//
// nchat is distributed under the MIT license, see LICENSE for details.

#include <iostream>
#include <string>

#include "uimediacursor.h"

#include "unittest.h"

static void TestResumeAndSuspendBalanceCursorState()
{
  UiMediaCursor cursor;

  unittest::ExpectEqual(std::string, cursor.Save(true), "\0337");
  unittest::ExpectEqual(std::string, cursor.Save(true), "");
  unittest::ExpectEqual(std::string, cursor.Restore(), "\0338");
  unittest::ExpectEqual(std::string, cursor.Restore(), "");
}

static void TestNoActiveVideoDoesNotSaveCursor()
{
  UiMediaCursor cursor;

  unittest::ExpectEqual(std::string, cursor.Save(false), "");
  unittest::ExpectEqual(std::string, cursor.Restore(), "");
}

int main()
{
  int rv = 0;
  try
  {
    TestResumeAndSuspendBalanceCursorState();
    TestNoActiveVideoDoesNotSaveCursor();
  }
  catch (const std::exception& ex)
  {
    std::cout << "exception: " << ex.what() << std::endl;
    rv = 1;
  }
  return rv;
}
