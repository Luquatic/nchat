// test005.cpp - inline video playback policy
//
// Copyright (c) 2026 Kristofer Berggren
// All rights reserved.
//
// nchat is distributed under the MIT license, see LICENSE for details.

#include <iostream>
#include <string>

#include "uimediapolicy.h"

#include "unittest.h"

static void TestOnlySelectedVideoAutoplays()
{
  unittest::ExpectFalse(UiMediaPolicy::ShouldAutoplayVideo(true, false, true, true));
  unittest::ExpectTrue(UiMediaPolicy::ShouldAutoplayVideo(true, true, true, true));
}

static void TestAutoplayRequiresSupportedVideoOutput()
{
  unittest::ExpectFalse(UiMediaPolicy::ShouldAutoplayVideo(false, true, true, true));
  unittest::ExpectFalse(UiMediaPolicy::ShouldAutoplayVideo(true, true, false, true));
  unittest::ExpectFalse(UiMediaPolicy::ShouldAutoplayVideo(true, true, true, false));
}

static void TestThumbnailUsesNerdFontPlayIcon()
{
  const std::string filter = UiMediaPolicy::GetVideoPreviewFilter();

  unittest::ExpectTrue(filter.find("JetBrainsMono Nerd Font Propo") != std::string::npos);
  unittest::ExpectTrue(filter.find("\U000f040a") != std::string::npos);
  unittest::ExpectTrue(filter.find("box=1") == std::string::npos);
  unittest::ExpectTrue(filter.find("borderw=4") != std::string::npos);
  unittest::ExpectEqual(std::string, UiMediaPolicy::GetVideoPreviewCacheVersion(), "v5");
}

int main()
{
  int rv = 0;
  try
  {
    TestOnlySelectedVideoAutoplays();
    TestAutoplayRequiresSupportedVideoOutput();
    TestThumbnailUsesNerdFontPlayIcon();
  }
  catch (const std::exception& ex)
  {
    std::cout << "exception: " << ex.what() << std::endl;
    rv = 1;
  }
  return rv;
}
