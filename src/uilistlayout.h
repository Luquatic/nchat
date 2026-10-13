// uilistlayout.h
//
// Copyright (c) 2026 Kristofer Berggren
// All rights reserved.
//
// nchat is distributed under the MIT license, see LICENSE for details.

#pragma once

#include <algorithm>

namespace UiListLayout
{
  inline int VisibleWidth(int p_ScreenWidth, int p_RequestedWidth)
  {
    static const int minListWidth = 3;
    static const int reservedChatWidth = 2; // border plus one chat column
    if ((p_RequestedWidth < minListWidth) ||
        (p_ScreenWidth < minListWidth + reservedChatWidth)) return 0;
    return std::min(p_RequestedWidth, p_ScreenWidth - reservedChatWidth);
  }
}
