// uimediacursor.h
//
// Copyright (c) 2026 Kristofer Berggren
// All rights reserved.
//
// nchat is distributed under the MIT license, see LICENSE for details.

#pragma once

#include <string>

class UiMediaCursor
{
public:
  std::string Save(bool p_HasActiveVideo)
  {
    if (!p_HasActiveVideo || m_Saved) return "";

    m_Saved = true;
    return "\0337";
  }

  std::string Restore()
  {
    if (!m_Saved) return "";

    m_Saved = false;
    return "\0338";
  }

private:
  bool m_Saved = false;
};
