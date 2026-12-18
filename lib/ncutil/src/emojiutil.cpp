// emojiutil.cpp
//
// Copyright (c) 2022 Kristofer Berggren
// All rights reserved.
//
// nchat is distributed under the MIT license, see LICENSE for details.

#include "emojiutil.h"

#include <cstdint>
#include <cstring>
#include <vector>

#include "emojiutil_map.h"
#include "emojiutil_view.h"
#include "strutil.h"

namespace {
bool IsSkinToneBase(uint32_t p_CodePoint) {
  return (p_CodePoint == 0x261d) || (p_CodePoint == 0x26f9) ||
         ((p_CodePoint >= 0x270a) && (p_CodePoint <= 0x270d)) ||
         (p_CodePoint == 0x1f385) ||
         ((p_CodePoint >= 0x1f3c2) && (p_CodePoint <= 0x1f3c4)) ||
         (p_CodePoint == 0x1f3c7) || (p_CodePoint == 0x1f3ca) ||
         ((p_CodePoint >= 0x1f3cb) && (p_CodePoint <= 0x1f3cc)) ||
         ((p_CodePoint >= 0x1f442) && (p_CodePoint <= 0x1f443)) ||
         ((p_CodePoint >= 0x1f446) && (p_CodePoint <= 0x1f450)) ||
         ((p_CodePoint >= 0x1f466) && (p_CodePoint <= 0x1f478)) ||
         (p_CodePoint == 0x1f47c) ||
         ((p_CodePoint >= 0x1f481) && (p_CodePoint <= 0x1f483)) ||
         ((p_CodePoint >= 0x1f485) && (p_CodePoint <= 0x1f487)) ||
         (p_CodePoint == 0x1f48f) || (p_CodePoint == 0x1f491) ||
         (p_CodePoint == 0x1f4aa) ||
         ((p_CodePoint >= 0x1f574) && (p_CodePoint <= 0x1f575)) ||
         (p_CodePoint == 0x1f57a) || (p_CodePoint == 0x1f590) ||
         ((p_CodePoint >= 0x1f595) && (p_CodePoint <= 0x1f596)) ||
         ((p_CodePoint >= 0x1f645) && (p_CodePoint <= 0x1f647)) ||
         ((p_CodePoint >= 0x1f64b) && (p_CodePoint <= 0x1f64f)) ||
         (p_CodePoint == 0x1f6a3) ||
         ((p_CodePoint >= 0x1f6b4) && (p_CodePoint <= 0x1f6b6)) ||
         (p_CodePoint == 0x1f6c0) || (p_CodePoint == 0x1f6cc) ||
         (p_CodePoint == 0x1f90c) || (p_CodePoint == 0x1f90f) ||
         (p_CodePoint == 0x1f918) ||
         ((p_CodePoint >= 0x1f919) && (p_CodePoint <= 0x1f91f)) ||
         (p_CodePoint == 0x1f926) ||
         ((p_CodePoint >= 0x1f930) && (p_CodePoint <= 0x1f939)) ||
         ((p_CodePoint >= 0x1f93c) && (p_CodePoint <= 0x1f93e)) ||
         (p_CodePoint == 0x1f977) ||
         ((p_CodePoint >= 0x1f9b5) && (p_CodePoint <= 0x1f9b6)) ||
         ((p_CodePoint >= 0x1f9b8) && (p_CodePoint <= 0x1f9b9)) ||
         (p_CodePoint == 0x1f9bb) ||
         ((p_CodePoint >= 0x1f9cd) && (p_CodePoint <= 0x1f9cf)) ||
         ((p_CodePoint >= 0x1f9d1) && (p_CodePoint <= 0x1f9dd)) ||
         ((p_CodePoint >= 0x1fac3) && (p_CodePoint <= 0x1fac5)) ||
         ((p_CodePoint >= 0x1faf0) && (p_CodePoint <= 0x1faf8));
}

bool IsSkinTone(uint32_t p_CodePoint) {
  return (p_CodePoint >= 0x1f3fb) && (p_CodePoint <= 0x1f3ff);
}

std::vector<uint32_t> DecodeUtf8(const std::string &p_Str) {
  std::vector<uint32_t> codePoints;
  for (size_t i = 0; i < p_Str.size();) {
    const unsigned char c = p_Str[i];
    uint32_t codePoint = c;
    size_t count = 1;
    if ((c & 0xe0) == 0xc0) {
      codePoint = c & 0x1f;
      count = 2;
    } else if ((c & 0xf0) == 0xe0) {
      codePoint = c & 0x0f;
      count = 3;
    } else if ((c & 0xf8) == 0xf0) {
      codePoint = c & 0x07;
      count = 4;
    }

    if ((i + count) > p_Str.size())
      return std::vector<uint32_t>();
    for (size_t j = 1; j < count; ++j) {
      const unsigned char continuation = p_Str[i + j];
      if ((continuation & 0xc0) != 0x80)
        return std::vector<uint32_t>();
      codePoint = (codePoint << 6) | (continuation & 0x3f);
    }
    codePoints.push_back(codePoint);
    i += count;
  }
  return codePoints;
}

void AppendUtf8(std::string &p_Str, uint32_t p_CodePoint) {
  if (p_CodePoint <= 0x7f) {
    p_Str += static_cast<char>(p_CodePoint);
  } else if (p_CodePoint <= 0x7ff) {
    p_Str += static_cast<char>(0xc0 | (p_CodePoint >> 6));
    p_Str += static_cast<char>(0x80 | (p_CodePoint & 0x3f));
  } else if (p_CodePoint <= 0xffff) {
    p_Str += static_cast<char>(0xe0 | (p_CodePoint >> 12));
    p_Str += static_cast<char>(0x80 | ((p_CodePoint >> 6) & 0x3f));
    p_Str += static_cast<char>(0x80 | (p_CodePoint & 0x3f));
  } else {
    p_Str += static_cast<char>(0xf0 | (p_CodePoint >> 18));
    p_Str += static_cast<char>(0x80 | ((p_CodePoint >> 12) & 0x3f));
    p_Str += static_cast<char>(0x80 | ((p_CodePoint >> 6) & 0x3f));
    p_Str += static_cast<char>(0x80 | (p_CodePoint & 0x3f));
  }
}
} // namespace

std::string EmojiUtil::Emojize(const std::string &p_Str, bool p_Pad) {
  std::string str = p_Str;
  std::size_t position = 0;
  std::size_t firstColon = std::string::npos;
  while (firstColon = str.find(":", position),
         firstColon != std::string::npos) {
    std::size_t secondColon = str.find(":", firstColon + 1);
    if (secondColon != std::string::npos) {
      std::string colonStr =
          str.substr(firstColon, secondColon - firstColon + 1);
      std::map<std::string, std::string>::iterator it = s_Map.find(colonStr);
      if (it != s_Map.end()) {
        std::string emoji =
            it->second + (p_Pad ? std::string(1, EMOJI_PAD) : "");
        str.replace(firstColon, secondColon - firstColon + 1, emoji);
      }
    }

    position = firstColon + 1;
  }

  return str;
}

std::string EmojiUtil::Textize(const std::string &p_In) {
  static const std::map<std::string, std::string> emojiToText = []() {
    // map both fully-qualified and bare (no VS16) forms, as protocols send
    // either, and prefer the name listed in the emoji picker over aliases
    std::map<std::string, std::string> emToText;
    for (const bool viewPass : {false, true}) {
      for (auto &emojiPair : s_Map) {
        if (viewPass && !s_View.count(emojiPair.first))
          continue;

        emToText[emojiPair.second] = emojiPair.first;
        emToText[StripVs16(emojiPair.second)] = emojiPair.first;
      }
    }

    return emToText;
  }();

  const bool enableDoubleMultiByteLookup = true;
  std::string out;
  const char *cstr = p_In.c_str();
  size_t charlen = 0;
  mbstate_t mbs;
  std::string mbprev;

  memset(&mbs, 0, sizeof(mbs));
  while ((charlen = mbrlen(cstr, MB_CUR_MAX, &mbs)) != 0 &&
         charlen != (size_t)-1 && charlen != (size_t)-2) {
    std::string mbcur = std::string(cstr, charlen);

    if (enableDoubleMultiByteLookup) {
      if (!mbprev.empty()) {
        std::string mbcomb = mbprev + mbcur;
        if (emojiToText.find(mbcomb) != emojiToText.end()) {
          out += emojiToText.at(mbcomb);
          mbcur.clear();
          mbprev.clear();
        } else {
          if (emojiToText.find(mbprev) != emojiToText.end()) {
            out += emojiToText.at(mbprev);
          } else {
            out += mbprev;
          }

          mbprev.clear();
        }
      }

      if (!mbcur.empty()) {
        mbprev = mbcur;
      }
    } else {
      if (emojiToText.find(mbcur) != emojiToText.end()) {
        out += emojiToText.at(mbcur);
      } else {
        out += mbcur;
      }
    }

    cstr += charlen;
  }

  if (enableDoubleMultiByteLookup && !mbprev.empty()) {
    if (emojiToText.find(mbprev) != emojiToText.end()) {
      out += emojiToText.at(mbprev);
    } else {
      out += mbprev;
    }
  }

  return out;
}

bool EmojiUtil::SupportsSkinTone(const std::string &p_Emoji) {
  const std::vector<uint32_t> codePoints = DecodeUtf8(p_Emoji);
  for (const uint32_t codePoint : codePoints) {
    if (IsSkinToneBase(codePoint))
      return true;
  }
  return false;
}

std::string EmojiUtil::ApplySkinTone(const std::string &p_Emoji,
                                     EmojiSkinTone p_Tone) {
  const std::vector<uint32_t> codePoints = DecodeUtf8(p_Emoji);
  if (codePoints.empty())
    return p_Emoji;

  const uint32_t tone =
      (p_Tone >= EmojiSkinToneLight) && (p_Tone <= EmojiSkinToneDark)
          ? (0x1f3fa + static_cast<uint32_t>(p_Tone))
          : 0;
  std::string emoji;
  for (size_t i = 0; i < codePoints.size(); ++i) {
    const uint32_t codePoint = codePoints[i];
    AppendUtf8(emoji, codePoint);
    if (IsSkinToneBase(codePoint)) {
      bool hasVariationSelector = false;
      if ((i + 1 < codePoints.size()) && (codePoints[i + 1] == 0xfe0f)) {
        hasVariationSelector = true;
        ++i;
      }
      if ((i + 1 < codePoints.size()) && IsSkinTone(codePoints[i + 1]))
        ++i;
      if (tone != 0) {
        AppendUtf8(emoji, tone);
      } else if (hasVariationSelector) {
        AppendUtf8(emoji, 0xfe0f);
      }
    }
  }
  return emoji;
}

std::string EmojiUtil::GetSkinToneEmoji(EmojiSkinTone p_Tone) {
  static const std::string tones[] = {"", "🏻", "🏼", "🏽", "🏾", "🏿"};
  const int tone = static_cast<int>(p_Tone);
  return ((tone >= EmojiSkinToneNeutral) && (tone <= EmojiSkinToneDark))
             ? tones[tone]
             : "";
}

std::string EmojiUtil::GetSkinToneName(EmojiSkinTone p_Tone) {
  static const std::string names[] = {"Neutral", "Light",       "Medium-light",
                                      "Medium",  "Medium-dark", "Dark"};
  const int tone = static_cast<int>(p_Tone);
  return ((tone >= EmojiSkinToneNeutral) && (tone <= EmojiSkinToneDark))
             ? names[tone]
             : names[0];
}

std::string EmojiUtil::GetSkinToneText(EmojiSkinTone p_Tone) {
  static const std::string names[] = {"",
                                      ":light_skin_tone:",
                                      ":medium_light_skin_tone:",
                                      ":medium_skin_tone:",
                                      ":medium_dark_skin_tone:",
                                      ":dark_skin_tone:"};
  const int tone = static_cast<int>(p_Tone);
  return ((tone >= EmojiSkinToneNeutral) && (tone <= EmojiSkinToneDark))
             ? names[tone]
             : "";
}

const std::map<std::string, std::string> &EmojiUtil::GetMap() { return s_Map; }

const std::set<std::string> &EmojiUtil::GetView() { return s_View; }

std::string EmojiUtil::StripVs16(const std::string &p_Str) {
  static const std::string vs16 = "\xef\xb8\x8f"; // U+FE0F
  std::string str = p_Str;
  std::size_t pos = 0;
  while ((pos = str.find(vs16, pos)) != std::string::npos) {
    str.erase(pos, vs16.size());
  }

  return str;
}
