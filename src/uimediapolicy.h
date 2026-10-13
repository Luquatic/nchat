// uimediapolicy.h
//
// Copyright (c) 2026 Kristofer Berggren
// All rights reserved.
//
// nchat is distributed under the MIT license, see LICENSE for details.

#pragma once

#include <string>

namespace UiMediaPolicy
{
  inline bool ShouldAutoplayVideo(bool p_IsVideo, bool p_IsSelected,
                                  bool p_HasMpv, bool p_HasKitty)
  {
    return p_IsVideo && p_IsSelected && p_HasMpv && p_HasKitty;
  }

  inline std::string GetVideoPreviewFilter()
  {
    return "drawtext=font='JetBrainsMono Nerd Font Propo':text='\U000f040a':fontcolor=white:fontsize=h/6:"
      "x=(w-text_w)/2:y=(h-text_h)/2:borderw=4:bordercolor=black";
  }

  inline std::string GetVideoPreviewCacheVersion()
  {
    return "v5";
  }
}
