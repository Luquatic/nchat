// uilistlayout.h
//
// Copyright (c) 2026 Kristofer Berggren
// All rights reserved.
//
// nchat is distributed under the MIT license, see LICENSE for details.

#pragma once

#include <algorithm>

namespace UiListLayout {
constexpr int MinWidth = 3;
constexpr int DefaultWidth = 14;

inline int VisibleWidth(int p_ScreenWidth, int p_RequestedWidth) {
  static const int reservedChatWidth = 2; // border plus one chat column
  if ((p_RequestedWidth < MinWidth) ||
      (p_ScreenWidth < MinWidth + reservedChatWidth))
    return 0;
  return std::min(p_RequestedWidth, p_ScreenWidth - reservedChatWidth);
}
} // namespace UiListLayout
