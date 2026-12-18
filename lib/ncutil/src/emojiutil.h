// emojiutil.h
//
// Copyright (c) 2022 Kristofer Berggren
// All rights reserved.
//
// nchat is distributed under the MIT license, see LICENSE for details.

#pragma once

#include <map>
#include <set>
#include <string>

enum EmojiSkinTone {
  EmojiSkinToneNeutral = 0,
  EmojiSkinToneLight = 1,
  EmojiSkinToneMediumLight = 2,
  EmojiSkinToneMedium = 3,
  EmojiSkinToneMediumDark = 4,
  EmojiSkinToneDark = 5,
};

class EmojiUtil {
public:
  static std::string Emojize(const std::string &p_Str, bool p_Pad);
  static std::string Textize(const std::string &p_In);
  static bool SupportsSkinTone(const std::string &p_Emoji);
  static std::string ApplySkinTone(const std::string &p_Emoji,
                                   EmojiSkinTone p_Tone);
  static std::string GetSkinToneEmoji(EmojiSkinTone p_Tone);
  static std::string GetSkinToneName(EmojiSkinTone p_Tone);
  static std::string GetSkinToneText(EmojiSkinTone p_Tone);
  static const std::map<std::string, std::string> &GetMap();
  static const std::set<std::string> &GetView();
  static std::string StripVs16(const std::string &p_Str);
};
