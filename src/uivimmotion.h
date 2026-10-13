// uivimmotion.h
//
// Copyright (c) 2026 Kristofer Berggren
// All rights reserved.
//
// nchat is distributed under the MIT license, see LICENSE for details.

#pragma once

#include <algorithm>
#include <string>

namespace UiVimMotion
{
  inline int CombineCounts(int p_OperatorCount, int p_MotionCount)
  {
    const long long combined = (long long)std::max(p_OperatorCount, 1) * std::max(p_MotionCount, 1);
    return (int)std::min(combined, 100000LL);
  }

  inline int NormalizePadding(const std::wstring& p_Str, int p_Pos, wchar_t p_Pad, bool p_Forward)
  {
    if ((p_Pad != 0) && (p_Pos >= 0) && (p_Pos < (int)p_Str.size()) && (p_Str[p_Pos] == p_Pad))
    {
      p_Pos += p_Forward ? 1 : -1;
    }
    return p_Pos;
  }

  inline int Left(const std::wstring& p_Str, int p_Pos, int p_Count, wchar_t p_Pad = 0)
  {
    for (int i = 0; i < p_Count; ++i)
    {
      p_Pos = std::max(0, p_Pos - 1);
      p_Pos = NormalizePadding(p_Str, p_Pos, p_Pad, false);
    }
    return p_Pos;
  }

  inline int Right(const std::wstring& p_Str, int p_Pos, int p_Count, wchar_t p_Pad = 0)
  {
    for (int i = 0; i < p_Count; ++i)
    {
      p_Pos = std::min((int)p_Str.size(), p_Pos + 1);
      p_Pos = NormalizePadding(p_Str, p_Pos, p_Pad, true);
    }
    return p_Pos;
  }

  inline bool IsMotionKey(wint_t p_Key)
  {
    switch (p_Key)
    {
      case L'h': case L'j': case L'k': case L'l':
      case L'0': case L'^': case L'$':
      case L'w': case L'W': case L'e': case L'E': case L'b': case L'B':
      case L'(': case L')': case L'{': case L'}':
      case L'G':
        return true;
      default:
        return false;
    }
  }

  inline int LineStart(const std::wstring& p_Str, int p_Pos)
  {
    while ((p_Pos > 0) && (p_Str[p_Pos - 1] != L'\n'))
    {
      --p_Pos;
    }
    return p_Pos;
  }

  inline int LineEnd(const std::wstring& p_Str, int p_Pos)
  {
    const int size = (int)p_Str.size();
    while ((p_Pos < size) && (p_Str[p_Pos] != L'\n'))
    {
      ++p_Pos;
    }
    return p_Pos;
  }

  inline int FirstLine(const std::wstring& p_Str, int p_Count)
  {
    int pos = 0;
    for (int line = 1; line < std::max(p_Count, 1); ++line)
    {
      const int lineEnd = LineEnd(p_Str, pos);
      if (lineEnd >= (int)p_Str.size()) return LineStart(p_Str, (int)p_Str.size());
      pos = lineEnd + 1;
    }
    return pos;
  }

  inline int LastLine(const std::wstring& p_Str, int p_Count)
  {
    return (p_Count > 0) ? FirstLine(p_Str, p_Count) : LineStart(p_Str, (int)p_Str.size());
  }

  inline int LineDown(const std::wstring& p_Str, int p_Pos, int p_Count, wchar_t p_Pad = 0)
  {
    const int originalPos = p_Pos;
    const int column = p_Pos - LineStart(p_Str, p_Pos);
    for (int i = 0; i < p_Count; ++i)
    {
      const int lineEnd = LineEnd(p_Str, p_Pos);
      if (lineEnd >= (int)p_Str.size()) break;
      p_Pos = lineEnd + 1;
    }
    if (p_Pos == originalPos) return -1;
    const int target = std::min(LineStart(p_Str, p_Pos) + column, LineEnd(p_Str, p_Pos));
    return NormalizePadding(p_Str, target, p_Pad, false);
  }

  inline int LineUp(const std::wstring& p_Str, int p_Pos, int p_Count, wchar_t p_Pad = 0)
  {
    const int originalPos = p_Pos;
    const int column = p_Pos - LineStart(p_Str, p_Pos);
    for (int i = 0; i < p_Count; ++i)
    {
      const int lineStart = LineStart(p_Str, p_Pos);
      if (lineStart <= 0) break;
      p_Pos = lineStart - 1;
    }
    if (p_Pos == originalPos) return -1;
    const int target = std::min(LineStart(p_Str, p_Pos) + column, LineEnd(p_Str, p_Pos));
    return NormalizePadding(p_Str, target, p_Pad, false);
  }
}
