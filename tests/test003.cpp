// test003.cpp - emoji skin tone handling
//
// Copyright (c) 2026 Kristofer Berggren
// All rights reserved.
//
// nchat is distributed under the MIT license, see LICENSE for details.

#include <iostream>
#include <string>

#include "emojiutil.h"

#include "unittest.h"

static void TestSkinToneSupport() {
  unittest::ExpectTrue(EmojiUtil::SupportsSkinTone("👍"));
  unittest::ExpectTrue(EmojiUtil::SupportsSkinTone("🧑‍💻"));
  unittest::ExpectFalse(EmojiUtil::SupportsSkinTone("😀"));
}

static void TestApplySkinTone() {
  unittest::ExpectEqual(
      std::string, EmojiUtil::ApplySkinTone("👍", EmojiSkinToneMedium), "👍🏽");
  unittest::ExpectEqual(
      std::string, EmojiUtil::ApplySkinTone("😀", EmojiSkinToneDark), "😀");
  unittest::ExpectEqual(
      std::string, EmojiUtil::ApplySkinTone("🧑‍💻", EmojiSkinToneDark),
      "🧑🏿‍💻");
  unittest::ExpectEqual(
      std::string, EmojiUtil::ApplySkinTone("☝️", EmojiSkinToneLight), "☝🏻");
  unittest::ExpectEqual(
      std::string, EmojiUtil::ApplySkinTone("👍🏻", EmojiSkinToneMediumDark),
      "👍🏾");
  unittest::ExpectEqual(std::string,
                        EmojiUtil::ApplySkinTone("👍🏻", EmojiSkinToneNeutral),
                        "👍");
}

static void TestSkinToneMetadata() {
  unittest::ExpectEqual(std::string,
                        EmojiUtil::GetSkinToneEmoji(EmojiSkinToneLight), "🏻");
  unittest::ExpectEqual(std::string,
                        EmojiUtil::GetSkinToneName(EmojiSkinToneMediumLight),
                        "Medium-light");
  unittest::ExpectEqual(std::string,
                        EmojiUtil::GetSkinToneText(EmojiSkinToneDark),
                        ":dark_skin_tone:");
}

static void TestDefaultView() {
  const std::set<std::string> &view = EmojiUtil::GetView();
  unittest::ExpectTrue(view.count(":heart_suit:") != 0);
  unittest::ExpectTrue(view.count(":red_heart:") != 0);
}

int main() {
  int rv = 0;
  try {
    TestSkinToneSupport();
    TestApplySkinTone();
    TestSkinToneMetadata();
    TestDefaultView();
  } catch (const std::exception &ex) {
    std::cout << "exception: " << ex.what() << std::endl;
    rv = 1;
  }
  return rv;
}
